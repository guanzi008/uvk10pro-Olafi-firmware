/* K10 board specific Si4732 sequencing. The SW Radio overlay owns the UI,
 * persisted configuration and station data. All tuner state belongs to its caller. */
#include "apps/siradio/receiver.h"

static void si_down(struct app_si_receiver *r)
{
    if (r->powered) SI4732_PowerDown();
    r->powered=0;
}
static void si_bw(struct app_si_receiver *r)
{
    SI4732_SetProperty(r->mode == M_AM ? 0x3102 : 0x0101,
                (r->mode == M_AM ? 0x0100 : 0x9010) | r->bandwidth);
}
static void si_att(struct app_si_receiver *r)
{
    const uint8_t c[]={0x48,r->att!=0,r->att};
    SI4732_Io(c,3,NULL,0,20);
}
static void si_tune(struct app_si_receiver *r)
{
    uint32_t hz=r->hz;
    uint8_t c[6];

    c[0] = 0x40; c[1] = 0x01; c[4] = 0;
    uint16_t v;
    if (r->mode >= M_LSB) {
        const uint32_t k = (hz + 500u) / 1000u;
        v = (uint16_t)k;
        c[1] = r->mode == M_USB ? 0x80 : 0x40;

        SI4732_SetProperty(0x0100, (uint16_t)(int16_t)((int32_t)hz - (int32_t)(k * 1000u) + r->bfo));   /* SSB_BFO */
    } else {
        v = (uint16_t)(hz / 1000u);
    }
    c[5] = v >= 1800u;
    c[2] = (uint8_t)(v >> 8); c[3] = (uint8_t)v;
    // AM_TUNE_FREQ takes five argument bytes including both ANTCAP bytes.
    if (!SI4732_Io(c, sizeof(c), NULL, 0, 100)) {
        r->error = SI_TUNE;
        r->ok = false;
    }
}

static void si_open(struct app_si_receiver *r)
{
    const bool ssb = r->mode >= M_LSB;
    const uint8_t up[] = { 0x01, ssb ? 0x31 : 0x11, 0x05 };
    const uint8_t ctl[] = { 0x80, 0x04 }, set[] = { 0x81, 0x04 };
    r->ok = false;
    si_down(r);
    for (unsigned attempt = 0; attempt < 2; ++attempt) {
        if (attempt) SYSTEM_DelayMs(20);
        r->powered = true;
        r->error = SI_POWER;
        if (!SI4732_Io(up, sizeof(up), NULL, 0, 800)) goto failed;
        // AN332: XOSCEN requires 500 ms before the first tune. Count the
        // patch transfer against this time. Never spin waiting for a clock.
        uint32_t start = SCHEDULER_Cycles();
        r->error = SI_PATCH;
        if (ssb && !SI4732_LoadSsbPatch()) goto failed;
        uint32_t elapsed = (SCHEDULER_Cycles() - start) / 48000u;
        if (elapsed < 500u) SYSTEM_DelayMs(500u - elapsed);
        r->error = SI_REV;
        if (!SI4732_CheckRevision()) goto failed;
        r->error = SI_SETUP;
        if (!SI4732_SetProperty(0x4000, 63) ||
            !SI4732_Io(ctl, 2, NULL, 0, 20) || !SI4732_Io(set, 2, NULL, 0, 20) ||
            !SI4732_SetProperty(0x0201, K10_PROTO_SiRefclk())) goto failed;
        SI4732_SetProperty(0x3302, 0);
        SI4732_SetProperty(0x3103, 0x7800);
        si_att(r);
        si_bw(r);
        r->ok = true;
        r->error = SI_OK;
        si_tune(r);
        if (r->ok) return;
    failed:
        si_down(r);
        // LoadSsbPatch already retries hardware failures at normal bus speed.
        if (r->error == SI_PATCH) break;
    }
}
static void app_si_control(unsigned op,struct app_si_receiver *r)
{
    uint8_t resp[8];
    if (r->mode == M_FM || r->mode >= M_N) {
        si_down(r);
        r->ok = r->seeking = r->has_group = false;
        return;
    }
    switch(op) {
    case SI_RX_OPEN: si_open(r); break;
    case SI_RX_CLOSE: si_down(r); break;
    case SI_RX_TUNE: si_tune(r); break;
    case SI_RX_BW: si_bw(r); break;
    case SI_RX_ATT: si_att(r); break;
    case SI_RX_RDS: r->has_group = false; break;  /* legacy overlay */
    case SI_RX_SIGNAL: {
        const uint8_t cmd[]={0x43,1};
        r->rssi = r->snr = 0;
        if (r->powered && SI4732_Io(cmd,2,resp,6,20)) { r->rssi=resp[4]; r->snr=resp[5]; }
        break;
    }
    case SI_RX_SEEK_DOWN: case SI_RX_SEEK_UP: {
        const uint8_t cmd[]={0x41,op==SI_RX_SEEK_UP?12:4,0,0,0,r->hz>1800000};
        SI4732_SetProperty(0x3402,r->spacing/1000u);
        r->seeking=SI4732_Io(cmd,6,NULL,0,50);
        break;
    }
    case SI_RX_SEEK_STATUS: {
        const uint8_t cmd[]={0x42,1};
        if (SI4732_Io(cmd,2,resp,8,20) && (resp[0]&1)) {
            r->seeking=false;
            r->hz=((resp[2]<<8)|resp[3])*1000u;
        }
        break;
    }
    }
}

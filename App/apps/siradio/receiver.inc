/* K10 board specific Si4732 sequencing. The SW Radio overlay owns the UI,
 * persisted configuration and station data. All tuner state belongs to its caller. */
#include "apps/siradio/receiver.h"
#include "external/printf/printf.h"

static void si_property(uint16_t p, uint16_t v)
{
    const uint8_t c[] = {0x12,0,p>>8,p,v>>8,v};
    SI4732_Io(c,sizeof(c),NULL,0,20);
}
static void si_down(struct app_si_receiver *r)
{
    const uint8_t c=0x11;
    if (r->powered) SI4732_Io(&c,1,NULL,0,20);
    r->powered=0;
}
static void si_bw(struct app_si_receiver *r)
{
    if (r->mode != M_FM)
        si_property(r->mode == M_AM ? 0x3102 : 0x0101,
                    (r->mode == M_AM ? 0x0100 : 0x9010) | r->bandwidth);
}
static void si_att(struct app_si_receiver *r)
{
    const uint8_t c[]={r->mode==M_FM ? 0x28 : 0x48,r->att!=0,r->att};
    SI4732_Io(c,3,NULL,0,20);
}
static void si_tune(struct app_si_receiver *r)
{
    uint32_t hz=r->hz;
    uint8_t c[6];
    uint8_t n = 5;
    c[0] = 0x40; c[1] = 0x01; c[4] = 0; c[5] = 0;
    uint16_t v;
    if (r->mode == M_FM) {
        v = (uint16_t)(hz / 10000u); c[0] = 0x20; n = 4;
    } else if (r->mode >= M_LSB) {
        const uint32_t k = (hz + 500u) / 1000u;
        v = (uint16_t)k;
        c[1] = r->mode == M_USB ? 0x80 : 0x40;
        c[5] = k >= 1800u;
        n = 6;
        si_property(0x0100, (uint16_t)(int16_t)((int32_t)hz - (int32_t)(k * 1000u) + r->bfo));   /* SSB_BFO */
    } else {
        v = (uint16_t)(hz / 1000u);
    }
    c[2] = (uint8_t)(v >> 8); c[3] = (uint8_t)v;
    SI4732_Io(c, n, 0, 0, 100);
}
static void si_open(const app_api_t *api,struct app_si_receiver *r)
{
    uint32_t start=api->cycles_48mhz();
    si_down(r);
    const uint8_t m = r->mode;
    const uint8_t c[3] = { 0x01, m == M_FM ? 0x10 : (r->mode >= M_LSB) ? 0x31 : 0x11, 0x05 };
    r->powered = 1; /* A timed-out power-up or incomplete patch still needs POWER_DOWN. */
    r->ok = SI4732_Io(c, 3, 0, 0, 800);
    uint32_t up = api->cycles_48mhz();
    if (r->ok && (r->mode >= M_LSB)) r->ok = api->si_patch();
    uint32_t patched = api->cycles_48mhz();
    uint8_t rev[9];
    static const uint8_t getRev[] = { 0x10 };
    if (r->ok) r->ok = SI4732_Io(getRev, 1, rev, sizeof(rev), 50) &&
                     !(rev[0] & 0x40u) && rev[1] == 0x20;
    if (!r->ok) { si_down(r); return; }
    si_property(0x4000, 63);                                  /* RX_VOLUME */
    {   /* GPO2 = AM/SW antenna path (stock 0x8019ee0): high for AM/SSB, low for FM */
        static const uint8_t ctl[2] = { 0x80, 0x04 };
        const uint8_t set[2] = { 0x81, m == M_FM ? 0x00 : 0x04 };
        SI4732_Io(ctl, 2, 0, 0, 20);
        SI4732_Io(set, 2, 0, 0, 20);
    }
    if (m != M_FM) {
        si_property(0x3302, 0);                               /* soft mute off */
        si_property(0x3103, 0x7800);
    }
    si_property(0x0201, api->si_refclk());                      /* REFCLK_FREQ calibration */
    if (m == M_FM) {
        si_property(0x1500,1); si_property(0x1501,12); si_property(0x1502,0xff01);
    }
    si_att(r);
    si_bw(r);
    si_tune(r);
    /* Bench record over an open USB connection only. Read TUNE_STATUS to
     * distinguish an accepted command from the receiver reaching the station. */
    if ((r->mode >= M_LSB) && api->serial_ctl && (api->serial_ctl(APP_SERIAL_USB, 0) & APP_SERIAL_HOST)) {
        static const uint8_t status[] = { 0x42, 0 };
        uint8_t reply[8];
        uint32_t tuned = api->cycles_48mhz();
        uint16_t khz = (r->hz + 500u) / 1000u;
        bool ready;
        do {
            ready = SI4732_Io(status, 2, reply, sizeof(reply), 20) && (reply[0] & 0xc1u) == 0x81u &&
                    (uint16_t)((reply[2] << 8) | reply[3]) == khz;
        } while (!ready && api->cycles_48mhz() - tuned < 4800000u);
        uint32_t record[] = { 0x31525753u, up - start, patched - up, tuned - start,
                              api->cycles_48mhz() - start, ready ? khz : 0u };
        api->serial_write(APP_SERIAL_USB, record, sizeof(record));
    }
}
static char printable(uint8_t c) { return c>=32 && c<=126 ? c : ' '; }

/* Groups 0, 2A/2B from losehu helper/rds.c. */
static void si_decode_rds(struct app_si_receiver *state, const uint8_t *r)
{
    if (((r[12]>>4)&3)==3 || (r[12]&3)==3) return;
    state->rds=true;
    state->pty=((r[6]&3)<<3)|(r[7]>>5);
    unsigned type=r[6]>>4, segment=r[7]&15;
    if (!type) {
        state->ps[2*(segment&3)]=printable(r[10]); state->ps[2*(segment&3)+1]=printable(r[11]);
    } else if (type==2) {
        unsigned width=(r[6]&8)?2:4;
        if (width==4 && ((r[12]>>2)&3)==3) return;
        if (state->ab!=(r[7]&16)) {
            state->ab=r[7]&16; state->scroll=0;
            for (unsigned j=0;j<64;++j) state->text[j]=' ';
        }
        for (unsigned j=0;j<width;++j) {
            uint8_t c=r[12-width+j];
            state->text[segment*width+j]=c==13?0:printable(c);
        }
    }

}
static const app_api_t app_api;
static void app_si_control(unsigned op,struct app_si_receiver *r)
{
    const bool fm=r->mode==M_FM;
    uint8_t resp[8];
    if (r->mode>=M_N) return;
    switch(op) {
    case SI_RX_OPEN: si_open(&app_api,r); break;
    case SI_RX_CLOSE: si_down(r); break;
    case SI_RX_TUNE: si_tune(r); break;
    case SI_RX_BW: si_bw(r); break;
    case SI_RX_ATT: si_att(r); break;
    case SI_RX_RDS: {
        const uint8_t cmd[]={0x24,1};
        uint8_t b[13];
        r->has_group=SI4732_Io(cmd,2,b,13,20) && b[3] && (b[2]&1);
        if (!r->has_group) break;
        si_decode_rds(r,b);
        /* losehu helper/rds.c group 4A. Only trust uncorrected blocks B/C/D. */
        if ((b[6]>>3)==8 && !(b[12]&63u)) {
            uint32_t mjd=((b[7]&3u)<<15)|(b[8]<<7)|(b[9]>>1);
            unsigned hour=((b[9]&1)<<4)|(b[10]>>4);
            unsigned min=((b[10]&15)<<2)|(b[11]>>6);
            int half_hours=(b[11]&31)*((b[11]&32)?-1:1);
            if (mjd>40587 && mjd<90295 && hour<24 && min<60) {
                k10_tm_t tm;
                uint32_t local=(mjd-40587)*86400u+(hour*60u+min)*60u+half_hours*1800;
                K10_Clock_Split(local,&tm);
                sprintf(r->clock,"%04u-%02u-%02u %02u:%02u",tm.year,tm.month,tm.day,tm.hour,tm.min);
            }
        }
        break;
    }
    case SI_RX_SIGNAL: {
        const uint8_t cmd[]={fm?0x23:0x43,1};
        if (r->powered && SI4732_Io(cmd,2,resp,fm?8:6,20)) { r->rssi=resp[4]; r->snr=resp[5]; }
        break;
    }
    case SI_RX_SEEK_DOWN: case SI_RX_SEEK_UP: {
        const uint8_t cmd[]={fm?0x21:0x41,op==SI_RX_SEEK_UP?12:4,0,0,0,r->hz>1800000};
        si_property(fm?0x1402:0x3402,r->spacing/(fm?10000u:1000u));
        r->seeking=SI4732_Io(cmd,fm?2:6,NULL,0,50);
        break;
    }
    case SI_RX_SEEK_STATUS: {
        const uint8_t cmd[]={fm?0x22:0x42,1};
        if (SI4732_Io(cmd,2,resp,8,20) && (resp[0]&1)) {
            r->seeking=false;
            r->hz=((resp[2]<<8)|resp[3])*(fm?10000u:1000u);
        }
        break;
    }
    }
}

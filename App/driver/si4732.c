/* Si4732 (UV-K10 Pro, optional AM/SW/SSB receiver on the PB8/PB9 bus shared
 * with the BK1080). Command interface as stock 0x8019c34 / 0x801a180 /
 * 0x801a1b8: 8-bit address 0x22 (write) / 0x23 (read), every command waits for
 * CTS (status bit 7) first. Both the resident API and the SW Radio overlay
 * use this bus. */

#include <stddef.h>
#include "driver/si4732.h"
#include "py32f0xx.h"
#include "driver/i2c.h"
#include "driver/system.h"
#include "driver/py25q16.h"
#include "scheduler.h"

#define SI_W 0x22u
#define SI_R 0x23u

static bool gSi4732Present;

/* A missing ACK on the shared bus means there is no valid status byte. */
static bool si_status(uint8_t *status)
{
    I2C_Start();
    bool ack = I2C_Write(SI_R) == 0;
    if (ack) *status = I2C_Read(true);
    I2C_Stop();
    return ack;
}

/* Poll CTS for up to timeout_ms; false if no chip answers or it never clears. */
static bool si_wait_cts(uint16_t timeout_ms, bool completed)
{
    uint8_t st;
    for (uint32_t i = 0; i <= timeout_ms; i++) {
        // The receiver may briefly NACK its address after POWER_UP.
        // Bound missing-device retries separately from the crystal timeout.
        if (!si_status(&st)) {
            if (i >= 4) return false;
        } else if (st & 0x80u)
            // ERR belongs to the previous command until another is accepted.
            return !completed || !(st & 0x40u);
        SYSTEM_DelayMs(1);
    }
    return false;
}

static bool si_cmd(const uint8_t *cmd, uint8_t n)
{
    I2C_Start();
    bool ack = I2C_Write(SI_W) == 0 && I2C_WriteBuffer(cmd, n) == 0;
    I2C_Stop();
    return ack;
}

static bool si_resp(uint8_t *buf, uint8_t n)
{
    I2C_Start();
    const bool ack = I2C_Write(SI_R) == 0;
    if (ack) I2C_ReadBuffer(buf, n);
    I2C_Stop();
    return ack && (buf[0] & 0xc0u) == 0x80u;
}

bool SI4732_Detect(void)
{
    if (gSi4732Present) return true;
    static const uint8_t up[] = { 0x01, 0x11, 0x05 };  /* AM, as in SW Radio */
    if (SI4732_Io(up, sizeof(up), NULL, 0, 800))
        SI4732_CheckRevision();
    SI4732_PowerDown();
    return gSi4732Present;
}

bool SI4732_CheckRevision(void)
{
    static const uint8_t cmd = 0x10;
    uint8_t rev[9];
    if (!SI4732_Io(&cmd, 1, rev, sizeof(rev), 50) || rev[1] != 0x20)
        return false;
    // Only cache a confirmed part. A transient failure must allow a later retry.
    gSi4732Present = true;
    return true;
}

/* ------------------------------------------------------------------------
 * Receiver basics, as stock 8.02.16 (0x8019cac power-up, 0x8019e5c tune,
 * 0x8019bdc RSQ, 0x8019f4c SET_PROPERTY). mode 0 = FM (10 kHz units),
 * 1 = AM (1 kHz units). Used by the stock serial/BLE commands 0x02D9/0x02E0/0x02DB.
 */
static uint8_t gSiMode;

static bool si_run(const uint8_t *cmd, uint8_t n, uint16_t cts_ms)
{
    return si_wait_cts(20, false) && si_cmd(cmd, n) && si_wait_cts(cts_ms, true);
}

bool SI4732_SetProperty(uint16_t prop, uint16_t val)
{
    const uint8_t c[6] = { 0x12, 0x00, (uint8_t)(prop >> 8), (uint8_t)prop, (uint8_t)(val >> 8), (uint8_t)val };
    return si_run(c, sizeof(c), 20);
}

bool SI4732_PowerUp(uint8_t mode, uint16_t refclk)
{
    const uint8_t pu[3] = { 0x01, mode ? 0x11 : 0x10, 0x05 };   /* crystal on, analog out */
    gSiMode = mode;
    if (!si_run(pu, sizeof(pu), 800))
        return false;
    SI4732_SetProperty(0x4000, 63);                 /* RX_VOLUME */
    if (mode) {
        SI4732_SetProperty(0x3302, 0);              /* AM soft-mute off */
        SI4732_SetProperty(0x3103, 0x7800);
    }
    {   /* GPO2 switches the AM/SW antenna path (stock 0x8019ee0 after every
         * power-up): output enabled, high for AM/SSB, low for FM */
        static const uint8_t ctl[2] = { 0x80, 0x04 };
        const uint8_t set[2] = { 0x81, mode ? 0x04 : 0x00 };
        si_run(ctl, sizeof(ctl), 20);
        si_run(set, sizeof(set), 20);
    }
    return SI4732_SetProperty(0x0201, refclk);      /* REFCLK_FREQ: crystal calibration */
}

bool SI4732_Tune(uint32_t f10)                      /* 10 Hz units */
{
    const uint16_t v = (uint16_t)(f10 / (gSiMode ? 100u : 1000u));
    uint8_t c[5] = { gSiMode ? 0x40 : 0x20, 0x01, (uint8_t)(v >> 8), (uint8_t)v, 0 };
    return si_run(c, gSiMode ? 5 : 4, 100);
}

bool SI4732_Rsq(uint8_t *rssi, uint8_t *snr)
{
    const uint8_t c[2] = { gSiMode ? 0x43 : 0x23, 0x01 };
    uint8_t r[8];
    if (!si_run(c, sizeof(c), 20) || !si_resp(r, gSiMode ? 6 : 8))
        return false;
    *rssi = r[4];
    *snr  = r[5];
    return true;
}

/* Raw command for the overlay apps: CTS, command, CTS (cts_ms), response. */
bool SI4732_Io(const uint8_t *cmd, uint8_t n, uint8_t *resp, uint8_t rn, uint16_t cts_ms)
{
    if (!cmd || !n || (rn && !resp) || !si_run(cmd, n, cts_ms))
        return false;
    return rn == 0 || si_resp(resp, rn);
}

/* CTS gates every patch command. Consecutive I2C status reads already pace
 * polling, so use a real deadline without adding millisecond sleeps. */
static bool patch_ready(bool hw)
{
    uint32_t start = SCHEDULER_Cycles();
    do {
        uint8_t st;
        if (!(hw ? I2C_PatchStatus(&st) : si_status(&st)) || (st & 0x40u)) return false;
        if (st & 0x80u) return true;
    } while (SCHEDULER_Cycles() - start < SystemCoreClock / 50u);
    return false;
}

/* Each 8-byte Si4732 command needs its own CTS and STOP. NOR can stream
 * many such commands in one physical read, including the short last block. */
static bool transfer_patch(bool hw)
{
    enum { PATCH_SIZE = 15832 };
    uint8_t block[128];
    for (unsigned off = 0; off < PATCH_SIZE; off += sizeof(block)) {
        unsigned n = PATCH_SIZE - off;
        if (n > sizeof(block)) n = sizeof(block);
        PY25Q16_ReadBufferPhysical(0x0A0000u + off, block, n);
        for (unsigned i = 0; i < n; i += 8) {
            if (!patch_ready(hw)) return false;
            if (!(hw ? I2C_PatchWrite(block + i) : si_cmd(block + i, 8))) return false;
        }
    }
    return patch_ready(hw);
}

bool SI4732_LoadSsbPatch(void)
{
    if (!I2C_PatchBegin()) return transfer_patch(false);
    bool ok = transfer_patch(true);
    I2C_PatchEnd(ok);
    if (ok) return true;

    /* The chip may have consumed part of the failed line. Re-enter patch
     * mode and resend from byte zero at the normal board timing. */
    const uint8_t down[] = {0x11}, up[] = {0x01, 0x31, 0x05};
    return si_run(down, sizeof(down), 50) && si_run(up, sizeof(up), 800)
        && transfer_patch(false);
}

void SI4732_PowerDown(void)
{
    static const uint8_t pd[1] = { 0x11 };
    si_run(pd, sizeof(pd), 20);
}

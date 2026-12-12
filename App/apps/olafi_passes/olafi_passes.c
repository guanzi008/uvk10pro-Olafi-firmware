/* K10 adaptation of the losehu precomputed two-second Doppler pass mode.
 * SPDX-License-Identifier: Apache-2.0 */
#include "../olafi_fsk.h"

#define PASS_MAGIC 0x31504c4fu /* OLP1 */
#define MAX_POINTS 477u       /* eight bytes per point in one app asset area */
#define MAX_RETUNE 20000u     /* 200 kHz around the calibrated VFO path */
#define TX_LIMIT_MS 30000u

struct pass {
    uint32_t magic, starts;
    uint16_t count, step;
    char name[12];
};

struct frequency {
    uint32_t tx, rx;          /* 10 Hz units, as in the losehu EEPROM table */
};

_Static_assert(sizeof(struct pass) + MAX_POINTS * sizeof(struct frequency) == 3840u,
               "invalid app asset layout");

static bool near(uint32_t hz, uint32_t nominal)
{
    uint32_t delta = hz > nominal ? hz - nominal : nominal - hz;
    return hz && delta <= MAX_RETUNE;
}

/* The same frequency and link sequence used by the F4HWN Sat FM radio
 * adapter. Keeping the nominal VFO within range preserves its RF path. */
static void tune(const app_api_t *api, uint32_t f)
{
    const uint16_t control = api->bk_read(0x30);
    api->bk_write(0x38, (uint16_t)f);
    api->bk_write(0x39, (uint16_t)(f >> 16));
    api->bk_write(0x30, 0);
    api->bk_write(0x30, control);
}

__attribute__((section(".text.entry")))
void app_main(const app_api_t *api)
{
    if (!olafi_available(api)) return;
    struct pass pass;
    const bool loaded = api->asset_read(0, &pass, sizeof(pass)) == sizeof(pass) &&
                        pass.magic == PASS_MAGIC && pass.count && pass.count <= MAX_POINTS &&
                        pass.step >= 1u && pass.step <= 60u;
    if (loaded) pass.name[sizeof(pass.name) - 1u] = 0;
    const uint32_t nominal_rx = api->rx_freq(), nominal_tx = api->tx_freq();
    uint32_t tuned = 0, last_time = UINT32_MAX, tx_start = 0;
    struct frequency current = {0, 0};
    bool transmitting = false, transmit_lock = false, monitor = false;
    bool active = false, ready_rx = false, ptt_previous = false;
    const char *tx_note = "";
    api->audio_path(false);

    for (;;) {
        const uint8_t key = api->get_key();
        if (key == APP_KEY_EXIT) break;
        const bool ptt = key == APP_KEY_PTT;
        const uint32_t now = api->utc_seconds ? api->utc_seconds() : 0;
        const uint32_t ms = api->ticks_ms();
        bool draw = now != last_time;
        if (draw) {
            last_time = now;
            active = loaded && now >= pass.starts;
            const uint32_t index = active ? (now - pass.starts) / pass.step : 0;
            active = active && index < pass.count;
            if (active && api->asset_read(sizeof(pass) + index * sizeof(current),
                                          &current, sizeof(current)) != sizeof(current))
                active = false;
            ready_rx = active && near(current.rx, nominal_rx);
        }

        if (!ptt) transmit_lock = false;
        const bool tx_slot = active && near(current.tx, nominal_tx) && api->tx_frequency_allowed(current.tx);
        if (transmitting && (!ptt || !tx_slot || ms - tx_start >= TX_LIMIT_MS)) {
            api->tx_end();
            transmitting = false;
            transmit_lock = ptt;
            tuned = 0;
            draw = true;
        }
        if (ptt && !ptt_previous && !transmit_lock) {
            if (tx_slot) {
                api->tx_prepare();
                tune(api, current.tx);
                api->tx_mute(false);
                api->tx_carrier(true);
                tuned = current.tx;
                transmitting = true;
                tx_start = ms;
                tx_note = "";
            } else {
                tx_note = "Uplink unavailable";
            }
            draw = true;
        }
        ptt_previous = ptt;

        if (transmitting && tuned != current.tx) {
            api->tx_carrier(false);
            tune(api, current.tx);
            api->tx_carrier(true);
            tuned = current.tx;
        } else if (!transmitting) {
            if (ready_rx && tuned != current.rx) {
                tune(api, current.rx);
                api->set_af(APP_AF_FM);
                tuned = current.rx;
            }
            monitor = key == APP_KEY_SIDE1;
            api->audio_path(ready_rx && (monitor || api->rssi_dbm() > -113));
        }
        if (draw) {
            api->display_clear();
            api->print_normal(loaded ? pass.name : "DOPPLER", 2, 0, 0);
            const char *message = !loaded ? "Load pass in Studio" : !now ? "Set radio UTC" :
                now < pass.starts ? "Waiting for AOS" : !active ? "Pass ended" :
                !ready_rx ? "Set nominal RX" : transmitting ? "Uplink" : "Downlink";
            api->print_normal(message, 2, 0, 1);
            if (active && (transmitting || ready_rx))
                api->draw_frequency(tuned, 2, 2);
            api->print_normal(tx_note, 2, 0, 5);
            api->print_normal("SIDE1 monitor", 2, 0, 6);
            api->blit_full();
        }

        api->backlight_update();
        api->delay_ms(20);
    }
    api->audio_path(false);
    api->tx_end();
}

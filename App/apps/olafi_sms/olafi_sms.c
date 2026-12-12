/* UV-K10 Pro adaptation of the losehu FFSK messenger.
 * SPDX-License-Identifier: Apache-2.0 */
#include "../olafi_fsk.h"
#include "sms_frame.h"

#define HISTORY 10u
#define RX_BYTES 54u
#define TAP_TIME 700u

struct message {
    char direction, text[SMS_TEXT + 1];
};

static bool send(const app_api_t *api, const char *text)
{
    uint8_t frame[SMS_PACKET];
    sms_encode(frame, text);
    return olafi_fsk_tx(api, frame, sizeof(frame), true);
}

static void add(struct message *history, uint8_t *latest, uint8_t *count,
                char direction, const char *text)
{
    *latest = (uint8_t)((*latest + 1u) % HISTORY);
    if (*count < HISTORY) ++*count;
    struct message *record = &history[*latest];
    record->direction = direction;
    for (unsigned i = 0; i <= SMS_TEXT; ++i) {
        record->text[i] = text[i];
        if (!text[i]) break;
    }
}

static void lines(const app_api_t *api, const char *text)
{
    char line[18];
    unsigned count = 0;
    while (count < sizeof(line) - 1u && text[count]) {
        line[count] = text[count];
        ++count;
    }
    line[count] = 0;
    api->print_normal(line, 2, 0, 2);
    if (text[count]) api->print_normal(text + count, 2, 0, 3);
}

__attribute__((section(".text.entry")))
void app_main(const app_api_t *api)
{
    if (!olafi_available(api)) return;
    struct message history[HISTORY];
    uint8_t latest = HISTORY - 1u, count = 0, selected = 0, rx_count = 0;
    uint8_t packet[RX_BYTES], last_key = APP_KEY_INVALID, tap_key = APP_KEY_INVALID;
    char draft[SMS_TEXT + 1] = {0};
    uint8_t length = 0, tap = 0, mode = 0, page = 0;
    const char *status = "";
    static const char *const keys[10] = {
        " 0", ".,?!/-1", "abc2", "def3", "ghi4", "jkl5", "mno6", "pqrs7", "tuv8", "wxyz9"
    };
    bool dirty = true, ack_auto = false;
    uint32_t last_tap = 0, rx_time = 0;

    api->audio_path(false);
    olafi_fsk_rx(api, true);
    for (;;) {
        const uint32_t now = api->ticks_ms();
        const uint16_t irq = olafi_irq(api);
        if (irq & FSK_RX_SYNC) {
            rx_time = now;
            rx_count = 0;
        }
        if (irq & (FSK_RX_FIFO | FSK_RX_DONE)) {
            unsigned words = irq & FSK_RX_DONE ? RX_BYTES / 2u : 1u;
            while (words-- && rx_count < RX_BYTES) {
                const uint16_t word = api->bk_read(0x5f);
                packet[rx_count++] = (uint8_t)word;
                packet[rx_count++] = (uint8_t)(word >> 8);
            }
            rx_time = now;
        }
        if (irq & FSK_RX_DONE) {
            char msg[SMS_TEXT + 1];
            if (sms_decode(packet, rx_count, msg)) {
                if (sms_is_ack(msg)) {
                    for (unsigned i = 0; i < count; ++i) {
                        unsigned index = (latest + HISTORY - i) % HISTORY;
                        if (history[index].direction == '>') {
                            history[index].direction = '+';
                            break;
                        }
                    }
                    status = "Delivery confirmed";
                } else {
                    add(history, &latest, &count, '<', msg);
                    selected = 0;
                    status = "New message";
                    if (ack_auto) send(api, sms_ack);
                }
                dirty = true;
            }
            rx_count = 0;
            olafi_fsk_rx(api, true);
        } else if (rx_count && now - rx_time > 150u) {
            rx_count = 0;
            olafi_fsk_rx(api, true);
        }

        const uint8_t key = api->get_key();
        if (key != last_key && key < APP_KEY_INVALID) {
            if (key == APP_KEY_EXIT) {
                if (!page) break;
                page = 0;
            } else if (!page) {
                if (key == APP_KEY_MENU) page = 1;
                if (key == APP_KEY_UP) page = 2;
                if (key == APP_KEY_F) ack_auto = !ack_auto;
            } else if (page == 2u) {
                const int8_t dir = api->nav_dir(key);
                if (dir > 0 && selected + 1u < count) ++selected;
                if (dir < 0 && selected) --selected;
                if (key == APP_KEY_MENU) page = 1;
            } else if (key == APP_KEY_MENU || key == APP_KEY_PTT) {
                if (length && send(api, draft)) {
                    add(history, &latest, &count, '>', draft);
                    length = 0;
                    draft[0] = 0;
                    status = "Message sent";
                    selected = 0;
                    page = 2;
                } else {
                    status = length ? "TX blocked/timeout" : "Empty message";
                }
                rx_count = 0;
                tap_key = APP_KEY_INVALID;
            } else if (key == APP_KEY_STAR) {
                mode = (uint8_t)((mode + 1u) % 3u);
                tap_key = APP_KEY_INVALID;
            } else if (key == APP_KEY_F || key == APP_KEY_SIDE1) {
                if (length) draft[--length] = 0;
                tap_key = APP_KEY_INVALID;
            } else if (key <= APP_KEY_9) {
                if (mode == 2u) {
                    if (length < SMS_TEXT) draft[length++] = '0' + key;
                } else {
                    const bool repeat = tap_key == key && length && now - last_tap < TAP_TIME;
                    if (repeat || length < SMS_TEXT) {
                        const char *letters = keys[key];
                        if (!repeat || !letters[++tap]) tap = 0;
                        char ch = letters[tap];
                        if (mode == 1u && ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
                        if (!repeat) ++length;
                        draft[length - 1u] = ch;
                    }
                    tap_key = key;
                    last_tap = now;
                }
                draft[length] = 0;
            }
            dirty = true;
        }
        last_key = key;
        if (dirty) {
            dirty = false;
            api->display_clear();
            api->print_normal(page == 1u ? "SMS / NEW" : page == 2u ? "SMS / HISTORY" : "SMS", 2, 0, 0);
            if (page == 1u) {
                lines(api, draft);
                api->print_normal(mode == 0u ? "* abc" : mode == 1u ? "* ABC" : "* 123", 2, 0, 4);
                api->print_normal("M send  F delete", 2, 0, 5);
            } else if (page == 2u && count) {
                const struct message *rec = &history[(latest + HISTORY - selected) % HISTORY];
                const char mark[] = {rec->direction, 0};
                api->print_normal(mark, 113, 0, 0);
                lines(api, rec->text);
            } else {
                api->print_normal("MENU new  UP history", 2, 0, 2);
                api->print_normal(ack_auto ? "F  auto ACK on" : "F  auto ACK off", 2, 0, 3);
            }
            api->print_normal(status, 2, 0, 6);
            api->blit_full();
        }
        api->backlight_update();
        api->delay_ms(5);
    }
    olafi_fsk_stop(api);
    api->tx_end();
}

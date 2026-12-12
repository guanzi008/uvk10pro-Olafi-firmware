/* UV-K10 Pro adaptation of the losehu FFSK messenger.
 * SPDX-License-Identifier: Apache-2.0 */
#include "../olafi_fsk.h"
#include "history.h"
#include "../../ui/olafi_ime.h"
#include <string.h>

#define RX_BYTES 54u
#define TAP_TIME 700u

static bool send(const app_api_t *api, const char *text)
{
    uint8_t frame[SMS_PACKET];
    sms_encode(frame, text);
    return olafi_fsk_tx(api, frame, sizeof(frame), true);
}

static void lines(const app_api_t *api, const char *text)
{
    char line[21];
    unsigned n = 0;
    while (text[n]) {
        unsigned bytes = (uint8_t)text[n] >= 0x80 ? 2 : 1;
        if (n + bytes > 20) break;
        n += bytes;
    }
    memcpy(line, text, n);
    line[n] = 0;
    api->ui_text_at(line, 2, 0, 0, 6);
    if (text[n]) api->ui_text_at(text + n, 2, 0, 12, 6);
}

__attribute__((section(".text.entry")))
void app_main(const app_api_t *api)
{
    if (!olafi_available(api)) return;
    if (api->api_size < APP_API_SIZE_OLAFI_SMS || !api->sms_history) return;
    sms_history_t *history = api->sms_history;
    uint8_t selected = 0, rx_count = 0;
    uint8_t packet[RX_BYTES], last_key = APP_KEY_INVALID, tap_key = APP_KEY_INVALID;
    char draft[SMS_TEXT + 1] = {0};
    uint8_t length = 0, tap = 0, mode = 0, page = history->unread ? 2 : 0;
    const bool has_ime = api->api_size >= APP_API_SIZE_OLAFI_IME && api->ime_key &&
                         api->ime_draw && api->ime_available && api->ime_available();
    OlafiIme ime = {0};
    mode = has_ime ? 3 : 0;
    history->unread = 0;
    const char *status = "";
    static const char *const keys[10] = {
        " 0", ".,?!/-1", "abc2", "def3", "ghi4", "jkl5", "mno6", "pqrs7", "tuv8", "wxyz9"
    };
    bool dirty = true, ack_auto = false, inverted = false;
    uint32_t last_tap = 0, rx_time = 0;

    api->audio_path(false);
    olafi_fsk_rx(api, true);
    for (;;) {
        const uint32_t now = api->ticks_ms();
        const uint16_t irq = olafi_irq(api);
        if (irq & FSK_RX_SYNC) {
            rx_time = now;
            rx_count = 0;
            inverted = (api->bk_read(0x0b) & 0x80u) != 0;
        }
        if (irq & (FSK_RX_FIFO | FSK_RX_DONE)) {
            unsigned words = irq & FSK_RX_DONE ? RX_BYTES / 2u : 1u;
            while (words-- && rx_count < RX_BYTES) {
                const uint16_t word = api->bk_read(0x5f) ^ (inverted ? 0xffffu : 0u);
                packet[rx_count++] = (uint8_t)word;
                packet[rx_count++] = (uint8_t)(word >> 8);
            }
            rx_time = now;
        }
        if (irq & FSK_RX_DONE) {
            char msg[SMS_TEXT + 1];
            if (sms_decode(packet, rx_count, msg)) {
                if (sms_is_ack(msg)) {
                    sms_delivered(history);
                    status = "Delivery confirmed";
                } else {
                    sms_add(history, '<', msg);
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
            int input = 0;
            if (page == 1 && mode == 3 && key != APP_KEY_STAR && key != APP_KEY_F)
                input = api->ime_key(&ime, key);
            if (input != 0) {
                if (input > 0 && length + 2 <= SMS_TEXT) {
                    draft[length++] = input >> 8;
                    draft[length++] = input;
                    draft[length] = 0;
                } else if (input > 0) status = "30 byte limit";
            } else if (key == APP_KEY_EXIT) {
                if (!page) break;
                page = 0;
            } else if (!page) {
                if (key == APP_KEY_MENU) page = 1;
                if (key == APP_KEY_UP) page = 2;
                if (key == APP_KEY_F) ack_auto = !ack_auto;
            } else if (page == 2u) {
                const int8_t dir = api->nav_dir(key);
                if (dir > 0 && selected + 1u < history->count) ++selected;
                if (dir < 0 && selected) --selected;
                if (key == APP_KEY_MENU) page = 1;
            } else if (key == APP_KEY_MENU || key == APP_KEY_PTT) {
                if (length && send(api, draft)) {
                    sms_add(history, '>', draft);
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
                memset(&ime, 0, sizeof(ime));
                mode = (uint8_t)((mode + 1u) % (has_ime ? 4u : 3u));
                tap_key = APP_KEY_INVALID;
            } else if (key == APP_KEY_F || key == APP_KEY_SIDE1) {
                if (ime.digits[0]) api->ime_key(&ime, APP_KEY_EXIT);
                else if (length) {
                    length -= (uint8_t)draft[length - 1] >= 0x80 ? 2 : 1;
                    draft[length] = 0;
                }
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
            if (page != 1 && !(page == 2 && history->count)) api->print_normal("SMS", 2, 0, 0);
            if (page == 1u) {
                lines(api, draft);
                if (mode == 3u) {
                    api->ime_draw(&ime, 24);
                } else {
                    api->print_normal(mode == 0u ? "* abc" : mode == 1u ? "* ABC" : "* 123", 2, 0, 4);
                    api->print_normal("M send  F delete", 2, 0, 5);
                }
            } else if (page == 2u && history->count) {
                history->unread = 0;
                const sms_message_t *rec = &history->records[sms_index(history, selected)];
                const char mark[] = {rec->direction, 0};
                api->print_normal(mark, 113, 0, 4);
                lines(api, rec->text);
            } else {
                api->print_normal("MENU new  UP history", 2, 0, 2);
                api->print_normal(ack_auto ? "F  auto ACK on" : "F  auto ACK off", 2, 0, 3);
            }
            const char *hint = status;
            if (page == 1 && mode == 3) {
                if (ime.selecting) hint = "M:PY <>:page 1-6:pick";
                else if (!status[0]) hint = "* mode  M/PTT send";
            }
            api->print_normal(hint, 2, 0, 6);
            api->blit_full();
        }
        api->backlight_update();
        api->delay_ms(5);
    }
    olafi_fsk_stop(api);
    api->tx_end();
}

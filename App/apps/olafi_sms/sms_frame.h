/* The 52-byte FFSK messenger frame defined by losehu app/messenger.c.
 * SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

enum { SMS_TEXT = 30, SMS_PACKET = 52 };

static const char sms_ack[] = "\x1b\x1b\x1b" "RCVD";

static inline void sms_encode(uint8_t packet[SMS_PACKET], const char *message)
{
    for (unsigned i = 0; i < SMS_PACKET; ++i) packet[i] = 0;
    packet[0] = 'M';
    packet[1] = 'S';
    for (unsigned i = 0; i < SMS_TEXT && message[i]; ++i) packet[2 + i] = message[i];
    packet[32] = 'I';
    packet[33] = 'D';
    packet[34] = '0';
    packet[SMS_PACKET - 1] = '#';
}

static inline bool sms_decode(const uint8_t *packet, unsigned length, char text[SMS_TEXT + 1])
{
    if (length < SMS_PACKET || packet[0] != 'M' || packet[1] != 'S' ||
        packet[SMS_PACKET - 1] != '#')
        return false;
    unsigned i = 0;
    for (; i < SMS_TEXT && packet[2 + i]; ++i) {
        const uint8_t ch = packet[2 + i];
        if (ch >= 0xa1 && ch <= 0xf7 && i + 1 < SMS_TEXT &&
            packet[3+i] >= 0xa1 && packet[3+i] <= 0xfe) {
            text[i] = ch;
            ++i;
            text[i] = packet[2+i];
            continue;
        }
        text[i] = ch >= 32u && ch <= 126u ? (char)ch : ' ';
        if (ch == 27u) text[i] = 27;
    }
    text[i] = 0;
    return i != 0;
}

static inline bool sms_is_ack(const char *text)
{
    for (unsigned i = 0; i < sizeof(sms_ack); ++i)
        if (text[i] != sms_ack[i]) return false;
    return true;
}

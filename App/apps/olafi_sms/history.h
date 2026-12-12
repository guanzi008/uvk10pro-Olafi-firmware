/* Shared RAM mailbox. The modal app and the resident receiver never run concurrently. */
#pragma once
#include "sms_frame.h"

#define SMS_HISTORY 10u
typedef struct {
    char direction, text[SMS_TEXT + 1];
} sms_message_t;
typedef struct olafi_mailbox {
    sms_message_t records[SMS_HISTORY];
    uint8_t next, count, unread;
} sms_history_t;

static inline unsigned sms_index(const sms_history_t *h, unsigned age)
{
    return (h->next + SMS_HISTORY - 1u - age) % SMS_HISTORY;
}

static inline void sms_add(sms_history_t *h, char direction, const char *message)
{
    sms_message_t *record = &h->records[h->next];
    record->direction = direction;
    unsigned i = 0;
    while (i < SMS_TEXT && message[i]) {
        record->text[i] = message[i];
        ++i;
    }
    record->text[i] = 0;
    h->next = (h->next + 1u) % SMS_HISTORY;
    if (h->count < SMS_HISTORY) ++h->count;
    if (direction == '<' && h->unread < SMS_HISTORY) ++h->unread;
}

static inline void sms_delivered(sms_history_t *h)
{
    for (unsigned i = 0; i < h->count; ++i) {
        sms_message_t *rec = &h->records[sms_index(h, i)];
        if (rec->direction == '>') {
            rec->direction = '+';
            return;
        }
    }
}

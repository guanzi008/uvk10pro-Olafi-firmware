/* Copyright 2026 Armel F4HWN, adapted for Olafi
 * SPDX-License-Identifier: Apache-2.0
 * The RX and navigation overlays share this launcher-owned RAM layout. */
#pragma once
#include "app_api.h"
#include <string.h>

#define HISTORY     5u
#define HISTORY_BYTES 768u

typedef struct {
    uint16_t len;
    int16_t rssi;
    uint8_t buf[];
} frame_t;

struct aprs_session {
    frame_t *history[HISTORY];
    uint8_t arena[HISTORY_BYTES];
    uint8_t count, cur;
    uint16_t top, nOk;
};
_Static_assert(sizeof(struct aprs_session)<=APP_RX_SESSION_BYTES,"RX session overflow");

/* Both demodulators supply complete FCS-checked UI frames, 18..330 bytes. */
static inline unsigned aprs_push(frame_t **history, uint8_t *arena, unsigned count,
                                 const uint8_t *body, uint16_t n, const app_api_t *api)
{
    frame_t *f=history[0];
    /* The menu and decoder share a 16 KiB MCU. Append into a bounded
     * halfword-aligned ring instead of reserving five maximum packets.
     * Drop overlapping frames and all older entries, never truncate a valid frame. */
    uint8_t *pool=arena;
    unsigned off=count ? (unsigned)((uint8_t *)f-pool)+sizeof(*f)+((f->len+1u)&~1u) : 0;
    unsigned size=sizeof(*f)+n;
    if(off+size>HISTORY_BYTES) off=0;
    f=(frame_t *)(pool+off);
    unsigned keep=0;
    while(keep<count && keep<HISTORY-1u){
        frame_t *old=history[keep];
        unsigned pos=(unsigned)((uint8_t *)old-pool);
        if(pos<off+size && off<pos+sizeof(*old)+old->len) break;
        keep++;
    }
    count=keep+1;
    while(keep){ history[keep]=history[keep-1u]; keep--; }
    history[0]=f;
    memcpy(f->buf,body,n);
    f->len=n;
    f->rssi=api->rssi_dbm();              /* capture while the carrier is still up */
    return count;
}

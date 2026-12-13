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
    uint32_t received[HISTORY]; /* ms, newest first. Prefix compatible with RX 1.5. */
};
_Static_assert(sizeof(struct aprs_session)<=APP_RX_SESSION_BYTES,"RX session overflow");

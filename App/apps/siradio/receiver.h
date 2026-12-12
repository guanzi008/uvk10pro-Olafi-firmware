#pragma once
#include <stdint.h>
enum { SI_RX_OPEN, SI_RX_CLOSE, SI_RX_TUNE, SI_RX_BW, SI_RX_SIGNAL, SI_RX_ATT, SI_RX_SEEK_UP, SI_RX_SEEK_DOWN, SI_RX_SEEK_STATUS, SI_RX_RDS };
enum { M_FM, M_AM, M_LSB, M_USB, M_N };
struct app_si_receiver {
    uint32_t hz, spacing;
    uint8_t has_group, rds, pty, scroll, ab;
    char text[65], ps[9];
    char clock[17];
    int16_t bfo;
    uint8_t mode, bandwidth, att, powered, ok, rssi, snr, seeking;
};

/* MDC1200 single-word codec adapted from losehu app/mdc1200.c.
 * SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { MDC_DATA = 14, MDC_FRAME = 22 };

static inline uint16_t mdc_crc(const uint8_t *data)
{
    uint16_t crc = 0;
    for (unsigned i = 0; i < 4; ++i) {
        crc ^= data[i];
        for (unsigned b = 0; b < 8; ++b)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0x8408u : 0u);
    }
    return (uint16_t)~crc;
}

static inline unsigned mdc_parity(uint8_t shift)
{
    return (shift ^ (shift >> 2) ^ (shift >> 5) ^ (shift >> 6)) & 1u;
}

static inline unsigned mdc_interleaved(unsigned bit)
{
    return bit / 7u + (bit % 7u) * 16u;
}

static inline void mdc_encode(uint8_t frame[MDC_FRAME], uint8_t op, uint8_t arg, uint16_t id)
{
    const uint8_t prefix[] = {0, 0, 0, 7, 9, 0x2a, 0x44, 0x6f};
    uint8_t data[MDC_DATA] = {op, arg, (uint8_t)(id >> 8), (uint8_t)id};
    const uint16_t crc = mdc_crc(data);
    data[4] = (uint8_t)crc;
    data[5] = (uint8_t)(crc >> 8);
    uint8_t shift = 0;
    for (unsigned i = 0; i < 7; ++i)
        for (unsigned b = 0; b < 8; ++b) {
            shift = (uint8_t)(shift << 1) | ((data[i] >> b) & 1u);
            data[i + 7u] |= mdc_parity(shift) << b;
        }
    for (unsigned i = 0; i < sizeof(prefix); ++i) frame[i] = prefix[i];
    for (unsigned i = sizeof(prefix); i < MDC_FRAME; ++i) frame[i] = 0;
    for (unsigned b = 0; b < MDC_DATA * 8u; ++b) {
        unsigned dest = mdc_interleaved(b);
        frame[8u + dest / 8u] |= ((data[b / 8u] >> (b & 7u)) & 1u) << (7u - (dest & 7u));
    }
    unsigned previous = 0;
    for (unsigned i = 0; i < MDC_FRAME; ++i) {
        uint8_t out = 0;
        for (unsigned b = 8; b-- > 0;) {
            unsigned bit = (frame[i] >> b) & 1u;
            out |= (1u ^ bit ^ previous) << b;
            previous = bit;
        }
        frame[i] = out;
    }
}

/* The BK hardware consumes the first four sync bytes. One sync byte
 * remains in the FIFO and supplies the differential decoder polarity. */
static inline bool mdc_decode(const uint8_t wire[MDC_DATA + 1], uint8_t *op,
                              uint8_t *arg, uint16_t *id)
{
    if (wire[0] != 0xa7u && wire[0] != 0x58u) return false;
    const bool inverted = wire[0] == 0x58u;
    uint8_t bits[MDC_DATA];
    unsigned previous = 1; /* last raw bit of 07 09 2A 44 6F */
    for (unsigned i = 0; i < MDC_DATA; ++i) {
        uint8_t byte = wire[i + 1] ^ (inverted ? 0xffu : 0u);
        uint8_t decoded = 0;
        for (unsigned b = 8; b-- > 0;) {
            previous ^= 1u ^ ((byte >> b) & 1u);
            decoded |= previous << b;
        }
        bits[i] = decoded;
    }
    uint8_t data[MDC_DATA] = {0};
    for (unsigned b = 0; b < MDC_DATA * 8u; ++b) {
        unsigned src = mdc_interleaved(b);
        data[b / 8u] |= ((bits[src / 8u] >> (7u - (src & 7u))) & 1u) << (b & 7u);
    }
    uint8_t shift = 0, syndrome = 0;
    for (unsigned b = 0; b < 56u; ++b) {
        unsigned i = b / 8u, bit = b & 7u;
        shift = (uint8_t)(shift << 1) | ((data[i] >> bit) & 1u);
        syndrome = (uint8_t)(syndrome << 1) | (mdc_parity(shift) ^ ((data[i + 7u] >> bit) & 1u));
        unsigned errors = ((syndrome >> 7) & 1u) + ((syndrome >> 5) & 1u) +
                          ((syndrome >> 2) & 1u) + ((syndrome >> 1) & 1u);
        if (errors >= 3u) {
            if (b >= 7u) data[(b - 7u) / 8u] ^= 1u << ((b - 7u) & 7u);
            syndrome ^= 0xa6u;
        }
    }
    if (mdc_crc(data) != (data[4] | (uint16_t)data[5] << 8)) return false;
    *op = data[0];
    *arg = data[1];
    *id = (uint16_t)data[2] << 8 | data[3];
    return true;
}

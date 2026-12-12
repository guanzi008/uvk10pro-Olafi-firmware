/* Evaluate the pinned SGP4 equations from the Olafi resource pack.
 * No writable/executable code is loaded. Each pass has a bounded instruction
 * budget and all file offsets, variables and stack accesses are checked. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "orbit_program.h"

typedef bool (*orbit_reader)(uint16_t, uint8_t *, uint8_t);
typedef float (*orbit_operator)(uint8_t, float, float);
struct orbit_stream { orbit_reader read; uint16_t pc, page; uint8_t buf[64]; };

static int orbit_byte(struct orbit_stream *s)
{
    if (s->pc >= ORB_BYTES) return -1;
    const uint16_t page = s->pc & ~63u;
    if (page != s->page) {
        const unsigned n = ORB_BYTES - page;
        if (!s->read(page, s->buf, n < 64 ? n : 64)) return -1;
        s->page = page;
    }
    return s->buf[s->pc++ & 63u];
}

static bool orbit_solve(float v[ORB_SLOTS], orbit_reader read, orbit_operator math)
{
    struct orbit_stream s = {.read=read, .page=UINT16_MAX};
    float stack[24];
    unsigned sp=0;
    for (unsigned budget=0; budget < 4096; ++budget) {
        int op = orbit_byte(&s);
        if (op < 0) return false;
        if (op < OP_CONST || op == OP_CONST) {
            if (sp == 24) return false;
            if (op == OP_CONST) {
                int i = orbit_byte(&s);
                if ((unsigned)i >= sizeof(orbit_constants)/sizeof(float)) return false;
                stack[sp++] = orbit_constants[i];
            } else {
                if (op >= ORB_SLOTS) return false;
                stack[sp++] = v[op];
            }
        } else if (op == OP_STORE) {
            int i = orbit_byte(&s);
            if ((unsigned)i >= ORB_SLOTS || !sp) return false;
            v[i] = stack[--sp];
        } else if (op == OP_JUMP || op == OP_JZ) {
            int lo=orbit_byte(&s), hi=orbit_byte(&s);
            if (lo<0 || hi<0 || (op == OP_JZ && !sp)) return false;
            if (op == OP_JUMP || !stack[--sp]) s.pc = lo + hi*256;
        } else if (op == OP_END) {
            return sp == 0;
        } else {
            bool binary = (op >= OP_ADD && op <= OP_AND) || op == OP_ATAN2 || op == OP_FMOD;
            if (op > OP_FMOD || sp < 1u + binary) return false;
            float b = binary ? stack[--sp] : 0;
            stack[sp-1] = math(op, stack[sp-1], b);
        }
    }
    return false;
}

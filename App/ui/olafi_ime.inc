/* Included in k10_zh.c with the validated external font pack. */
#include "ui/olafi_ime.h"
#include "driver/keyboard.h"

typedef struct { uint32_t code; uint16_t start, variants; } Reading;
#define IME_INDEX (OLAFI_RES_BASE + OLAFI_RES_HEADER_SIZE + OLAFI_GLYPH_BYTES)

static void ime_record(unsigned n, Reading *record)
{
    PY25Q16_ReadBufferPhysical(IME_INDEX + n * sizeof(Reading), record, sizeof(*record));
}

static void ime_lookup(OlafiIme *ime)
{
    unsigned n = strlen(ime->digits);
    uint32_t code = 1;
    for (unsigned i = 0; i < n; ++i) code = (code << 3) | (ime->digits[i] - '2');
    unsigned lo = 0, hi = OLAFI_GROUPS;
    Reading r, next;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        ime_record(mid, &r);
        if (r.code < code) lo = mid + 1;
        else hi = mid;
    }
    ime->count = 0;
    ime->spelling[0] = 0;
    ime_record(lo, &r);
    if (r.code != code) return;
    if (ime->reading) {
        ime_record(lo + ime->reading, &next);
        if (next.code == code) { lo += ime->reading; r = next; }
        else ime->reading = 0;
    }
    ime->spelling[n] = 0;
    while (n) {
        --n;
        ime->spelling[n] = "adgjmptw"[ime->digits[n] - '2'] + (r.variants & 3);
        r.variants >>= 2;
    }
    ime_record(lo + 1, &next);
    unsigned count = next.start - r.start;
    if (6u * ime->page >= count) ime->page = (count - 1) / 6;
    unsigned offset = 6u * ime->page;
    count -= offset;
    ime->count = count < 6 ? count : 6;
    PY25Q16_ReadBufferPhysical(IME_INDEX + (OLAFI_GROUPS + 1) * sizeof(Reading) +
                              (r.start + offset) * 2, ime->glyphs, ime->count * 2);
}

int Olafi_IME_Key(OlafiIme *ime, unsigned key)
{
    unsigned n = strlen(ime->digits);
    if (!font_pack_ready) return 0;
    if (ime->selecting && key >= KEY_1 && key <= KEY_9) {
        if (key > ime->count) return -1;
        unsigned at = 2 * (key - KEY_1);
        int glyph = (ime->glyphs[at] << 8) | ime->glyphs[at + 1];
        memset(ime, 0, sizeof(*ime));
        return glyph;
    }
    if (key >= KEY_2 && key <= KEY_9) {
        if (n == 6) return -1;
        ime->digits[n] = '0' + key;
        ime->digits[n + 1] = 0;
    } else if (!n) {
        return 0;
    } else if (key == KEY_MENU) {
        if (!ime->count) return -1;
        if (ime->selecting) ++ime->reading;
        ime->selecting = 1;
        ime->page = 0;
    } else if (key == KEY_EXIT) {
        if (!ime->selecting) ime->digits[n-1] = 0;
        ime->selecting = ime->reading = ime->page = 0;
    } else if (ime->selecting && (key == KEY_DOWN || key == KEY_UP)) {
        if (key == KEY_UP) ++ime->page; /* K10 right arrow */
        else if (ime->page) --ime->page;
    } else {
        return -1;
    }
    ime_lookup(ime);
    return -1;
}

void Olafi_IME_Draw(const OlafiIme *ime, unsigned y)
{
    ZH_DrawSmall(ime->digits, 2, 0, y, 6);
    ZH_DrawSmall(ime->spelling, 54, 0, y, 6);
    if (ime->selecting) {
        char line[19];
        for (unsigned i = 0; i < ime->count; ++i) {
            line[3*i] = '1' + i;
            line[3*i+1] = ime->glyphs[2*i];
            line[3*i+2] = ime->glyphs[2*i+1];
        }
        line[ime->count * 3] = 0;
        ZH_Draw(line, 2, 0, y + 12, 6);
    } else {
        ZH_DrawSmall("2-9拼音 MENU选音", 2, 0, y + 12, 6);
    }
}

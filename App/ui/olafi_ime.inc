/* Included in k10_zh.c with the validated external font pack. */
#include "ui/olafi_ime.h"
#include "driver/keyboard.h"

typedef struct __attribute__((packed)) {
    uint32_t code_first; /* T9 code in the upper bits, first reading in bits 0..8. */
    uint8_t readings;
} Prefix;
typedef struct { char spelling[6]; uint16_t start; } Reading;

#define IME_INDEX (OLAFI_RES_BASE + OLAFI_RES_HEADER_SIZE + OLAFI_GLYPH_BYTES)
#define IME_READINGS (IME_INDEX + OLAFI_PREFIXES * sizeof(Prefix))
#define IME_GLYPHS (IME_READINGS + (OLAFI_READINGS + 1) * sizeof(Reading))

static bool ime_prefix(const char *digits, Prefix *p)
{
    uint32_t code = 1;
    while (*digits) code = (code << 3) | (*digits++ - '2');
    unsigned lo = 0, hi = OLAFI_PREFIXES;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        PY25Q16_ReadBufferPhysical(IME_INDEX + mid * sizeof(*p), p, sizeof(*p));
        uint32_t key = p->code_first >> 9;
        if (key == code) return true;
        if (key < code) lo = mid + 1;
        else hi = mid;
    }
    return false;
}

static void ime_candidates(OlafiIme *ime, const Prefix *p)
{
    Reading pair[2]; /* The following entry also supplies the end offset. */
    unsigned index = (p->code_first & 511) + ime->reading;
    PY25Q16_ReadBufferPhysical(IME_READINGS + index * sizeof(Reading), pair, sizeof(pair));
    memcpy(ime->spelling, pair[0].spelling, 6); /* byte 6 stays NUL */
    unsigned count = pair[1].start - pair[0].start;
    if (6u * ime->page >= count) --ime->page; /* advancing past the last page */
    unsigned offset = 6u * ime->page;
    count -= offset;
    ime->count = count < 6 ? count : 6;
    PY25Q16_ReadBufferPhysical(IME_GLYPHS + (pair[0].start + offset) * 2,
                              ime->glyphs, ime->count * 2);
}

int Olafi_IME_Key(OlafiIme *ime, unsigned key)
{
    if (!font_pack_ready) return 0;
    unsigned n = strlen(ime->digits);
    Prefix p;
    if (ime->count && key >= KEY_1 && key <= KEY_9 && (key == KEY_1 || ime->selecting)) {
        if (key > ime->count) return -1;
        unsigned at = 2 * (key - KEY_1);
        int glyph = (ime->glyphs[at] << 8) | ime->glyphs[at + 1];
        memset(ime, 0, sizeof(*ime));
        return glyph;
    }
    bool digit = key >= KEY_2 && key <= KEY_9;
    if (digit) {
        if (n == 6) return -1;
        ime->digits[n] = '0' + key;
        ime->digits[n + 1] = 0;
    } else if (!n) {
        return 0;
    } else if (key == KEY_MENU || (key == KEY_EXIT && ime->selecting)) {
        ime->selecting ^= 1;
        return -1;
    } else if (key == KEY_EXIT || key == KEY_F) {
        ime->digits[--n] = 0;
        if (!n) {
            memset(ime, 0, sizeof(*ime));
            return -1;
        }
    } else if (key != KEY_UP && key != KEY_DOWN) {
        return -1;
    }
    if (!ime_prefix(ime->digits, &p)) {
        ime->digits[n] = 0; /* An invalid extension leaves the previous preview intact. */
        return -1;
    }
    if (key == KEY_UP || key == KEY_DOWN) {
        if (ime->selecting) {
            if (key == KEY_UP) {
                if (++ime->reading == p.readings) ime->reading = 0;
            } else {
                if (!ime->reading) ime->reading = p.readings;
                --ime->reading;
            }
            ime->page = 0;
        } else if (key == KEY_UP) ++ime->page;
        else if (ime->page) --ime->page;
    } else {
        ime->reading = ime->page = ime->selecting = 0;
    }
    ime_candidates(ime, &p);
    return -1;
}

void Olafi_IME_Draw(const OlafiIme *ime, unsigned y)
{
    if (!ime->count) {
        ZH_DrawSmall("2-9拼音", 2, 0, y, 6);
        return;
    }
    ZH_DrawSmall(ime->digits, 2, 0, y, 6);
    ZH_DrawSmall(ime->spelling, 54, 0, y, 6);
    char line[19];
    for (unsigned i = 0; i < ime->count; ++i) {
        line[3*i] = '1' + i;
        line[3*i+1] = ime->glyphs[2*i];
        line[3*i+2] = ime->glyphs[2*i+1];
    }
    line[ime->count * 3] = 0;
    ZH_Draw(line, 2, 0, y + 10, 6);
    ZH_DrawSmall(ime->selecting ? "<>换音 1-6选字" : "1首字 <>翻页 M选音", 2, 0, y + 24, 6);
}

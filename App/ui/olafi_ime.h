/* Nine-key Pinyin composition adapted from losehu app/menu.c (Apache-2.0). */
#pragma once
#include <stdint.h>

typedef struct olafi_ime {
    char digits[7], spelling[7];
    uint8_t reading, page, selecting, count;
    uint8_t glyphs[12];
} OlafiIme;

/* 0 = pass to editor, -1 = consumed, positive = selected GB2312 character. */
int Olafi_IME_Key(OlafiIme *ime, unsigned key);
void Olafi_IME_Draw(const OlafiIme *ime, unsigned y);

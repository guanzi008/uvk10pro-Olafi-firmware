#pragma once
#include <stdbool.h>
#include <stdint.h>

bool ZH_IsPair(const uint8_t *p);
bool ZH_HasText(const char *text);
unsigned ZH_Width(const char *text, unsigned ascii_pitch);
unsigned ZH_WidthSmall(const char *text, unsigned ascii_pitch);
void ZH_Draw(const char *text, unsigned x, unsigned end, unsigned y, unsigned ascii_pitch);
void ZH_DrawSmall(const char *text, unsigned x, unsigned end, unsigned y, unsigned ascii_pitch);

bool ZH_PinyinAvailable(void);
#ifdef ENABLE_OLAFI
void ZH_Label(char *dst,uint32_t size,const char *src,uint32_t width);
#endif
#define ZH_CANDIDATES 9
unsigned ZH_PinyinCandidates(uint32_t keys, unsigned skip, uint16_t out[ZH_CANDIDATES]);

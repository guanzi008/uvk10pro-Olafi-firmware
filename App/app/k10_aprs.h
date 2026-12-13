#pragma once
#include <stdbool.h>
#include <stdint.h>
uint32_t K10_APRS_BeaconFrequency(void);
bool K10_APRS_NeedsGPS(void);
unsigned K10_APRS_ReadPosition(char pos[19], bool live);
bool K10_APRS_StagePosition(const char pos[19]);
void K10_APRS_CommitPosition(void);
void K10_APRS_Service(void);
void K10_APRS_Page(void);

/* Dual-VFO layout adapted from losehu ui/main.c for the K10 framebuffer.
 * SPDX-License-Identifier: Apache-2.0 */
#include "ui/olafi_vfo_icons.inc"
#include "app/k10_aprs.h"

static void olafi_draw_vfo(unsigned v, uint8_t line, bool selected)
{
    const VFO_Info_t *vfo = &gEeprom.VfoInfo[v];
    const uint16_t channel = gEeprom.ScreenChannel[v];
    const bool memory = IS_MR_CHANNEL(channel);
    const bool transmit = gCurrentFunction == FUNCTION_TRANSMIT && (gPttOnB ? 1u : gEeprom.TX_VFO) == v;
    const bool receive = !transmit && FUNCTION_IsRx() && gEeprom.RX_VFO == v;
    char text[22];
    memcpy(gFrameBuffer[line] + 1, selected ? olafi_VFO_Default : olafi_VFO_NotDefault,
           sizeof(olafi_VFO_Default));
    if (transmit || receive)
        memcpy(gFrameBuffer[line] + 14, transmit ? olafi_SEND : olafi_RECV, sizeof(olafi_SEND));
    if (memory) {
        if (gInputBoxIndex && selected)
            sprintf(text, "M%.4s", INPUTBOX_GetAscii());
        else
            sprintf(text, "M%04u", channel + 1u);
    } else if (IS_NOAA_CHANNEL(channel)) {
        sprintf(text, "N%u", channel - NOAA_CHANNEL_FIRST + 1u);
    } else {
        sprintf(text, "F%u", vfo->Band + 1u);
    }
    GUI_DisplaySmallest(text, 1, (line + 1u) * 8u, false, true);

    if (VfoState[v] != VFO_STATE_NORMAL && VfoState[v] < _VFO_STATE_LAST_ELEMENT) {
        UI_LoadText(text, sizeof(text), (UI_Text_t)(UI_TEXT_VFO_NORMAL + VfoState[v]));
        ZH_Draw(text, 32, 127, line * 8u, 7);
        return;
    }

    const uint32_t f = transmit ? vfo->pTX->Frequency : vfo->pRX->Frequency;
    if (gInputBoxIndex && selected && IS_FREQ_CHANNEL(channel)) {
        const char *input = INPUTBOX_GetAscii();
        const unsigned whole = f >= _1GHz_in_KHz ? 4u : 3u;
        sprintf(text, "%.*s.%.3s", whole, input, input + whole);
        if (f >= _1GHz_in_KHz)
            UI_PrintStringSmallNormal(text, 32, 0, line);
        else
            UI_DisplayFrequency(text, 32, line, false);
    } else if (memory && gEeprom.CHANNEL_DISPLAY_MODE != MDF_FREQUENCY && !transmit) {
        if (gEeprom.CHANNEL_DISPLAY_MODE == MDF_CHANNEL)
            sprintf(text, "CH-%04u", channel + 1u);
        else {
            SETTINGS_FetchChannelName(text, channel);
            if (!text[0]) sprintf(text, "CH-%04u", channel + 1u);
        }
        ZH_Draw(text, 32, 127, line * 8u, 7);
        if (gEeprom.CHANNEL_DISPLAY_MODE == MDF_NAME_FREQ) {
            sprintf(text, "%u.%05u", f / 100000u, f % 100000u);
            UI_PrintStringSmallNormal(text, 32, 127, line + 2u);
            return;
        }
    } else {
        sprintf(text, "%3u.%05u", f / 100000u, f % 100000u);
        if (f < _1GHz_in_KHz) {
            UI_PrintStringSmallNormal(text + 7, 113, 0, line + 1u);
            text[7] = 0;
            UI_DisplayFrequency(text, 32, line, false);
        } else {
            UI_PrintStringSmallNormal(text, 32, 0, line);
        }
    }

    const char *mod = vfo->Modulation == MODULATION_FM ? "FM" :
                      vfo->Modulation == MODULATION_AM ? "AM" : "USB";
    const char *code = vfo->pRX->CodeType == CODE_TYPE_CONTINUOUS_TONE ? "CT" :
                       vfo->pRX->CodeType != CODE_TYPE_OFF ? "DCS" : "";
    static const char power[] = "UL1234MH";
    const unsigned p = vfo->OUTPUT_POWER < sizeof(power) - 1u ? vfo->OUTPUT_POWER : 0;
    sprintf(text, "%s %c%c%c %s", mod, power[p],
            vfo->CHANNEL_BANDWIDTH == BANDWIDTH_WIDE ? 'W' : 'N',
            vfo->FrequencyReverse ? 'R' : ' ', code);
    GUI_DisplaySmallest(text, 32, (line + 2u) * 8u, false, true);
}

static void olafi_draw_main(void)
{
    const unsigned selected = gEeprom.TX_VFO;
    olafi_draw_vfo(selected, selected * 4u, true);
    char text[22];
    if (gScanRangeStart) {
        const unsigned line = (selected ^ 1u) * 4u;
        ZH_DrawSmall(LCD_STR("Scan range", "扫描范围"), 2, 0, line * 8u, 7);
        sprintf(text, "%u.%05u", gScanRangeStart / 100000u, gScanRangeStart % 100000u);
        UI_PrintStringSmallNormal(text, 57, 0, line + 1u);
        sprintf(text, "%u.%05u", gScanRangeStop / 100000u, gScanRangeStop % 100000u);
        UI_PrintStringSmallNormal(text, 57, 0, line + 2u);
    } else {
        olafi_draw_vfo(selected ^ 1u, (selected ^ 1u) * 4u, false);
    }

    if (gEeprom.KEY_LOCK && gKeypadLocked) {
        ZH_DrawSmall(LCD_STR("Hold # to unlock", "长按井键解锁"), 0, 127, 24, 7);
    } else if (gDTMF_InputMode) {
        GUI_DisplaySmallest(gDTMF_InputBox, 2, 25, false, true);
    } else if (gSetting_live_DTMF_decoder && gDTMF_RX_live[0]) {
        GUI_DisplaySmallest(gDTMF_RX_live, 2, 25, false, true);
    } else if (gOlafiMailbox.unread) {
        sprintf(text, "SMS %u", gOlafiMailbox.unread);
        GUI_DisplaySmallest(text, 2, 25, false, true);
    } else if (gOlafiMdcTime && SCHEDULER_GetTick10ms() - gOlafiMdcTime < 500u) {
        sprintf(text, "MDC %04X", gOlafiMdcHeard);
        GUI_DisplaySmallest(text, 2, 25, false, true);
    } else if (gScanStateDir != SCAN_OFF) {
        ZH_DrawSmall(LCD_STR("Scanning", "扫描"), 0, 127, 24, 7);
    } else {
        for (unsigned v = 0; v < 2; ++v) {
            if (gK10VfoRssi[v] > -200)
                sprintf(text, "%c%d", 'A' + v, gK10VfoRssi[v]);
            else
                sprintf(text, "%c---", 'A' + v);
            GUI_DisplaySmallest(text, v ? 40 : 2, 25, false, true);
        }
        if (K10_Clock_Utc()) {
            k10_tm_t local;
            K10_Clock_Split(K10_Clock_Local(), &local);
            sprintf(text, "%02u:%02u", local.hour, local.min);
            GUI_DisplaySmallest(text, 106, 25, false, true);
        }
        if (K10_APRS_TimerEnabled() && !FUNCTION_IsRx())
            GUI_DisplaySmallest("APRS", 77, 25, false, true);
        if (FUNCTION_IsRx()) {
            const int16_t level = gK10VfoRssi[gEeprom.RX_VFO] + 125;
            for (int16_t i = 0; i < 8 && i * 5 < level; ++i) {
                gFrameBuffer[3][65 + 4 * i] = (uint8_t)(0x78u >> (i < 3 ? 3 - i : 0));
                gFrameBuffer[3][66 + 4 * i] = gFrameBuffer[3][65 + 4 * i];
            }
        }
    }
    center_line = CENTER_LINE_IN_USE;
    ST7565_BlitFullScreen();
}

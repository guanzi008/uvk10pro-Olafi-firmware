/* Shared menu order and names from losehu ui/menu.c. SPDX-License-Identifier: Apache-2.0 */
OLAFI_MENU(MENU_SQL, "Sql", "静噪等级")
OLAFI_MENU(MENU_STEP, "Step", "步进频率")
OLAFI_MENU(MENU_R_DCS, "RxDCS", "接收数字亚音")
OLAFI_MENU(MENU_R_CTCS, "RxCTCS", "接收模拟亚音")
OLAFI_MENU(MENU_T_DCS, "TxDCS", "发送数字亚音")
OLAFI_MENU(MENU_T_CTCS, "TxCTCS", "发送模拟亚音")
OLAFI_MENU(MENU_SFT_D, "TxODir", "频差方向")
OLAFI_MENU(MENU_OFFSET, "TxOffs", "频差频率")
OLAFI_MENU(MENU_W_N, "W/N", "宽窄带")
OLAFI_MENU(MENU_BCL, "BusyCL", "遇忙禁发")
OLAFI_MENU(MENU_COMPAND, "Compnd", "压扩")
OLAFI_MENU(MENU_MEM_CH, "ChSave", "存置信道")
OLAFI_MENU(MENU_DEL_CH, "ChDele", "删除信道")
OLAFI_MENU(MENU_MEM_NAME, "ChName", "命名信道")
OLAFI_MENU(MENU_S_LIST, "SList", "信道扫描列表")
OLAFI_MENU(MENU_SC_REV, "ScnRev", "搜索恢复模式")
OLAFI_MENU(MENU_SET_TOT, "TxTOut", "发送超时")
OLAFI_MENU(MENU_SAVE, "BatSav", "省电模式")
OLAFI_MENU(MENU_MIC, "Mic", "麦克风增益")
OLAFI_MENU(MENU_MDF, "ChDisp", "信道显示模式")
OLAFI_MENU(MENU_PONMSG, "POnMsg", "开机显示")
OLAFI_MENU(MENU_ABR, "BackLt", "自动背光")
OLAFI_MENU(MENU_ABR_MAX, "BLMax", "背光亮度")
OLAFI_MENU(MENU_ROGER, "Roger", "首尾音")
OLAFI_MENU(MENU_STE, "STE", "尾音消除")
OLAFI_MENU(MENU_RP_STE, "RP STE", "过中继尾音消除")
OLAFI_MENU(MENU_1_CALL, "1 Call", "按键即呼")
OLAFI_MENU(MENU_F1SHRT, "F1Shrt", "侧键1短按")
OLAFI_MENU(MENU_F1LONG, "F1Long", "侧键1长按")
OLAFI_MENU(MENU_F2SHRT, "F2Shrt", "侧键2短按")
OLAFI_MENU(MENU_F2LONG, "F2Long", "侧键2长按")
#ifdef ENABLE_DTMF_CALLING
OLAFI_MENU(MENU_ANI_ID, "ANI ID", "DTMF身份")
#endif
OLAFI_MENU(MENU_UPCODE, "UPCode", "DTMF上线码")
OLAFI_MENU(MENU_DWCODE, "DWCode", "DTMF下线码")
OLAFI_MENU(MENU_PTT_ID, "PTT ID", "DTMF发送")
OLAFI_MENU(MENU_D_ST, "D ST", "DTMF侧音")
#ifdef ENABLE_DTMF_CALLING
OLAFI_MENU(MENU_D_RSP, "D Resp", "DTMF响应")
#endif
#ifdef ENABLE_DTMF_CALLING
OLAFI_MENU(MENU_D_HOLD, "D Hold", "DTMF复位")
#endif
OLAFI_MENU(MENU_D_PRE, "D Prel", "DTMF预载波")
#ifdef ENABLE_DTMF_CALLING
OLAFI_MENU(MENU_D_DCD, "D Decd", "DTMF解码")
#endif
#ifdef ENABLE_DTMF_CALLING
OLAFI_MENU(MENU_D_LIST, "D List", "DTMF联系人")
#endif
OLAFI_MENU(MENU_D_LIVE_DEC, "D Live", "DTMF显示")
OLAFI_MENU(MENU_TDR, "RxMode", "收发模式")

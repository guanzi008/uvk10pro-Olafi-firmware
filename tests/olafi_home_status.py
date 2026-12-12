"""Check menu previews and active RX/TX pixels in the release ARM image."""
from pathlib import Path
import struct
import sys

from unicorn import UC_HOOK_CODE
from k10_panel_elf import REGS, SCRATCH, layout
from olafi_lcd import OlafiDisplay, RESOURCE, png


def check(build):
    r = OlafiDisplay(build)
    pack = (build / "OlafiLCD.bin").read_bytes()
    r.nor[RESOURCE:RESOURCE+len(pack)] = pack
    r.call("ZH_RefreshLanguage")
    cpu, ee = r.cpu, r.sym["gEeprom"]
    cpu.mem_map(0x50000000, 0x3000)  # K10 RGB GPIO writes during TX
    vfo, size, channel, rx, dw, apps, position, cat_apps, cat_gps = layout(build, [
        "offsetof(__typeof__(gEeprom), VfoInfo)", "sizeof(VFO_Info_t)",
        "offsetof(__typeof__(gEeprom), ScreenChannel)", "offsetof(__typeof__(gEeprom), RX_VFO)",
        "offsetof(__typeof__(gEeprom), DUAL_WATCH)", "MENU_OLAFI_APPS", "MENU_K10_POSITION",
        "CAT_APPS", "CAT_K10",
    ])
    for v, freq in enumerate([14550000, 43880000]):
        r.call("RADIO_InitInfo", ee + vfo + v*size, v, freq)
        cpu.mem_write(ee + channel + v*2, struct.pack("<H", v))
    cpu.mem_write(ee + dw, bytes([1]))
    r.call("RADIO_SelectVfos")
    r.set_byte("gSetting_mic_bar", 1)
    r.call("UI_DisplayMain")
    r.set_byte("gBatteryDisplayLevel", 4)
    cpu.mem_write(r.sym["gBatteryVoltageAverage"], struct.pack("<H", 785))
    r.call("UI_DisplayStatus")
    idle = r.frame()
    assert any(idle[:128])

    def active_check(frame, v, marker):
        # Every pixel of the active row is inverted, including the right edge.
        # Only its 13-column RX/TX indicator has different content than idle.
        page = (1 + 4*v)*128
        other = (1 + 4*(1-v))*128
        assert frame[other:other+384] == idle[other:other+384]
        assert frame[page:page+14] == bytes(b ^ 255 for b in idle[page:page+14])
        assert frame[page+27:page+384] == bytes(b ^ 255 for b in idle[page+27:page+384])
        assert frame[page+14:page+27] == bytes(b ^ 255 for b in cpu.mem_read(r.sym[marker], 13))

    middle = 4*128
    figures = build / "screens"
    figures.mkdir(exist_ok=True)
    # S0, S1..S9, then +10..+40. Include thresholds on both sides and saturation.
    for v in (0, 1):
        cpu.mem_write(ee+rx, bytes([v]))
        cpu.mem_write(r.sym["gRxVfo"], struct.pack("<I", ee+vfo+v*size))
        r.set_byte("gCurrentFunction", 3)
        for dbm in [-200, -142, *range(-141, -92, 6), -84, -83, -73, -63, -54, -53, -30]:
            cpu.mem_write(r.sym["gK10VfoRssi"]+v*2, struct.pack("<h", dbm))
            r.call("UI_DisplayMain")
            frame = r.frame()
            active_check(frame, v, "olafi_RECV")
            segment_count = max(0, min(9, (dbm+147)//6)) + max(0, min(4, (dbm+93)//10))
            for i in range(13):
                start = middle+62+5*i
                if i >= segment_count: expected = bytes(4)
                elif i < 9: expected = bytes([(0x7f ^ (0x7f >> (i+1)))])*4
                else: expected = bytes([0x7f,0x41,0x41,0x7f])
                assert frame[start:start+4] == expected, (dbm, i)
                assert not frame[start+4]
            if v == 1 and dbm == -73: png(figures/"olafi-receive.png", frame)

    # Full redraws interleave with 150 ms voice samples. The line must never
    # revert to idle or disappear between equal samples, including side-B PTT.
    level = 800
    r.hook("BK4819_ReadRegister", lambda reg,*_: cpu.reg_write(REGS[0], level if reg == 0x64 else 0))
    r.hook("BK4819_WriteRegister", lambda *_: None)
    flushed = []
    r.hook("ST7565_BlitScreen", lambda page,*_: flushed.append(page))
    for v in (0, 1):
        r.set_byte("gCurrentFunction", 1)
        cpu.mem_write(r.sym["gCurrentVfo"], struct.pack("<I", ee+vfo+v*size))
        r.call("UI_DisplayMain")
        r.call("UI_DisplayAudioBar")
        full = r.frame()
        active_check(full, v, "olafi_SEND")
        previous = full[middle:middle+128]
        assert any(previous)
        for _ in range(4):
            r.call("UI_DisplayMain")
            assert r.frame()[middle:middle+128] == previous
            r.call("UI_DisplayAudioBar")
            assert r.frame() == full
        level = 0
        for _ in range(26): r.call("UI_DisplayAudioBar")
        assert not any(r.frame()[middle:middle+128])
        level = 800
        r.set_byte("gCurrentFunction", 0)
        r.call("UI_DisplayMain")
        assert r.frame()[:middle] == idle[:middle] and r.frame()[middle+128:] == idle[middle+128:]
    assert flushed == [4]*62  # panel page 0 is the status line

    def menu(cat, item):
        r.set_byte("gMenuLevel", 1)
        r.set_byte("gMenuCategory", cat)
        r.call("UI_MENU_BuildView")
        for n in range(r.byte("gMenuListCount")):
            r.set_byte("gMenuCursor", n)
            if r.call("UI_MENU_GetCurrentMenuId") == item: break
        else: raise AssertionError(item)
        r.call("MENU_ShowCurrentSetting")

    # Observe the visible right panel through its normal renderer.
    labels = []
    def capture(cpu, address, length, _):
        if cpu.reg_read(REGS[1]) >= 48:
            data = bytes(cpu.mem_read(cpu.reg_read(REGS[0]), 40)).split(bytes(1))[0]
            labels.append(data.decode("gb2312"))
    addr = r.sym["ZH_Draw"] & ~1
    cpu.hook_add(UC_HOOK_CODE, capture, begin=addr, end=addr)
    def expect(text):
        labels.clear()
        r.call("UI_DisplayMenu")
        assert text in labels, (text, labels)
    def slot(number, name, committed=True):
        at = 0x1a2000 + number * 8192
        hdr = bytearray((build/"apps/olafi_sms.app").read_bytes()[:64])
        hdr[20:36] = name.encode().ljust(16,bytes(1))
        if not committed: hdr[18] &= 0xfe
        r.nor[at:at+64] = hdr

    menu(cat_apps, apps)
    expect("0 个")
    slot(0,"SMS"); slot(13,"MDC"); slot(3,"Pending",False); slot(45,"K10Font")
    r.call("APP_NotifySlotChanged")
    expect("2 个")
    assert r.call("APP_MenuScanSlots", SCRATCH) == 2 and cpu.mem_read(SCRATCH,2) == bytes([0,13])
    pos = 0x1a2000 + 13*8192
    r.nor[pos:pos+64] = bytes([255])*64
    r.call("APP_NotifySlotChanged")
    expect("1 个")
    slot(44,"SAT"); r.call("APP_NotifySlotChanged")
    expect("2 个")
    menu(cat_gps, position)
    state = 0
    r.hook("K10_GPS_State", lambda *_: cpu.reg_write(REGS[0], state))
    for state, label in enumerate(("已关闭", "启动中", "搜星中", "已定位")): expect(label)
    print("ARM: installed Apps and GPS previews, both RX/TX rows, 13 Mooi segments and interleaved TX redraws passed")


if __name__ == "__main__":
    check(Path(sys.argv[1]))

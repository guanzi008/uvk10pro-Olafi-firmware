"""Run APRS RX -> GeoNav -> RX via the resident launcher in the built image."""
import itertools
import struct
import sys
from pathlib import Path
from unicorn import UC_HOOK_BLOCK, UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE
from unicorn.arm_const import UC_ARM_REG_SP, UC_ARM_REG_PC, UC_ARM_REG_LR
from k10_panel_elf import REGS, RETURN, SCRATCH
from elftools.elf.elffile import ELFFile
from olafi_lcd import OlafiDisplay, png


def check(build, fix):
    r = OlafiDisplay(build)
    cpu = r.cpu
    cpu.mem_map(0xe000e000, 0x1000)
    cpu.mem_map(0x40000000, 0x30000)
    cpu.mem_map(0x50000000, 0x3000)
    def word(addr):
        return int.from_bytes(cpu.mem_read(addr, 4), "little")
    def stub(name, fn=lambda: 0):
        def run(*args):
            cpu.reg_write(REGS[0], fn() or 0)
        r.hook(name, run)
    for i, name in enumerate(("aprsrx", "geonav")):
        data = (build/"apps"/(name+".app")).read_bytes()
        n = int.from_bytes(data[8:12], "little")
        base = 0x1a2000 + i*8192
        for off, part in [(0, data[:64]), (256, data[64+n:]), (4096, data[64:64+n])]:
            r.nor[base+off:base+off+len(part)] = part
    dest = int.from_bytes(data[52:56], "little")
    for name in ("app_audio_path", "app_backlight_update", "app_set_af", "SYSTEM_DelayMs",
                 "app_battery_sample", "app_af_capture_open", "app_af_capture_close",
                 "app_draw_battery", "ST7565_BlitScreen", "RADIO_SetupRegisters",
                 "BK4819_ReadRegister", "BK4819_WriteRegister", "app_backlight_on",
                 "app_serial_flush", "app_cfg_commit"):
        if name in r.sym:
            stub(name)
    stub("app_af_capture_sample", lambda: 2048)
    stub("SCHEDULER_Cycles", itertools.count(0, 5010).__next__)
    stub("app_ticks_ms", lambda: 100)
    stub("KEYBOARD_Poll", lambda: 19)
    stub(next(s for s in r.sym if s.startswith("GPIO_IsPttPressed")))
    def gps(*args):
        if fix:
            cpu.mem_write(args[0], struct.pack("<ii", *fix))
        cpu.reg_write(REGS[0], int(bool(fix)))
    r.hook("app_gps_position", gps)
    low = 0x20004000
    launches = []
    def stack(cpu, addr, size, data):
        nonlocal low
        low = min(low, cpu.reg_read(UC_ARM_REG_SP))
        if addr == dest:
            launches.append(r.byte("gAppLastSlot"))
    cpu.hook_add(UC_HOOK_BLOCK, stack)
    def alignment(cpu, access, addr, size, value, data):
        assert addr % min(size, 4) == 0, (hex(addr), size, hex(cpu.reg_read(UC_ARM_REG_PC)))
    cpu.hook_add(UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, alignment)
    messages = []
    def handoff(cpu, addr, size, data):
        messages.append(bytes(cpu.mem_read(cpu.reg_read(REGS[1]),cpu.reg_read(REGS[2]))))
    a = r.sym["app_handoff"] & ~1
    cpu.hook_add(UC_HOOK_CODE, handoff, begin=a, end=a)
    def flush(cpu, addr, size, data):
        cpu.ctl_remove_cache(dest, dest+4096)
    a = r.sym["RADIO_SetupRegisters"] & ~1
    cpu.hook_add(UC_HOOK_CODE, flush, begin=a, end=a)
    # Inject a complete UI frame at the first housekeeping slot, after demodulation.
    with Path("App/apps/aprsrx/aprsrx.elf").open("rb") as stream:
        syms = ELFFile(stream).get_section_by_name(".symtab")
        state = syms.get_symbol_by_name("g")[0]["st_value"]
        r.sym["hdlcBit"] = syms.get_symbol_by_name("hdlcBit")[0]["st_value"]
    def address(name, last):
        return bytes(x<<1 for x in name.ljust(6)) + bytes([96+last])
    packet = address(b"APRS",0)+address(b"TEST01",1)+b"\x03\xf0!3113.82N/12128.42E>Test\x00\x00"
    keys = iter([19,10,19,13,13])
    def key():
        k = next(keys)
        if len(launches) == 1 and k == 19:
            frame = word(word(state+28))
            cpu.mem_write(frame, struct.pack("<Hh",len(packet),-93)+packet)
            cpu.mem_write(state+3, b"\1")
        if k == 10:
            assert cpu.mem_read(word(state+32)+30, 1)[0] & 1
        if len(launches) == 2 and k == 13:
            png(build/"screens"/("geo-fix.png" if fix else "geo-no-fix.png"), r.frame())
        return k
    r.sym["key"] = word(r.sym["app_api"]+44)
    stub("key",key)
    r.call("RADIO_SelectVfos")
    r.call("RADIO_InitInfo", word(r.sym["gRxVfo"]),1000,14464000)
    cpu.reg_write(REGS[0],0)
    # Reserve 768 bytes for main, dispatch, MENU_ProcessKeys and APP_MenuOpen.
    cpu.reg_write(UC_ARM_REG_SP, 0x20004000 - 768)
    cpu.reg_write(UC_ARM_REG_LR, RETURN | 1)
    try:
        cpu.emu_start(r.sym["APP_LaunchOverlay"] | 1, RETURN, count=5000000)
        assert cpu.reg_read(UC_ARM_REG_PC) == RETURN and cpu.reg_read(REGS[0]) == 0
        assert launches == [0,1,0], launches
        assert len(messages)==2 and messages[0]==messages[1] and messages[0].startswith(b"TEST01")
        assert struct.unpack_from("<ii",messages[0],12)==(31*360000+1382*60,121*360000+2842*60)
        assert low-r.sym["_ebss"] >= 384, "insufficient IRQ headroom"
    finally:
        print(launches, "low SP",hex(low), "headroom", low-r.sym["_ebss"], "pc",hex(cpu.reg_read(UC_ARM_REG_PC)), "lr",hex(cpu.reg_read(UC_ARM_REG_LR)))


    # Execute the receiver's real HDLC closing flag, duplicate suppression
    # and ring insertion on a mix of odd, even and full AX.25 lengths.
    stub("app_rssi_dbm",lambda: 0xffffffa0)
    raw=(build/"apps/aprsrx.app").read_bytes()
    size=int.from_bytes(raw[8:12],"little")
    cpu.mem_write(dest,raw[64:64+size].ljust(4096,bytes(1)))
    cpu.ctl_remove_cache(dest, dest+4096)
    history, arena = SCRATCH+400, SCRATCH+460
    for off, ptr in [(20,r.sym["app_api"]), (28,history), (32,SCRATCH+424), (36,arena)]:
        cpu.mem_write(state+off,struct.pack("<I",ptr))
    cpu.mem_write(history,struct.pack("<I",arena))
    expected = []
    for number,n in enumerate([45,46,47,48,49]*5+[330,330,330,327,45,46]*4,1):
        body = packet[:16]+bytes([number])*(n-16)
        for crc in (0,0xf0b8,0xf0b8):
            slicer = bytearray(23)
            struct.pack_into("<HH",slicer,8,n,crc)
            slicer[15],slicer[19] = 0xfc,1
            cpu.mem_write(SCRATCH,bytes(slicer)+body)
            r.call("hdlcBit",SCRATCH,0)
            assert cpu.mem_read(state+16,1)[0] == number-int(crc==0)
        expected.insert(0,body)
        count=cpu.mem_read(state+3,1)[0]
        assert 1<=count<=5 and (number>25 or count==min(number,5))
        for i in range(count):
            frame = word(history+4*i)
            assert frame%2==0 and arena<=frame<=arena+768-4-len(expected[i])
            assert cpu.mem_read(frame+4,len(expected[i]))==expected[i]


if __name__ == "__main__":
    for fix in (None, (31*360000,121*360000)):
        check(Path(sys.argv[1]), fix)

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


class AppRadio(OlafiDisplay):
    def write(self, addr, buf, size, append):
        assert not append and (addr == 0xa180 or 0x1a2000 <= addr < 0x1a4000)
        self.writes.append((addr,size))
        self.nor[addr:addr+size] = self.cpu.mem_read(buf, size)


def setup(build, apps):
    r = AppRadio(build)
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
    for i, name in enumerate(apps):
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
                 "app_serial_flush"):
        if name in r.sym:
            stub(name)
    stub("app_af_capture_sample", lambda: 2048)
    stub("SCHEDULER_Cycles", itertools.count(0, 5010).__next__)
    stub("KEYBOARD_Poll", lambda: 19)
    stub(next(s for s in r.sym if s.startswith("GPIO_IsPttPressed")))
    def flush(cpu, addr, size, data):
        cpu.ctl_remove_cache(dest, dest+4096)
    a = r.sym["RADIO_SetupRegisters"] & ~1
    cpu.hook_add(UC_HOOK_CODE, flush, begin=a, end=a)
    r.sym["key"] = word(r.sym["app_api"]+44)
    r.call("RADIO_SelectVfos")
    r.call("RADIO_InitInfo", word(r.sym["gRxVfo"]),1000,14464000)
    return r, cpu, word, stub, dest


def check(build, fix):
    r,cpu,word,stub,dest = setup(build,("aprsrx","geonav"))
    now = 100
    stub("app_ticks_ms", lambda: now)
    live = fix == "fix"
    if fix != "no-fix":
        # A stored point is still usable when the resident timer uses live GPS.
        r.nor[0xa180:0xa1a4] = b"\x03\x00TEST01\x003114.00N\x0012130.00E\0" + bytes(8)
    def gps(lat,lon,*_):
        if live:
            cpu.mem_write(lat, b"3100.00N\0")
            cpu.mem_write(lon, b"12100.00E\0")
        cpu.reg_write(REGS[0], int(live))
    r.hook("K10_GPS_AprsPos", gps)
    sources = []
    def source(cpu, addr, size, data):
        label = bytes(cpu.mem_read(cpu.reg_read(REGS[0]),4))
        if label in (b"GPS\0",b"MEM\0"): sources.append(label[:3])
    addr=r.sym["GUI_DisplaySmallest"] & ~1
    cpu.hook_add(UC_HOOK_CODE, source, begin=addr, end=addr)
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
    # Inject a complete UI frame at the first housekeeping slot, after demodulation.
    with Path("App/apps/aprsrx/aprsrx.elf").open("rb") as stream:
        syms = ELFFile(stream).get_section_by_name(".symtab")
        state = syms.get_symbol_by_name("g")[0]["st_value"]
        r.sym["hdlcBit"] = syms.get_symbol_by_name("hdlcBit")[0]["st_value"]
    def address(name, last):
        return bytes(x<<1 for x in name.ljust(6)) + bytes([96+last])
    packet = address(b"APRS",0)+address(b"TEST01",1)+b"\x03\xf0!3113.82N/12128.42E>Test\x00\x00"
    keys = iter([19,10,19,19,19,13,19,10,19,13,19,13])
    checks = 0
    screens = []
    def key():
        nonlocal checks, now, live
        k = next(keys)
        if len(launches) == 1 and k == 19:
            history = word(state+28)
            frame = word(history)
            for i,body in enumerate([packet.replace(address(b"TEST01",1),address(b"NEW",1)),packet]):
                cpu.mem_write(history+4*i,struct.pack("<I",frame+80*i))
                cpu.mem_write(frame+80*i, struct.pack("<Hh",len(body),-93-i)+body)
            cpu.mem_write(state+3,b"\2\1")
            cpu.mem_write(state+12,struct.pack("<HHH",1,0,123))
        if len(launches) in (3,5) and k==19:
            assert bytes(cpu.mem_read(state+3,2)) == b"\2\1"
            assert struct.unpack("<HHH",cpu.mem_read(state+12,6))[::2] == (1,123)
            frame=word(word(state+28)+4)
            assert cpu.mem_read(frame+4,len(packet))==packet
        if k == 10 or (len(launches)==5 and k==13):
            assert cpu.mem_read(word(state+32)+30, 1)[0] & 1
            screens.append(r.frame())
        if len(launches)==2:
            if checks==0:
                png(build/"screens"/("geo-"+fix+".png"),r.frame())
                assert sources == {"fix":[b"GPS"], "saved":[b"MEM"], "no-fix":[]}[fix]
            if checks==1:
                assert sources[-1]==b"GPS"
            if checks==2 and fix!="no-fix":
                assert sources[-1]==b"MEM"
            live = checks==0
            now += 1010
            checks += 1
        return k
    stub("key",key)
    cpu.reg_write(REGS[0],0)
    # Reserve 768 bytes for main, dispatch, MENU_ProcessKeys and APP_MenuOpen.
    cpu.reg_write(UC_ARM_REG_SP, 0x20004000 - 768)
    cpu.reg_write(UC_ARM_REG_LR, RETURN | 1)
    try:
        cpu.emu_start(r.sym["APP_LaunchOverlay"] | 1, RETURN, count=10000000)
        assert cpu.reg_read(UC_ARM_REG_PC) == RETURN and cpu.reg_read(REGS[0]) == 0
        assert launches == [0,1,0,1,0], launches
        assert screens[0]==screens[1]==screens[2]
        assert len(messages)==4 and len(set(messages))==1 and messages[0].startswith(b"TEST01")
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


def shared_position(build):
    import zlib
    r,cpu,word,stub,dest=setup(build,("aprstx","aprsedit"))
    stub("app_ticks_ms",lambda:100)
    # No real TX access, including on erroneous beacon attempts.
    def forbidden(*args):
        raise AssertionError("unexpected TX")
    r.hook("RADIO_SetTxParameters",forbidden)
    with Path("App/apps/aprstx/aprstx.elf").open("rb") as f:
        g=ELFFile(f).get_section_by_name(".symtab").get_symbol_by_name("g")[0]["st_value"]
    base=0x1a2000
    n=int.from_bytes(r.nor[base+60:base+62],"little")
    assets=base+256
    r.nor[assets+110:assets+117]=b"\x06N0CALL"
    def update_crc():
        struct.pack_into("<H",r.nor,base+62,zlib.crc32(r.nor[assets:assets+n])&65535)
    update_crc()
    original=bytes(r.nor[assets:assets+117])
    packets=[]
    timers=[]
    def key():
        if r.byte("gAppLastSlot")==0:
            packets.append(bytes(cpu.mem_read(word(g+28),cpu.mem_read(g,1)[0])))
            timers.append((cpu.mem_read(g+19,1)[0],word(g+44)-100))
        return next(keys)
    stub("key",key)
    def run(presses):
        nonlocal keys
        keys=iter([v for k in presses for v in (k,19)])
        packets.clear()
        timers.clear()
        cpu.ctl_remove_cache(dest,dest+4096)
        cpu.reg_write(REGS[0],0)
        cpu.reg_write(UC_ARM_REG_SP,0x20004000-768)
        cpu.reg_write(UC_ARM_REG_LR,RETURN|1)
        cpu.emu_start(r.sym["APP_LaunchOverlay"]|1, RETURN, count=8000000)
        assert cpu.reg_read(UC_ARM_REG_PC)==RETURN and not cpu.reg_read(REGS[0]),(hex(cpu.reg_read(UC_ARM_REG_PC)),cpu.reg_read(REGS[0]))
        assert list(keys)==[19]
    keys=iter(())
    run([13])
    assert packets==[b""] and not any(a==0xa180 for a,n in r.writes)
    old=b"\x03\x00TEST01\x003823.12N\x0010454.56W\0"+struct.pack("<BBHI",6,1,60,14464000)
    r.nor[0xa180:0xa1a4]=old
    r.set_byte("profile",0)
    run([3]*10+[3,15,3,13])
    assert b"!3823.12N/10454.56W" in packets[0],packets
    assert [timers[i] for i in (0,1,3,5,7,9,11,13,15,17,19,21,25)]==[
        (i,sec*1000) for i,sec in zip([0,8,6,7,9,1,2,3,4,5,0,8,0],
                                     [0,3,5,10,30,60,300,900,1800,3600,0,3,0])],timers
    down=next(k for k in (11,12) if r.call("app_nav_dir",k)==1)
    run([0,down,down,10,9,13,13,13])  # cancel a field
    assert bytes(r.nor[0xa180:0xa1a4])==old
    run([0,down,down,10,3,1,1,3,8,2,14,10,down,10,1,2,1,2,8,4,2,14,10,13,13])
    assert b"!3113.82S/12128.42E" in packets[-1],packets
    expected=old[:9]+b"3113.82S\x0012128.42E\0"+old[28:]
    assert bytes(r.nor[0xa180:0xa1a4])==expected
    assert r.writes.count((0xa180,36))==1
    assert r.nor[assets:assets+7]==original[:7] and r.nor[assets+21:assets+117]==original[21:]
    r.set_byte("profile",0)
    assert r.call("K10_APRS_ReadPosition",SCRATCH,0)==1
    assert cpu.mem_read(SCRATCH,19)==expected[9:28]
    cpu.mem_write(SCRATCH,b"9161.00N\x0018100.00E\0")
    assert not r.call("K10_APRS_StagePosition",SCRATCH)
    run([13])
    assert b"!3113.82S/12128.42E" in packets[-1]
    print("APRS TX 10 intervals, #3, Edit cancel/save, shared S/E coordinates, reload and profile isolation passed")


if __name__ == "__main__":
    shared_position(Path(sys.argv[1]))
    for fix in ("fix","no-fix","saved"):
        check(Path(sys.argv[1]), fix)

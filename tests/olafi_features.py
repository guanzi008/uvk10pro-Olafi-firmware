"""Replay the shipped overlays and resident IRQ handler, substituting only board I/O."""
import argparse
import struct
from pathlib import Path

from k10_panel_elf import REGS, layout
from olafi_lcd import OlafiDisplay, RESOURCE, png
from unicorn import UC_HOOK_CODE


def check(build, catalogue):
    screen=OlafiDisplay(build)
    cpu=screen.cpu
    from unicorn import UC_HOOK_MEM_INVALID
    from unicorn.arm_const import UC_ARM_REG_PC
    def unmapped(cpu,access,addr,size,value,_):
        pc=cpu.reg_read(UC_ARM_REG_PC)
        funcs=[(v,k) for k,v in screen.sym.items() if 0x08002000<=v<=pc]
        print(f"PC {pc:#x} near {max(funcs,default=None)}, access {addr:#x}")
        return False
    cpu.hook_add(UC_HOOK_MEM_INVALID,unmapped)
    pack=(build/"OlafiLCD.bin").read_bytes()
    screen.nor[RESOURCE:RESOURCE+len(pack)]=pack
    screen.call("ZH_RefreshLanguage")

    def stub(name, func):
        def callback(*args):
            value=func(*args)
            if value is not None:
                cpu.reg_write(REGS[0], value & 0xffffffff)
        screen.hook(name, callback)

    # Use the resident interrupt dispatcher with its normal register sequence.
    active=next(n for n in screen.sym if n.split(".")[0]=="fskActive")
    screen.set_byte(active,1)
    irq=[]; fifo=[]; inverted=False; registers={}
    def bk_read(reg,*_):
        if reg==0x0c: return int(bool(irq))
        if reg==2: return irq.pop(0)
        if reg==0x0b: return 128 if inverted else 0
        if reg==0x5f: return fifo.pop(0) if fifo else 0
        return registers.get(reg,0)
    stub("BK4819_ReadRegister", bk_read)
    stub("BK4819_WriteRegister", lambda reg,v,*_: registers.update({reg:v}))
    for index in range(12):
        inverted=bool(index%2)
        msg = ("收件11" if index == 11 else "FROM%02d" % index).encode("gb2312")
        frame=b"MS"+msg.ljust(30,b"\0")+b"ID0"+bytes(16)+b"#"
        fifo.extend(v^(65535 if inverted else 0) for v in struct.unpack("<26H",frame))
        irq.extend([2]+[4096]*24+[8192])
        screen.call("CheckRadioInterrupts")
        assert not irq and not fifo
    mailbox=bytes(cpu.mem_read(screen.sym["gOlafiMailbox"],323))
    assert mailbox[-3:]==bytes((2,10,10))
    assert mailbox[32:39]=="<收件11".encode("gb2312")

    # Enter through the panel, visit every public category, then launch Apps.
    apps, key, tools, all_items, service, back = layout(build, [
        "MENU_OLAFI_APPS", "KEY_MENU", "CAT_APPS", "CAT_ALL", "CAT_SERVICE", "KEY_EXIT"])
    screen.call("RADIO_SelectVfos")
    screen.call("MAIN_ProcessKeys",key,0,0)
    assert screen.byte("gMenuLevel")==0
    groups=list(cpu.mem_read(screen.sym["gCatOrder"],screen.byte("gMenuListCount")))
    assert groups[0]==tools and groups[-1]==all_items and service not in groups
    visible=set()
    for cursor,category in enumerate(groups):
        screen.set_byte("gMenuCursor",cursor)
        screen.call("MENU_ProcessKeys",key,1,0)
        assert screen.byte("gMenuLevel")==1 and screen.byte("gMenuCategory")==category
        items=set()
        for pos in range(screen.byte("gMenuListCount")):
            screen.set_byte("gMenuCursor",pos)
            items.add(screen.call("UI_MENU_GetCurrentMenuId"))
        assert items
        if category==all_items:
            assert items==visible,(items-visible,visible-items)
            print(f"Menu: {len(groups)} groups including All, {len(items)} settings/launchers")
        else:
            visible.update(items)
        screen.call("MENU_ProcessKeys",back,1,0)
        assert screen.byte("gMenuLevel")==0 and screen.byte("gMenuCursor")==cursor
    screen.set_byte("gMenuCursor",0)
    screen.call("MENU_ProcessKeys",key,1,0)
    assert screen.byte("gMenuCursor")==3   # last position in Tools
    screen.set_byte("gMenuCursor",0)
    assert screen.call("UI_MENU_GetCurrentMenuId")==apps
    launches=[]
    stub("APP_MenuOpen",lambda slot,*_: launches.append(slot))
    screen.call("MENU_ProcessKeys",key,1,0)
    assert launches==[255]

    # Execute the compiled FAP1 payload with its linked firmware API. Real text
    # drawing, packed resources, orbit operators and overlay math run as Thumb.
    def string(address):
        return bytes(cpu.mem_read(address,60)).split(b"\0")[0].decode("gb2312",errors="replace")
    labels=[]
    for symbol in ("UI_PrintStringSmallNormal","GUI_DisplaySmallest","ZH_Draw","ZH_DrawSmall"):
        addr=screen.sym[symbol]&~1
        def trace(cpu,address,size,data):
            labels.append(string(cpu.reg_read(REGS[0])))
        cpu.hook_add(UC_HOOK_CODE,trace,begin=addr,end=addr)
    for name in ("app_audio_path","app_backlight_update","app_set_af","app_tx_end","SYSTEM_DelayMs"):
        stub(name,lambda *_: None)
    keys=[]
    assets=catalogue
    screen.sym["app_get_key"]=struct.unpack("<I",cpu.mem_read(screen.sym["app_api"]+44,4))[0]
    stub("app_get_key",lambda *_: keys.pop(0))
    stub("app_ticks_ms",lambda *_: 100)
    def run(app):
        raw=(build/"apps"/(app+".app")).read_bytes()
        size=struct.unpack_from("<I",raw,8)[0]
        dest=struct.unpack_from("<I",raw,52)[0]
        cpu.mem_write(dest,raw[64:64+size].ljust(4096,b"\0"))
        cpu.ctl_remove_cache(dest,dest+4096)
        screen.sym["overlay"]=dest
        screen.call("overlay",screen.sym["app_api"])
        assert not keys

    keys.extend([19,13,19,13])  # history -> welcome -> exit
    run("olafi_sms")
    assert "收件11" in labels and screen.byte("gOlafiMailbox") == ord("<")
    assert cpu.mem_read(screen.sym["gOlafiMailbox"]+322,1)[0]==0

    # Enter the SMS composer, select the second reading on 26 (ao), commit
    # the first character, delete it whole, then compose zhong and display it.
    def taps(seq):
        return [event for key in seq for event in (19, key)]
    labels.clear()
    keys.extend(taps([10,2,6,1,15,2,6,10,11,1,15,9,4,6,6,4,10,11,1,13,13]))
    run("olafi_sms")
    assert "xiong" in labels and "zhong" in labels
    assert "按" in labels and "袄" in labels and "中" in labels and "袄中" not in labels
    live = [line for line in labels if line.startswith(("1胸2雄", "1中2重"))]
    assert live[0].startswith("1胸2雄") and live[-1].startswith("1中2重")

    def asset(offset,dest,n,*_):
        part=assets[offset:offset+n]
        if part: cpu.mem_write(dest,part)
        return len(part)
    stub("app_asset_read",asset)
    stub("app_gps_position",lambda *_: 0)
    epoch=struct.unpack_from("<I",catalogue,40)[0]
    stub("K10_Clock_Utc",lambda *_: epoch+60)
    stub("app_rx_freq",lambda *_: 14580000)
    stub("app_tx_freq",lambda *_: 43500000)
    stub("app_tx_frequency_allowed",lambda *_: 0)
    stub("app_rssi_dbm",lambda *_: -121)
    labels.clear()
    keys.extend([19,10,19,12,19,10,19,15,19,15,19,13])
    run("olafi_sat")
    assert {"SAMPLE A","SAMPLE B","EL deg","AZ deg","km"}<=set(labels),labels
    assert labels.count("EL deg")>=2
    assert {"Uplink MHz","RX only"}<=set(labels),labels
    actual=registers[0x38] | (registers[0x39]<<16)
    assert abs(actual-14590000)<1000, actual
    png(build/"screens"/"olafi-satellite.png",screen.frame())
    # Keep receiver sequencing and decoding in the ELF. Supply a simulated
    # Si4732 GET_REV, tune, RSQ and RDS responses at the I2C boundary.
    raw=(build/"apps/siradio.app").read_bytes()
    assets=raw[64+struct.unpack_from("<I",raw,8)[0]:]
    commands=[]; groups=[]
    def command(src,n,*_):
        commands.append(bytes(cpu.mem_read(src,n)))
        return 1
    def response(dest,size,*_):
        cmd=commands[-1]
        reply=bytearray(size)
        if size:
            reply[0]=0x80
            if cmd[0]==0x10: reply[1]=0x20
            if cmd[0] in (0x23,0x43): reply[4:6]=bytes((40,12))
            if cmd[0]==0x24 and groups: reply[:]=groups.pop(0)
            cpu.mem_write(dest,bytes(reply))
        return 1
    for i,ch in enumerate((b"OL", b"AF", b"I ", b"FM")):
        packet=bytearray(13)
        packet[2:4]=bytes((1,1)); packet[7]=i; packet[10:12]=ch
        groups.append(packet)
    # 2026-12-11 18:55 UTC + 08:00 crosses midnight.
    mjd=40587+epoch//86400; hour=18; minute=55
    clock=bytearray(13); clock[2:4]=bytes((1,1)); clock[6]=0x40
    clock[7]=mjd>>15; clock[8]=(mjd>>7)&255
    clock[9]=((mjd&127)<<1)|(hour>>4)
    clock[10]=((hour&15)<<4)|(minute>>2); clock[11]=((minute&3)<<6)|16
    groups.append(clock)
    for name in ("app_backlight_on","app_cfg_save","ST7565_BlitScreen","app_draw_battery","app_serial_ctl","app_cycles_48mhz"):
        stub(name,lambda *_: 0)
    stub("K10_PROTO_SiRefclk",lambda *_: 32768)
    stub("SI4732_LoadSsbPatch",lambda *_: 1)
    stub(next(n for n in screen.sym if n.split(".")[0]=="si_run"),command)
    for name in ("I2C_Start","I2C_Stop","I2C_Write","SCHEDULER_Cycles"):
        stub(name,lambda *_: 0)
    stub(next(n for n in screen.sym if n.split(".")[0]=="I2C_ReadBuffer"),response)
    stub("app_cfg_load",lambda addr,n,*_: cpu.mem_write(addr,bytes([255])*n))
    labels.clear()
    keys.extend([19,0,19,15,19,0,19]+[19]*14+[13,19])  # AM -> LSB -> USB -> FM
    run("siradio")
    assert {cmd[1] for cmd in commands if cmd[0]==1}=={0x10,0x11,0x31}
    assert {cmd[1] for cmd in commands if cmd[0]==0x40}>={0x40,0x80}
    assert any(x.startswith("OLAFI FM") for x in labels),labels
    assert "2026-12-12 02:55" in labels,labels
    assert {"AM","LSB","USB","FM","RDS"}<=set(labels),labels
    png(build/"screens"/"olafi-fm.png",screen.frame())
    cpu.mem_write(screen.sym["gRxVfo"],struct.pack("<I",0x20005000))
    cpu.mem_write(screen.sym["fMeasure"],struct.pack("<I",14550000))
    stub("RADIO_SetupAGC",lambda *_: None)
    for field,reg,mask,inc in ((1,0x13,0x300,0x100),(2,0x13,0xe0,0x20),
                                (3,0x13,7,1),(4,0x3d,65535,0x2aaa)):
        screen.call("OnKeyDownStill",10)
        assert screen.byte("menuState")==field
        screen.call("OnKeyDownStill",11)
        assert registers[reg]&mask==inc
        screen.call("OnKeyDownStill",12)
        assert registers[reg]&mask==0
    screen.call("UI_DisplayClear")
    screen.call("UI_StatusClear")
    labels.clear()
    screen.call("RenderStill")
    assert {"LNAs","LNA","PGA","IF"}<=set(labels),labels
    png(build/"screens"/"olafi-spectrum.png",screen.frame())
    print("ARM: background SMS IRQ in both polarities, ten-message rollover, real SMS history, Apps menu, TLE import, multi-satellite list, SGP4 sky plot, SW/SSB mode changes, FM RDS and four spectrum gains passed")

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build",type=Path)
    parser.add_argument("catalogue",type=Path)
    args=parser.parse_args()
    check(args.build,args.catalogue.read_bytes())

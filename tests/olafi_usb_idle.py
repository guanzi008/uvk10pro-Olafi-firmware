"""Run the release USB reply path, CPU idle gate and APRS TX timing on Cortex-M0+."""
from pathlib import Path
import struct
import sys
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_PRIMASK
from k10_panel_elf import REGS
from olafi_geo import setup, idle_clock, fcs


def usb_out(build):
    """Check the actual CDC rearm size and parser, including a ring wrap."""
    r,cpu,word,stub,_=setup(build,("aprsrx",))
    buf=r.sym["read_buffer"]
    write=r.sym["VCP_RxBufPointer"]
    cpu.mem_write(r.sym["client_rx_buf"],struct.pack("<III",r.sym["VCP_RxBuf"],256,write))
    cpu.mem_write(write,struct.pack("<I",231))
    cpu.mem_write(r.sym["VCP_ReadIndex"],struct.pack("<H",231))
    armed=[]
    r.hook(next(s for s in r.sym if s.split(".")[0]=="usbd_ep_start_read"),
           lambda ep,ptr,size,_: armed.append((ep,ptr,size)))
    r.call("usbd_cdc_acm_bulk_out",2,0)
    assert armed[-1]==(2,buf,64),armed
    for length in (40,128,40):
        body=struct.pack("<HHIHHI",0x2e2,12+length,0x102010,length,0,123)+bytes(length)
        frame=struct.pack("<HH",0xcdab,len(body))+body+struct.pack("<HH",fcs(body),0xbadc)
        for off in range(0,len(frame),64):
            chunk=frame[off:off+64]
            cpu.mem_write(buf,chunk)
            r.call("usbd_cdc_acm_bulk_out",2,len(chunk))
            assert armed[-1]==(2,buf,64)
            assert r.call("UART_IsCommandAvailable",1)==int(off+len(chunk)==len(frame))
        # Legacy Studio padding is outside the frame and must not stall the next read.
        if length==40:
            cpu.mem_write(buf,b"\x00")
            r.call("usbd_cdc_acm_bulk_out",2,1)
            assert not r.call("UART_IsCommandAvailable",1)
    print("USB OUT: 64-byte rearm, boundary, trailing pad and 64+64+24 wrapped parser passed")


def usb(build):
    r,cpu,word,stub,_=setup(build,("aprsrx",))
    # Capture the real USB driver's retained pointer, not a copy. Delay IN
    # completion until a second request is already waiting in the ring.
    pending=[]
    def write(ep,ptr,n,_):
        pending.append((ptr,n))
        cpu.reg_write(REGS[0],0)
    r.hook("usbd_ep_start_write",write)
    def cancel():
        r.set_byte("ep_tx_busy_flag",0)
    stub("cdc_acm_cancel_send",cancel)
    cpu.mem_write(r.sym["VCP_Timestamp"],struct.pack("<I",123))
    def request(offset):
        data=struct.pack("<HHBBIHI",0x760,12,0,0,offset,128,123)
        import binascii
        data+=struct.pack("<H",binascii.crc_hqx(data,0))
        key=bytes.fromhex("16 6c 14 e6 2e 91 0d 40 21 35 d5 40 13 03 e9 80")
        return b"\xab\xcd\x10\0"+bytes(b^key[i%16] for i,b in enumerate(data))+b"\xdc\xba"
    data=request(0)+request(4096)+request(128)
    cpu.mem_write(r.sym["VCP_RxBuf"],data)
    cpu.mem_write(r.sym["VCP_RxBufPointer"],struct.pack("<I",len(data)))
    def send():
        assert r.call("UART_IsCommandAvailable",1)==1
        r.call("UART_HandleCommand",1)
        assert r.byte("ep_tx_busy_flag")
        ptr,n=pending[-1]
        assert n==148
        return bytes(cpu.mem_read(ptr,n))
    first=send()
    assert r.call("UART_IsCommandAvailable",1)==0
    assert r.byte("VCP_ReadIndex")==24 and bytes(cpu.mem_read(*pending[-1]))==first
    r.call("usbd_cdc_acm_bulk_in",0x81,148)
    assert not r.byte("ep_tx_busy_flag") and send()!=first
    cpu.mem_write(r.sym["gGlobalSysTickCounter"],struct.pack("<I",100))
    send()
    assert len(pending)==3
    r.call("usbd_cdc_acm_bulk_in",0x81,64)
    assert pending[-1]==(0,0) and r.byte("ep_tx_busy_flag")
    r.call("usbd_cdc_acm_bulk_in",0x81,0)
    assert not r.byte("ep_tx_busy_flag")
    print("USB queued slot reads, retained 148-byte response, stale IN timeout and ZLP passed")


def idle(build):
    r,cpu,word,stub,_=setup(build,("aprsrx",))
    pc=r.sym["olafi_idle"]&~1
    wfi=pc+bytes(cpu.mem_read(pc,180)).index(b"\x30\xbf")
    sleeps=[]
    def wake(cpu,addr,*_):
        assert cpu.reg_read(UC_ARM_REG_PRIMASK)
        sleeps.append(1)
        cpu.reg_write(UC_ARM_REG_PC,(addr+2)|1)
    cpu.hook_add(UC_HOOK_CODE,wake,begin=wfi,end=wfi)
    for state in (0,5,1,3,4):
        r.set_byte("gCurrentFunction",state)
        r.call("olafi_idle")
        assert not cpu.reg_read(UC_ARM_REG_PRIMASK)
    assert len(sleeps)==2
    r.set_byte("gCurrentFunction",0)
    for sym in ("gNextTimeslice","gScanStateDir","gCssBackgroundScan","ep_tx_busy_flag",
                "VCP_RxBufPointer","gSerialConfigCountDown_500ms"):
        r.set_byte(sym,1)
        r.call("olafi_idle")
        r.set_byte(sym,0)
        assert len(sleeps)==2,sym
    cpu.reg_write(UC_ARM_REG_PRIMASK,1)
    r.call("olafi_idle")
    assert cpu.reg_read(UC_ARM_REG_PRIMASK) and len(sleeps)==2
    print("Shallow sleep: standby and battery saver only, pending USB, scheduler, scan and IRQ guards passed")


def beacon(build, stalled):
    r,cpu,word,stub,dest=setup(build,("aprstx",))
    raw=(build/"apps/aprstx.app").read_bytes()
    clock=idle_clock(cpu,raw)
    stub("app_ticks_ms",lambda:clock[0])
    start=clock[0]
    r.nor[0xa180:0xa1a4]=b"\x03\x01TEST01\x003114.00N\x0012130.00E\0"+bytes(8)
    stub("app_boot_callsign",lambda:cpu.mem_write(cpu.reg_read(REGS[0]),b"TEST01\0"))
    base=0x1a2000
    r.nor[base+64:base+69]=bytes([0xaa,1,0,0,6]) # 5 seconds
    events=[]
    for name in ("RADIO_SetTxParameters","app_tx_tone","app_tx_mute","app_tx_end"):
        stub(name,lambda name=name:events.append((name,clock[0]-start)))
    stub("app_tx_state")
    stub("key",lambda:13 if clock[0]-start>=11000 else 19)
    samples=[]
    a=r.sym["app_battery_sample"]&~1
    cpu.hook_add(UC_HOOK_CODE,lambda *_:samples.append(clock[0]),begin=a,end=a)
    syst=0xe000e018
    cpu.mem_write(syst-4,struct.pack("<I",479999))
    if not stalled:
        def tick(cpu,*_):
            cpu.mem_write(syst,struct.pack("<I",(word(syst)-4000)%480000))
        cpu.hook_add(UC_HOOK_MEM_READ,tick,begin=syst,end=syst)
    from unicorn.arm_const import UC_ARM_REG_SP, UC_ARM_REG_LR
    from k10_panel_elf import RETURN
    cpu.reg_write(REGS[0],0)
    cpu.reg_write(UC_ARM_REG_SP,0x20004000-768)
    cpu.reg_write(UC_ARM_REG_LR,RETURN|1)
    cpu.emu_start(r.sym["APP_LaunchOverlay"]|1,RETURN,count=16000000)
    assert cpu.reg_read(UC_ARM_REG_PC)==RETURN
    due=[5000] if stalled else [5000,10000]
    assert events==[(name,t) for t in due for name in (
        "RADIO_SetTxParameters","app_tx_tone","app_tx_mute","app_tx_end")],events
    assert 11<=len(samples)<=13,len(samples)
    print("APRS TX simulated 11 seconds: stalled bit clock",stalled,"PA releases",len(due),"samples",len(samples))


if __name__=="__main__":
    build=Path(sys.argv[1])
    usb_out(build)
    usb(build)
    idle(build)
    beacon(build,False)
    beacon(build,True)

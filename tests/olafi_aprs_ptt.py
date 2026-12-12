"""Replay a real timed AX.25 transmission and the next two FM push-to-talk operations."""
import itertools
import struct
import sys
from pathlib import Path

from k10_panel_elf import Radio, REGS


def check(elf):
    r = Radio(elf)
    r.nor.extend(b"\xff" * (0x200000 - len(r.nor)))
    r.cpu.mem_map(0x40000000, 0x30000)
    r.cpu.mem_map(0x50000000, 0x3000)
    r.cpu.mem_map(0x48000000, 0x3000)
    raw = next(name for name in r.sym if name.split(".")[0] == "ReadBufferRaw")
    r.hook(raw, r.read)
    r.cpu.mem_write(0x40013008, b"\x03")  # LCD SPI TX empty / RX ready
    for name in ("SYSTICK_DelayUs", "SYSTEM_DelayMs", "BATTERY_Sample", "GUI_DisplayScreen"):
        r.hook(name, lambda *_: None)
    def returning(value):
        r.cpu.reg_write(REGS[0], value)

    writes, regs = [], {}
    def write(reg, value, *_):
        regs[reg] = value
        writes.append((reg, value))
    r.hook("BK4819_WriteRegister", write)
    r.hook("BK4819_ReadRegister", lambda reg, *_: returning(regs.get(reg, 0)))
    r.hook("KEYBOARD_GetKey", lambda *_: returning(19))
    cycles = itertools.count(0, 100000)
    r.hook("SCHEDULER_Cycles", lambda *_: returning(next(cycles)))
    def put(name, value, fmt="<I"):
        r.cpu.mem_write(r.sym[name], struct.pack(fmt, value))

    beacon = 14439000
    data = bytearray(36)
    data[:28] = b"\x03\x01TEST01\x003823.12N\x0010454.56W\0"
    struct.pack_into("<BBHI", data, 28, 1, 0, 15, beacon)
    r.nor[0xa180:0xa1a4] = data
    due = next(name for name in r.sym if name.split(".")[0] == "beacon_due")
    put("gBatteryDisplayLevel", 4, "<B")
    r.call("RADIO_SelectVfos")
    vfo = struct.unpack("<I", r.cpu.mem_read(r.sym["gTxVfo"], 4))[0]
    put("gGlobalSysTickCounter", 100)
    r.call(due, 0)
    for seq, voice in enumerate((beacon, 43880000), 1):
        r.call("RADIO_InitInfo", vfo, 1000, voice)
        r.call("RADIO_SetupRegisters", 1)
        assert regs[0x59] & 0x1000 and regs[0x70] & 0x80
        writes.clear()
        put("gGlobalSysTickCounter", 100 + seq * 1500)
        r.call(due, 0)
        assert sum(reg == 0x71 for reg, _ in writes) > 50, "AFSK beacon did not run"
        assert (regs[0x39] << 16 | regs[0x38]) == voice
        assert regs[0x59] & 0x1000, "FM packet receiver did not re-arm"

        r.call("GENERIC_Key_PTT", 1)
        assert r.byte("gFlagPrepareTX")
        r.call("RADIO_PrepareTX")  # dispatcher consumes the queued press
        put("gFlagPrepareTX", 0, "<B")
        assert r.byte("gCurrentFunction") == 1
        assert (regs[0x39] << 16 | regs[0x38]) == voice
        assert regs[0x30] & 4 and not regs[0x50] & 0x8000, "microphone ADC or TX mute"
        assert not (regs[0x58] or regs[0x59] & 0x1800 or regs[0x70] & 0x8080), (
            f"voice PTT retained modem/tone at {voice/1e5:g} MHz: "
            f"58={regs[0x58]:04x} 59={regs[0x59]:04x} 70={regs[0x70]:04x}")
        r.call("GENERIC_Key_PTT", 0)
        assert regs[0x59] & 0x1000 and regs[0x70] & 0x80, "PTT release did not restore RX"
    print("Real timed AFSK -> FM standby -> voice PTT -> packet RX passed on VHF and UHF")


if __name__ == "__main__":
    check(Path(sys.argv[1]))

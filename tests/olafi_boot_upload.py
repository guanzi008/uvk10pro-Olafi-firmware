"""Replay Studio's write journal, cold-load settings and capture the LCD SPI bus."""
import json
import struct
import sys
from pathlib import Path

from unicorn import UC_HOOK_MEM_WRITE
from k10_panel_elf import Radio, layout
from olafi_lcd import pixel


class BootRadio(Radio):
    def hook(self, name, handler):
        # Exercise the linked EEPROM translation, sector cache and bank mapping.
        if name not in ("PY25Q16_ReadBuffer", "PY25Q16_WriteBuffer"):
            super().hook(name, handler)

    def __init__(self, elf):
        super().__init__(elf)
        self.nor = bytearray(b"\xff" * 0x200000)
        self.cpu.mem_map(0x40000000, 0x30000)
        self.cpu.mem_map(0x50000000, 0x3000)
        self.cpu.mem_write(0x40013008, b"\x03")
        self.hook("ReadBufferRaw", self.read)
        self.hook("WaitWIP", lambda *_: None)
        self.hook("SectorErase", self.erase)
        self.hook("SectorProgram", self.program)

    def erase(self, addr, *_):
        assert 0xc0000 <= addr < 0xd0000 or addr == 0xd1000, hex(addr)
        self.nor[addr:addr+4096] = b"\xff" * 4096

    def program(self, addr, ptr, size, _):
        assert 0xc0000 <= addr < 0xd0000 or addr // 4096 == 0xd1, hex(addr)
        for i, value in enumerate(self.cpu.mem_read(ptr, size)):
            self.nor[addr+i] &= value


def check(build, journal):
    elf = build / "f4hwn.k10.elf"
    r = BootRadio(elf)
    ts = 0x12345678
    r.command(0x0514, struct.pack("<I", ts))
    for address, payload in json.loads(journal.read_text()):
        record = struct.pack("<HBBI", address, len(payload), 0, ts)
        assert r.command(0x051d, record + bytes(payload))[:2] == b"\x1e\x05"
        assert r.command(0x051b, record)[8:] == bytes(payload)
    mode, gpio, bsrr, brr = layout(build, ["offsetof(__typeof__(gEeprom),POWER_ON_DISPLAY_MODE)",
                                          "GPIOF_BASE", "offsetof(GPIO_TypeDef, BSRR)",
                                          "offsetof(GPIO_TypeDef, BRR)"])
    assert r.cpu.mem_read(r.sym["gEeprom"] + mode, 1)[0] == 5
    assert r.nor[0xca0af] == 5
    r2 = BootRadio(elf)
    r2.nor = r.nor
    r2.call("SETTINGS_InitEEPROM", 0)
    assert r2.cpu.mem_read(r2.sym["gEeprom"] + mode, 1)[0] == 5
    frame = bytearray(128*8)
    data = False
    page, col = 0, 0
    def bus(_cpu, _access, addr, _size, value, _):
        nonlocal data, page, col
        if addr == gpio + bsrr:
            if value & 4: data = True
            if value & (4 << 16): data = False
        elif addr == gpio + brr:
            if value & 4: data = False
        elif addr == 0x4001300c:
            if data:
                if 4 <= col < 132: frame[page*128 + col-4] = value
                col += 1
            elif 0xb0 <= value <= 0xb7: page = value & 7
            elif 0x10 <= value <= 0x1f: col = (col & 15) | ((value & 15) << 4)
            elif value < 16: col = (col & 0xf0) | value
    for begin, end in [(gpio+bsrr, gpio+brr+3), (0x4001300c, 0x4001300f)]:
        r2.cpu.hook_add(UC_HOOK_MEM_WRITE, bus, begin=begin, end=end)
    r2.call("UI_DisplayWelcome")
    assert frame == r.nor[0xd1008:0xd1408]
    for y in range(64):
        for x in range(128):
            border = 40 <= x < 88 and 15 <= y < 48 and not (42 <= x < 86 and 17 <= y < 46)
            corners = (x < 3 or x > 122) and (y < 2 or y > 60)
            assert pixel(frame,x,y) == (border or corners), (x,y)
    print("Studio journal -> physical NOR -> cold settings -> LCD SPI passed all 8,192 pixels")


if __name__ == "__main__":
    check(Path(sys.argv[1]), Path(sys.argv[2]))

"""Package the Dondji glyph rows as a K10 data resource in overlay slot 45."""
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
FIRST_GLYPHS = 210

def pinyin_runs():
    """Pack consecutive GB2312 level-1 characters with the same keypad code."""
    keys = str.maketrans("abcdefghijklmnopqrstuvwxyz", "22233344455566677778889999")
    runs = bytearray()
    count = 0
    for line in (ROOT / "App/ui/fonts/k10-zh/pinyin-runs.txt").read_text().splitlines():
        if not line or line.startswith("#"):
            continue
        spelling, length = line.split()
        assert re.fullmatch("[a-z]{1,6}", spelling), spelling
        code = 1
        for digit in spelling.translate(keys):
            code = (code << 3) | (int(digit) - 2)
        length = int(length)
        count += length
        while length:
            run = min(length, 32)
            runs.extend(((code << 5) | (run - 1)).to_bytes(3, "little"))
            length -= run
    assert count == 3755, count
    return bytes(runs)

def parts():
    keys_text, table = (ROOT / "App/ui/k10_zh_font.inc").read_text().split("zh_rows[][18] = {")
    keys = [int(v, 16) for v in re.findall(r"0x([0-9a-f]{4})\b", keys_text)]
    rows = bytes(int(v, 16) for v in re.findall(r"0x([0-9a-f]{2})\b", table))
    assert len(rows) % 18 == 0 and FIRST_GLYPHS * 18 < len(rows)
    assert len(keys) == len(rows) // 18 and keys == sorted(set(keys))
    glyph_code = b"\x70\x47" + rows[18*FIRST_GLYPHS:]
    # Keep the full index in the font slot and one search key per block in ROM.
    index = struct.pack(f"<{len(keys)}H", *keys)
    return glyph_code + index, rows[:18*FIRST_GLYPHS], keys

def pack(path):
    code, assets, keys = parts()
    with tempfile.TemporaryDirectory() as d:
        stub, data = Path(d)/"font.bin", Path(d)/"assets"
        stub.write_bytes(code + pinyin_runs())
        data.write_bytes(assets)
        subprocess.run([sys.executable, ROOT/"App/apps/pack_app.py", stub, path,
                        "--assets", data, "--name", "K10Font", "--ver", "1.2",
                        "--api-min", "2", "--vma", "0x20000280"], check=True)

if __name__ == "__main__":
    if sys.argv[1] == "--header":
        code, assets, keys = parts()
        pinyin = pinyin_runs()
        Path(sys.argv[2]).write_text(f"#define ZH_FONT_FIRST {FIRST_GLYPHS}u\n"
             f"#define ZH_FONT_INDEX {len(code)-2*len(keys)}u\n"
             f"#define ZH_FONT_COUNT {len(keys)}u\n"
             "static const uint16_t zh_blocks[] = {" + ",".join(map(str,keys[::16])) + "};\n"
             f"#define ZH_FONT_LEGACY_CODE_CRC 0x{zlib.crc32(code):08x}u\n"
             f"#define ZH_FONT_CODE_CRC 0x{zlib.crc32(code + pinyin):08x}u\n"
             f"#define ZH_PINYIN_OFFSET {len(code)}u\n"
             f"#define ZH_PINYIN_SIZE {len(pinyin)}u\n"
             f"#define ZH_FONT_ASSET_CRC 0x{zlib.crc32(assets)&65535:04x}u\n")
    else:
        pack(Path(sys.argv[1]))

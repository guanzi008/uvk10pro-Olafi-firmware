#!/usr/bin/env python3
"""Build the on-radio losehu GB2312 glyph and Pinyin resource pack."""
import argparse
import ast
import re
import struct
import zlib
from pathlib import Path

FONT = Path(__file__).resolve().parents[1] / "App/ui/fonts/losehu"
HEADER = struct.Struct("<4sIII")
GROUP = struct.Struct("<IHH")
KEYPAD = str.maketrans("abcdefghijklmnopqrstuvwxyz", "22233344455566677778889999")


def keypad_code(spelling: str) -> int:
    result = 1
    for digit in spelling.translate(KEYPAD):
        result = (result << 3) | (int(digit) - 2)
    return result


def lcd_glyphs(raw: bytes) -> bytes:
    """Transpose losehu's CAL output into its firmware's two-page packing."""
    assert len(raw) == (6763 * 11 * 12 + 7) // 8
    rendered = bytearray(len(raw))
    for start in range(0, 6763 * 132, 132):
        for y in range(12):
            for x in range(11):
                source = start + y * 11 + x
                if raw[source // 8] & (1 << (source % 8)):
                    target = start + (x * 8 + y if y < 8 else 88 + x * 4 + y - 8)
                    rendered[target // 8] |= 1 << (target % 8)
    return bytes(rendered)


def label_pack():
    labels = {}
    ui = FONT.parents[1]
    for file in (ui / "helper.c", ui / "menu.c", ui / "menu_list.def"):
        for en, zh in re.findall(r'LCD_LABEL\(\w+,\s*("[^"]*"),\s*("[^"]*")\)', file.read_text()):
            labels.setdefault(ast.literal_eval(en), ast.literal_eval(zh))
    definitions = (ui/"menu_list.def").read_text()
    for menu, en, zh in re.findall(r'OLAFI_MENU\((\w+), "([^"]+)", "([^"]+)"\)', (ui/"olafi_menu.inc").read_text()):
        row = next((line for line in definitions.splitlines() if re.search(r',\s*'+menu+r'\s*\)', line)), "")
        match = re.search(r'"([^"]+)"',row)
        if match:
            labels[match[1]] = zh
    entries = {}
    for en, zh in labels.items():
        key = 5381
        for b in en.encode("ascii"):
            key = (33*key+b) & 65535
        if key in entries:
            raise ValueError(f"Translation hash collision: {en}")
        entries[key] = zh.encode("gb2312") + b"\0"
    index, strings = bytearray(), bytearray()
    for key, value in sorted(entries.items()):
        index += struct.pack("<HH", key, 4*len(entries) + len(strings))
        strings += value
    return index + strings + bytes(64), len(entries)


def pack(labels: bytes) -> tuple[bytes, int, int]:
    glyphs = lcd_glyphs((FONT / "gb2312.dat").read_bytes())
    # Keep separate readings for identical keypad sequences, as in the
    # upstream PINYIN_CODE -> spelling -> six-character selection workflow.
    letters = "abcdefghijklmnopqrstuvwxyz"
    groups = sorted((keypad_code(spelling), spelling, chars) for spelling, chars in
                    (line.split() for line in (FONT / "pinyin.txt").read_text().splitlines()))
    index, candidates = bytearray(), bytearray()
    for code, spelling, chars in groups:
        variants = 0
        for char in spelling:
            digit = char.translate(KEYPAD)
            variants = (variants << 2) | (letters.index(char) - letters.translate(KEYPAD).index(digit))
        index += GROUP.pack(code, len(candidates) // 2, variants)
        candidates += chars.encode("gb2312")
    index += GROUP.pack(0xffffffff, len(candidates) // 2, 0)
    program = (FONT.parents[2] / "apps/olafi_sat/sgp4.ops").read_bytes()
    data = glyphs + index + candidates + program + labels
    assert len(data) + HEADER.size <= 33 * 4096
    return HEADER.pack(b"OLF1", zlib.crc32(data), len(data), 0x31594452) + data, len(groups), len(candidates) // 2


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--header", required=True, type=Path)
    args = parser.parse_args()
    labels, label_count = label_pack()
    data, groups, candidates = pack(labels)
    args.output.write_bytes(data)
    args.header.write_text(
        f"#define OLAFI_GLYPH_BYTES {(FONT / 'gb2312.dat').stat().st_size}u\n"
        f"#define OLAFI_LABEL_COUNT {label_count}u\n"
        f"#define OLAFI_LABEL_OFFSET {len(data)-HEADER.size-len(labels)}u\n"
        f"#define OLAFI_ORBIT_OFFSET {(FONT / 'gb2312.dat').stat().st_size + (groups + 1) * GROUP.size + 2 * candidates}u\n"
        f"#define OLAFI_GROUPS {groups}u\n"
        f"#define OLAFI_CANDIDATES {candidates}u\n"
        f"#define OLAFI_PAYLOAD_BYTES {len(data) - HEADER.size}u\n"
        f"#define OLAFI_PAYLOAD_CRC 0x{HEADER.unpack_from(data)[1]:08x}u\n"
    )


if __name__ == "__main__":
    main()

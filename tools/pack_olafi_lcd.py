#!/usr/bin/env python3
"""Build the on-radio losehu GB2312 glyph and Pinyin resource pack."""
import argparse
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


def pack() -> tuple[bytes, int, int]:
    glyphs = lcd_glyphs((FONT / "gb2312.dat").read_bytes())
    groups: dict[int, dict[str, None]] = {}
    for line in (FONT / "pinyin.txt").read_text().splitlines():
        spelling, characters = line.split()
        group = groups.setdefault(keypad_code(spelling), {})
        group.update(dict.fromkeys(characters))
    index = bytearray()
    candidates = bytearray()
    for code, group in sorted(groups.items()):
        index += GROUP.pack(code, len(candidates) // 2, len(group))
        candidates += "".join(group).encode("gb2312")
    data = glyphs + index + candidates
    return HEADER.pack(b"OLF1", zlib.crc32(data), len(data), 0x31594452) + data, len(groups), len(candidates) // 2


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--header", required=True, type=Path)
    args = parser.parse_args()
    data, groups, candidates = pack()
    args.output.write_bytes(data)
    args.header.write_text(
        f"#define OLAFI_GLYPH_BYTES {(FONT / 'gb2312.dat').stat().st_size}u\n"
        f"#define OLAFI_GROUPS {groups}u\n"
        f"#define OLAFI_CANDIDATES {candidates}u\n"
        f"#define OLAFI_PAYLOAD_BYTES {len(data) - HEADER.size}u\n"
        f"#define OLAFI_PAYLOAD_CRC 0x{HEADER.unpack_from(data)[1]:08x}u\n"
    )


if __name__ == "__main__":
    main()

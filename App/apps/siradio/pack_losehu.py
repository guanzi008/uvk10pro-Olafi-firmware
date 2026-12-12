"""Pack the band table from losehu app/si.c and the RDS names from helper/rds.c."""
from pathlib import Path
import struct

out = bytearray()
for line in Path("losehu_stations.tsv").read_text().splitlines():
    name, low, high = line.split("\t")
    label = f"{name} {low}-{high}k"
    out += struct.pack("<HH28s", int(low), int(high), label.encode("ascii"))
offset = len(out)
for genre in Path("losehu_pty.txt").read_text().splitlines():
    out += struct.pack("24s", genre.encode("ascii"))
steps = len(out)
for row in ((10000,50000,100000,500000,1000000,5000000,10000000,0),
            (1000,5000,9000,10000,50000,100000,500000,1000000),
            (10,50,100,500,1000,5000,10000,50000)):
    out += struct.pack("<8I", *row)
Path("station_assets.bin").write_bytes(out)
Path("station_assets.h").write_text(f"#define GENRE_OFFSET {offset}u\n#define STEP_OFFSET {steps}u\n")

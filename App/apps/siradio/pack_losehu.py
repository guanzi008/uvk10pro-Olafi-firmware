"""Pack the band table from losehu app/si.c and the AM/SSB step tables."""
from pathlib import Path
import struct

# Several narrow broadcast windows overlap the wider bands. Split at each
# boundary before sorting, keeping source order as the tie-breaker.
bands = []
edges = set()
for line in Path("losehu_stations.tsv").read_text().splitlines():
    name, low, high = line.split("\t")
    label = f"{name} {low}-{high}k".encode("ascii")
    bands.append((int(low), int(high), label))
    edges.update((int(low), int(high) + 1))
edges = sorted(edges)
ranges = []
for first, end in zip(edges, edges[1:]):
    label = next(name for lo, hi, name in bands if lo <= first <= hi)
    if ranges and ranges[-1][2] == label:
        first = ranges.pop()[0]
    ranges.append((first, end - 1, label))

out = bytearray()
for low, high, label in ranges:
    out += struct.pack("<HH28s", low, high, label)
steps = len(out)
for row in (
    (1000, 5000, 9000, 10000, 50000, 100000, 500000, 1000000),
    (10, 50, 100, 500, 1000, 5000, 10000, 50000),
):
    out += struct.pack("<8I", *row)
Path("station_assets.bin").write_bytes(out)
Path("station_assets.h").write_text(f"#define STEP_OFFSET {steps}u\n")

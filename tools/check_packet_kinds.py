"""Check the Mik01 packet submissions from the measured C adapters.

Python 3, standard library. Supply both saved runs and the instrumented
build. The byte at +7 is sampled before the selected consumer runs. This
does not measure calls made entirely inside the executable or pixels drawn.
"""

import argparse
from collections import Counter
from pathlib import Path
import re

from check_mik01 import fields, one, require
from check_phase2_calls import ROOT, check_pair, read, targets


SOFTWARE = 0x4F9FC4
DIRECT3D = 0x4F15B4
COMMON = {0x20, 0x28, 0x24, 0x2C, 0x74, 0x7C, 0x40, 0xC0}
KINDS = {
    SOFTWARE: COMMON | {0xA0, 0xB0, 0x90, 0x50},
    DIRECT3D: COMMON | {0x80},
}


def submissions(lines, direct3d):
    """Return counts by masked kind, route and presence of bit 0x02."""
    counts = targets(lines)
    active, other = (DIRECT3D, SOFTWARE) if direct3d else (SOFTWARE, DIRECT3D)
    require(active in counts and other not in counts, "Unexpected consumer path")
    phases = [0, 0, 0]
    routes = [0, 0]
    result = Counter()
    seen = set()
    for line in lines:
        if not line.startswith("PKTYPE"):
            continue
        match = re.fullmatch(r"PKTYPE ([012]) ([01]) ([0-9A-F]{2}) ([1-9][0-9]*)", line)
        require(match, f"Malformed packet count {line}")
        phase, route = int(match[1]), int(match[2])
        raw, n = int(match[3], 16), int(match[4])
        kind = raw & 0xFD
        require(kind in KINDS[active], f"Unknown packet byte {raw:02X} for {active:06X}")
        key = (phase, route, raw)
        require(key not in seen, f"Duplicate packet count {key}")
        seen.add(key)
        phases[phase] += n
        routes[route] += n
        result[kind, route, bool(raw & 2)] += n
    require(tuple(phases) == counts[active], "Packet totals disagree with target phases")
    total = sum(phases)
    sw, d3 = (0, total) if direct3d else (total, 0)
    require(one(lines, "PKTOTAL") == f"PKTOTAL sw={sw} d3={d3} bad=0",
            "Packet totals disagree or a submission has no unique caller")
    require(min(routes) > 0 and one(lines, "ENTRY packet_draw ") == f"ENTRY packet_draw {routes[0]}",
            "Missing route or packet_draw entry mismatch")
    return result


def check_vertices(lines, data):
    """Cross-check copy counts with the independent +7 samples."""
    record = fields(one(lines, "D3CMP "))
    inline = generated = 0
    for (kind, _, _), n in data.items():
        if kind == 0x80:
            inline += n
        elif kind in (0x40, 0xC0):
            generated += n * 2
        elif kind in (0x20, 0x24):
            generated += n * 3
        else:
            generated += n * 4
    require(inline == int(record["tl"]) and generated == int(record["vertices"]),
            "Device vertex counts disagree with packet kinds")


def report(software, direct3d, build, root=ROOT):
    check_pair(software, direct3d, build, root=root)
    output = ["run kind single grouped with_bit_02 total"]
    for run, device in ((software, False), (direct3d, True)):
        lines = read(run / "trace.txt").splitlines()
        data = submissions(lines, device)
        if device and any(s.startswith("D3CMP ") for s in lines):
            check_vertices(lines, data)
        for kind in sorted({key[0] for key in data}):
            single, grouped = (data[kind, route, False] + data[kind, route, True]
                               for route in (0, 1))
            flagged = data[kind, 0, True] + data[kind, 1, True]
            output.append(f"{run.name} {kind:02X} {single} {grouped} {flagged} {single + grouped}")
    return output


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for name in ("software", "direct3d", "build"):
        cli.add_argument(name, type=Path)
    cli.add_argument("--root", type=Path, default=ROOT, help="source and symbol tree for names")
    try:
        for row in report(**vars(cli.parse_args())):
            print(row)
    except (OSError, ValueError, KeyError, IndexError, TypeError) as exc:
        cli.error(str(exc))

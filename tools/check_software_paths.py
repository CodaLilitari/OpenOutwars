"""Reconcile the seven batch 164 software observers with a saved Mik01 walk.

Python 3, standard library. This checks calls from the original 0x4F9FC4
dispatcher. Observer installations are separate from replacement coverage.
"""

import argparse
from collections import Counter
from pathlib import Path
import re

from check_mik01 import fields, one, require, verify
from check_packet_kinds import submissions
from check_phase2_calls import check_submit, read, targets
from phase2_inventory import hook_records


# Consumer entry and return addresses of each direct call within 0x4F9FC4.
PATHS = (
    (0x4FBDE4, {0xB0: 0x4FA585, 0x20: 0x4FAA08, 0x28: 0x4FAB84}),
    (0x4FBF38, {0x90: 0x4FA8C6, 0x24: 0x4FAEDA, 0x2C: 0x4FB25E,
                0x74: 0x4FB4C6, 0x7C: 0x4FB778}),
    (0x4FC22C, {0xA0: 0x4FA477}),
    (0x4FC9EC, {0xA0: 0x4FA468}),
    (0x4FCF3C, {0xA0: 0x4FA44A}),
    (0x4FDF0C, {0x40: 0x4FB85C, 0x50: 0x4FB85C}),
    (0x4FE084, {0xC0: 0x4FB820}),
)


def check_paths(lines):
    data = submissions(lines, False)
    require(one(lines, "SWPATH") == "SWPATH outside=0 nested=0 twice=0 loss=0",
            "Unaccounted software call")
    submitted = Counter()
    for (kind, route, flag), count in data.items():
        submitted[kind | (2 if flag else 0)] += count
    calls, sites, skipped = {}, {}, {}
    for row in lines:
        if row.startswith("SWSKIP"):
            m = re.fullmatch(r"SWSKIP ([0-9A-F]{2}) ([1-9][0-9]*)", row)
            require(m, f"Invalid skip record {row}")
            raw = int(m[1], 16)
            require(raw not in skipped and (raw & 0xFD) not in (0x40, 0x50, 0xC0),
                    "Unexpected or duplicate skip")
            skipped[raw] = int(m[2])
        elif row.startswith(("SWKIND", "SWFROM")):
            m = re.fullmatch(r"SW(KIND|FROM) ([0-6]) ([0-9A-F]+) ([1-9][0-9]*)", row)
            require(m, f"Invalid path record {row}")
            is_kind = m[1] == "KIND"
            table = calls if is_kind else sites
            key = int(m[2]), int(m[3], 16)
            require(len(m[3]) == (2 if is_kind else 6) and key not in table,
                    "Invalid or repeated path")
            table[key] = int(m[4])
    expected = Counter()
    accounted = Counter(skipped)
    for (index, raw), n in calls.items():
        _, addresses = PATHS[index]
        kind = raw & 0xFD
        require(kind in addresses, "Unexpected packet for software routine")
        expected[index, addresses[kind]] += n
        accounted[raw] += n
    require(sites and expected == sites and accounted == submitted,
            "Packet, caller or submission totals disagree")
    rows = ["raw submitted skipped destinations"]
    for raw in sorted(submitted):
        used = [(f"{PATHS[i][0]:06X}", n) for (i, k), n in sorted(calls.items()) if k == raw]
        detail = " ".join(f"{address}={n}" for address, n in used) or "-"
        rows.append(f"{raw:02X} {submitted[raw]} {skipped.get(raw, 0)} {detail}")
    return rows


def report(run, build):
    verify(run, build)
    hooks = hook_records(read(build / "src/hook/dinput_proxy.c"))
    require(all(addr in hooks and hooks[addr][1] == f"inspect_sw_{addr:06x}"
                for addr, _ in PATHS), "Missing original software observer")
    lines = read(run / "trace.txt").splitlines()
    require(fields(one(lines, "QA "))["renderer"] == "0", "Expected software renderer")
    check_submit(lines, targets(lines), False, False)
    return check_paths(lines)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("run", type=Path)
    cli.add_argument("build", type=Path)
    try:
        for line in report(**vars(cli.parse_args())):
            print(line)
    except (OSError, ValueError, KeyError, IndexError, TypeError) as exc:
        cli.error(str(exc))

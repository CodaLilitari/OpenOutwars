"""Check the target inventory against the exact two saved Mik01 walks.

Python 3, standard library. Supply a production QA build with the same
hook table as the source snapshot. This reads only local evidence.
"""

import argparse
import csv
from itertools import zip_longest
from pathlib import Path

from check_mik01 import require
from check_phase2_calls import CD, bucket, check_pair, read, targets
from phase2_inventory import (
    PROXY, ROOT, SYMBOLS, hook_sites, imports, inventory, supplemental_inventory,
)


HEADER = (
    "address", "symbol", "classification", "observed",
    "software_before", "software_mission", "software_after",
    "d3d_before", "d3d_mission", "d3d_after", "literal_sites", "supplemental_sites",
)


def target_rows(first, second, symbols, hooks, thunks, literal, extra):
    installed = hooks.keys() - {CD}
    known = literal.keys() | extra.keys()
    observed = first.keys() | second.keys()
    require(not (observed - known), "Measured calls missing from source inventory")
    for addr in sorted(known):
        kind = bucket(addr, installed, symbols, thunks)
        if addr == CD:
            kind = "retained GOG CD stub"
        name = symbols.get(addr, thunks.get(addr, ("",)))[0]
        counts = first.get(addr, (0, 0, 0)) + second.get(addr, (0, 0, 0))
        yield (f"{addr:08X}", name, kind, str(int(addr in observed)),
               *map(str, counts), " | ".join(literal.get(addr, ())),
               " | ".join(extra.get(addr, ())))


def verified_rows(software, direct3d, build, root):
    check_pair(software, direct3d, build, root=root)
    symbols, hooks, literal = inventory(root)
    require(hook_sites(read(build / PROXY)).keys() == hooks.keys(),
            "Expected the production hook set")
    thunks = imports(read(root / SYMBOLS))
    extra = supplemental_inventory(root)
    first, second = [targets(read(run / "trace.txt").splitlines())
                     for run in (software, direct3d)]
    return list(target_rows(first, second, symbols, hooks, thunks, literal, extra))


def check_table(stream, expected):
    reader = csv.reader(stream, strict=True)
    require(tuple(next(reader, [])) == HEADER, "Incorrect target CSV header")
    total = active = unresolved = 0
    for index, (actual, want) in enumerate(zip_longest(reader, expected), 2):
        require(actual is not None and want is not None, f"Target count differs at row {index}")
        require(len(actual) == len(HEADER), f"Wrong column count at row {index}")
        for col, got, ref in zip(HEADER, actual, want):
            require(got == ref, f"Row {index} ({want[0]}) {col}: expected {ref}, got {got}")
        total += 1
        if want[2] == "unresolved":
            unresolved += int(want[3])
            active += int(int(want[5]) + int(want[8]) > 0)
    return f"Checked {total} targets, {unresolved} unresolved observed, {active} during play"


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for name in ("software", "direct3d", "build", "table"):
        cli.add_argument(name, type=Path)
    cli.add_argument("--root", type=Path, default=ROOT, help="saved source and symbol tree")
    args = cli.parse_args()
    try:
        rows = verified_rows(args.software, args.direct3d, args.build, args.root)
        with args.table.open(encoding="utf-8-sig", newline="") as data:
            print(check_table(data, rows))
    except (OSError, ValueError, KeyError, IndexError, TypeError, csv.Error) as exc:
        cli.error(str(exc))

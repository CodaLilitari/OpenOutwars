#!/usr/bin/env python3
"""Read, check and write Outwars network mission lists (outwars.mml).

    python tools/mml_tool.py path/to/outwars.mml                   list the entries
    python tools/mml_tool.py --check path/to/outwars.mml [--game DIR]
    python tools/mml_tool.py --roundtrip path/to/outwars.mml       decode, rebuild, compare
    python tools/mml_tool.py --build out.mml name [name ...]       write a list

outwars.mml names the network missions that the game offers. Each entry is a
mission name without its extension, in a 64-byte field padded with zero bytes.
The retail file holds 11 entries and then 44 zero bytes; a community list from
2021 has 14 entries and the same 44-byte tail, so --build writes that tail too.

Community notes (RushWorx, 2020) say the game takes at most 15 entries and
crashes on an invalid one. --check therefore reports:

  * more than 15 entries;
  * names that are empty, too long for the field, or not plain ASCII;
  * the same name listed twice;
  * with --game DIR, names that have no netmisn/<name>.mis under DIR
    (letter case ignored, as on Windows).

Standard library only. --build is the only command that writes, and only to
the path it is given.
"""
from __future__ import annotations

import sys
from pathlib import Path

RECORD = 64
MAX_ENTRIES = 15
RETAIL_TAIL = bytes(44)


def parse(data: bytes) -> dict:
    """Split a list into its entries and the bytes after the last full record."""
    count = len(data) // RECORD
    entries = []
    for i in range(count):
        rec = data[i * RECORD:(i + 1) * RECORD]
        name, _, pad = rec.partition(b"\0")
        e = {"name": name.decode("latin-1")}
        if pad.strip(b"\0"):
            e["pad"] = rec.hex()          # keep the raw record if the padding isn't zero
        entries.append(e)
    return {"entries": entries, "tail": data[count * RECORD:].hex()}


def build(m: dict) -> bytes:
    out = bytearray()
    for e in m["entries"]:
        if "pad" in e:
            out += bytes.fromhex(e["pad"])
            continue
        name = e["name"].encode("latin-1")
        if len(name) >= RECORD:
            raise ValueError(f"name {e['name']!r} is too long for a {RECORD}-byte field")
        out += name + bytes(RECORD - len(name))
    out += bytes.fromhex(m.get("tail", RETAIL_TAIL.hex()))
    return bytes(out)


def check(m: dict, game: Path | None) -> list[str]:
    problems = []
    names = [e["name"] for e in m["entries"]]
    if len(names) > MAX_ENTRIES:
        problems.append(f"{len(names)} entries; the game takes at most {MAX_ENTRIES}")
    seen: dict[str, int] = {}
    for i, name in enumerate(names):
        if not name:
            problems.append(f"entry {i}: empty name")
        elif not name.isascii() or not name.isprintable():
            problems.append(f"entry {i}: {name!r} is not plain ASCII")
        key = name.lower()
        if key in seen:
            problems.append(f"entry {i}: {name!r} repeats entry {seen[key]}")
        else:
            seen[key] = i
    if bytes.fromhex(m["tail"]).strip(b"\0"):
        problems.append("the bytes after the last entry are not all zero")
    if game is not None:
        netmisn = next((p for p in game.iterdir() if p.is_dir() and p.name.lower() == "netmisn"), None)
        have = {p.stem.lower() for p in netmisn.iterdir() if p.suffix.lower() == ".mis"} if netmisn else set()
        for i, name in enumerate(names):
            if name and name.lower() not in have:
                problems.append(f"entry {i}: no netmisn/{name}.mis in {game}")
    return problems


def main(argv: list[str]) -> int:
    args = argv[1:]
    if args[:1] == ["--build"]:
        if len(args) < 3:
            print("usage: mml_tool.py --build out.mml name [name ...]", file=sys.stderr)
            return 2
        m = {"entries": [{"name": n} for n in args[2:]], "tail": RETAIL_TAIL.hex()}
        problems = check(m, None)
        if problems:
            print("\n".join(problems), file=sys.stderr)
            return 1
        data = build(m)
        Path(args[1]).write_bytes(data)
        print(f"wrote {args[1]} ({len(data)} bytes, {len(m['entries'])} entries)")
        return 0
    game = None
    if "--game" in args:
        i = args.index("--game")
        if i + 1 >= len(args):
            print("--game needs a directory", file=sys.stderr)
            return 2
        game = Path(args[i + 1])
        del args[i:i + 2]
    modes = {"--check", "--roundtrip"}
    mode = next((a for a in args if a in modes), None)
    paths = [a for a in args if a not in modes]
    if not paths:
        print(__doc__)
        return 2
    status = 0
    for p in paths:
        data = Path(p).read_bytes()
        m = parse(data)
        if mode == "--roundtrip":
            ok = build(m) == data
            print(f"{p}: {'OK' if ok else 'FAIL'}")
            status |= not ok
        elif mode == "--check":
            problems = check(m, game)
            print(f"{p}: {'OK' if not problems else str(len(problems)) + ' problem(s)'}")
            for line in problems:
                print(f"  {line}")
            status |= bool(problems)
        else:
            print(f"== {p}: {len(m['entries'])} entries, {len(bytes.fromhex(m['tail']))}-byte tail")
            for i, e in enumerate(m["entries"]):
                print(f"  {i:2} {e['name']}" + ("  (non-zero padding)" if "pad" in e else ""))
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv))

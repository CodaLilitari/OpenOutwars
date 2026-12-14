#!/usr/bin/env python3
"""List, extract, or pack Outwars .ff archives (units.ff, motion.ff, shelldb/*.ff).

    python tools/ff_tool.py list    path/to/units.ff
    python tools/ff_tool.py extract path/to/units.ff OUTDIR
    python tools/ff_tool.py pack    OUT.ff INPUT [INPUT ...]
    python tools/ff_tool.py --pack  OUT.ff INPUT [INPUT ...]

Each INPUT to ``pack`` may be a directory (all regular files directly inside it
are packed by filename) or a file path.

Format, as read by ff_open (0x4CD344) and ff_open_entry (0x4CD5E8) in the GOG exe:

    u32 count                      number of table entries, including a final sentinel
    count x { u32 offset;          absolute offset of the entry's data
              char name[40]; }     zero-padded; entries sorted case-insensitively by name
    data...

The last entry is a sentinel with an empty name whose offset equals the file size,
so each entry's size is the next entry's offset minus its own. Entry names are
sorted using Outwars's exact ``ow_ff_stricmp`` order (unsigned bytes, ASCII
``A-Z`` folded to ``a-z`` only, matching ``0x5000FB`` / ``src/hook/ff.c``).

Standard library only. ``list`` and ``extract`` never modify the source archive;
``pack`` writes only to OUT.ff.
"""
from __future__ import annotations

import struct
import sys
from collections.abc import Iterable, Sequence
from pathlib import Path

ENTRY = struct.Struct("<I40s")
MAX_NAME_LEN = 39  # 40-byte NUL-terminated char[40] field


def ff_sort_key(name: str | bytes) -> bytes:
    """Sort key matching ow_ff_stricmp (0x5000FB / src/hook/ff.c).

    Unsigned byte comparison with ASCII A-Z (0x41..0x5A) folded to a-z only;
    non-ASCII bytes (e.g. 0xC0) and punctuation ('[', '_') are left untouched.
    """
    raw = name.encode("latin-1") if isinstance(name, str) else name
    return bytes(b + 0x20 if 0x41 <= b <= 0x5A else b for b in raw)


def ow_ff_stricmp(a: str | bytes, b: str | bytes) -> int:
    """Exact replica of outwars.exe 0x5000FB / src/hook/ff.c:ow_ff_stricmp."""
    ka = ff_sort_key(a)
    kb = ff_sort_key(b)
    for ca, cb in zip(ka, kb):
        if ca != cb:
            return ca - cb
    if len(ka) == len(kb):
        return 0
    return ka[len(kb)] if len(ka) > len(kb) else -kb[len(ka)]


def read_table(data: bytes) -> list[tuple[str, int, int]]:
    if len(data) < 4:
        raise ValueError("too small to be an .ff archive")
    count = struct.unpack_from("<I", data, 0)[0]
    table_end = 4 + ENTRY.size * count
    if count < 1 or table_end > len(data):
        raise ValueError(f"implausible entry count {count}")
    raw = [ENTRY.unpack_from(data, 4 + ENTRY.size * i) for i in range(count)]
    entries = []
    for i, (offset, name) in enumerate(raw[:-1]):
        end = raw[i + 1][0]
        if not (table_end <= offset <= end <= len(data)):
            raise ValueError(f"entry {i} has bad bounds {offset}..{end}")
        entries.append((name.split(b"\0", 1)[0].decode("latin-1"), offset, end - offset))
    sentinel_offset, sentinel_name = raw[-1]
    if sentinel_name.strip(b"\0") or sentinel_offset != len(data):
        print("warning: last entry is not the expected sentinel", file=sys.stderr)
    return entries


def validate_flat_name(name: str) -> str:
    """Validate that an archive entry name is a safe flat filename."""
    if not name or name in (".", ".."):
        raise ValueError(f"unsafe archive entry name: {name!r}")
    if "/" in name or "\\" in name or "\0" in name:
        raise ValueError(
            f"entry name {name!r} must be a flat filename without path separators or NUL"
        )
    return name


def pack_entries(entries: Iterable[tuple[str, bytes]]) -> bytes:
    """Build an Outwars .ff archive from (name, payload) pairs.

    Entries are validated, checked for case-insensitive duplicates under
    ``ow_ff_stricmp``, sorted in exact game lookup order, and terminated with
    the standard zero-named sentinel entry whose offset equals the file size.
    """
    normalized: list[tuple[bytes, str, bytes, bytes]] = []
    seen: dict[bytes, str] = {}
    for name, payload in entries:
        validate_flat_name(name)
        try:
            name_bytes = name.encode("latin-1")
        except UnicodeEncodeError as exc:
            raise ValueError(f"entry name {name!r} is not latin-1 encodable") from exc
        if len(name_bytes) > MAX_NAME_LEN:
            raise ValueError(f"entry name {name!r} exceeds {MAX_NAME_LEN} bytes")
        key = ff_sort_key(name_bytes)
        if key in seen:
            raise ValueError(f"duplicate entry name (case-insensitive): {name!r} conflicts with {seen[key]!r}")
        seen[key] = name
        normalized.append((key, name, name_bytes, bytes(payload)))

    normalized.sort(key=lambda item: item[0])

    total_entries = len(normalized) + 1  # plus final sentinel
    table_end = 4 + ENTRY.size * total_entries
    total_size = table_end + sum(len(item[3]) for item in normalized)
    if total_size > 0xFFFFFFFF:
        raise ValueError(f"archive size {total_size} exceeds 32-bit offset limit")

    out = bytearray()
    out += struct.pack("<I", total_entries)
    offset = table_end
    for _key, _name, name_bytes, payload in normalized:
        padded = name_bytes + bytes(40 - len(name_bytes))
        out += ENTRY.pack(offset, padded)
        offset += len(payload)
    # Final sentinel: offset == total file size, 40 zero bytes
    out += ENTRY.pack(offset, bytes(40))
    for _key, _name, _name_bytes, payload in normalized:
        out += payload
    return bytes(out)


def collect_input_files(inputs: Sequence[Path], out_path: Path | None = None) -> list[tuple[str, bytes]]:
    """Collect (filename, bytes) pairs from files and/or directories."""
    resolved_out = out_path.resolve() if out_path is not None else None
    collected: list[tuple[str, bytes]] = []
    for raw_inp in inputs:
        inp = Path(raw_inp)
        if not inp.exists():
            raise FileNotFoundError(f"input path does not exist: {inp}")
        if inp.is_dir():
            for child in sorted(inp.iterdir(), key=lambda p: p.name):
                if child.is_file():
                    if resolved_out is not None and child.resolve() == resolved_out:
                        continue
                    collected.append((child.name, child.read_bytes()))
        elif inp.is_file():
            if resolved_out is not None and inp.resolve() == resolved_out:
                raise ValueError(f"refusing to pack output archive into itself: {inp}")
            collected.append((inp.name, inp.read_bytes()))
        else:
            raise ValueError(f"unsupported input path: {inp}")
    return collected


def pack_paths(inputs: Sequence[Path], out_path: Path) -> list[tuple[str, int, int]]:
    """Pack input files/directories into ``out_path`` and return its entry table."""
    entries = collect_input_files(inputs, out_path=out_path)
    blob = pack_entries(entries)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(blob)
    return read_table(blob)


def main(argv: list[str]) -> int:
    if len(argv) < 3:
        print(__doc__)
        return 2
    cmd = argv[1]
    if cmd in ("pack", "--pack"):
        if len(argv) < 4:
            print(__doc__)
            return 2
        out_path = Path(argv[2])
        inputs = [Path(a) for a in argv[3:]]
        try:
            table = pack_paths(inputs, out_path)
        except (OSError, ValueError) as exc:
            print(f"pack error: {exc}", file=sys.stderr)
            return 1
        print(f"packed {len(table)} entries into {out_path} ({out_path.stat().st_size} bytes)")
        return 0

    if cmd not in ("list", "extract") or (cmd == "extract" and len(argv) < 4):
        print(__doc__)
        return 2
    path = Path(argv[2])
    data = path.read_bytes()
    entries = read_table(data)
    if cmd == "list":
        for name, offset, size in entries:
            print(f"{offset:10d} {size:10d}  {name}")
        print(f"{len(entries)} entries, {len(data)} bytes")
        return 0
    out = Path(argv[3])
    try:
        validated = [(validate_flat_name(name), offset, size) for name, offset, size in entries]
    except ValueError as exc:
        print(f"extract error: {exc}", file=sys.stderr)
        return 1
    out.mkdir(parents=True, exist_ok=True)
    for name, offset, size in validated:
        target = out / name
        target.write_bytes(data[offset:offset + size])
    print(f"extracted {len(validated)} entries to {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

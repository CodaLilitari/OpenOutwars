#!/usr/bin/env python3
"""Map the unit actor classes of outwars.exe (GOG 1.00): which class each unit
type gets from the actor factory (0x452CAC), and how much code the classes'
vtables reach.

Usage:
    python3 tools/unit_class_map.py /path/to/outwars.exe [--markdown]

Python 3 standard library only. Reads the exe read-only, with
symbols/outwars_gog_1.00.csv for names and for which functions are marked
reimplemented. For each of the 36 unit type ids it follows the factory's
compare tree on the id (from 0x4531FA) to the block that allocates the
actor, and reports the allocation size, the constructor, the vtable stored
at +0x3C (by the block or by the constructor chain) and the vtable's tick
(+0x28), move (+0x20), act (+0x24) and damage (+0x08) slots. Then it seeds
the function recovery of tools/code_coverage_audit.py with every slot of
those vtables and the three base vtables and counts what the slots reach
through direct calls.
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import code_coverage_audit as cca  # noqa: E402

GOG_100_SHA256 = cca.GOG_100_SHA256
SYMBOLS = TOOLS_DIR.parent / "symbols" / "outwars_gog_1.00.csv"

FACTORY_DISPATCH = 0x4531FA       # first compare on the unit type id
FACTORY_REGION = (0x4531F1, 0x453408)
FACTORY_JOIN = 0x452CFC           # every class block jumps back here
ALLOC = 0x4D91AC                  # operator new
BASE_VTABLES = (0x5261F8, 0x525A88, 0x525828)  # actor, Hydran ground, flyer
VTABLE_SLOTS = 14

# The 36 unit type ids of unit_stats_init_by_type (0x452244)
UNIT_TYPES = (
    0x64, 0x96, 0xC8, 0xFA, 0x12C, 0x15E, 0x190, 0x1C2,
    0x3E8, 0x3FC, 0x406, 0x410, 0x424, 0x42E, 0x438, 0x442, 0x44C, 0x456,
    0x474, 0x47E, 0x488, 0x492, 0x4A6, 0x4B0, 0x4BA, 0x4CE, 0x4D8, 0x4E2,
    0x4EC, 0x4F6, 0x514, 0x1394, 0x13A4, 0x13B0, 0x13BA, 0x13C4,
)

# jcc opcodes: short form byte -> condition, near form is 0x0F (byte + 0x10)
_JCC = {0x72: "b", 0x73: "ae", 0x74: "e", 0x75: "ne", 0x76: "be", 0x77: "a"}


class Image:
    def __init__(self, pe: cca.PEBinary, data: bytes) -> None:
        self.pe = pe
        self.data = data

    def raw(self, va: int, n: int) -> bytes:
        off = cca._va_to_raw(self.pe.sections, va)
        if off is None:
            raise ValueError(f"{va:#x} is not in the image")
        return self.data[off:off + n]

    def u32(self, va: int) -> int:
        return struct.unpack("<I", self.raw(va, 4))[0]

    def insn(self, va: int) -> tuple[int, bytes]:
        code = self.raw(va, 16)
        size, _kind, _target = cca.decode_x86_32_insn(code, 0, va)
        if size <= 0:
            raise ValueError(f"cannot decode {va:#x}")
        return size, code[:size]


def _branch(va: int, size: int, code: bytes) -> tuple[str, int] | None:
    """(condition, target) for jmp/jcc forms, else None."""
    op = code[0]
    if op == 0xEB:
        return "always", va + size + struct.unpack("<b", code[1:2])[0]
    if op == 0xE9:
        return "always", va + size + struct.unpack("<i", code[1:5])[0]
    if op in _JCC:
        return _JCC[op], va + size + struct.unpack("<b", code[1:2])[0]
    if op == 0x0F and code[1] - 0x10 in _JCC:
        return _JCC[code[1] - 0x10], va + size + struct.unpack("<i", code[2:6])[0]
    return None


def _cmp_eax(code: bytes) -> int | None:
    """The immediate of cmp eax, imm (3D imm32, 81 F8 imm32, 83 F8 imm8)."""
    if code[0] == 0x3D:
        return struct.unpack("<I", code[1:5])[0]
    if code[0] == 0x81 and code[1] == 0xF8:
        return struct.unpack("<I", code[2:6])[0]
    if code[0] == 0x83 and code[1] == 0xF8:
        return struct.unpack("<b", code[2:3])[0] & 0xFFFFFFFF
    return None


def factory_block(img: Image, type_id: int, start: int = FACTORY_DISPATCH,
                  region: tuple[int, int] = FACTORY_REGION) -> int:
    """Follow the compare tree on EAX = type_id to the block it reaches."""
    va, cmp = start, None
    for _ in range(256):
        size, code = img.insn(va)
        imm = _cmp_eax(code)
        if imm is not None:
            cmp = (type_id > imm) - (type_id < imm)
            va += size
            continue
        br = _branch(va, size, code)
        if br is None:
            return va
        cond, target = br
        take = {
            "always": True, "b": cmp is not None and cmp < 0,
            "be": cmp is not None and cmp <= 0, "e": cmp == 0,
            "ne": cmp is not None and cmp != 0, "a": cmp is not None and cmp > 0,
            "ae": cmp is not None and cmp >= 0,
        }[cond]
        if not take:
            va += size
            continue
        if not region[0] <= target < region[1]:
            return target
        va = target
    raise ValueError(f"no block for type {type_id:#x}")


def _eax_adjust(code: bytes) -> int | None:
    if code[0] == 0x05:  # add eax, imm32
        return struct.unpack("<i", code[1:5])[0]
    if code[0] == 0x2D:  # sub eax, imm32
        return -struct.unpack("<i", code[1:5])[0]
    if code[0] == 0x83 and code[1] == 0xC0:
        return struct.unpack("<b", code[2:3])[0]
    if code[0] == 0x83 and code[1] == 0xE8:
        return -struct.unpack("<b", code[2:3])[0]
    return None


def _eax_store(code: bytes) -> tuple[int, int] | None:
    """(displacement, imm32) for mov dword ptr [eax + disp], imm32."""
    if code[0] == 0xC7 and code[1] == 0x40:
        return struct.unpack("<b", code[2:3])[0], struct.unpack("<I", code[3:7])[0]
    if code[0] == 0xC7 and code[1] == 0x80:
        return struct.unpack("<i", code[2:6])[0], struct.unpack("<I", code[6:10])[0]
    return None


def stored_vtable(img: Image, start: int, depth: int = 0,
                  stop_at: int | None = None) -> tuple[int | None, int | None, int | None]:
    """Scan straight-line code from start for the vtable stored at object +0x3C,
    tracking adds to EAX and following the first direct call (a base
    constructor) when nothing in this function stores one. Returns
    (allocation size, first direct call other than operator new, vtable)."""
    va, off = start, 0
    size_imm = ctor = vtable = None
    for _ in range(64):
        size, code = img.insn(va)
        if code[0] == 0xB8 and size_imm is None:
            size_imm = struct.unpack("<I", code[1:5])[0]
        if code[0] == 0xE8:
            target = va + size + struct.unpack("<i", code[1:5])[0]
            if target != ALLOC and ctor is None:
                ctor = target
                if depth < 3:
                    inner = stored_vtable(img, target, depth + 1)[2]
                    if inner is not None and vtable is None:
                        vtable = inner
        adj = _eax_adjust(code)
        if adj is not None:
            off += adj
        st = _eax_store(code)
        if st is not None and off + st[0] == 0x3C:
            vtable = st[1]
        if code[0] == 0xC3:
            break
        br = _branch(va, size, code)
        if br is not None and br[0] == "always":
            if stop_at is not None and br[1] == stop_at:
                break
            if depth > 0:
                break
        va += size
    return size_imm, ctor, vtable


def class_table(img: Image) -> list[dict]:
    rows = []
    for t in UNIT_TYPES:
        block = factory_block(img, t)
        size, ctor, vtable = stored_vtable(img, block, stop_at=FACTORY_JOIN)
        slots = [img.u32(vtable + 4 * i) for i in range(VTABLE_SLOTS)] if vtable else []
        rows.append({
            "type": t, "block": block, "size": size, "ctor": ctor, "vtable": vtable,
            "slots": slots,
        })
    return rows


def reach(img: Image, rows: list[dict], symbols: dict[int, tuple[str, bool, str]]) -> dict:
    vtables = sorted({r["vtable"] for r in rows if r["vtable"]} | set(BASE_VTABLES))
    seeds = set()
    for vt in vtables:
        seeds.update(img.u32(vt + 4 * i) for i in range(VTABLE_SLOTS))
    funcs = cca.recover_functions(img.pe, set(symbols), extra_seeds=sorted(seeds))
    seen, stack = set(), sorted(seeds)
    while stack:
        va = stack.pop()
        if va in seen or va not in funcs:
            continue
        seen.add(va)
        stack.extend(funcs[va].calls)
    replaced = {va for va, (_n, reimpl, _c) in symbols.items() if reimpl}
    rest = [va for va in seen if va not in replaced]
    return {
        "vtables": len(vtables), "slot_functions": len(seeds), "reachable": len(seen),
        "not_reimplemented": len(rest),
        "not_reimplemented_bytes": sum(funcs[va].insn_bytes for va in rest),
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("exe", type=Path, help="GOG 1.00 outwars.exe (read only)")
    ap.add_argument("--markdown", action="store_true", help="print a Markdown table")
    args = ap.parse_args(argv)

    data = args.exe.read_bytes()
    pe = cca.parse_pe_bytes(data, args.exe)
    if pe.sha256 != GOG_100_SHA256:
        print(f"warning: {args.exe} is not GOG 1.00 outwars.exe; addresses may not apply",
              file=sys.stderr)
    img = Image(pe, data)
    symbols, _thunks = cca.load_csv_symbols(SYMBOLS.read_text(encoding="utf-8"))
    rows = class_table(img)
    if args.markdown:
        print("| Type | Size | Constructor | Vtable | Tick `+0x28` | Move `+0x20` | Act `+0x24` | Damage `+0x08` |")
        print("| --- | ---: | --- | --- | --- | --- | --- | --- |")
    for r in rows:
        s = r["slots"]
        cells = [f"`{r['type']:#06x}` ({r['type']})", f"`{r['size']:#x}`",
                 f"`{r['ctor']:#x}`", f"`{r['vtable']:#x}`"] + \
                [f"`{s[i // 4]:#x}`" for i in (0x28, 0x20, 0x24, 0x08)]
        print(("| " + " | ".join(cells) + " |") if args.markdown else "  ".join(cells).replace("`", ""))
    stats = reach(img, rows, symbols)
    print(f"\n{stats['vtables']} vtables, {stats['slot_functions']} slot functions; "
          f"{stats['reachable']} functions reachable through direct calls, "
          f"{stats['not_reimplemented']} not marked reimplemented "
          f"({stats['not_reimplemented_bytes']:,} instruction bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())

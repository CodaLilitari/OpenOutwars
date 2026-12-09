#!/usr/bin/env python3
"""owre: small reverse-engineering helpers for the Watcom-built Outwars executables.

Requires: pip install pefile capstone

Cross-references come from two places that are reliable in this binary:
  * base relocations: every absolute address in code or data is relocated,
    so the relocation table lists every pointer to a string, global, function
    pointer or jump table;
  * direct E8 calls (relative, so not relocated).

Usage:
  python tools/owre.py strings  EXE REGEX         strings matching REGEX and the functions using them
  python tools/owre.py xrefs    EXE ADDR          who references ADDR (hex VA)
  python tools/owre.py disasm   EXE ADDR [N]      disassemble the function containing ADDR (or N instructions)
  python tools/owre.py callers  EXE ADDR          functions that call the function at ADDR
  python tools/owre.py thunks   EXE               import thunks as CSV rows for symbols/

Symbols from symbols/*.csv next to this repo are used to annotate output when
the executable's SHA-256 matches the file named in the CSV header.
"""
from __future__ import annotations

import bisect
import csv
import hashlib
import re
import struct
import sys
from pathlib import Path

import capstone
import pefile

REPO = Path(__file__).resolve().parent.parent


class Exe:
    def __init__(self, path: str | Path):
        self.path = Path(path)
        self.raw = self.path.read_bytes()
        self.sha256 = hashlib.sha256(self.raw).hexdigest()
        self.pe = pefile.PE(data=self.raw)
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        sec = self.pe.sections
        self.code_sec = sec[0]
        self.code = self.code_sec.get_data()
        self.code_va = self.base + self.code_sec.VirtualAddress
        self.code_end = self.code_va + len(self.code)
        self.sections = [(s.Name.rstrip(b"\0").decode("latin-1"), self.base + s.VirtualAddress,
                          max(s.Misc_VirtualSize, s.SizeOfRawData)) for s in sec]
        self._imports()
        self._relocs()
        self._calls()
        self._strings()
        self._functions()
        self.symbols: dict[int, str] = {}
        self.comments: dict[int, str] = {}
        self._load_symbols()

    # ---- basic maps -------------------------------------------------------
    def _imports(self):
        self.iat: dict[int, str] = {}
        for e in self.pe.DIRECTORY_ENTRY_IMPORT:
            for imp in e.imports:
                name = imp.name.decode() if imp.name else f"ord{imp.ordinal}"
                self.iat[imp.address] = f"{e.dll.decode()}!{name}"
        self.thunks: dict[int, str] = {}
        for m in re.finditer(rb"\xff\x25(....)", self.code):
            slot = struct.unpack("<I", m.group(1))[0]
            if slot in self.iat:
                self.thunks[self.code_va + m.start()] = self.iat[slot]

    def _relocs(self):
        """site VA -> target VA for every HIGHLOW relocation."""
        self.reloc: dict[int, int] = {}
        for block in getattr(self.pe, "DIRECTORY_ENTRY_BASERELOC", []):
            for e in block.entries:
                if e.type != 3:
                    continue
                site = self.base + e.rva
                off = self.pe.get_offset_from_rva(e.rva)
                if off is None or off + 4 > len(self.raw):
                    continue
                self.reloc[site] = struct.unpack_from("<I", self.raw, off)[0]
        self.refs_to: dict[int, list[int]] = {}
        for site, target in self.reloc.items():
            self.refs_to.setdefault(target, []).append(site)

    def _calls(self):
        self.calls_to: dict[int, list[int]] = {}
        code, va0, end = self.code, self.code_va, self.code_end
        for i in range(len(code) - 5):
            if code[i] == 0xE8:
                t = va0 + i + 5 + struct.unpack_from("<i", code, i + 1)[0]
                if va0 <= t < end:
                    self.calls_to.setdefault(t, []).append(va0 + i)

    def _strings(self):
        self.strings: dict[int, str] = {}
        for name, va, size in self.sections:
            if name in ("BEGTEXT", ".bss", ".reloc", ".idata"):
                continue
            off = self.va_to_off(va)
            if off is None:
                continue
            blob = self.raw[off:off + size]
            for m in re.finditer(rb"[\x20-\x7e\t\r\n]{3,}\x00", blob):
                self.strings[va + m.start()] = m.group()[:-1].decode("latin-1")

    def _functions(self):
        starts = set(self.calls_to)
        # pointers stored in data that point into code: function pointers, callbacks
        for site, target in self.reloc.items():
            if self.code_va <= target < self.code_end and not (self.code_va <= site < self.code_end):
                starts.add(target)
        starts.add(self.base + self.pe.OPTIONAL_HEADER.AddressOfEntryPoint)
        starts -= set(self.thunks)
        self.func_starts = sorted(starts)

    def _load_symbols(self):
        sym_dir = REPO / "symbols"
        for p in sorted(sym_dir.glob("*.csv")) if sym_dir.is_dir() else []:
            lines = p.read_text(encoding="utf-8").splitlines()
            if not lines or not lines[0].startswith("#") or self.sha256 not in lines[0]:
                continue
            for row in csv.DictReader(l for l in lines if not l.startswith("#")):
                va = int(row["address"], 16)
                self.symbols[va] = row["name"]
                if row.get("comment"):
                    self.comments[va] = row["comment"]

    # ---- helpers ----------------------------------------------------------
    def va_to_off(self, va: int) -> int | None:
        try:
            return self.pe.get_offset_from_rva(va - self.base)
        except Exception:
            return None

    def func_of(self, va: int) -> int | None:
        i = bisect.bisect_right(self.func_starts, va) - 1
        return self.func_starts[i] if i >= 0 else None

    def func_end(self, start: int) -> int:
        i = bisect.bisect_right(self.func_starts, start)
        return self.func_starts[i] if i < len(self.func_starts) else self.code_end

    def name(self, va: int) -> str:
        if va in self.symbols:
            return self.symbols[va]
        if va in self.thunks:
            return "j_" + self.thunks[va].split("!")[1]
        if va in self.iat:
            return "__imp_" + self.iat[va].split("!")[1]
        if va in self.calls_to or va in self.func_starts:
            return f"sub_{va:X}"
        return f"{va:#x}"

    def describe(self, va: int) -> str:
        if va in self.strings:
            return repr(self.strings[va][:70])
        if va in self.symbols or va in self.thunks or va in self.iat:
            return self.name(va)
        if self.code_va <= va < self.code_end:
            return self.name(va)
        return ""

    def xrefs(self, va: int) -> list[tuple[int, str]]:
        out = [(s, "ptr") for s in self.refs_to.get(va, [])]
        out += [(s, "call") for s in self.calls_to.get(va, [])]
        return sorted(out)

    def disasm(self, start: int, end: int | None = None, max_ins: int = 4000):
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        end = end or self.func_end(start)
        lo, hi = start - self.code_va, end - self.code_va
        for n, ins in enumerate(md.disasm(self.code[lo:hi], start)):
            if n >= max_ins:
                break
            notes = []
            for m in re.finditer(r"0x([0-9a-f]{5,8})", ins.op_str):
                d = self.describe(int(m.group(1), 16))
                if d:
                    notes.append(d)
            yield ins, notes


def parse_va(s: str) -> int:
    return int(s, 16)


def cmd_strings(exe: Exe, pattern: str):
    rx = re.compile(pattern, re.I)
    for va, s in sorted(exe.strings.items()):
        if rx.search(s):
            users = sorted({exe.func_of(site) for site, _ in exe.xrefs(va)
                            if exe.code_va <= site < exe.code_end} - {None})
            data_refs = [site for site, _ in exe.xrefs(va) if not (exe.code_va <= site < exe.code_end)]
            print(f"{va:#x}  {s[:80]!r}")
            if users:
                print("    used by: " + ", ".join(exe.name(u) for u in users))
            if data_refs:
                print("    pointed to from data: " + ", ".join(f"{d:#x}" for d in data_refs[:8]))


def cmd_xrefs(exe: Exe, va: int):
    for site, kind in exe.xrefs(va):
        f = exe.func_of(site) if exe.code_va <= site < exe.code_end else None
        where = f"in {exe.name(f)}" if f else "(data)"
        print(f"{site:#x}  {kind:4s} {where}")


def cmd_disasm(exe: Exe, va: int, count: int | None):
    start = exe.func_of(va) if count is None else va
    end = None if count is None else exe.code_end
    print(f"; {exe.name(start)}  ({len(exe.calls_to.get(start, []))} callers)")
    if start in exe.comments:
        print(f"; {exe.comments[start]}")
    for ins, notes in exe.disasm(start, end, max_ins=count or 4000):
        label = f"{exe.name(ins.address)}:\n" if ins.address in exe.symbols and ins.address != start else ""
        note = ("   ; " + " | ".join(notes)) if notes else ""
        print(f"{label}  {ins.address:#x}: {ins.bytes.hex():<22} {ins.mnemonic} {ins.op_str}{note}")


def cmd_callers(exe: Exe, va: int):
    for site in exe.calls_to.get(va, []):
        print(f"{site:#x}  in {exe.name(exe.func_of(site))}")


def cmd_thunks(exe: Exe):
    print("address,name,kind,comment")
    for va, imp in sorted(exe.thunks.items()):
        print(f"{va:08X},j_{imp.split('!')[1]},thunk,{imp}")


def main(argv: list[str]) -> int:
    if hasattr(__import__("signal"), "SIGPIPE"):  # behave well when piped into head
        import signal
        signal.signal(signal.SIGPIPE, signal.SIG_DFL)
    if len(argv) < 3:
        print(__doc__)
        return 2
    cmd, exe = argv[1], Exe(argv[2])
    if cmd == "strings":
        cmd_strings(exe, argv[3])
    elif cmd == "xrefs":
        cmd_xrefs(exe, parse_va(argv[3]))
    elif cmd == "disasm":
        cmd_disasm(exe, parse_va(argv[3]), int(argv[4]) if len(argv) > 4 else None)
    elif cmd == "callers":
        cmd_callers(exe, parse_va(argv[3]))
    elif cmd == "thunks":
        cmd_thunks(exe)
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

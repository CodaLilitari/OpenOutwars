#!/usr/bin/env python3
"""Compare two Watcom-built PE builds of the same game (e.g. outwars.exe vs owtrial.exe).

Usage: python tools/func_diff.py path/to/outwars.exe path/to/owtrial.exe
Requires: pip install pefile


1. Strings found in the data section (DGROUP) of only one build.
2. A function-level comparison: function starts are taken from direct call
   targets (E8 rel32) in the code section; each function's bytes are hashed
   with relocated dwords and rel32 call/jump operands masked, so code that only
   moved in memory still matches.
"""
import collections
import hashlib
import re
import struct
import sys

import pefile


def load(path):
    pe = pefile.PE(path)
    base = pe.OPTIONAL_HEADER.ImageBase
    code_sec = pe.sections[0]
    data_sec = next(s for s in pe.sections if s.Name.rstrip(b"\0") == b"DGROUP")
    relocs = set()
    for block in getattr(pe, "DIRECTORY_ENTRY_BASERELOC", []):
        for e in block.entries:
            if e.type == 3:  # HIGHLOW
                relocs.add(e.rva)
    return pe, base, code_sec, data_sec, relocs


def data_strings(data_sec):
    data = data_sec.get_data()
    out = set()
    for m in re.finditer(rb"[\x20-\x7e]{5,}", data):
        s = m.group().decode()
        letters = sum(c.isalpha() for c in s)
        if letters >= 4 and letters / len(s) >= 0.5:
            out.add(s)
    return out


def functions(pe, base, code_sec, relocs):
    code = code_sec.get_data()
    va0 = base + code_sec.VirtualAddress
    end = va0 + len(code)
    starts = set()
    for i in range(len(code) - 5):
        if code[i] == 0xE8:
            t = va0 + i + 5 + struct.unpack_from("<i", code, i + 1)[0]
            if va0 <= t < end:
                starts.add(t)
    starts = sorted(starts)
    # mask: relocated dwords (absolute addresses) and rel32 operands of E8/E9
    mask = bytearray(len(code))
    rva0 = code_sec.VirtualAddress
    for r in relocs:
        off = r - rva0
        if 0 <= off < len(code) - 3:
            mask[off:off + 4] = b"\x01\x01\x01\x01"
    for i in range(len(code) - 5):
        if code[i] in (0xE8, 0xE9) and not mask[i]:
            t = va0 + i + 5 + struct.unpack_from("<i", code, i + 1)[0]
            if va0 <= t < end:
                mask[i + 1:i + 5] = b"\x01\x01\x01\x01"
    funcs = []
    for a, b in zip(starts, starts[1:] + [end]):
        lo, hi = a - va0, b - va0
        body = bytes(0 if mask[k] else code[k] for k in range(lo, hi))
        # trim trailing alignment padding so neighbours' padding does not matter
        body = body.rstrip(b"\x90")
        funcs.append((a, hi - lo, hashlib.sha1(body).hexdigest()))
    return funcs


def main(a_path, b_path):
    A = load(a_path)
    B = load(b_path)
    sa, sb = data_strings(A[3]), data_strings(B[3])
    print(f"data strings: {len(sa)} in A, {len(sb)} in B, {len(sa & sb)} shared")
    print(f"\n-- only in A ({a_path}):")
    for s in sorted(sa - sb):
        print("   ", s[:150])
    print(f"\n-- only in B ({b_path}):")
    for s in sorted(sb - sa):
        print("   ", s[:150])
    fa = functions(A[0], A[1], A[2], A[4])
    fb = functions(B[0], B[1], B[2], B[4])
    ca = collections.Counter(h for _, _, h in fa)
    cb = collections.Counter(h for _, _, h in fb)
    common = sum((ca & cb).values())
    print(f"\nfunctions (call targets): A {len(fa)}, B {len(fb)}, identical-after-masking {common}")
    only_a = [(va, size) for va, size, h in fa if h not in cb]
    only_b = [(va, size) for va, size, h in fb if h not in ca]
    print(f"A-only bodies: {len(only_a)} ({sum(s for _, s in only_a)} bytes); "
          f"B-only bodies: {len(only_b)} ({sum(s for _, s in only_b)} bytes)")
    print("largest A-only:", ", ".join(f"{va:#x}+{s:#x}" for va, s in sorted(only_a, key=lambda x: -x[1])[:15]))
    print("largest B-only:", ", ".join(f"{va:#x}+{s:#x}" for va, s in sorted(only_b, key=lambda x: -x[1])[:15]))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])

"""Check the x86 instructions copied by dinput_proxy.c for shadow calls.

Run with Python 3 and Capstone (pip install capstone). No game files needed.
The DLL checks the signatures against the running executable at installation.
Only hooks that call a copy of the original prologue require relocation.
"""

from pathlib import Path
import re
import sys

import capstone as cs


SOURCE = Path(__file__).resolve().parents[1] / "src/hook/dinput_proxy.c"
ORIGINAL = r"\(void\s*\*\*\)\s*&ow_orig_\w+"
ROW = re.compile(
    r"\{\s*0x[\da-fA-F]+u,\s*\{([^}]+)\},\s*(\d+),"
    r"(?:\s*(-?\d+),)?\s*\(const void\s*\*\)\w+,\s*"
    + ORIGINAL + r',\s*"([^"]+)"\s*\}'
)


def windows(source):
    # The angle hook uses make_trampoline's fixed five-byte copy.
    angles = re.search(r"angles_prologue\[5\]\s*=\s*\{([^}]+)\}", source)
    if not angles:
        raise ValueError("missing angles_prologue")
    yield "angles_to_matrix", angles[1], 5, -1
    rows = ROW.findall(source)
    if not rows or len(rows) != len(re.findall(ORIGINAL, source)):
        raise ValueError("unrecognized shadow hook table format")
    for signature, size, pre, name in rows:
        yield name, signature, int(size), int(pre or -1)


def check(decoder, signature, size, pre):
    data = bytes(int(value, 0) for value in signature.split(",") if value.strip())
    if not 5 <= size <= len(data):
        return "jump size outside signature"
    insns = list(decoder.disasm(data[:size], 0))
    if sum(insn.size for insn in insns) != size:
        return "copied bytes end in an incomplete or invalid instruction"
    relative = [i.address for i in insns if cs.CS_GRP_BRANCH_RELATIVE in i.groups]
    if pre < 0:
        if relative:
            return "unhandled relative branch"
    elif (pre + 2 != size or relative != [pre] or
          not (0x70 <= data[pre] <= 0x7F or data[pre] == 0xEB)):
        return "expected one trailing short branch for make_trampoline_jcc8"
    return None


def main():
    decoder = cs.Cs(cs.CS_ARCH_X86, cs.CS_MODE_32)
    decoder.detail = True
    rows = list(windows(SOURCE.read_text(encoding="utf-8")))
    errors = 0
    for name, signature, size, pre in rows:
        problem = check(decoder, signature, size, pre)
        if problem:
            print(f"{name} ({size} bytes) - {problem}", file=sys.stderr)
            errors += 1
    print(f"{len(rows)} shadow trampolines checked, {errors} errors")
    return int(bool(errors))


if __name__ == "__main__":
    sys.exit(main())

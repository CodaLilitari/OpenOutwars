# Import an OpenOutwars symbols CSV into the current Ghidra program.
# @category OpenOutwars
# @menupath Tools.OpenOutwars.Import symbols CSV
#
# Works with Ghidra's Jython (Python 2.7) and with PyGhidra (Python 3).
# Rows: address,name,kind,confidence,comment  (see symbols/README in docs/reverse-engineering.md)
#   func    -> create a function (if missing) and name it
#   data    -> label
#   thunk   -> name the import thunk function
#   patch   -> label + plate comment
#   comment -> EOL comment only
# The first line of the CSV names the executable's SHA-256; the script warns on a mismatch.

import csv

from ghidra.program.model.symbol import SourceType


def main():
    f = askFile("OpenOutwars symbols CSV", "Import")
    lines = open(f.getAbsolutePath(), "r").read().splitlines()
    header = lines[0] if lines else ""
    exe_hash = currentProgram.getExecutableSHA256() or ""
    if header.startswith("#") and exe_hash and exe_hash.lower() not in header.lower():
        if not askYesNo("Hash mismatch",
                        "This CSV was made for a different executable:\n%s\n\nImport anyway?" % header):
            return
    rows = csv.DictReader([l for l in lines if not l.startswith("#")])
    listing = currentProgram.getListing()
    named = commented = 0
    for row in rows:
        addr = toAddr(int(row["address"], 16))
        name = row["name"].strip()
        kind = row["kind"].strip()
        note = row.get("comment", "").strip()
        conf = row.get("confidence", "").strip()
        if kind in ("func", "thunk"):
            fn = getFunctionAt(addr)
            if fn is None:
                fn = createFunction(addr, name or None)
            if fn is not None and name:
                fn.setName(name, SourceType.USER_DEFINED)
                named += 1
            if note:
                setPlateComment(addr, "%s [%s]" % (note, conf) if conf else note)
        elif kind in ("data", "patch"):
            if name:
                createLabel(addr, name, True, SourceType.USER_DEFINED)
                named += 1
            if note:
                setPlateComment(addr, "%s [%s]" % (note, conf) if conf else note)
        elif kind == "comment" and note:
            cu = listing.getCodeUnitAt(addr)
            if cu is not None:
                cu.setComment(cu.EOL_COMMENT, note)
                commented += 1
    println("OpenOutwars: named %d symbols, added %d comments" % (named, commented))


main()

#!/usr/bin/env python3
"""Check a release's bundles before they are published (docs/releasing.md).

    python3 tools/release_audit.py check DIST TAG
    python3 tools/release_audit.py version TAG
    python3 tools/release_audit.py rehearsal-tag RUN_NUMBER

``check`` reads the bundles that .github/workflows/release.yml built into the
folder DIST and writes DIST/SHA256SUMS.txt. It fails, and writes nothing, unless

- every platform's bundle is there, under the name that the updater looks for
  (src/standalone/ow_updater.c), and nothing else is;
- no bundle holds one of the game's files, by extension or by name;
- every bundle holds LICENSE, NOTICE and LICENSE-ADDENDUM.md;
- every client in the bundles reports the tag's version: the text behind
  ``OW_CLIENT_VERSION=`` in ow_updater.c, which the compiled client carries.

``version`` prints the version of a release tag (v0.2.0 gives 0.2.0) and fails
on anything else. ``rehearsal-tag`` prints the tag that a rehearsal builds
under: the next release's version from CMakeLists.txt with the run's number.

Reads the bundles without unpacking or running them. Standard library only
(Python 3.9+).
"""

from __future__ import annotations

import argparse
import hashlib
from pathlib import Path
import re
import sys
import tarfile
from typing import Dict, List, Tuple
import zipfile

REPO_ROOT = Path(__file__).resolve().parent.parent

LICENSE_FILES = ("LICENSE", "NOTICE", "LICENSE-ADDENDUM.md")

# Each bundle, by the end of its name, and the files it cannot do without: the
# clients, which carry the version, and the rest. {top} is the bundle's own
# folder, named like the bundle without its extension.
BUNDLES: Dict[str, Tuple[Tuple[str, ...], Tuple[str, ...]]] = {
    "windows-x64.zip": (("openoutwars.exe",), ("openoutwars-mcp.exe",)),
    "windows-arm64.zip": (("openoutwars.exe",), ("openoutwars-mcp.exe",)),
    "macos-arm64.tar.gz": (("{top}/OpenOutwars.app/Contents/MacOS/openoutwars",), ("{top}/openoutwars-mcp",)),
    "macos-x64.tar.gz": (("{top}/OpenOutwars.app/Contents/MacOS/openoutwars",), ("{top}/openoutwars-mcp",)),
    "linux-x64.tar.gz": (("{top}/openoutwars",), ("{top}/openoutwars-mcp",)),
    "linux-arm64.tar.gz": (("{top}/openoutwars",), ("{top}/openoutwars-mcp",)),
    "android-universal.apk": (("lib/arm64-v8a/libmain.so", "lib/armeabi-v7a/libmain.so"), ("classes.dex",)),
    "wasm-webgl2.zip": (("{top}/openoutwars.wasm",), ("{top}/openoutwars.js", "{top}/index.html")),
    # Runs inside the original outwars.exe and is no client: it has no version.
    "hook-gog-1.00.zip": ((), ("dinput.dll", "README.txt")),
}

# The game's file types (.gitignore) and the names that share an extension with
# files of ours.
GAME_EXTENSIONS = frozenset(
    "avi chm cmp cnt dpc ff fnt gpc gry hlp mc mis mml ogg pcx rpc spt tpc wav".split())
GAME_FILES = frozenset(("outwars.exe", "owres.dll", "sintab.dat"))

VERSION_RE = re.compile(rb"OW_CLIENT_VERSION=([0-9A-Za-z.+-]*)\0")
_NUMBER = r"(?:0|[1-9][0-9]*)"
_PRE = r"(?:0|[1-9][0-9]*|[0-9]*[A-Za-z-][0-9A-Za-z-]*)"
TAG_RE = re.compile(rf"v({_NUMBER}\.{_NUMBER}\.{_NUMBER}(?:-{_PRE}(?:\.{_PRE})*)?)")
SOURCE_VERSION_RE = re.compile(r'^ *set\(OW_CLIENT_VERSION "([^"]*)"', re.MULTILINE)


class AuditError(Exception):
    """A tag or a bundle that must not be published."""


def version_of_tag(tag: str) -> str:
    match = TAG_RE.fullmatch(tag)
    if not match:
        raise AuditError(f"{tag!r} is not a release tag like v0.2.0 or v0.2.0-rc.1")
    return match.group(1)


def source_version(root: Path = REPO_ROOT) -> str:
    """The version that a build from source gets (CMakeLists.txt)."""
    match = SOURCE_VERSION_RE.search((root / "CMakeLists.txt").read_text(encoding="utf-8"))
    if not match:
        raise AuditError("CMakeLists.txt sets no OW_CLIENT_VERSION")
    return version_of_tag("v" + match.group(1))


def rehearsal_tag(run_number: int, root: Path = REPO_ROOT) -> str:
    tag = f"v{source_version(root).split('-')[0]}-ci.{run_number}"
    version_of_tag(tag)
    return tag


def bundle_name(tag: str, suffix: str) -> str:
    return f"OpenOutwars-{tag}-{suffix}"


def _read_bundle(path: Path, wanted: Tuple[str, ...]) -> Tuple[List[str], Dict[str, bytes]]:
    """The names of a bundle's files, and the contents of the wanted ones."""
    names: List[str] = []
    data: Dict[str, bytes] = {}
    if path.name.endswith(".tar.gz"):
        with tarfile.open(path, "r:gz") as tar:
            for member in tar:
                if member.isdir():
                    continue
                name = member.name[2:] if member.name.startswith("./") else member.name
                names.append(name)
                if name in wanted and member.isfile():
                    data[name] = tar.extractfile(member).read()
    else:
        with zipfile.ZipFile(path) as archive:
            for info in archive.infolist():
                if info.is_dir():
                    continue
                name = info.filename.replace("\\", "/")
                names.append(name)
                if name in wanted:
                    data[name] = archive.read(info)
    return names, data


def is_game_file(name: str) -> bool:
    base = name.replace("\\", "/").rsplit("/", 1)[-1].lower()
    return base in GAME_FILES or ("." in base and base.rsplit(".", 1)[-1] in GAME_EXTENSIONS)


def audit_bundle(path: Path, tag: str, suffix: str) -> List[str]:
    """What is wrong with one bundle."""
    version = version_of_tag(tag)
    top = bundle_name(tag, suffix)
    for ending in (".tar.gz", ".zip", ".apk"):
        if top.endswith(ending):
            top = top[:-len(ending)]
    clients, others = (tuple(name.format(top=top) for name in group) for group in BUNDLES[suffix])
    try:
        names, data = _read_bundle(path, clients)
    except (OSError, EOFError, tarfile.TarError, zipfile.BadZipFile) as error:
        return [f"{path.name}: cannot be read ({error})"]

    problems = [f"{path.name}: holds the game's file {name}" for name in names if is_game_file(name)]
    held = {name.rsplit("/", 1)[-1] for name in names}
    problems += [f"{path.name}: lacks {name}" for name in LICENSE_FILES if name not in held]
    problems += [f"{path.name}: lacks {name}" for name in clients + others if name not in names]
    for name, content in sorted(data.items()):
        found = sorted({match.decode("ascii") for match in VERSION_RE.findall(content)})
        if found != [version]:
            problems.append(f"{path.name}: {name} reports version "
                            f"{' and '.join(found) or 'none'}, not {version}")
    return problems


def audit(dist: Path, tag: str) -> List[str]:
    """What keeps the bundles in dist from being published as tag."""
    expected = {bundle_name(tag, suffix): suffix for suffix in BUNDLES}
    present = {path.name for path in dist.iterdir()} if dist.is_dir() else set()
    problems = [f"missing: {name}" for name in sorted(set(expected) - present)]
    problems += [f"unexpected: {name}" for name in sorted(present - set(expected) - {"SHA256SUMS.txt"})]
    for name in sorted(set(expected) & present):
        problems += audit_bundle(dist / name, tag, expected[name])
    return problems


def write_sums(dist: Path, tag: str) -> Path:
    lines = []
    for name in sorted(bundle_name(tag, suffix) for suffix in BUNDLES):
        digest = hashlib.sha256((dist / name).read_bytes()).hexdigest()
        lines.append(f"{digest}  {name}\n")
    sums = dist / "SHA256SUMS.txt"
    sums.write_bytes("".join(lines).encode("ascii"))
    return sums


def main(argv: List[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    commands = parser.add_subparsers(dest="command", required=True)
    check = commands.add_parser("check", help="audit the bundles in DIST and write SHA256SUMS.txt")
    check.add_argument("dist", type=Path)
    check.add_argument("tag")
    version = commands.add_parser("version", help="print the version of a release tag")
    version.add_argument("tag")
    rehearsal = commands.add_parser("rehearsal-tag", help="print the tag a rehearsal builds under")
    rehearsal.add_argument("run_number", type=int)
    args = parser.parse_args(argv)

    try:
        if args.command == "version":
            print(version_of_tag(args.tag))
            return 0
        if args.command == "rehearsal-tag":
            print(rehearsal_tag(args.run_number))
            return 0
        version_of_tag(args.tag)
        (args.dist / "SHA256SUMS.txt").unlink(missing_ok=True)
        problems = audit(args.dist, args.tag)
        if problems:
            for problem in problems:
                print(f"ERROR: {problem}", file=sys.stderr)
            return 1
        sums = write_sums(args.dist, args.tag)
        print(f"{len(BUNDLES)} bundles pass the audit for {args.tag}; sums in {sums}")
        return 0
    except AuditError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())

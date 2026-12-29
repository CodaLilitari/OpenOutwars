#!/usr/bin/env python3
"""Measure the GOG software polygons that reach 0x47AAA8. Needs GOG 1.0 and Unicorn.

    python tools/emulate_polygons.py GAME_DIR > tests/phase4/polygons_golden.h

Use Red's original picture investigation schedule. Keep only inputs, counts
and hashes. No snapshots or extracted textures are written. The separate
scene hash includes pixels even where the cockpit would have covered them.
"""
from __future__ import annotations

import argparse
import gc
import hashlib
import struct
from dataclasses import replace
from pathlib import Path

import emulate_game as eg
import emulate_picture as ep

RUNS = (("fight", 5, (20, 90, 170, 240)), ("wild", 9, (60, 140, 220)))
STEP = 32259
DEEP, CLEAR, LAMP = 0x10, 0x40, 0x4000


def word(n: int) -> bytes:
    return struct.pack("<I", n & 0xFFFFFFFF)


def texture(read, slot: int) -> bytes:
    """Identity of a texture independent of the order of the .tpc files."""
    if not 0 <= slot < 512:
        raise ValueError(f"texture index {slot} out of range")
    ptr, w, h, palette, key, lit = struct.unpack("<6I", read(0x12888F8 + slot * 0x30, 24))
    if not (ptr and 0 < w <= 4096 and 0 < h <= 4096 and palette):
        raise ValueError(f"invalid texture {slot}")
    # The plain palette is in the middle. In a lit table the fifteen
    # brighter and fifteen foggier palettes can also be used.
    colours = read(palette - 15 * 512, 31 * 512) if lit else read(palette, 512)
    return (struct.pack("<4I", w, h, bool(key), bool(lit)) +
            hashlib.sha256(read(ptr, w * h)).digest() + hashlib.sha256(colours).digest())


def polygon(read, address: int, depth: int, textures: dict[int, bytes]) -> tuple[int, bytes]:
    """Order and packet fields used for drawing, with no pointers or padding."""
    following, flags, count, kind = struct.unpack("<IHBB", read(address, 8))
    kind &= 0xFD   # packet_submit_software, 0x4F9FC4
    corners = {0xA0: 0x78, 0x90: 0x48, 0xB0: 8}.get(kind)
    if corners is None or count > 16:
        raise ValueError(f"invalid polygon at {address:#x}")
    data = read(address, corners + count * 8)
    result = bytearray(word(depth) + word(count))
    result.extend(data[corners:])
    if kind == 0xB0:
        return following, bytes(result) + word(0) + word(flags)  # solid colour

    if not flags & 1 or bool(flags & DEEP) != (kind == 0xA0):
        raise ValueError(f"unexpected polygon flags at {address:#x}")
    slot = struct.unpack_from("<H", data, 12)[0] if flags & DEEP else struct.unpack_from("<I", data, 0x44)[0]
    if slot not in textures:
        textures[slot] = texture(read, slot)
    result.extend(word(flags) + textures[slot])
    if flags & DEEP:
        if not flags & CLEAR:
            result.extend(data[0x10:0x14])     # range
        result.extend(data[0x68:0x78])         # nearest, farthest, from
        if flags & LAMP:
            result.extend(word(struct.unpack_from("<H", data, 14)[0]))
        # U, V, optional X/Y/Z, reciprocal depth. The game stores each
        # component in a separate row, the port stores them per plane.
        for plane in ((0, 1, 2, 3, 4, 6) if flags & LAMP else (0, 1, 6)):
            for base in (0x4C, 0x14, 0x30):
                start = base + plane * 4
                result.extend(data[start:start + 4])
    else:
        if not flags & CLEAR:
            result.extend(word(struct.unpack_from("<I", data, 8)[0] & 0x1F00))
        result.extend(data[12:60])             # three UV pairs, three screen pairs
    return following, bytes(result)


def buckets(read, begin: int) -> tuple[int, str]:
    h = hashlib.sha256()
    count = 0
    textures: dict[int, bytes] = {}
    for depth, address in enumerate(struct.unpack("<4095I", read(begin, 4095 * 4))):
        while address and address != begin + 4 * (depth + 1):
            if count >= 70000:
                raise ValueError(f"invalid bucket chain at {depth}")
            address, record = polygon(read, address, depth, textures)
            h.update(record)
            count += 1
    return count, h.hexdigest()


class Polygons(ep.Picture):
    def __init__(self, path: Path, run: eg.Run, frames: tuple[int, ...]):
        sample = eg.Small(run.mission, run, 99, [], [], [])
        super().__init__(path, sample, [*frames, max(frames) + 1])
        self.frames = frames
        self.order: dict[int, tuple[int, str]] = {}
        self.watch(0x47AAA8, self.collect)

    def collect(self):
        n = len(self.lines)
        if n in self.frames:
            if n in self.order:
                raise ValueError(f"repeated frame {n}")
            self.order[n] = buckets(self.mu.mem_read, self.r32(self.r32(0x5299C4)))


def controls(kind: str, seed: int, frames: tuple[int, ...]) -> str:
    keys = eg.Run.new("", max(frames) + 1, kind, seed, mouse=False).keys
    rows = [f"static const action {kind}[] = {{"]
    for i, (actions, dx, dy) in enumerate(keys):
        if dx or dy:
            raise ValueError("unexpected mouse input")
        if not i or keys[i] != keys[i - 1]:
            rows.append(f"    {{{i}u, {actions:#x}u}},")
    rows.append("    {UINT32_MAX, 0u}\n};")
    return "\n".join(rows)


def reference(run: eg.Run, kind: str, seed: int, frames: tuple[int, ...], lines: list[str],
              after_load: int, scenes: dict[int, tuple[int, str]], order: dict[int, tuple[int, str]]) -> str:
    """Compress repeated inputs and clocks, checking every original T line."""
    if not lines or len(lines) > len(run.keys):
        raise ValueError("bad number of updates")
    expected = [n for n in frames if n < len(lines)]
    if not expected or list(order) != expected or any(n not in scenes for n in expected):
        raise ValueError(f"{run.mission} has incomplete frames {list(order)}, expected {expected}")
    clock, changes, clocks = 0, [], []
    for i, line in enumerate(lines):
        update = eg.Update.parse(line)
        if int(update.head[0]) != 2 or run.steps[i] != (STEP if i else 0):
            raise ValueError(f"unexpected step at {i}")
        clock += run.steps[i]
        actual = int(update.more["c"])
        if actual != clock:
            changes.append(f"{{{i}u, {actual}}}")
            clock = actual
        clocks.append(clock)
    if not 1 <= len(changes) <= 3 or run.at_spawn is None:
        raise ValueError(f"check clocks and spawn for {run.mission}")
    measured = replace(run, clocks=clocks, states=[run.at_spawn])
    state = ep.detail_states(measured, lines, [len(lines)])[len(lines)]
    rows = [f'    {{"{run.mission}", {kind}, {seed}u, {len(lines)}u, {run.at_load:#010x}u, '
            f'{after_load:#010x}u, {run.at_spawn:#010x}u,',
            '     {' + ', '.join(changes) + '},',
            f'     "{state}", {{']
    for n in expected:
        us, image = scenes[n]
        count, digest = order[n]
        rows.append(f'        {{{n}u, {us}u, {count}u, "{digest}", "{image}"}},')
    return "\n".join(rows + ["    }},"])


def header() -> str:
    return "\n\n".join(["/* tools/emulate_polygons.py, GOG 1.0. Numeric controls and SHA-256 only. */",
                         *(controls(*spec) for spec in RUNS), "static const play SAMPLES[] = {"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("--only", help="one case, e.g. Anub02_fight5")
    args = parser.parse_args()
    rows = []
    for kind, seed, frames in RUNS:
        for mission in eg.campaign(args.game):
            if args.only and args.only.casefold() != f"{mission}_{kind}{seed}".casefold():
                continue
            run = eg.Run.new(mission, max(frames) + 1, kind, seed, mouse=False)
            game = Polygons(args.game, run, frames)
            why = game.play()
            if why or game.elsewhere:
                raise ValueError(f"{mission} failed: {why}, other seeds {game.elsewhere}")
            trace = game.recording("original software polygons", 99, seed)
            lines = [line for line in trace.splitlines() if line.startswith("T ")]
            rows.append(reference(run, kind, seed, frames, lines, game.after_load, game.results, game.order))
            del game
            gc.collect()
    if not rows:
        parser.error("no such case")
    print(header(), *rows, "};", sep="\n")


if __name__ == "__main__":
    main()

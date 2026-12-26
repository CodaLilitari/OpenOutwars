#!/usr/bin/env python3
"""Hash GOG software scenes or full frames before Windows text. Needs GOG 1.0 and Unicorn.

    python tools/emulate_picture.py GAME_DIR > picture_golden.h
    python tools/emulate_picture.py GAME_DIR --cockpit > cockpit_golden.h
    python tools/emulate_picture.py GAME_DIR --only Jug01_fight6 --detail low

Uses the existing fight and wild recordings. Counts updates from one and
records the clock used for water. Print only numbers, names and checksums.
The game files are read-only. No framebuffer or snapshot is saved.
"""
from __future__ import annotations

import argparse
import hashlib
import struct
import sys
from collections.abc import Iterator
from dataclasses import replace
from pathlib import Path

import emulate_game as eg

TRACES = Path(__file__).resolve().parents[1] / "traces" / "emulated"
WIDTH, HEIGHT, FULL = 640, 404, 480
TILES, TILE_BYTES = 0x13A6DC8, 84 * 64 * 64
SURFACE, PITCH = 0x1329B14, 0x13FAE50
# Return from each detail key test, the setting it selects and its LOD divisor.
DETAIL = {"low": (0x46D0CE, 0, 2248), "medium": (0x46D0E3, 1, 2248), "high": (0x46D0F8, 2, 4095)}


def cases() -> Iterator[tuple[eg.Small, list[int]]]:
    for name, frames in (("fight", (20, 90, 170, 240)), ("wild", (60, 140, 220))):
        for sample in eg.Small.read((TRACES / (name + ".txt")).read_text(encoding="ascii")):
            yield sample, [n for n in frames if n <= len(sample.moves) and sample.moves[n - 1] >= 0]


class Picture(eg.Game):
    """The software renderer covers each pixel at most once. The HUD normally
    goes first. To compare the whole scene, including what the panel hides,
    restore the untouched coverage bits and the requested background colour
    just before buckets_draw submits its first polygon. Let the game run all
    the HUD logic including its random draws. With --cockpit the original draws
    the whole frame normally, with only the DirectDraw colour fill supplied
    here. Read before the separate GDI pass.
    """

    def __init__(self, path: Path, sample: eg.Small, frames: list[int], cockpit: bool = False,
                 detail: str | None = None):
        super().__init__(path, replace(sample.run, keys=sample.run.keys[:max(frames)]))
        self.wanted = frames
        self.cockpit = cockpit
        self.detail, self.pressed = detail, False
        if detail is not None:
            self.watch(DETAIL[detail][0], self.detail_key)
        self.water_frame = -1
        self.results: dict[int, tuple[int, str]] = {}
        self.when: int | None = None
        self.tiles: bytes | None = None
        self.fill: tuple[int, int] | None = None
        self.pixels = 0
        self.watch(0x4D4F11, self.water)    # time_now_us, before conversion to two angles
        self.watch(0x4F9FBA, self.empty)    # return from sw_tiles_begin
        self.watch(0x4F3300, self.begin)    # after locking the software surface
        self.watch(0x4F332A, self.end)      # before unlocking it

    def detail_key(self) -> None:
        # Let the original handle a single press before the first picture.
        if self.in_mission and not self.pressed:
            self.pressed = True
            self.set_reg("eax", 1)

    def check_detail(self) -> None:
        if self.detail is not None and (not self.pressed or
                (self.r32(0x52D1D4), self.r32(0x52D21C)) != DETAIL[self.detail][1:]):
            raise ValueError(f"could not verify {self.detail} detail")

    def water(self) -> None:
        self.water_frame = len(self.lines)
        self.when = self.reg("eax")

    def c_Surface_Blt(self, this, rect, src, part, flags, fx):
        # DirectDraw DDBLT_COLORFILL, from 0x47A9CB through display_fill_rect.
        if (flags & 0x400 and rect and fx and self.in_mission
                and self.mu.mem_read(rect, 16) == struct.pack("<4i", 0, 0, WIDTH, HEIGHT)):
            self.fill = self.surfaces[this][2], self.r32(fx + 0x50)
            if self.cockpit and len(self.lines) in self.wanted:
                self.mu.mem_write(self.fill[0], struct.pack("<H", self.fill[1]) * (WIDTH * HEIGHT))
        return 0

    def empty(self) -> None:
        if not self.cockpit and len(self.lines) in self.wanted:
            self.tiles = bytes(self.mu.mem_read(TILES, TILE_BYTES))

    def begin(self) -> None:
        if len(self.lines) not in self.wanted:
            return
        self.check_detail()
        self.pixels = self.r32(SURFACE)
        if not self.pixels or self.r32(PITCH) != WIDTH * 2 or not self.fill or self.fill[0] != self.pixels:
            raise ValueError("missing software surface or clear")
        if not self.cockpit:
            if self.tiles is None:
                raise ValueError("missing initial tile masks")
            self.mu.mem_write(self.pixels, struct.pack("<H", self.fill[1]) * (WIDTH * HEIGHT))
            self.mu.mem_write(TILES, self.tiles)
        self.tiles = self.fill = None

    def end(self) -> None:
        if not self.pixels:
            return
        n = len(self.lines)
        if self.when is None or self.water_frame != n or n in self.results:
            raise ValueError(f"missing water time or repeated frame {n}")
        rgb565 = self.mu.mem_read(self.pixels, 2 * WIDTH * (FULL if self.cockpit else HEIGHT))
        self.results[n] = self.when, hashlib.sha256(rgb565).hexdigest()
        self.pixels = 0
        self.when = None


def measure(path: Path, sample: eg.Small, frames: list[int], cockpit: bool = False,
            detail: str | None = None) -> list[str]:
    game = Picture(path, sample, frames, cockpit, detail)
    why = game.play()
    if why or game.elsewhere or list(game.results) != frames:
        raise ValueError(f"{sample.name} frames {list(game.results)}, RNG resets {game.elsewhere}, {why or ''}")
    # Reject a picture from a different play, even with the same mission name.
    lines = [line for line in game.recording("test", sample.driver, 0).splitlines() if line.startswith("T ")]
    if [eg.line_hash(line) for line in lines] != sample.hashes[:max(frames)]:
        raise ValueError(f"{sample.name} differs from the recording")
    return [f'{{"{sample.name}", {n}u, {when}u, "{digest}"}},'
            for n, (when, digest) in game.results.items()]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("game_dir", type=Path)
    parser.add_argument("--only", help="exact name of one recording")
    parser.add_argument("--cockpit", action="store_true", help="include the instrument panel and sights")
    parser.add_argument("--detail", choices=DETAIL, help="press a detail key once at mission start")
    args = parser.parse_args()
    mode = " --cockpit" if args.cockpit else ""
    if args.detail:
        mode += " --detail " + args.detail
    print("/* tools/emulate_picture.py" + mode + ", GOG 1.0. Recording, updates, water time (us), SHA-256 of RGB565LE. */")
    count = 0
    for sample, frames in cases():
        if args.only and args.only != sample.name:
            continue
        print(sample.name, file=sys.stderr, flush=True)
        print("\n".join(measure(args.game_dir, sample, frames, args.cockpit, args.detail)), flush=True)
        count += len(frames)
    if not count:
        parser.error("no matching recordings")


if __name__ == "__main__":
    main()

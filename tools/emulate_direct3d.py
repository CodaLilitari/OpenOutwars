#!/usr/bin/env python3
"""What GOG 1.0 gives to its Direct3D card for a scene. Needs GOG 1.0 and Unicorn.

    python tools/emulate_direct3d.py GAME_DIR > direct3d_golden.h
    python tools/emulate_direct3d.py GAME_DIR --only Jug01_fight6 --out DIR

Plays the recordings of emulate_picture.py with a card that draws nothing. The
game finds it, sets it up and loads its textures on its own. Only the registry's
"Renderer" is told to it. Each scene becomes a text with one polygon in a line,
in the order of drawing:

    TEXTURE FOG FILTER BLEND CORNER CORNER CORNER...

TEXTURE is the beginning of the SHA-256 of its width, its height (16 bits each)
and its dots as the card has them, or "-". FOG is 0 or 1. FILTER is 1 for the
nearest dot, 2 for linear. BLEND has the two factors as Direct3D counts them, or
"-". A corner is its D3DTLVERTEX in eight hexadecimal words. What the card does
not look at is 0.

The header holds the SHA-256 of each text. --out writes the texts themselves and
the whole recordings. With OW_POLYGONS_OUT=DIR in the environment test_recordings
writes the same texts for the port, so that diff names the polygon.
--jobs plays several at once. The game files are read-only.
"""
from __future__ import annotations

import argparse
import hashlib
import multiprocessing
import struct
import sys
from dataclasses import replace
from pathlib import Path

import emulate_game as eg
import emulate_picture
import win32_emulator as win

# The first word of what the game asks an object for
DIRECT3D_2, TEXTURE_2 = 0x6AAE1EC1, 0x93281502
DIRECT3D = """QueryInterface 3 AddRef 1 Release 1 EnumDevices 3 CreateLight 3 CreateMaterial 3 CreateViewport 3
FindDevice 3 CreateDevice 4"""
MATERIAL = "QueryInterface 3 AddRef 1 Release 1 SetMaterial 2 GetMaterial 2 GetHandle 3"
VIEWPORT = """QueryInterface 3 AddRef 1 Release 1 Initialize 2 GetViewport 2 SetViewport 2 TransformVertices 5
LightElements 3 SetBackground 2 GetBackground 3 SetBackgroundDepth 2 GetBackgroundDepth 3 Clear 4 AddLight 2
DeleteLight 2 NextLight 4 GetViewport2 2 SetViewport2 2"""
CARD = """QueryInterface 3 AddRef 1 Release 1 GetCaps 3 SwapTextureHandles 3 GetStats 2 AddViewport 2 DeleteViewport 2
NextViewport 4 EnumTextureFormats 3 BeginScene 1 EndScene 1 GetDirect3D 2 SetCurrentViewport 2 GetCurrentViewport 2
SetRenderTarget 3 GetRenderTarget 2 Begin 4 BeginIndexed 6 Vertex 2 Index 2 End 2 GetRenderState 3 SetRenderState 3
GetLightState 3 SetLightState 3 SetTransform 3 GetTransform 3 MultiplyTransform 3 DrawPrimitive 6
DrawIndexedPrimitive 8 SetClipStatus 2 GetClipStatus 2"""
TEXTURE = "QueryInterface 3 AddRef 1 Release 1 GetHandle 3 PaletteChanged 3 Load 2"
# Its texture formats: bits, red, green, blue, alpha. The game takes the third.
FORMATS = ((8, 0, 0, 0, 0), (16, 0xF800, 0x7E0, 0x1F, 0), (16, 0x7C00, 0x3E0, 0x1F, 0x8000),
           (16, 0xF00, 0xF0, 0xF, 0xF000))
# What it can do, by the place in D3DDEVICEDESC: RGB, fog at the corners, smooth colours and transparency,
# textures in perspective with transparency, both filters, modulation with and without alpha, 1 to 2,048 dots.
# For a card of that time with 256 at most, the game would shrink its few textures of 512.
CAN = {0x08: 2, 0x6C: 0x81, 0x74: 0x1FFF, 0x78: 0x1FFF, 0x80: 0x1008, 0x84: 7, 0x88: 3, 0x8C: 0xA,
       0xAC: 1, 0xB0: 1, 0xB4: 2048, 0xB8: 2048}
HANDLE, FILTER, FROM, TO, MIX, FOG, FOG_COLOUR = 1, 17, 19, 20, 27, 28, 34   # D3DRENDERSTATETYPE
FAN, CORNERS = 6, 3                 # D3DPT_TRIANGLEFAN, D3DVT_TLVERTEX


class Card(eg.Game):
    def __init__(self, path: Path, sample: eg.Small, frames: list[int]):
        super().__init__(path, replace(sample.run, keys=sample.run.keys[:max(frames)]))
        self.wanted, self.results, self.texts = frames, {}, {}
        self.tables: dict[str, int] = {}
        self.states: dict[int, int] = {}
        self.kept: dict[int, int] = {}          # the surface of a texture
        self.handles: dict[int, int] = {}       # and of a handle
        self.said: dict[int, str] = {}
        self.draws: list[str] | None = None
        self.draw_at, self.target = 0, 0
        self.when: int | None = None
        for at in (0x4EE59A, 0x46D59D):         # ddraw_init and settings_load find the game's key in the registry
            self.watch(at, lambda: self.set_reg("eax", 0))
        self.watch(0x4D4F11, lambda: setattr(self, "when", self.reg("eax")))    # as in emulate_picture.py
        self.watch(0x47AAD2, self.scene_begins)     # around buckets_draw, before the instruments
        self.watch(0x47AAD7, self.scene_ends)

    def new_object(self, kind: str, methods: str) -> int:
        """There are hundreds of textures, so one table serves them all."""
        if kind not in self.tables:
            at = super().new_object(kind, methods)
            self.tables[kind] = self.r32(at)
            return at
        at = self.alloc(16)
        self.w32(at, self.tables[kind])
        return at

    # ---- the game sets it up ----

    def w_RegQueryValueExA(self, key, name, unused, kind, at, size):
        if self.text(name) != "Renderer":
            return super().w_RegQueryValueExA(key, name, unused, kind, at, size)
        self.w32(at, 1)
        return 0

    def c_Draw_QueryInterface(self, this, which, out):
        if self.r32(which) != DIRECT3D_2:
            return super().c_Draw_QueryInterface(this, which, out)
        self.w32(out, self.new_object("Direct3D", DIRECT3D))
        return 0

    def c_Direct3D_CreateMaterial(self, this, out, outer):
        self.w32(out, self.new_object("Material", MATERIAL))
        return 0

    def c_Material_GetHandle(self, this, card, out):
        self.w32(out, 1)
        return 0

    def c_Direct3D_CreateViewport(self, this, out, outer):
        self.w32(out, self.new_object("Viewport", VIEWPORT))
        return 0

    def c_Direct3D_CreateDevice(self, this, which, surface, out):
        self.target = surface
        self.states = {FILTER: 1, FROM: 2, TO: 1}
        self.w32(out, self.new_object("Card", CARD))
        return 0

    def c_Card_GetCaps(self, this, hardware, software):
        for at, value in CAN.items():
            self.w32(hardware + at, value)
        return 0

    def c_Card_GetRenderTarget(self, this, out):
        self.w32(out, self.target)
        return 0

    def c_Card_EnumTextureFormats(self, this, back, user):
        calls = []
        for bits, *masks in FORMATS:
            at = self.alloc(108)
            flags = 0x60 if bits == 8 else 0x41 if masks[3] else 0x40   # DDPF_RGB, and a palette or alpha
            self.put(at, "<2I", 108, 0x1000)
            self.put(at + 0x48, "<8I", 32, flags, 0, bits, *masks)
            calls.append((back, at, user))
        return win.Calls(calls)

    def c_Card_SetRenderState(self, this, which, value):
        self.states[which] = value
        return 0

    # ---- its textures ----

    def c_Draw_CreateSurface(self, this, like, out, outer):
        self.draw_at = this
        return super().c_Draw_CreateSurface(this, like, out, outer)

    def c_Surface_GetDDInterface(self, this, out):
        self.w32(out, self.draw_at)
        return 0

    def c_Surface_QueryInterface(self, this, which, out):
        if self.r32(which) != TEXTURE_2:
            return super().c_Surface_QueryInterface(this, which, out)
        at = self.new_object("Texture", TEXTURE)
        self.kept[at] = this
        self.w32(out, at)
        return 0

    def c_Texture_GetHandle(self, this, card, out):
        handle = 0x1000 + len(self.handles)
        self.handles[handle] = self.kept[this]
        self.w32(out, handle)
        return 0

    def dots(self, surface: int) -> bytes:
        width, height, pixels, _ = self.surfaces[surface]
        return bytes(self.mu.mem_read(pixels, 2 * width * height))

    def c_Texture_Load(self, this, other):
        self.mu.mem_write(self.surfaces[self.kept[this]][2], self.dots(self.kept[other]))
        return 0

    def texture(self, handle: int) -> str:
        if not handle:
            return "-"
        if handle not in self.said:
            surface = self.handles[handle]
            size = struct.pack("<2H", *self.surfaces[surface][:2])
            self.said[handle] = hashlib.sha256(size + self.dots(surface)).hexdigest()[:16]
        return self.said[handle]

    # ---- a scene ----

    def scene_begins(self) -> None:
        self.draws = [] if len(self.lines) in self.wanted else None

    def c_Card_DrawPrimitive(self, this, shape, kind, at, count, flags):
        if self.draws is None:
            return 0
        if shape != FAN or kind != CORNERS:
            raise ValueError(f"shape {shape} of kind {kind} in the scene")
        s = self.states
        handle, fog = s.get(HANDLE, 0), s.get(FOG, 0)
        corners = []
        for i in range(count):
            words = list(struct.unpack("<8I", self.mu.mem_read(at + 32 * i, 32)))
            if not fog:
                words[5] = 0
            if not handle:
                words[6:] = 0, 0
            corners.append(",".join(f"{w:08x}" for w in words))
        blend = f"{s[FROM]}:{s[TO]}" if s.get(MIX) else "-"
        self.draws.append(" ".join((self.texture(handle), str(fog), str(s[FILTER] if handle else 0), blend, *corners)))
        return 0

    def scene_ends(self) -> None:
        if self.draws is None:
            return
        n = len(self.lines)
        if self.when is None or n in self.results:
            raise ValueError(f"missing water time or repeated frame {n}")
        self.texts[n] = "\n".join(self.draws) + "\n"
        digest = hashlib.sha256(self.texts[n].encode("ascii")).hexdigest()
        self.results[n] = self.when, len(self.draws), self.states[FOG_COLOUR], digest
        self.draws = self.when = None


def measure(path: Path, sample: eg.Small, frames: list[int], out: Path | None = None) -> list[str]:
    game = Card(path, sample, frames)
    why = game.play()
    if why or game.elsewhere or list(game.results) != frames:
        raise ValueError(f"{sample.name} frames {list(game.results)}, RNG resets {game.elsewhere}, {why or ''}")
    text = game.recording(f"with its card under emulation (tools/emulate_direct3d.py), {sample.name}", sample.driver, 0)
    lines = [line for line in text.splitlines() if line.startswith("T ")]
    if [eg.line_hash(line) for line in lines] != sample.hashes[:max(frames)]:
        raise ValueError(f"{sample.name} differs from the recording")
    if out:
        out.mkdir(parents=True, exist_ok=True)
        (out / f"{sample.name}.owtr").write_text(text, encoding="utf-8", newline="\n")
        for n, polygons in game.texts.items():
            (out / f"{sample.name}_{n}.polygons").write_text(polygons, encoding="ascii", newline="\n")
    return [f'{{"{sample.name}", {n}u, {when}u, {count}u, {fog:#08x}u, "{digest}"}},'
            for n, (when, count, fog, digest) in game.results.items()]


def _measure(job: tuple) -> list[str]:
    print(job[1].name, file=sys.stderr, flush=True)
    return measure(*job)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("game_dir", type=Path)
    parser.add_argument("--only", help="exact name of one recording")
    parser.add_argument("--out", type=Path, help="keep the whole recordings and the polygons there")
    parser.add_argument("--jobs", type=int, default=1, help="play so many at once")
    args = parser.parse_args()
    jobs = [(args.game_dir, sample, frames, args.out)
            for sample, frames in emulate_picture.cases() if args.only in (None, sample.name)]
    if not jobs:
        parser.error("no matching recordings")
    print("/* tools/emulate_direct3d.py, GOG 1.0. Recording, updates, water time (us), polygons, fog colour, "
          "SHA-256 of their text. */")
    with multiprocessing.Pool(args.jobs) as pool:
        for lines in pool.imap(_measure, jobs, 1):
            print("\n".join(lines), flush=True)


if __name__ == "__main__":
    main()

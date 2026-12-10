#!/usr/bin/env python3
"""Read .mc motion files, the marine animations in motion.ff.

    python tools/mc_tool.py path/to/mwalk1.mc [more.mc ...]      summary per file
    python tools/mc_tool.py --frames path/to/mwalk1.mc           every frame as CSV
    python tools/mc_tool.py --sets path/to/outwars.exe           the game's 30 motion sets
    python tools/mc_tool.py --bvh out.bvh --model scout_fa.dpc fwait7.mc
        export a BioVision file: the model's 15 bones, posed as the game poses
        them (channels 3, 4 and 8, which no bone uses, are dropped)

Layout, after the game's loader (motion_read_named, 0x415CD8 in outwars.exe):

  * a u32 frame count;
  * per frame, 19 vectors of three i16 and 2 padding bytes (always F7 BF,
    leftover memory from the Windows 95 tool that wrote them).

Vector 0 is the root's position. The game subtracts 578.56 from its y as it
loads, truncating toward zero. Vectors 1-18 are rotations in 4096ths of a
turn. The one .prn file in motion.ff is the source of fwait7.mc: the motion
part of a BioVision file, 57 numbers a frame, the root's position and then 18
rotations in degrees, each given as Z, X, Y. Each .mc rotation is
(-X, -Y, -Z) of the .prn's, and the root's height is 21.3 times the .prn's.
Channel c drives the transform node whose bone number (u16 at +0x34) is c.

Sampling, after motion_channel_sample (0x415134) and motion_advance
(0x41580C): the loader gives every channel 2 ticks per frame. At actor time
t (eighth-ticks scaled by the actor's speed divisor, 8 by default) the frame
is t // ticks_per_frame and the fraction (t % ticks_per_frame) /
ticks_per_frame interpolates linearly to the next frame, each angle taking
the shortest way round the 4096-step turn and the result wrapped back into
[-2048, 2048). At the end the next frame wraps to 0 when the motion loops
(the root record's byte at +0x17C, set by .mc loads) and clamps otherwise.
While t is negative (motion_start sets it to -|blend|) each channel instead
blends 35% of the way to frame 0 per advance (0x414FE0), and the root
position averages halfway to frame 0's.

Standard library only; read-only.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

VECTORS = 19
ROOT_Y_OFFSET = -578.56       # added to the root's y on load (the double at 0x520690)


class Motion:
    def __init__(self, data: bytes):
        if len(data) < 4:
            raise ValueError("too short for a .mc file")
        self.frame_count = struct.unpack_from("<I", data, 0)[0]
        expected = 4 + self.frame_count * VECTORS * 8
        if len(data) < expected:
            raise ValueError(f"{self.frame_count} frames need {expected} bytes, the file has {len(data)}")
        # The game reads only the frames the count names; fstand2.mc carries one more.
        self.extra_bytes = len(data) - expected
        self.frames = []
        for f in range(self.frame_count):
            base = 4 + f * VECTORS * 8
            self.frames.append([struct.unpack_from("<3h", data, base + 8 * i) for i in range(VECTORS)])

    def root(self, f: int) -> tuple[int, int, int]:
        """The root's position in frame f, as the game holds it after loading."""
        x, y, z = self.frames[f][0]
        return x, int(y + ROOT_Y_OFFSET), z

    def degrees(self, f: int, channel: int) -> tuple[float, float, float]:
        """Rotation channel 1-18 of frame f, in degrees."""
        return tuple(v * 360 / 4096 for v in self.frames[f][channel])


def skeleton(model_path: str):
    """The marine bones of a .dpc model as a BVH hierarchy, in skeleton
    (Y-up) space below the bone-0 fixer node: [(bone, parent bone or 0,
    offset)] in hierarchy order, root (bone 1) first. Offsets are each
    bone's bind-pose displacement from its parent bone, in the parent's
    bind orientation, composed the way dpc_tool.instances composes them
    (needs tools/dpc_tool.py beside this file)."""
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import dpc_tool

    d = dpc_tool.Dpc(Path(model_path).read_bytes())
    b = d.data

    def bone_of(o):
        return struct.unpack_from("<H", b, o + 0x34)[0] if b[o] == 5 else None

    # Find the fixer (the bone-0 transform node), then walk below it.
    fixer = next((o for o, op in d.nodes.items() if op == 5 and bone_of(o) == 0), None)
    if fixer is None:
        return []
    ident = dpc_tool.IDENTITY
    # node -> (rotation, translation, scale, shift, parent bone)
    world = {}
    stack = [(c, ident, (0.0, 0.0, 0.0), 1.0, d.u32(0x10), 0)
             for c in reversed(d.children(fixer))]
    bones = {}
    order = []
    while stack:
        o, rot, move, scale, shift, parent_bone = stack.pop()
        op = b[o]
        bone = bone_of(o) if op == 5 else None
        kids = d.children(o) if op not in (0,) else []
        if op == 2:
            kids = [min(d.lod_bands(o))[2]]
        elif op == 3:
            kids = kids[b[o + 0x0C]:b[o + 0x0C] + 1]
        elif op == 9:
            kids = kids[b[o + 0x07]:b[o + 0x07] + 1]
        elif op == 11:
            kids = kids[1:]
        elif op == 12:
            child_shift = struct.unpack_from("<H", b, o + 4)[0]
            scale *= 2.0 ** (shift - child_shift)
            shift = child_shift
        elif op == 4:
            t = struct.unpack_from("<3i", b, o + 4)
            move = tuple(m + scale * r for m, r in zip(move, dpc_tool.mat_vec(rot, t)))
        elif op == 5:
            m = tuple(v / 4096 for v in struct.unpack_from("<9i", b, o + 4))
            local = tuple(tuple(m[j * 3 + i] for j in range(3)) for i in range(3))
            t = struct.unpack_from("<3i", b, o + 0x28)
            move = tuple(mm + scale * r for mm, r in zip(move, dpc_tool.mat_vec(rot, t)))
            rot = dpc_tool.mat_mul(rot, local)
        if bone:
            bones[bone] = (parent_bone, rot, move, scale)
            order.append(bone)
            parent_bone = bone
        world[o] = (rot, move, scale)
        stack.extend((k, rot, move, scale, shift, parent_bone) for k in reversed(kids))

    def inv3(m):
        # rotations here are orthonormal up to fixed-point rounding
        return tuple(tuple(m[j][i] for j in range(3)) for i in range(3))

    out = []
    for bone in order:
        parent, rot, move, scale = bones[bone]
        if parent == 0:
            offset = move
        else:
            prot, pmove, pscale = bones[parent][1], bones[parent][2], bones[parent][3]
            delta = tuple((move[i] - pmove[i]) / pscale for i in range(3))
            offset = dpc_tool.mat_vec(inv3(prot), delta)
        out.append((bone, parent, offset))
    return out


def write_bvh(motion: Motion, bones, frame_time: float = 1 / 30) -> str:
    """A BVH of this motion on the given skeleton. Rotations use BVH's
    Z, X, Y order with the .prn's signs (-z, -x, -y of the file's angles),
    which is the rotation motion_apply applies. Successive Euler keys
    follow the game's signed shortest arc before conversion to BVH signs.
    The root position includes the game's load-time height offset. Frame time is written
    as 1/30 s: the loader's 2 ticks per frame against the per-frame tick
    delta motion_advance's callers pass in (from 0x4CC53C at 0x4713E3),
    whose rate is not yet traced, so scale on import if that proves wrong."""
    by_parent = {}
    for bone, parent, offset in bones:
        by_parent.setdefault(parent, []).append((bone, offset))
    lines = ["HIERARCHY"]
    channel_order = []

    def emit(bone, offset, depth):
        channel_order.append(bone)
        pad = "\t" * depth
        kind = "ROOT" if depth == 0 else "JOINT"
        lines.append(f"{pad}{kind} bone{bone}")
        lines.append(f"{pad}{{")
        lines.append(f"{pad}\tOFFSET {offset[0]:.4f} {offset[1]:.4f} {offset[2]:.4f}")
        ch = "Xposition Yposition Zposition " if depth == 0 else ""
        lines.append(f"{pad}\tCHANNELS {6 if depth == 0 else 3} {ch}Zrotation Xrotation Yrotation")
        kids = by_parent.get(bone, [])
        for cb, coff in kids:
            emit(cb, coff, depth + 1)
        if not kids:
            end = offset if any(offset) else (0.0, 100.0, 0.0)
            lines.append(f"{pad}\tEnd Site")
            lines.append(f"{pad}\t{{")
            lines.append(f"{pad}\t\tOFFSET {end[0]:.4f} {end[1]:.4f} {end[2]:.4f}")
            lines.append(f"{pad}\t}}")
        lines.append(f"{pad}}}")

    root = bones[0]
    emit(root[0], (0.0, 0.0, 0.0), 0)

    lines.append("MOTION")
    lines.append(f"Frames: {motion.frame_count}")
    lines.append(f"Frame Time: {frame_time:.6f}")
    previous = {}
    for f in range(motion.frame_count):
        rx, ry, rz = motion.root(f)
        cells = [f"{rx:.4f}", f"{ry:.4f}", f"{rz:.4f}"]
        for bone in channel_order:
            angles = motion.frames[f][bone]
            if f:
                # Work in game units: an exact half turn is -2048, before
                # reversing the signs to match the BVH rotation channels.
                angles = tuple(last + ((raw - last + 2048) % 4096 - 2048)
                               for raw, last in zip(angles, previous[bone]))
            previous[bone] = angles
            x, y, z = angles
            cells.extend(f"{-a * 360 / 4096:.4f}" for a in (z, x, y))
        lines.append(" ".join(cells))
    return "\n".join(lines) + "\n"


def motion_sets(exe: bytes) -> list[tuple[str, str]]:
    """The 30 (male, female) motion names from the GOG 1.0 exe's tables at 0x5278E0 and 0x527958."""
    import pefile                                            # only needed here
    pe = pefile.PE(data=exe)
    image_base = pe.OPTIONAL_HEADER.ImageBase

    def string_at(va: int) -> str:
        raw = pe.get_data(va - image_base, 64)
        return raw[:raw.index(b"\0")].decode("latin-1").replace("motion\\", "")

    tables = [struct.unpack_from("<30I", pe.get_data(t - image_base, 120)) for t in (0x5278E0, 0x527958)]
    return [(string_at(m), string_at(f)) for m, f in zip(*tables)]


def main(argv: list[str]) -> int:
    args = argv[1:]
    if args[:1] == ["--bvh"] and len(args) == 5 and args[2] == "--model":
        out, model, mc = args[1], args[3], args[4]
        bones = skeleton(model)
        if not bones or bones[0][0] != 1:
            print(f"{model}: no bone-1 root found", file=sys.stderr)
            return 1
        motion = Motion(Path(mc).read_bytes())
        Path(out).write_text(write_bvh(motion, bones), encoding="ascii")
        dropped = [c for c in range(1, VECTORS) if c not in {b for b, _, _ in bones}]
        print(f"wrote {out}: {motion.frame_count} frames, {len(bones)} joints"
              + (f", channels {dropped} drive no bone and were dropped" if dropped else ""))
        return 0
    if args[:1] == ["--sets"] and len(args) == 2:
        for i, (male, female) in enumerate(motion_sets(Path(args[1]).read_bytes())):
            print(f"  {i:2d}  {male:12s} {female}")
        return 0
    if args[:1] == ["--frames"] and len(args) == 2:
        m = Motion(Path(args[1]).read_bytes())
        print("frame,root_x,root_y,root_z," + ",".join(f"r{c}_x,r{c}_y,r{c}_z" for c in range(1, VECTORS)))
        for f in range(m.frame_count):
            cells = list(m.root(f)) + [v for c in range(1, VECTORS) for v in m.frames[f][c]]
            print(f"{f}," + ",".join(str(v) for v in cells))
        return 0
    if not args or args[0].startswith("--"):
        print(__doc__)
        return 2
    status = 0
    for p in args:
        try:
            m = Motion(Path(p).read_bytes())
        except (ValueError, struct.error) as e:
            print(f"{p}: ERROR {e}", file=sys.stderr)
            status = 1
            continue
        ys = [m.root(f)[1] for f in range(m.frame_count)]
        moves = any(m.frames[f][0][0] or m.frames[f][0][2] for f in range(m.frame_count))
        extra = f", {m.extra_bytes} bytes after the last frame" if m.extra_bytes else ""
        print(f"{Path(p).name}: {m.frame_count} frames, root height {min(ys)} to {max(ys)}"
              + (", root moves sideways" if moves else "") + extra)
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv))

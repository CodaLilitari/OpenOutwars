#!/usr/bin/env python3
"""Read .dpc model databases (the structs/ environments and the models in units.ff).

    python tools/dpc_tool.py path/to/rag01.dpc [more.dpc ...]     summary per file
    python tools/dpc_tool.py --ids path/to/rag01.dpc              switch and volume ids
    python tools/dpc_tool.py --check Mission.mis path/to/structs  check a mission's ids
    python tools/dpc_tool.py --obj out.obj path/to/rag01.dpc      export the meshes as OBJ, with
                                                                  textures when rag01.tpc is beside it

The layout follows the Mission Builder's own loader (builder:0x40A230), which
reads a .dpc to learn its special id, and the hierarchy walker it calls
(builder:0x409E30), which fixes up every pointer in the file:

  * +0x00 magic "DCPM", +0x04 version 0x43, +0x08 a Unix timestamp;
  * +0x0C a base address (0x80019C40 in every shipped file). Pointers in the
    file are addresses as if the file were loaded there, so a pointer's file
    offset is (pointer - base) rounded down to 4;
  * +0x14 a pointer to the root list: a u32 count, then pointers to nodes.

Each node starts with an opcode byte (0 to 15; 10 and 14 are invalid) and a
second byte that the Builder overwrites as a "visited" mark. Most nodes keep
a u16 special id at +2. The walker knows where each opcode keeps its count
and its child pointers; LAYOUT below copies that. The first root node is a
group (opcode 1) whose id is the file's special id: 1 for an environment,
2810 for flag_blu.dpc.

The renderer (sub_4DDB1C in the game) walks the same hierarchy. A group
(opcode 1) holds a bounding sphere; opcode 2 picks a level of detail by
distance (see Dpc.lod_bands); opcode 3 shows one frame of an animation; opcode 4 translates its
children and opcode 5 rotates and translates them (a 3x3 matrix in 4.12 fixed
point, stored by columns, then a translation); opcode 9 shows the child its
state picks; opcode 11 (a zone) draws its inside child at +0x0C when the
camera is inside one of its volumes and its outside child at +0x08
otherwise; opcode 12 rescales its children by a power of 2 (its u16 shift
at +4 against its parent's; the header's shift at +0x10 is the root's).
Opcode 0 is a mesh: a vertex array (x, y, z as i16, then 2 zero
bytes), a table of vertex normals for its smooth-shaded polygons, and a list
of polygons. +z is up.

A polygon record (drawn by sub_4D4EA4) starts with the number of texture
coordinates it has (0, 3 or 4; bit 7 set when its texture repeats), how
many colour words it holds (1, or 3 for one per corner), its length in
words and the size of its PlayStation GPU packet; then four vertex indices, its normal (i16 x 3, 4.12 fixed point), a
type in the low 3 bits of +0x12 (3 a triangle, 4 a quad, 0 a sprite, 1 a
sprite stretched between two vertices), and at +0x13 where its corner data
starts. At +0x18 comes the colour (0x00RRGGBB) under the GPU command byte:
bit 4 smooth (Gouraud) shading, bit 2 textured, bit 1 semi-transparent. A
textured polygon has one (u, v) pair of u16 per corner, in texels, then a
word whose bits 0-8 name a texture in the paired .tpc (tools/tpc_tool.py)
and bits 12-13 its blend mode. A repeating texture's coordinates run past
its edge, and a PlayStation texture-window word (0xE2...) follows. A smooth
polygon with one colour word has a u16 per corner indexing the mesh's
normal table. A polygon's vertices go round its edge clockwise about the
stored normal.

Missions name parts of their environment by special id: a destructable
trigger and a switch action name an opcode-9 node, which has child groups;
a unit's "touches volume" trigger names an opcode-13 node. Several nodes can
share an id; the switch action's instance number tells them apart.

Standard library only; read-only.
"""
from __future__ import annotations

import collections
import math
import struct
import sys
from pathlib import Path

# opcode -> (count offset, count size, first pointer offset, how the pointers lead on)
#   "children": the pointers are child nodes
#   "records":  the pointers lead to records whose +8 is a child node
#   "pair":     two child nodes at +8 and +0xC
#   None:       no children
LAYOUT = {
    0: None, 6: None, 7: None, 8: None, 13: None,
    1: (0x14, 1, 0x18, "children"),       # group
    2: (0x10, 4, 0x14, "records"),
    3: (0x0B, 1, 0x20, "children"),
    4: (0x12, 1, 0x14, "children"),
    5: (0x36, 1, 0x38, "children"),
    9: (0x06, 1, 0x10, "children"),       # switch: a destructable or switchable part
    11: (None, None, None, "pair"),
    12: (0x06, 2, 0x08, "children"),
    15: (0x0A, 1, 0x0C, "children"),
}
SWITCH, VOLUME = 9, 13


class Dpc:
    def __init__(self, data: bytes):
        if data[:4] != b"DCPM":
            raise ValueError("not a .dpc file (no DCPM magic)")
        self.data = data
        self.version, self.timestamp, self.base = struct.unpack_from("<III", data, 4)
        roots = self.at(self.u32(0x14))
        self.roots = [self.at(p) for p in struct.unpack_from(f"<{self.u32(roots)}I", data, roots + 4)]
        self.nodes = self.walk()

    def u32(self, o: int) -> int:
        return struct.unpack_from("<I", self.data, o)[0]

    def at(self, pointer: int) -> int:
        o = (pointer - self.base) & ~3
        if not 0 <= o < len(self.data):
            raise ValueError(f"pointer {pointer:#x} is outside the file")
        return o

    def children(self, o: int) -> list[int]:
        op = self.data[o]
        if op not in LAYOUT:
            raise ValueError(f"bad hierarchy opcode {op} at {o:#x}")
        lay = LAYOUT[op]
        if lay is None:
            return []
        count_at, size, first, how = lay
        if how == "pair":
            return [self.at(self.u32(o + 8)), self.at(self.u32(o + 0xC))]
        count = struct.unpack_from({1: "<B", 2: "<H", 4: "<I"}[size], self.data, o + count_at)[0]
        pointers = struct.unpack_from(f"<{count}I", self.data, o + first)
        if how == "records":
            return [self.at(self.u32(self.at(p) + 8)) for p in pointers]
        return [self.at(p) for p in pointers]

    def lod_bands(self, o: int) -> list[tuple[int, int, int]]:
        """A level of detail's records, in file order: (near, far, child offset).

        render_hierarchy (0x4DDE3F) draws the first record with near <= d < far,
        where d is the camera's squared distance from the centre at +4 in
        units of 2^shift, divided by the detail level's divisor (0x52D21C) as
        a whole number and then multiplied by 4096.
        """
        count = self.u32(o + 0x10)
        bands = []
        for p in struct.unpack_from(f"<{count}I", self.data, o + 0x14):
            r = self.at(p)
            far, near = struct.unpack_from("<II", self.data, r)
            bands.append((near, far, self.at(self.u32(r + 8))))
        return bands

    def walk(self) -> dict[int, int]:
        """Every node reachable from the roots, in file order: offset -> opcode."""
        seen: dict[int, int] = {}
        stack = list(reversed(self.roots))
        while stack:
            o = stack.pop()
            if o in seen:
                continue
            seen[o] = self.data[o]
            stack.extend(reversed(self.children(o)))
        return dict(sorted(seen.items()))

    def special_id(self, o: int) -> int:
        return struct.unpack_from("<H", self.data, o + 2)[0]

    def node_shifts(self) -> dict[int, int]:
        """Each node's coordinate shift: the header's (+0x10) at the roots,
        reset by every scale node (opcode 12) for its children."""
        shift: dict[int, int] = {}
        stack = [(r, self.u32(0x10)) for r in reversed(self.roots)]
        while stack:
            o, sh = stack.pop()
            if o in shift:
                continue
            shift[o] = sh
            if self.data[o] == 12:
                sh = struct.unpack_from("<H", self.data, o + 4)[0]
            stack.extend((c, sh) for c in reversed(self.children(o)))
        return shift

    def heightfields(self) -> list[dict]:
        """The opcode-15 collision grids, decoded after heightfield_point_test
        (0x50EE30): header at the node's +0x04 pointer, then row-major cells
        of two diagonal-split triangles (10 x i16: A0 B0 C0 F0 A1 B1 C1 F1
        D0 D1), doubled when the +0x1C two-layer flag is set. Raises
        ValueError when a record's size field disagrees with its grid."""
        out = []
        shifts = self.node_shifts()
        for o, op in self.nodes.items():
            if op != 15:
                continue
            t = self.at(self.u32(o + 4))
            total, w, h, ox, oy, oz = struct.unpack_from("<6i", self.data, t)
            sx, subx, sy, suby = self.data[t + 0x18:t + 0x1C]
            two = bool(self.data[t + 0x1C] & 1)
            cx, cy = w >> (sx + shifts[o]), h >> (sy + shifts[o])
            if total != 0x20 + (cx + 1) * (cy + 1) * 20:
                raise ValueError(f"heightfield at {o:#x}: size field {total} "
                                 f"!= 0x20 + {(cx + 1) * (cy + 1)} cells x 20")
            cells = []
            entry = 40 if two else 20
            for i in range(cx * cy):
                base = t + 0x20 + i * entry
                layers = [struct.unpack_from("<10h", self.data, base + 20 * k)
                          for k in range(2 if two else 1)]
                cells.append(layers)
            out.append({"node": o, "at": t, "extent": (w, h), "origin": (ox, oy, oz),
                        "cell_shift": (sx, sy), "sub_shift": (subx, suby),
                        "cells_x": cx, "cells_y": cy, "two_layers": two,
                        "cells": cells})
        return out

    def ids(self, opcode: int) -> dict[int, list[int]]:
        """Special id -> offsets of the nodes with that opcode, in file order."""
        out: dict[int, list[int]] = collections.defaultdict(list)
        for o, op in self.nodes.items():
            if op == opcode:
                out[self.special_id(o)].append(o)
        return dict(out)


IDENTITY = ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))


def mat_mul(a, b):
    return tuple(tuple(sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)) for i in range(3))


def mat_vec(a, v):
    return tuple(sum(a[i][k] * v[k] for k in range(3)) for i in range(3))


class Mesh:
    """An opcode-0 node: its vertices and polygons, in the mesh's own frame.

    The low 3 bits of a polygon's flags (u8 at +0x12) give its type, which
    the renderer (sub_4D4EA4) also reads: 3 a triangle and 4 a quad, both
    culled when they face away; 0 a sprite, whose index slots hold a centre
    vertex, a half-width and a half-height; 1 a vertical sprite, whose slots
    hold a centre vertex, a half-width and a signed half-height along z
    (0x4D52E5); it turns only about z to face the camera.
    """

    TRIANGLE, QUAD, SPRITE, BEAM = 3, 4, 0, 1
    SMOOTH, TEXTURED, SEMI_TRANSPARENT = 0x10, 0x04, 0x02     # bits of the GPU command byte

    def __init__(self, d: Dpc, o: int):
        b = d.data
        self.data = b
        self.offset = o
        self.special_id = d.special_id(o)
        vertex_base = d.at(d.u32(o + 4))
        # Meshes without smooth polygons keep a stale pointer here, outside the file.
        normals = (d.u32(o + 8) - d.base) & ~3
        self.normal_table = normals if normals < len(b) else None
        self.sphere = struct.unpack_from("<4i", b, o + 0x1C)    # centre x, y, z and radius
        self.polygons = []
        used = [-1]
        p = d.at(d.u32(o + 0xC))
        for _ in range(d.u32(o + 0x10)):
            length = b[p + 2]
            if length == 0:
                raise ValueError(f"empty polygon record at {p:#x}")
            slots = struct.unpack_from("<4H", b, p + 4)
            kind = b[p + 0x12] & 7
            command = b[p + 0x1B]
            packed = struct.unpack_from("<I", b, p + 0x14)[0]
            poly = {"type": kind, "slots": slots,
                    "normal": struct.unpack_from("<3h", b, p + 0xC),
                    "command": command,                     # top byte of the word at +0x18
                    "colour": struct.unpack_from("<I", b, p + 0x18)[0] & 0xFFFFFF,
                    # +0x12 bits 3-5: <2 face-normal lighting, >=2 corner normals (0x4D6884)
                    "lighting": (b[p + 0x12] >> 3) & 7,
                    # +0x14 bits 1-6: fog distance index (63 = no fog); bits 6-12: sort bias
                    "fog": (packed & 0x7F) >> 1,
                    "sort_bias": (((packed << 19) & 0xFFFFFFFF) - (1 << 32)
                                  if packed << 19 & 0x80000000 else (packed << 19) & 0xFFFFFFFF) >> 26,
                    "uvs": [], "texture": None, "blend": 0, "repeats": bool(b[p] & 0x80),
                    "corner_normals": None}
            uv_count = b[p] & 0x7F
            if uv_count:
                uv_at = p + 0x18 + 4 * ((b[p + 0x13] >> 4) & 7)
                poly["uvs"] = [struct.unpack_from("<2H", b, uv_at + 4 * i) for i in range(uv_count)]
                word = struct.unpack_from("<H", b, uv_at + 4 * uv_count)[0]
                poly["texture"], poly["blend"] = word & 0x1FF, (word >> 12) & 3
            # Smooth polygons with one colour word index the normal table; those with a colour
            # per corner (byte 1 = 3) keep something else there.
            if command & self.SMOOTH and b[p + 1] == 1 and self.normal_table is not None:
                at = p + 0x18 + 4 * (b[p + 0x13] & 0xF)
                poly["corner_normals"] = struct.unpack_from(f"<{4 if command & 8 else 3}H", b, at)
            if kind == self.TRIANGLE:
                used += slots[:3]
            elif kind == self.QUAD:
                used += slots
            else:
                used.append(slots[0])
            self.polygons.append(poly)
            p += length * 4
        self.vertices = [struct.unpack_from("<3h", b, vertex_base + 8 * i) for i in range(max(used) + 1)]

    def vertex_normal(self, i: int) -> tuple[float, float, float]:
        return tuple(c / 4096 for c in struct.unpack_from("<3h", self.data, self.normal_table + 8 * i))

    def faces(self):
        """(polygon, corner positions, corner (u, v) or None, corner normals or None) for each
        exportable polygon, wound counter-clockwise about the stored normal as OBJ expects.
        Sprites become quads facing their normal, with the texture's top edge up."""
        for poly in self.polygons:
            s, kind = poly["slots"], poly["type"]
            v = self.vertices
            if kind == self.QUAD:
                order = (0, 3, 2, 1)
                corners = [v[s[i]] for i in order]
            elif kind == self.TRIANGLE:
                order = (0, 2, 1)
                corners = [v[s[i]] for i in order]
            elif kind in (self.SPRITE, self.BEAM):
                order = (3, 2, 1, 0)
                n = tuple(c / 4096 for c in poly["normal"])
                right = (n[1], -n[0], 0.0) if abs(n[2]) < 0.99 else (1.0, 0.0, 0.0)
                size = (right[0] ** 2 + right[1] ** 2 + right[2] ** 2) ** 0.5
                right = tuple(c / size for c in right)
                if kind == self.SPRITE:
                    up = (n[1] * right[2] - n[2] * right[1], n[2] * right[0] - n[0] * right[2],
                          n[0] * right[1] - n[1] * right[0])
                    w, h = s[1], s[2]
                else:                                       # upright, signed sizes
                    up = (0.0, 0.0, 1.0)
                    w, h = (x - 0x10000 if x >= 0x8000 else x for x in (s[1], s[2]))
                c = v[s[0]]
                corners = [tuple(c[i] + a * w * right[i] + e * h * up[i] for i in range(3))
                           for a, e in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
            else:
                continue
            uvs = [poly["uvs"][i] for i in order] if len(poly["uvs"]) > max(order) else None
            cn = poly["corner_normals"]
            normals = [self.vertex_normal(cn[i]) for i in order] if cn and len(cn) > max(order) else None
            yield poly, corners, uvs, normals


def angles_matrix(ax: float, ay: float, az: float) -> tuple[float, ...]:
    """The game's angles_to_matrix (0x4C5DB0) as fractions: angles in 4096ths of
    a turn, returned by rows as Ry(y) Rx(x) Rz(z), the way a transform node
    stores its matrix at +0x04."""
    turn = 2 * math.pi / 4096
    sx, cx = math.sin(ax * turn), math.cos(ax * turn)
    sy, cy = math.sin(ay * turn), math.cos(ay * turn)
    sz, cz = math.sin(az * turn), math.cos(az * turn)
    return (cy * cz + sy * sx * sz, sy * sx * cz - cy * sz, sy * cx,
            cx * sz, cx * cz, -sx,
            cy * sx * sz - sy * cz, cy * sx * cz + sy * sz, cy * cx)


def instances(d: Dpc, inside: bool = True, pose: dict | None = None):
    """Meshes as the level starts: (mesh offset, rotation, translation, scale) for each one drawn.

    Takes each level of detail's nearest band (the one with the smallest near
    distance), each switch's and animation's current child, and each zone's
    inside child (opcode 11), which holds the detailed geometry; inside=False
    takes the coarse outside children instead. Skips
    hidden nodes. Coordinates under a scale node (opcode 12) are scaled to the
    root's units: the header's shift at +0x10 is the root's, and each scale
    node sets its own.

    A pose, {"angles": {bone: (x, y, z)}, "root": (x, y, z)}, replaces bone
    nodes' rotations and bone 1's translation, as motion_apply (0x4159AC) does.
    """
    b = d.data
    hidden_flag = {1: 0x15, 4: 0x13, 5: 0x37, 11: 0x04}
    out = []
    root_shift = d.u32(0x10)
    stack = [(r, IDENTITY, (0.0, 0.0, 0.0), 1.0, root_shift) for r in reversed(d.roots)]
    while stack:
        o, rot, move, scale, shift = stack.pop()
        op = b[o]
        if op in hidden_flag and b[o + hidden_flag[op]] & 2:
            continue
        if op == 0:
            out.append((o, rot, move, scale))
            continue
        kids = d.children(o)
        if op == 2:
            # The nearest band: the records can come in either order.
            kids = [min(d.lod_bands(o))[2]]
        elif op == 3:
            kids = kids[b[o + 0x0C]:b[o + 0x0C] + 1]
        elif op == 9:
            kids = kids[b[o + 0x07]:b[o + 0x07] + 1]
        elif op == 11:
            kids = kids[1:] if inside else kids[:1]
        elif op == 12:
            child_shift = struct.unpack_from("<H", b, o + 4)[0]
            scale *= 2.0 ** (shift - child_shift)
            shift = child_shift
        elif op == 4:
            t = struct.unpack_from("<3i", b, o + 4)
            move = tuple(m + scale * r for m, r in zip(move, mat_vec(rot, t)))
        elif op == 5:
            m = tuple(v / 4096 for v in struct.unpack_from("<9i", b, o + 4))
            t = struct.unpack_from("<3i", b, o + 0x28)
            bone = struct.unpack_from("<H", b, o + 0x34)[0]
            if pose and bone in pose["angles"]:
                m = angles_matrix(*pose["angles"][bone])
                if bone == 1:
                    t = pose["root"]
            local = tuple(tuple(m[j * 3 + i] for j in range(3)) for i in range(3))
            move = tuple(m_ + scale * r for m_, r in zip(move, mat_vec(rot, t)))
            rot = mat_mul(rot, local)
        stack.extend((k, rot, move, scale, shift) for k in reversed(kids))
    return out


def write_obj(d: Dpc, path: str, name: str, tpc=None, pose: dict | None = None) -> tuple[int, int, int]:
    """Write every mesh instance as one OBJ object; returns (objects, faces, textures).

    With the paired .tpc (a tpc_tool.Tpc), also writes an .mtl and one PNG per
    texture used, beside the OBJ. Texture coordinates take each texel's
    centre, as the renderer does; repeating textures need wrapping on."""
    out = Path(path)
    lines = [f"# {name}: exported by tools/dpc_tool.py; file units, +z up"]
    if tpc is not None:
        lines.append(f"mtllib {out.stem}.mtl")
    base_v = base_vt = base_n = 1
    faces = 0
    materials: dict[str, list[str]] = {}
    current = None
    meshes: dict[int, Mesh] = {}
    found = instances(d, pose=pose)
    for o, rot, move, scale in found:
        mesh = meshes.setdefault(o, Mesh(d, o))
        lines.append(f"o mesh_{o:06x}" + (f"_id{mesh.special_id}" if mesh.special_id else ""))
        for poly, corners, uvs, normals in mesh.faces():
            for corner in corners:
                x, y, z = (scale * a + t for a, t in zip(mat_vec(rot, corner), move))
                lines.append(f"v {x:.1f} {y:.1f} {z:.1f}")
            if normals is None:
                normals = [tuple(c / 4096 for c in poly["normal"])]
            for n in normals:
                nx, ny, nz = mat_vec(rot, n)
                lines.append(f"vn {nx:.4f} {ny:.4f} {nz:.4f}")
            textured = tpc is not None and poly["texture"] is not None and uvs is not None
            if tpc is not None:
                mat = material(poly, textured, tpc, out.stem, materials)
                if mat != current:
                    lines.append(f"usemtl {mat}")
                    current = mat
            if textured:
                t = tpc.textures[poly["texture"]]
                for u, v in uvs:
                    lines.append(f"vt {(u + 0.5) / t.width:.5f} {1 - (v + 0.5) / t.height:.5f}")
            refs = []
            for i in range(len(corners)):
                vt = str(base_vt + i) if textured else ""
                refs.append(f"{base_v + i}/{vt}/{base_n + (i if len(normals) > 1 else 0)}")
            lines.append("f " + " ".join(refs))
            base_v += len(corners)
            base_vt += len(corners) if textured else 0
            base_n += len(normals)
            faces += 1
    out.write_text("\n".join(lines) + "\n", encoding="ascii")
    used = sorted({int(m[1:4]) for m in materials if m.startswith("t")})
    if tpc is not None:
        mtl = [f"# {name}: materials from its .tpc"]
        for mat, body in sorted(materials.items()):
            mtl += [f"newmtl {mat}"] + body + [""]
        out.with_suffix(".mtl").write_text("\n".join(mtl), encoding="ascii")
        tpc_tool = sys.modules[type(tpc).__module__]
        for i in used:
            t = tpc.textures[i]
            tpc_tool.write_png(out.parent / f"{out.stem}_t{i:03d}.png", t.width, t.height, tpc.rgba(i))
    return len(found), faces, len(used)


def material(poly: dict, textured: bool, tpc, stem: str, materials: dict) -> str:
    """The material name for a polygon, adding its definition the first time."""
    semi = bool(poly["command"] & Mesh.SEMI_TRANSPARENT)
    if textured:
        i = poly["texture"]
        name = f"t{i:03d}" + (f"_blend{poly['blend']}" if semi else "")
        if name not in materials:
            png = f"{stem}_t{i:03d}.png"
            body = ["Kd 1 1 1", f"map_Kd {png}"]
            if tpc.textures[i].flags & 0x10:
                body.append(f"map_d {png}")
            if semi:
                body.insert(0, "d 0.5" if poly["blend"] == 0 else "d 0.5  # blend mode 1, probably additive")
            materials[name] = body
        return name
    c = poly["colour"]
    name = f"c{c:06x}" + ("_semi" if semi else "")
    if name not in materials:
        r, g, b = (c >> 16) & 255, (c >> 8) & 255, c & 255
        materials[name] = [f"Kd {r / 255:.3f} {g / 255:.3f} {b / 255:.3f}"] + (["d 0.5"] if semi else [])
    return name


def summary(path: str, d: Dpc) -> list[str]:
    import datetime
    when = datetime.datetime.fromtimestamp(d.timestamp, datetime.timezone.utc)
    ops = collections.Counter(d.nodes.values())
    lines = [f"== {path}",
             f"  version {d.version:#x}, built {when:%Y-%m-%d %H:%M} UTC, base {d.base:#x}",
             f"  special id {d.special_id(d.roots[0])}, {len(d.roots)} root nodes, {len(d.nodes)} nodes",
             "  nodes by opcode: " + ", ".join(f"{op}: {n}" for op, n in sorted(ops.items())),
             f"  switch ids: {len(d.ids(SWITCH))}, volume ids: {len(d.ids(VOLUME))}"]
    grids = d.heightfields()
    if grids:
        cells = sum(g["cells_x"] * g["cells_y"] for g in grids)
        lines.append(f"  heightfields: {len(grids)} ({cells} cells, "
                     f"{sum(g['two_layers'] for g in grids)} two-layer)")
    return lines


def id_lines(d: Dpc) -> list[str]:
    out = []
    for name, opcode in (("switch", SWITCH), ("volume", VOLUME)):
        for sid, offsets in sorted(d.ids(opcode).items()):
            states = ""
            if opcode == SWITCH:
                states = (", instances " + "/".join(
                    str(struct.unpack_from("<H", d.data, o + 4)[0]) for o in offsets)
                    + ", child groups " + "/".join(str(len(d.children(o))) for o in offsets))
            out.append(f"  {name} {sid}: {len(offsets)} node(s) at "
                       + ", ".join(f"{o:#x}" for o in offsets) + states)
    return out


def check(mission: str, structs: str) -> tuple[list[str], int]:
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import mis_tool
    m = mis_tool.parse(Path(mission).read_bytes())
    env = m["environment_file"]
    matches = [p for p in Path(structs).iterdir() if p.name.lower() == env.lower()]
    if not matches:
        return [f"{mission}: environment {env!r} not found in {structs}"], 1
    d = Dpc(matches[0].read_bytes())
    switches, volumes = d.ids(SWITCH), d.ids(VOLUME)
    body = m["body"]
    wanted = []
    for t in body["triggers"]:
        if t["kind"] == 2:
            wanted.append((f"trigger {t['label']!r}", "switch", t["params"][0]))
        if t["kind"] == 1 and t["params"][1] == 5:
            wanted.append((f"trigger {t['label']!r}", "volume", t["params"][2]))
    for a in body["actions"]:
        if a["kind"] == 5:
            wanted.append((f"action {a['label']!r}", "switch", a["params"][0]))
    out, bad = [f"== {mission} ({env})"], 0
    for who, kind, sid in wanted:
        found = (switches if kind == "switch" else volumes).get(sid, [])
        if not found:
            bad = 1
        out.append(f"  {who}: {kind} {sid} " + (f"OK, {len(found)} node(s)" if found else "MISSING"))
    if not wanted:
        out.append("  no structure or volume ids")
    return out, bad


def main(argv: list[str]) -> int:
    args = argv[1:]
    if args[:1] == ["--check"]:
        if len(args) != 3:
            print("usage: dpc_tool.py --check Mission.mis path/to/structs", file=sys.stderr)
            return 2
        lines, status = check(args[1], args[2])
        print("\n".join(lines))
        return status
    if args[:1] == ["--obj"]:
        pose = None
        if "--motion" in args:
            i = args.index("--motion")
            frame = 0
            if "--frame" in args:
                j = args.index("--frame")
                frame = int(args[j + 1])
                del args[j:j + 2]
                i = args.index("--motion")
            sys.path.insert(0, str(Path(__file__).resolve().parent))
            import mc_tool
            motion = mc_tool.Motion(Path(args[i + 1]).read_bytes())
            del args[i:i + 2]
            pose = {"angles": {c: motion.frames[frame][c] for c in range(1, mc_tool.VECTORS)},
                    "root": motion.root(frame)}
        if len(args) not in (3, 4):
            print("usage: dpc_tool.py --obj out.obj path/to/file.dpc [path/to/file.tpc] [--motion file.mc [--frame N]]",
                  file=sys.stderr)
            return 2
        source = Path(args[2])
        d = Dpc(source.read_bytes())
        tpc_path = Path(args[3]) if len(args) == 4 else next(
            (p for p in source.parent.iterdir() if p.name.lower() == source.stem.lower() + ".tpc"), None)
        tpc = None
        if tpc_path is not None:
            sys.path.insert(0, str(Path(__file__).resolve().parent))
            import tpc_tool
            tpc = tpc_tool.Tpc(tpc_path.read_bytes())
            if tpc.timestamp != d.timestamp:
                print(f"warning: {tpc_path.name} was built at a different time from {source.name}", file=sys.stderr)
        objects, faces, textures = write_obj(d, args[1], source.name, tpc, pose)
        extra = f", {textures} textures from {tpc_path.name}" if tpc is not None else ", no .tpc found"
        print(f"wrote {args[1]}: {objects} meshes, {faces} faces{extra}")
        return 0
    show_ids = "--ids" in args
    paths = [a for a in args if a != "--ids"]
    if not paths:
        print(__doc__)
        return 2
    status = 0
    for p in paths:
        try:
            d = Dpc(Path(p).read_bytes())
        except (ValueError, struct.error) as e:
            print(f"{p}: ERROR {e}", file=sys.stderr)
            status = 1
            continue
        print("\n".join(summary(p, d) + (id_lines(d) if show_ids else [])))
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv))

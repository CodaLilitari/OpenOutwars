# Renderer plan

Agreed with Andrei on 9 December 2026. The new renderer replaces the game's DirectDraw and Direct3D code, which is behind the Direct3D problems on modern systems that GOG works around with a wrapper.

## Where to cut in

Replace the game's own drawing layer: the functions that hand triangles, textures and 2D images to DirectDraw and Direct3D. GOG's `ddraw.dll` works one level lower, translating DirectX 1–7 calls to Direct3D 9, so it inherits that interface's limits. From one level higher we control resolution, aspect, filtering and which texture gets bound.

That layer is found (9 December 2026). Everything hangs off one display-device struct, `g_displayDevice` at `0x1353B38`, whose fields the replacement has to provide or bypass: `+0x08` the `IDirectDraw2*`, `+0x0C`/`+0x10`/`+0x14` the primary/back/render surfaces, `+0x24` the `IDirect3D2*`, `+0x28` the `IDirect3DDevice2*`, `+0x2C` the viewport, `+0x34` the chosen device GUID, `+0x54` the window handle, `+0x58`/`+0x5C`/`+0x64` width/height/bpp. The chain, all in the GOG exe:

1. `mission_start` calls `ddraw_init` (`0x4EE4AC`, device in EAX) at `0x48B877`, and again on mode changes from four other callers (`0x48B9D2`, `0x48BB4A`, `0x48C435`, `0x48DCEF`, `0x48E2BA`). Inside: `DirectDrawEnumerateA` (callback `0x4F2DFC`) collects driver GUIDs; `DirectDrawCreate` (chosen GUID, then NULL on retry, at `0x4EE782`/`0x4EE7F8`) fills `+0x04`; `QueryInterface(IID_IDirectDraw2)` — the GUID at `0x5265C4` — fills `+0x08` and the `IDirectDraw` is released; `SetCooperativeLevel(hwnd, DDSCL_NORMAL)` goes through vtable +0x50; display modes are enumerated into the list at `0x1353BD8` (callback `0x4F0304`, 16 bpp and width ≤ 640 only, at most 30) and caps read by `ddraw_get_caps` (`0x4F024C`).
2. `d3d_query` (`0x4F05B8`) then QueryInterfaces `IID_IDirect3D2` (`0x526644`) from the `IDirectDraw2` into `+0x24`. Whether hardware is offered at all is decided earlier by the enumeration itself (corrected in Phase 2 batch 128): the `DirectDrawEnumerateA` callback `0x4F2DFC` (reached via the wrapper `0x4F2DE8`, and also run inside `ddraw_init`) does a throwaway create of the same three objects per device plus `IDirect3D2::FindDevice` (vtable +0x1C) searching the HAL device GUID (`0x526674`, also the default copied into `+0x34`; Ramp and RGB GUIDs sit beside it at `0x526654`/`0x526664`), recording only the primary and hardware devices. The function Phase 1 guessed was that probe, `0x4F2BF4`, is actually the windowed surface present (client-rect `Blt` of the work surface).
3. `display_set_mode` (`0x4EED54`) picks from the enumerated modes. Windowed: surfaces through `ddraw_create_surface` (`0x4EEFC0`, `IDirectDraw2` vtable +0x18) and a clipper from `surface_attach_clipper` (`0x4EF354`). Fullscreen (`display_set_fullscreen`, `0x4EF420`): cooperative level 0x13, `SetDisplayMode` (vtable +0x54), then the flip chain from `display_create_flip_chain` (`0x4EF08C`).
4. `d3d_create_device` (`0x4F08DC`) calls `IDirect3D2::CreateDevice` (vtable +0x20) with the GUID at `+0x34` and the render surface at `+0x14` into `+0x28`, creates the viewport (vtable +0x18) into `+0x2C` and adds it; `d3d_viewport_setup` (`0x4F1098`) adds the background material. `d3d_is_enabled` (`0x4E729C`) — a device exists — is the switch the higher code branches on (33 callers), and `d3d_release_device` (`0x4F09AC`) tears it down.

So the cut points for a new renderer are exactly the `g_displayDevice` fields and the functions above them: above `render_mesh`'s output the game is API-free, and below `d3d_create_device` everything is DirectDraw/Direct3D 5.

The level above it is already found: `render_hierarchy` (`0x4DDB1C`) walks each model's nodes, `render_mesh` (`0x4D4EA4`) turns a mesh's polygons into the game's own vertex lists, and the Direct3D path that reads the texture table's flags starts at `0x4F15B4`.

## Native Mik01 renderer checks

On 12 December 2026, a local diagnostic build of `2bf004f` counted
the two calls at the end of the polygon path in `ow_render_mesh`
(`0x4D4EA4`, [render.c](../src/hook/render.c)). It reset both
counters immediately before each presentation at `0x4E74C0`.
Frames 2–160 exclude any work before the first presentation.

| Windowed mode | Software calls to `0x4D638C` | Direct3D calls to `0x4D7950` | Local trace directory |
| --- | ---: | ---: | --- |
| Software | 67,612 | 0 | `careCountSoft` |
| Direct3D | 0 | 67,380 | `careCountD3D` |

The `SUBMIT` records in each `trace.txt` show that the renderer
choice reached the polygon loop. These counts are calls into the
game's draw routines. They cannot tell us how many triangles the
GPU drew. The simulation reached tick 325 in software and tick 320
in Direct3D at frame 160, so these sums cover different game times.
`mesh136_cases` in [test_render.c](../src/hook/test_render.c) checks
the same triangle in both modes, including the low byte of
`0x4E729C` and the Direct3D context passed in EAX.

### Presentation in the 32-bit runtime

[Batch 145](replacements.md) replaces the presentation and scene
dispatchers inside the GOG game. The display byte at +0x74 selects
the route at `0x4EFAC4` or `0x4EFAD8`. The dword at +0x6C chooses
the table. It cannot identify a flip by itself. In the
[controlled mission runs](phase2-batch-log.md#frame-and-device-checks),
both software and windowed Direct3D used mode 0 with +0x6C set
during play. They copied to the primary surface. Fullscreen
Direct3D used mode 4 with +0x6C set and called Flip.

The render target checks compare direct and copied pixels before
presentation. The separate Blt and Flip counters check the returned
HRESULT. Neither records the wrapper's final composited output.
### Software tile setup

[Batch 150](replacements.md) replaces the scene helper at `0x4F97D4`.
The viewport records start at `0x13A21C0` with a stride of `0x1958`.
The full record in slot 2 includes the width and height as high
edges. At 640 by 480 this covers 81 by 61 tiles starting at index
170. Pitch updates at `0x4F9EB0` touch the 80 by 60 interior of the
84 by 64 grid. The byte offset for interior column x and row y is
`8*y*pitch + 16*x`, stored at tile offset `+0x24`.

The two mask dwords at `+8` and `+12` describe eight rows of eight
pixels. A partial right edge keeps low bits in every byte. A partial
bottom edge keeps the first rows, with both rules applied at the
corner. See [the five in-game comparisons](phase2-batch-log.md#window-and-viewport-checks)
and [the partial-tile cases](../src/hook/test_render.c).

### Plane clipping

At `0x4D5BD4`, each input and output list starts with a count,
then 32-bit vertex pointers. The edge from the last vertex to
the first comes first. Operation 1 subtracts the second selected
component from the first. Other operations add them. A vertex
survives at distance zero. A strict crossing allocates 52 bytes
from the cursor at `0x1291E38` and sets `0x1291DDC` to one.

The [C implementation](../src/hook/render.c) rounds both distances
and the intersection fraction to binary32, as at `0x4D5C18`,
`0x4D5C65`, `0x4D5CC4` and `0x4D5CFA`. Interpolation starts at
the inside endpoint and retains the wider product until the
final store. Only the components selected by `0x1291DE0` are
interpolated. Offsets +0x28 and +0x2C receive the near value
0.1 and the range at `0x52D1D8`. On two-point lines the game
processes only one edge and emits the retained endpoints.

The [control runs](phase2-batch-log.md#measured-calls-and-rendering-checks)
check the list order, generated components and pool cursor. The
[offline fixtures](../src/hook/test_render.c) also check both line
directions and distinguish a rounded product from a wider one.

### Mesh drawing commands

The [batch 156 and 157 replacements](replacements.md) still feed the
original display pipeline. The mesh loop calls them through their
existing entries. State offsets below use `0x1291D20` as the base.
The vertex pool starts at `0x1291910` with a stride of 52 bytes.

**Projection.** At `0x4D7270` the direction is the node's fixed matrix
times (0, 0, 4095), with X and Y scaled by the inverse viewport factors.
The first facing test uses the wide values while storing them at
`0x4D730E`, `0x4D7318` and `0x4D7328`. The second uses those stored
values and the rotated translation. For an accepted corner, let D
be the stored direction divided by 4096, T the rotated and scaled
translation and V the transformed vertex with the same inverse XY
factors. The result is `V - D * dot(V - 8*T, D)`, followed by
the forward XY factors. Both constants occur at `0x5248B4` and
`0x5248B8`. The outer mesh loop still applies its own scale.

**Software.** When the flags select perspective interpolation,
`0x4D5E70` can write seven sets of horizontal slope, vertical slope
and starting value at packet offsets +0x14, +0x30 and +0x4C.
The builder at `0x4D638C` must preserve those values. Types 90, A0
and B0 append pairs of rounded integer screen coordinates with bit
zero set. The headers are 72, 120 and 8 bytes respectively. The
affine form uses three original vertices in the header and the
clipped vertex list for the outline. A disabled brightness update
still clamps and masks the previous dword at +8.

**Direct3D.** At `0x4D7950` each polygon has a 20-byte header then
32 bytes per vertex. Source XY values are clamped in place. At
`0x4D7BEC` a keyed texture without the +0x2C flag uses a half-texel
inset and a reduced span. The other paths divide the 4.12 coordinates
by 4096 times the texture dimension. Untextured packets leave both
UV words and the texture index alone. The fog alpha at `0x4D7DF9`
uses truncation after the single-precision store.

Both emitters have a 16-byte line form for two points. Software
writes RGB and shifts the rounded endpoints right by five before
subtracting 16. Direct3D writes BGR and uses the rounded endpoints
directly. Software buckets usually append via the table at owner
+0x4004 with the next head as a sentinel. Direct3D prepends. The
[comparison](phase2-batch-log.md#mesh-packet-and-sprite-checks) includes
link order and cursor changes.

**Sprites and UVs.** A point doubles its two half extents and expands
around its scaled center. At `0x4D6F40` a segment uses the direction
`A cross (B - A)`. Its length uses each wide component times the
corresponding stored float at `0x4D7024` through `0x4D7052`.
Near rejection leaves the smaller Z unscaled. Zero-length rejection
keeps the scaled minimum and both scratch vectors. Modes `0x1C84`
and `0x1C88` apply waves to every corner. Mode `0x1C89` moves the
first pair if either initial V is exactly 2048, otherwise the last
pair. The [tests](../src/hook/test_render.c) cover this choice
and the two distinct U stores at `0x4D78CC` and `0x4D78E8`.

### Screen bounds before sprite and mesh submission

[Batch 163](phase2-batch-log.md#scene-collection-and-sprite-checks) replaces
the two screen limit entries and the compact draw in [render.c](../src/hook/render.c).
At `0x4D4E18` the game calls `display_width` (`0x4E72C8`) and
`display_height` (`0x4E72D4`), adds the single-precision value
at `0x524860` to each integer and stores floats at `0x1291D48` and
`0x1291D4C`. The call at `0x4D4E4E` passes the renderer and packet
to `0x4D7E70`. That routine reads renderer +0x8008 and packet +0x38,
+0x3C and +0x34 before further processing.

The neighbouring entry `0x4D4E58` has direct callers at `0x4DF593`
and `0x4DF6C0`. It uses `0x524864` for both adjustments, forwards
one stack argument to `render_mesh` at `0x4D4EA4` and returns with
`ret 4`. Both constants have bits `0xBDCCCCCD` (about -0.1).
At `0x4D7E70`, bits 16 through 18 of the dword at +0x34 choose
the geometry. Zero expands a point and one expands a segment.
Two keeps the first two clipped vertices for a line. Higher counts
describe explicit vertices. The five clip calls at `0x4D8497`
through `0x4D8535` alternate lists at `0x1291E3C` and `0x1291DE4`.
The point and segment paths ran in both [native checks](phase2-batch-log.md#original-scene-comparisons).
The other paths have offline coverage only.

### Packet order

[Batch 162](phase2-batch-log.md#packet-order-and-animation-checks) moves the
list setup and traversal into [render.c](../src/hook/render.c).
The owner at `0x1355BC0` points to the head array through its first
dword. Tail pointers start at owner +0x4004. Mode selection uses
`0x4E729C`, with a second check on the forward path.

| Original entry | List setup and return | Submission |
| --- | --- | --- |
| Software `0x4F3244` | Each head links to the next. Head 4,095 is the sentinel and its tail stays untouched. EAX is the head array and EDX the count. | `0x4F32EC` walks 4,095 lists upwards and calls `0x4F9FC4` with the packet in EAX. |
| Direct3D `0x4F31E8` | Each head links to its predecessor. Head zero ends at NULL. EAX is zero and EDX the head array. | `0x4F1564` walks all 4,096 lists downwards and calls `0x4F15B4` with display `0x1353B38` in EAX and packet in EDX. |

Both walks reload the next link after the consumer returns. The
Direct3D walk returns incoming EDI in EAX and the final link in EDX.
Both consumers dispatch on packet byte +7 masked by 0xFD.
The measured order says which packets they received. Rasterization
and final presentation still depend on the running game and driver.

Software locks once per grouped pass or single submission.
At `0x4E7B5C` the default surface comes from display +0x14, with 1
selecting the primary at +0x0C. A successful lock stores the address
at `0x1329B14` and calls `0x4F9EB0` on a pitch change. With the
primary selected and display +0x70 zero, the byte offset is
`pitch * y + 2 * x` from +0x7C and +0x78. Unlock at `0x4E7B78`
clears the target even on failure. The general lock and unlock at
`0x4EEBCC` and `0x4EEC98` still support other callers.

#### General surface calls

The default wrappers above set EDX and EBX to zero, and lock
also clears ECX and pushes a null rectangle. The wrappers at
`0x4E7B8C` and `0x4E7BA8` move their surface argument to EDX
instead. [owre.py](../tools/owre.py) reports 15 direct calls to
`0x4EEBCC` and 16 to `0x4EEC98`, including the default wrappers.
These counts describe the executable before installation.

The lock accepts display in EAX, surface in EDX, optional target
and pitch outputs in EBX and ECX, and a rectangle on the stack.
The return at `0x4EEC95` removes four bytes. Zero selects
display +0x14, then 1 selects +0x0C. The vtable call at
`0x4EEC16` uses offset +0x64, the rectangle, a zeroed 0x6C-byte
descriptor with size set, flags 1 and a null event. A nonzero
result skips the output writes.

On success, the address at descriptor +0x24 goes to the supplied
target output or the global at `0x1329B14`. Even with a separate
output, `0x4EEC39` reloads the global for the identity store at
`0x4F9F7C`. A supplied pitch output takes descriptor +0x10
without updating display +0x60 or rebuilding tile steps. The
primary offset at `0x4EEC6C` still uses display +0x60 and changes
the global target only. Without a pitch output, a change at +0x60
also updates `0x1329B10` before calling `0x4F9EB0`.

The unlock passes EBX as the second argument to vtable offset
+0x80 at `0x4EECAC`. It preserves the result in EAX and clears
EDX and the global target, including on failure. At `0x437971`
the caller relies on zero EDX for the next unlock at `0x43797D`.

[Batch 168](phase2-batch-log.md#general-surface-lock-and-unlock) shares
[the C implementation](../src/hook/render.c) between the default
wrappers and general entries. The [lock thunk](../src/hook/thunks.asm)
returns the status in EAX and EDX and the stacked rectangle in EBX.
On success ECX holds the pitch output pointer or the Y coordinate
when applying the primary offset. A failing COM call may leave a
different volatile ECX. The [comparisons](phase2-batch-log.md#original-comparisons-for-batch-168)
exclude ECX on that path. Unlock preserves EBX and ECX.

### Remaining packet consumers

Both consumers now run C replacements on successful installation.
The source inventory covers the direct software calls through the
render adapters. Calls into the Direct3D device still use its vtable.

- Software at `0x4F9FC4` compares the kind with A0, B0, 90, 20, 28,
  24, 2C, 74 and 7C from `0x4F9FF7` through `0x4FB4D0`. This path
  calls edge setup at `0x4FB8B4` and scan conversion at `0x510790`.
  The A0 branch can reach `0x4FCF3C`, `0x4FC9EC` or `0x4FC22C`.
  Other polygon branches call `0x4FBDE4` or `0x4FBF38`. Checks for
  40, C0 and 50 start at `0x4FB782`, `0x4FB7CE` and `0x4FB82A`.
- Direct3D at `0x4F15B4` compares 80, 20, 28, 24, 2C, 74, 7C,
  40 and C0 from `0x4F15D4` through `0x4F2862`. These paths share
  device calls through vtable offsets +0x5C and +0x74. The texture
  filter at `0x4F0D8C` and the blend helper at `0x4F0DEC` are
  replaced. The latter caches enable at `0x1355B30` and factors
  at +0x50 and +0x54. The stipple path updates states 0x27 and 0x21
  on enable transitions. See `d3d_blend163_cases` in
  [test_render.c](../src/hook/test_render.c).

#### Software packet dispatch

[Batch 167](phase2-batch-log.md#software-packet-dispatch) replaces
`0x4F9FC4` in [render.c](../src/hook/render.c). It increments the
stamp at `0x52D3EC` and clears both queue counts (`0x13FAF18` and
`0x13FAF50`) and coverage (`0x13FAE60`) even for a line or an
unknown kind. The latter returns the masked type in EAX.

| Kind | Original branch | Input and output |
| --- | --- | --- |
| A0 | `0x4F9FF7` | Count at +6, XY list at +0x78. Perspective setup follows the coverage test. |
| B0 | `0x4FA481` | Count at +6, list at +8. Duplicate the colour word at +4 into both solid fill patterns before preparing edges. |
| 90 | `0x4FA58F` | Count at +6, list at +0x48. Use separate UV and screen triples at +0x0C and +0x24 for the gradients. |
| 20, 28 | `0x4FA8D0`, `0x4FAA12` | Triangle or quad of signed XY pairs. The quad follows corners 0, 1, 3, 2. Pack RGB from bytes +4 through +6 after scanning. |
| 24, 2C | `0x4FAB8E`, `0x4FAEE4` | Three edges in both cases. The second path uses vertices 0, 1, 3 for both the gradients and the edges. |
| 74, 7C | `0x4FB268`, `0x4FB4D0` | Rectangle from signed XY and unsigned extents. 74 starts at UV zero. 7C divides the signed UV differences by the two extents. |
| 40, C0, 50 | `0x4FB782`, `0x4FB7CE`, `0x4FB82A` | Signed endpoints start at +8. C0 uses the alternate line. 50 uses colour 0xFE and takes the second point from +0x10. |

For fixed polygons the conversion from a signed coordinate to an
edge point is `32 * c + 512`. The lists already contain 32-bit edge
coordinates. All prepares, including the closing edge, precede the
first scan. Eight 64-byte slots fit from `0x13A1FC0` up to the first
viewport at `0x13A21C0`. The driver flags lists outside 1 through 8.

The edge scan can leave coverage zero. In that case the list paths
return the count, 20 and 28 the packed colour, and the fixed texture
paths the last scan result. The live [comparison](phase2-batch-log.md#original-comparisons-for-batch-167)
also checks the scratch words on each entry to a downstream routine.

`sp_texture` looks up a 48-byte record at `0x12888F8` using the low
12 bits of the texture ID. The width shift has a minimum of three
and defaults to eight for zero width (`0x4FA18B`). In 90 the origin
uses an arithmetic shift by five. The same shift on differences
comes **after** subtraction. Signed division truncates before the
V row shift. Zero determinants produce zero gradients. For malformed
input the C code avoids the original zero-count write before the
edge array and guards the invalid fixed-format divisions in
`sp_poly_step`. These inputs are outside the equivalence checks.

A0 writes single precision values at the original store boundaries.
Lighting without flag 0x40 writes 4096 divided by the depth at +0x10
to `0x13FADD0`. Flag 1 selects texture planes, 0x4000 the material
record at `0x13290BC` with stride 124, and 0x80 another interpolated
channel. At `0x4FA428` flag 2 or flag 0x40 without either 0x4080 bit
selects mask. Otherwise an enabled `[0x52D1F0]` or either 0x4080
bit selects lit. The remaining cases select simple.
See `software167_cases` in [test_render.c](../src/hook/test_render.c).

#### Direct3D packet rules

[Batch 164](phase2-batch-log.md#direct3d-submission-and-software-edge-checks)
replaces all nine branches in [render.c](../src/hook/render.c).
The draw at device offset +0x74 takes vertex type 3 and flags 0.
The draw result survives state failures. Unknown kinds return
incoming ECX at `0x4F297B`. The single-packet dispatchers preserve
this value through both mode queries.

| Masked kind | Primitive | Vertex source |
| --- | --- | --- |
| 80 | Fan | Count at +6, inline vertices at +0x14. Texture index at +8. |
| 20, 28 | Fan | Signed XY pairs from +8. The flat quad orders corners 0, 1, 3, 2 at `0x4F1980`. |
| 24, 2C | Fan | Three or four sequential 8-byte records from +8. Each has signed XY and two UV bytes. Index at +0x20 or +0x28. |
| 74, 7C | Fan | Signed origin at +8, unsigned extents at +0x0C. Type 74 uses the extents for UVs, 7C reads endpoints at +0x10. Index at +0x10 or +0x14. |
| 40, C0 | Line strip | Two signed XY pairs from +8. Unbind after selecting blend at `0x4F27E5` or `0x4F28FE`. Flat fans unbind first. |

Texture indices use the low 12 bits. Handle records start at
`0x12858F8` with stride 24. Texture records start at `0x12888F8`
with stride 48. For types 24 and 2C multiply each UV byte by the
wide reciprocal dimension. For types 74 and 7C round the scale
and bias separately to float before applying them. When texture
+0x2C is zero, use scale `((D - 1) / D) / D` and bias `0.5 / D`
for dimension D. Otherwise use `1 / D` and zero. See the stores
at `0x4F21CB` and `0x4F257E` and the 31 × 37 cases in
[packet164_cases](../src/hook/test_render.c).

Generated vertices have Z 0.1 and reciprocal W 10. The replacement
zeroes the specular word and unused UVs that the original leaves
unwritten. The live comparison excludes those fields. Passing
draw arguments alone cannot establish final display parity.

#### Software edge records

The original packet dispatcher calls `0x4FB8B4` at 27 sites and
`0x510790` at 24 sites. The former builds a 64-byte edge from two
XY pairs with eight fractional bits. The octant tests at `0x4FB8CE`,
`0x4FB8D6` and `0x4FB8FA` sample bit 15. The branch at `0x4FB888`
shifts the numerator in 32 bits before signed division. Record
+0x3C is untouched.

The scan at `0x510790` updates two mask words per flagged tile,
stamped left or right limits per row, the edge accumulator and the
global Y range. At `0x510829` the two remaining distances are
combined with OR. The bounds tests at `0x510844` and `0x510846`
use that combined value. A strict greater-than comparison against
`0x1000000` selects the step at `0x510930`. The
[offline scan case](../src/hook/test_render.c) distinguishes the
combined distances from the tile index and tests the exact threshold.

#### Software work after the scan

The [separate software walk](phase2-batch-log.md#software-packet-destinations)
reached `0x4FBDE4` 356,377 times. The two row stamps are checked
at `0x4FBE23`. A missing stamp resets masks inside the view and
advances both row pointers at `0x4FBE59` and again at `0x4FBEF9`.
The logical Y counter advances only once. When both stamps match,
the code clips to the view, intersects the low and high coverage
words, clears consumed bits and queues nonempty tiles at
`0x135C6B0`. The test at `0x4FBF17` selects `0x510A10` or
`0x510B90` using the value at `0x52D3DC`.

At `0x4FBF38` the missing-stamp path advances both pointers once
at `0x4FBFDA` and jumps at `0x4FBFF0` to `0x4FC1B8`, bypassing
the increments at `0x4FC1A2`. Its other path writes interpolated
fields into the current, next and lower tiles at `0x4FC0F2`.
The tests at `0x4FC1E5` use `0x52D3DC` and `0x52D42C` to select
`0x510D20`, `0x511980`, `0x512400` or `0x512FB0`. The batch 164 observers stopped
at the seven entries listed in the handoff.

The [C queues](../src/hook/render.c) retain these rules. Batch 165
still used the original four textured draws. Of these, only
`0x511980` ran in its [software walk](phase2-batch-log.md#software-tiles-and-lines).
The two solid draws share `ow_solid_fill`. The 32-bit mask at +0x18
covers the first four rows and +0x1C the last four. With all bits set,
`0x510A10` repeats eight bytes from `0x13FADC8` while `0x510B90`
repeats four from `0x13FAE14`. In a partial half, both use the low
dword for pairs and the low word for either single pixel, even the
second one. See `0x510AC8`, `0x510C56` and `solid165_cases` in
[test_render.c](../src/hook/test_render.c).

#### Perspective and line coverage

The A0 paths at `0x4FC22C`, `0x4FC9EC` and `0x4FCF3C` share
`perspective_run`. Regular and overlapping tile pointers start at
`0x135C6B0` and `0x13572B0` with counts at `0x13FAF18` and
`0x13FAF50`. The simple path uses only the regular queue. The lit
and mask paths split coverage against the words at +0x28 and +0x2C.
Bit 1 at `0x13FAE24` lets the mask path retain the overlapping
bits in the regular queue. An active tile needs projected corners
even when all of its coverage goes to the overlap queue.

The current and right corners check the stamp at +0x20. The lower
corner, 84 tiles away, is always recomputed for an active tile.
The lit path spills its X origin to single precision at `0x4FC36D`
and reloads it at `0x4FC39E`. The lower corner's vertical offset
and the products before UV conversion keep their extra precision.
See `persp165_cases` for rounding, depth and shade limits, overlapping
masks, dispatch order and the three passes below.

| Draw | Selection |
| --- | --- |
| `0x4FD404` | Lit path with regular tiles and the switch at `0x52D40C` set |
| `0x4FD83C` | Overlap queue before any regular draw, except on the mask-only branch |
| `0x4FDCA4` | Mask-only branch at `0x4FD390` with regular tiles |

Both line routines include the endpoints. A tie selects the Y loop
and zero error leaves the minor coordinate unchanged. `0x4FDF0C`
clips each point to the inclusive bounds in the active view at
+0x24 through +0x30. The coverage test at `0x4F9780` and clear at
`0x4F9730` each have two direct calls, all within this routine.
The C path folds them into the pixel loop. `0x4FE084` assumes the
line fits and leaves coverage untouched. The two adapters return
EDX and EAX. The callers at `0x4FB857` and `0x4FB81B` restore
their saved registers, so the adapters preserve incoming EBX and
ECX instead of recreating unused arithmetic residues.

#### Software tile draws

Batch 166 replaces the seven draws in [render.c](../src/hook/render.c).
The queues still call their original entry addresses. A successful
installation redirects each address to C. The [Mik01 counters](phase2-batch-log.md#software-tile-draws)
compare those entries against calls from the queue adapters.

| Textured draw | Coordinate calculation | Duplicate even rows |
| --- | --- | --- |
| `0x510D20` | MMX lanes | Yes |
| `0x511980` | MMX lanes | No |
| `0x512400` | Scalar sum | Yes |
| `0x512FB0` | Scalar sum | No |

`ow_sw_draw_texture` takes one tile pointer per queue entry from
`[0x52D3E8]`. The dwords at +0 and +4 start the U and V coordinates.
The differences to the right and lower neighbours wrap at 32 bits
before the arithmetic shift by three. The MMX paths shift each
masked coordinate arithmetically by 12 and add the two results.
The scalar paths add before a logical shift by 12. See `0x511AD6`
and `0x5126C0`. The first two adapters finish with EMMS.

The queued masks at +0x18 and +0x1C each describe four rows. The
least significant bit selects the left pixel of the first row.
An empty low half advances by `[0x13FAE48]` bytes and four vertical
increments. An empty row advances by `[0x13FAE50]` bytes, a drawn
one by `16 + [0x13FAE3C]` bytes. On the two repeating paths a full even row
with bit 3 at `0x13FAE24` clear is copied to the following row
regardless of that row's mask (`0x510E65`, `0x51268C`).

With bit 3 set, index 255 is transparent on MMX and on full
scalar rows. Partial scalar rows instead test for a zero palette
word at `0x513617` and `0x513706`. A single transparent pixel can
restore both bits in its pair. This happens on either side in the
scalar paths and only on the right in MMX (`0x512278`). With the
ordinary queue intersection the extra bit is usually invisible.
`texel166_cases` uses a deliberately wider consume mask to expose it.

The three other passes use `raster_tile` with shared scratch words
at `0x13FADD4` through `0x13FADE0`, `0x13FAF28`, `0x13FAF2C`,
`0x13FAF40` and `0x13FAF44`. For a skipped half, the original
vertical difference shifts by one before being added (`0x4FD7B3`).
Rounding after each eighth can yield a different result.

- `0x4FD404` and `0x4FD83C` use 32 and 64 shade bands respectively
  when the switches at `0x52D410` and `0x52D40C` enable dithering
  and bit 6 at `0x13FAE24` is clear. Visited rows consume eight
  dither entries. Skipped rows consume none.
- `0x4FD83C` halves the masked colour using `0x13FAF6C`. Its tests
  at `0x4FDBEA` and `0x4FDC36` check both halves of the regular
  coverage before retiring the overlap. `0x4FDCA4` accumulates
  overlap without storing pixels. EAX carries the high half's new
  bits before the OR, visible at `0x4FDEB6`.
- [raster166_cases](../src/hook/test_render.c) checks empty returns,
  shade selection, rounding and coverage changes. The
  [live comparisons](phase2-batch-log.md#original-comparisons-for-batch-166)
  separate calls from the actual walk and synthetic cases.

Batch 166 retained the dispatcher at `0x4F9FC4` for the draw checks.
[owre.py](../tools/owre.py) disassembly up to `0x4FB868` shows
68 direct call sites reaching ten replaced entries. There are
27 calls to edge preparation, 24 to scanning, four to colour
packing at `0x4E8000` and 13 to the seven [queue and line
destinations](phase2-batch-log.md#software-packet-destinations). These are
static counts. A zero-coverage exit can skip drawing entirely.

#### Baseline packet counts in batch 163

The [separate packet runs](phase2-batch-log.md#packet-kinds-in-mik01)
sampled byte +7 at the C call immediately before each original
consumer. Single packets entered via `0x4F32C4`, grouped packets
via `0x4F32EC`. Counts below combine variants of each masked kind.
The final column is a subset of the Direct3D grouped column.

| Kind (hex) | Software single | Software grouped | Direct3D single | Direct3D grouped | With bit 0x02 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 28 | 21,005 | 0 | 20,768 | 0 | 0 |
| 40 | 62,521 | 0 | 59,644 | 0 | 0 |
| 7C | 7,937 | 0 | 7,877 | 0 | 0 |
| 80 | 0 | 0 | 0 | 689,196 | 18,516 |
| 90 | 0 | 18,905 | 0 | 0 | 0 |
| A0 | 0 | 342,366 | 0 | 0 | 0 |
| B0 | 0 | 339,313 | 0 | 0 | 0 |
| **Total** | **91,463** | **700,584** | **88,289** | **689,196** | **18,516** |

At `0x4F15CA` the Direct3D consumer retains bit 0x02 separately.
For kind 80 the test at `0x4F16D6` selects the blend value from
packet +0x0C for raw 82. Raw 80 selects 3 or 4 using texture flags
and tables. The call at `0x4F172D` precedes the draw at `0x4F1748`,
which takes the vertex count at +6 and vertex data at +0x14. The
[batch 164 controls](phase2-batch-log.md#original-comparisons-for-batch-164)
check both blend paths and exercise the rarer Direct3D branches
with synthetic packets. The table counts
submissions from measured C callers only. It cannot establish pixel
coverage or count calls entirely within the executable.

### Direct3D readback limit

In `careCopyFull` and the six-entry `careCopyControl`,
`IDirect3DDevice2::GetRenderTarget` returned `0x80070057` at all
ten sample points per run. The fallback compared a read-only lock
of the game's offscreen surface (+0x14) with a DirectDraw copy of
that surface into system memory. The two checksums agreed at all
20 points. In each run the full frame had six distinct checksums
while the central 320 × 240 region had only one. The readbacks
therefore do not establish what reached the game window. See the
[earlier tile test](phase2-batch-log.md#render-buffer-comparison) and the
[software recording](handoff.md#recorded-run).

### Direct3D on dgVoodoo2

On 12 December 2026 we ran Mik01 in two disposable copies of GOG 1.0
(`484c7dc1...f6a4c3`). All 1,942 shared game files matched by SHA-256. One
copy used GOG's `ddraw.dll` (`2feffa91651799f7`, D3D9). The other
used the x86 DirectX pair from [dgVoodoo2 2.87.6](https://github.com/dege-diosg/dgVoodoo2/releases/tag/2.87.6)
(`DDraw.dll` `f68cd82bfb585c9b`, `D3DImm.dll` `85aa1d15d6880dbe`,
D3D11). The release archive matched its published SHA-256
`9afa493396feec7108f42a2d97661eef96bbaac5addf0dfb5cfbc3001cd76a0a`.
dgVoodoo kept its output windowed on a private desktop, with
resolution unforced and filtering and antialiasing application-controlled.
The game requested 640 x 480 x 16 throughout.

**Why windowed mode failed.** The windowed pair at `0x4EF2B8` puts
the render target (+0x14) in system memory (caps `0x2800`). In
`dg-init`, CreateDevice returned `0x887602EB`
(`D3DERR_SURFACENOTINVIDMEM`, Windows SDK `d3d.h`, code 747).
The original sequence calls the capability helper at `0x4F06EC`
with a null device, faulting at `0x4F072C` in `dg-start`. Returning
the error alone moved the fault to `0x4F0CF8` in `dg-init`. Changing
only the windowed target request to video memory (`0x6000`) gave
a working device and a moving scene in the short `dg-video-ram` probe.

**Compatibility changes.** In [render.c](../src/hook/render.c),
`ow_display_set_mode` passes a null aggregation argument to
CreateClipper. The previous DirectDraw vtable value produced
`0x80070057` and message 11. Device creation now checks the result
and device before querying capabilities. Only a successful windowed
surface pair can retry the specific memory error, once, with a
separately allocated video target. A successful bind replaces +0x14
and releases the old surface. A failed bind releases the candidate
and retains the old surface. Both operations use the counter at
`0x1355BB0`. The standalone `0x4F08DC` entry and flip chains never
retry. Other failures propagate to the caller. The original callers
can still assume a device exists after an unrecovered failure.
[Tests](../src/hook/test_render.c) cover allocation, bind, null
outputs, shared surfaces, failure propagation and surface counts.

**What we measured.** The six-entry control and 439-entry run share
the settings, display setup, mission loader and movement driver.
Both are instrumented. The control still calls our mode-setting
and device creation code. The driver supplies movement keys until
the game queues its own result. At 16 points from frame 1 through
1,680 it reads the non-primary target before `0x4E74C0` and also
reads a DirectDraw copy. The center checksum covers 320 x 240 pixels.
A matching target means GetRenderTarget returned the pointer stored
at +0x14. The GOG wrapper returned `0x80070057` for that query, so
those samples used +0x14 directly.

All seven runs below returned 4 and exited with code 0. A direct
read and a copy agreed at every sample. The two initial flip runs
used `careDGProof` (test DLL SHA-256 prefix `9efa1666b141d050`).
The other five used `careDGChecked` (`8af9e35db8607396`) with
the compatibility changes. Each 439-entry run logged 100,000 cell
ray checks with zero mismatches.

| Wrapper and game path | Hooks | Draws | Ticks | Matching target | Distinct centers | Local run |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| GOG window | 6 | 1849 | 3698 | 0/16 | 1 | `gog-window-control` |
| GOG window | 439 | 1858 | 3716 | 0/16 | 1 | `gog-checked` |
| dgVoodoo window | 6 | 1849 | 3698 | 16/16 | 16 | `dg-window-control` |
| dgVoodoo window | 439 | 1849 | 3698 | 16/16 | 16 | `dg-windowed` |
| dgVoodoo flip | 6 | 1865 | 3730 | 16/16 | 16 | `dg-control` |
| dgVoodoo flip | 439 | 1849 | 3698 | 16/16 | 16 | `dg-open` |
| dgVoodoo flip | 439 | 1843 | 3695 | 16/16 | 16 | `dg-record` |

Among nine flip-chain samples with matching logged simulation
fields, frames 2, 100 and 120 were byte-identical. The RGB565
frame 100 SHA-256 was
`c23d1bafd72288b7bc19d1e1852ecf2c75ed04343de0ae6b434b2167d7fff7fe`.
In the two 32-bit windowed dgVoodoo runs, frame 100 at tick 200
had the same recorded player state but 5,507 of 307,200 pixels
differed in RGB. These traces do not isolate the cause. Check
repeatability within each build before attributing a difference
to a replacement. Local `comparison.json` records the matched
samples and hashes.

The GOG readback retained the loading image behind changing HUD text.
This leaves the final GOG window unverified. dgVoodoo2 supplied a
32-bit target in game-windowed mode and an RGB565 back buffer when
the game requested a fullscreen flip chain. The latter is useful as
a 16-bit reference. Neither test captures the desktop compositor.
Timing and player state can diverge, so compare corresponding poses
before assessing visual differences. We have no period-hardware
reference for pixel fidelity.

Local evidence lives under `wrappers-1212` in the native build area
described in [the handoff](phase2-batch-log.md#native-windows-mission-check).
Each run has `trace.txt`, `owhook.log` and `end.json`. The
`dg-record` run also has `encoded.json`. Its 1,843 RGB565 frames
span 59.91 seconds at the measured average rate, with no audio.
Frame 1,520 shows mission completion. The MP4 SHA-256 is
`4c7cbfea97afe6fbd72764d73eb570dcd7efe6f427b1b085bed7d144c8e72a16`.
The wrapper, game data, test builds and footage stay outside Git.

## What the original draws

Both classic modes (below) have to match each of these; where the original's software and Direct3D paths differ, the list says so. They are read from the code so far; the formats are in [data-files.md](data-files.md#other-formats-preliminary).

- **Scene graph.** `render_hierarchy` culls groups by their bounding spheres and picks a level of detail by distance (scaled by the detail level, below), an animation's current frame and a switch's current state. A zone draws its detailed inside child when the camera is inside one of its volumes, and a coarse stand-in otherwise. Scale nodes change the precision of coordinates by powers of 2, starting from the shift in the `.dpc` header.
- **Meshes.** Triangles and quads; sprites that face the camera; and vertical sprites that turn only about z, which meshes with special ids 7308 and 7309 animate. Triangles and quads are drawn only when they look at the camera: `render_mesh` goes by the polygon's normal, as the file has it, and its first corner (`0x4D510D`), and so does the standalone (`ow_dpc_faces`). Smooth-shaded polygons light each corner from the mesh's vertex normals; some polygons carry a colour per corner instead.
- **Textures.** 8 bits per pixel with a 256-colour palette, up to 512 × 512, in one table of 512 (`g_textures`) that each model's `.tpc` adds to. Palette index 255 is see-through in textures flagged for it. Textures flagged 0x80 are drawn without filtering (`d3d_set_texture_filter`, `0x4F0D8C`). Semi-transparent polygons blend: a card mixes them with what is there or only makes that darker (`0x4F0DEC`, [below](#the-same-scene-on-a-graphics-card)). Repeating textures wrap.
- **Colour and fog.** Polygon colours are `0x00RRGGBB`, and the renderer blends them with the mission's fog colour (`g_fogColour`, through `0x4D9084`). The fog's distances are below.
- **Shadows.** Only a player has one. The first of the two visuals that make him has the type `0x65` (`0x46E448`) and stands below him on the ground, turned as he is (`0x42B670`). `render_mesh` flattens that type along the world's up axis, without the polygons that look down (`0x4D7270`), and takes its levels of detail as if it were 16 times as far away. At the low detail level there are none (`0x52D1F0`). In the standalone all three modes have them, but not the general renderer, which draws for a camera of one's own.
- **The view** is 70° wide, with square pixels, and lies above the panel while that is shown ([The player's camera](reverse-engineering.md#the-players-camera)).
- **On a card** there are neither lamps nor smooth shading: every corner of a polygon has the same colour in all pictures of [the check](#the-same-scene-on-a-graphics-card).
- **Still to read:** sensor degradation, and the 2D layer for menus and movies. (Opcode 15's data turned out to be collision, not rendering: a heightfield, in [data-files.md](data-files.md#other-formats-preliminary).)

### Fog, clip range and detail level

When a mission starts (`0x48B728`), the game hands the `.MIS` atmosphere block ([data-files.md](data-files.md)) to the renderer:

- **Fog** is on only when both the mission's Fog On byte and the player's Fog Enabled setting are: mission start reloads the settings (`0x46D580`), which AND the two (`0x46D6A5`). Each colour channel's fog power p, clamped to at most 1, becomes a factor 2/p (`0x48B810`). The software renderer keeps the three factors (`0x52D41C` to `0x52D424`), so each channel can fog at its own rate. It does no arithmetic with colours while it draws: `tpc_load` keeps every palette 32 times (`0x4FEE24`, `0x4FE838`), 16 of them brighter and brighter for lights and 16 in more and more fog, and a polygon says which one a dot takes. The Direct3D path keeps only their sum divided by 6, the mean of 1/p (`0x52D2B4`, set at `0x4E7F2C`), and sets its fog end to the fog range divided by that mean (`0x4E7EA8`): a power of 1 ends the fog at the range and a power of 0.5 at half of it.
- **The fog range and clip range** are scaled by the detail level, below. The clip range is then cut to a whole number and kept as a float (`0x4D4DEC`, `0x52D1D8`). `render_mesh` copies it into its draw state beside the constant 0.1 (`0x4D5592`), which suggests the far and near planes.
- **The background colour** goes to `0x4E1C1C` (`0x435880`).
- **The lantern** is a light that goes where the player goes (`0x42ED46`, `0x42B6E4`), in a mission that has a range and an intensity for it: Anub04 and ANUB05. A key (the action `0x56`, on L) turns it off and on again. Where it shines, no other light does.
- **Sensor degradation** is read by game code (`0x472BF9` and `0x473420`) that is not followed yet.

**Detail level.** The setup screen keeps the player's choice at `0xA04628`, 0 to 2, and saves 2 minus it as the registry value `Detail Level` under HKEY_LOCAL_MACHINE (`0x4B9BEC`). At 2, fog and clip reach their full ranges and levels of detail switch furthest out, so 2 draws the most. `0x46CFF4` also switches it during play, on what look like three key bindings (`0x46D0C2`). Mission start applies the level from `0xA04628`, then again from the registry when it reloads the settings. Each level has one function that sets the following:

| Setting | 0 (`0x46D7A8`) | 1 (`0x46D844`) | 2 (`0x46D8D8`) | Read by |
| --- | --- | --- | --- | --- |
| Fog range and clip range | × 0.5 | × 0.75 | × 1 | the fog and clip setters above |
| Level-of-detail divisor (`0x52D21C`) | 2248 | 2248 | 4095 | `render_hierarchy`; at 2248 every band ends at 0.74 of its distance at 4095 ([data-files.md](data-files.md#other-formats-preliminary)) |
| Float at `0x52D1E0` | 5000 | 7500 | 10000 | `render_mesh`, which compares the float at `0x1291D90` with it when `0x52D1DC` is set (`0x4D593D`) |
| `0x52D1DC` | 1 | 1 | 0 | `render_mesh` |
| `0x52D1D4` | 0 | 1 | 2 | `render_mesh` |
| `0x52D1F0`, shadows | 0 | 1 | 1 | `render_mesh` (`0x4D505B`) and `0x4F9FC4` |
| `0x52D2A4` | 0 | 0 | 1 | `0x4E6E88` |
| `0x52D42C` | 1 | 1 | 0 | the software rasteriser (`0x4FBF38` and three others) |

Classic Software uses all three settings. Below high detail, a polygon beyond the distance at `0x52D1E0` loses its texture. Nearby lights count only at high detail. Low detail omits the sky and shadows. The low-detail unmasked perspective path at `0x4FC9EC` keeps extra precision in its horizontal coordinate step. Rounding that step to a float too soon can change a sampled texel. See `ow_tiles.c` and the synthetic cases in `test_picture_parts.c`.

**The check.** The original has played the 54 missions of `fight.txt` and `wild.txt` at both lower levels too, from the same beginning and with the same keys ([traces.md](traces.md#5-recordings-made-under-emulation)). `tests/phase4/test_recordings.c` does the same in 23,780 updates, with the random numbers of each frame, and has the same 364 pictures, dot for dot, with and without the panel. What is drawn takes random numbers, so with less detail a mission can go another way. Five of the 54 do.

### The same picture without a graphics card

In **Classic: Software**, a loaded mission at 640 × 480 uses `ow_classic.c` for both the game camera and captures. The software rasteriser produces RGB565 pixels on the CPU. In play `game_render_frame` uploads them through the active backend. A headless `capture_frame` needs no graphics device for this mode. The general renderer still handles custom cameras, other sizes, menus and scenes without the required model data. The table names the files in `src/standalone/`.

| Part | What it does |
| --- | --- |
| `ow_picture.c` | goes through the level, the sky, all who are in it, the shots, the player and his shadow, and what smokes and burns, in the order of the original's frame (`0x47A81D` to `0x47AAAF` in `mission_run`) |
| `ow_scene.c` | keeps the meshes in view: no more than 1,000, with no more than 400 matrices |
| `ow_mesh.c` | makes polygons of them, cuts them off at the edges of the picture, and sorts them by distance into 4,096 steps |
| `ow_textures.c` | has every palette 32 times, in every light and fog |
| `ow_tiles.c` | fills the free pixels of each 8 × 8 tile, nearest polygon first |
| `ow_panel.c` | collects contacts and recent hits and advances the radar, lock brackets and five gauges once per update |
| `ow_cockpit.c` | draws the panel, damage and weapon icons, radar, sights, gauges and recent target health bars |

What hangs in the air is there with them:

- **Clouds and lights** (`ow_effects.c`). There are 100 clouds (`0x6488F8`) and 16 lights (`0x1329050`), and who finds no free place gets none. Their pictures are the level's own: some of its models have numbers that say what they are for (`0x420B00`). Four more models are put somewhere when something happens (`0x433DC0`): two where a Hydran has burst, one where a tower falls, and what flies off a dying player.
- **What a shot looks like** (`ow_looks.c`), by its weapon: a streak, a model of the level's file or a glow, and behind it smoke, a ribbon or lightning. Most give light. The original makes no shot for which there is no free streak, model, glow or lightning.
- **Pieces.** What breaks flies apart in eight of them (`0x4E427C`). Which one a polygon goes with is a number that the game writes into it when it loads the files (`0x4E59C8`), counting from 0 to 7 again and again: through the level first, and then through the units' files in the order of the mission's list (`ow_dpc_walk_numbers`).
- **Random numbers.** Smoke, glows and lightning draw from the gameplay stream. At `0x4725CC` the panel follows. The gauges use one draw each, and a marker uses three even when its jitter mask is zero. The number of visible markers matters. `ow_panel_finish` runs on the simulation side, even in headless playback. Repainting an update consumes no random numbers. See [the separate checks of replay and stream continuity](traces.md#current-measurements).

#### Checking the ordered polygons

Red's 23 December comparison checked clouds, lights, projectiles, fragments and other effects during 54 plays. She reported 183 matching images and 14 cases of different polygons. Her working tools are on `red/picture-programs`. Their memory dumps contain game art and stay outside the repository.

The 26 December repeat uses the same schedules in all 27 missions. The `fight` run uses seed 5 and updates 20, 90, 170 and 240. The `wild` run uses seed 9 and updates 60, 140 and 220. Five plays ended early. We keep every sample they reached, including the prefixes of those plays. Across 12,263 updates the new check covers **43,873 ordered polygons and all 183 software scenes**.

- **Nine frames had missing pickups.** The scene needs the magnitudes of the visibility and collision ranges in world units, 32 per metre (`0x46DDA8`, `0x46E184`). Only the drawing code converts the two values. Substituting the earlier `picture_items` from `7ab42fc` in an isolated build removed three polygons on Anub02 and seven on Oasis3. All nine pictures still matched. `test_pickup_view` in `test_classic.c` checks the exact distance, one unit beyond it and the hidden flag.
- **Five frames had duplicate textures.** The old comparison assigned each texture to the first identical entry. On OASIS1 both renderers drew slot 34 at updates 90 and 170 and slot 59 at update 240. The first matches were 10 and 13. On OASIS5 both used slot 60 at updates 90 and 170, with another copy at 31. This accounts for 122 false differences. Both cases are in the `fight` play.

`tools/emulate_polygons.py` reads the original's 4,095 depth buckets at `0x47AAA8` before the call to `0x4F32EC`. The test hashes depth, order, corners, colours and the drawing fields of each packet, including UVs, perspective planes, fog and lamp data when used. A texture contributes its dimensions, transparency and lighting flags, texel digest and palette digest. This makes duplicate textures unambiguous and permits different archive loading orders. A separate hash covers RGB565 pixels. A third covers every gameplay update including the camera and the random stream. The native test supplies only the load and spawn seeds and the original input and clock schedule.

```sh
OW_TEST_GAME_DIR="$GAME_DIR" ./test_polygons
OW_TEST_GAME_DIR="$GAME_DIR" OW_POLYGONS=Oasis3 ./test_polygons
python3 tools/emulate_polygons.py "$GAME_DIR" --only Anub02_fight5
```

#### Network pilots

The GOG receiver at `0x467504` copies the incoming slot record. A transition from positive health to zero starts sound `0x4F` and a blast cloud of size `0x80` at the **previous** position (`0x46754C`–`0x4675B8`). The first new coordinate is written at `0x467635`. `tools/tests/test_network_picture.py` checks this branch against the supplied executable. OpenOutwars handles either the kill notification or the snapshot first, deduplicates the effect by health, and keeps the host in charge of respawns. A client predicts only its own live pilot.

`game_load_suits` loads both variants of the five suits on multiplayer maps. `picture_pilots` gives each slot its own pose and motion time. The host uses its simulated body. A client uses the interpolated position and the host's common motion clip. The original changes clips at `0x46773D` and poses the joints at `0x474640`. The OpenOutwars protocol uses the previously unused high half of `state_bits` without changing the packet length. Values 1 through 14 carry clips 0 through 13. Value 15 means clip 11 with jets burning. Zero selects the velocity and glider fallback for older senders and unrepresented idle or death clips.

The loopback checks in `test_mp_sync.c` include motion, duplicate death reports and a predicted death corrected by the host. `test_classic.c` checks the software view on rag2m, including two pilots sharing a suit, motion, removal and first-person visibility. A separate local two-pass check on all 11 installed network maps found 13 visible meshes in each of 110 suit and gender cases. Removing the pilot and its shadow reproduced the corresponding empty frame in all 110. These are controlled camera and loopback checks. Network packets still omit fine aim, the precise wing opening, water state, airborne ground height and the original animation time. Live peer and stock DirectPlay interoperability need separate checks.

#### The two queens

The model keeps a matrix for each joint. Types 1170 and 1270 select part 3 at 30 HP or above, then part 8 below 30 HP (`0x476616` and `0x44771D`). The pointer at actor offset `+0x198` remembers the last selection. Closing and aiming write the matrix into the selected part. The other part keeps its previous orientation. After the burst the same pointer selects part 6. Its height decreases by 160 units per update. Reapplying the pose uses the model file's original height plus the cumulative displacement.

`python3 tools/emulate_hydrans.py "$GAME_DIR/outwars.exe" --queen-poses` runs 96 synthetic encounters of 320 updates for each type. `test_hydran_squads.c` checks the three local matrices and translations on every update, with a separate checksum from the existing actor checks.

#### Drawing the cockpit

1. Between projectile impacts and door movement, `0x433FAC` calls `target_overlay_tick` (`0x438B88`). It samples the position and health of the eight recently hit actors and structures. A new hit refreshes the same target for 120 ticks or uses the last free slot (`0x438B00`). The target health bar at Anub01 fight update 90 tests the sampling order.
2. The colour fill at `0x47A9CB` clears the first 404 rows. The lower 76 rows persist. The fixed panel is repainted for four pictures at the start and when the counter passes 300 (`0x47A9D5` through `0x47AA5E`). When a music switch at the end of a frame writes four to the same counter (`0x4B3AAA`), repaint the next four pictures. In `ANUB05_wild7` the switches at updates 1, 79 and 104 renew this count. Without those repaints the samples at updates 60, 140 and 220 keep 5, 28 and 28 stray pixels from earlier frames. OpenOutwars also refreshes the base on the first capture after a gap in drawing. Such a capture cannot show residue from intervening pictures that were never drawn.
3. Slot 2 holds the active instruments. The last x coordinate in the clip is the width itself (`0x4F9B24`). At width 640 this admits an extra tile column with surface offset zero. Its visible texels can appear in the top left corner. In `OASIS2_fight6` at update 170, 48 such pixels survive the scene. `ow_tiles_begin_panel` and `tl_dots` model this with a bounded destination in the first tile and separate coverage for the extra column.
4. Switching to slot 0 at `0x47AA8B` keeps the coverage bits. The sight strokes must have both ends inside the vertical bounds (`0x4AD9E0`). The recent health bars follow (`0x438D54`). The world then fills the remaining pixels (`0x4F32EC`). The last scene tile includes rows 404–407, which is why a pixel of the scene can remain on the panel in later frames. `test_classic.c` exercises this boundary and the extra column with synthetic data.

The public C function `ow_game_software_view` returns the 640 × 404 scene alone or the full 640 × 480 frame before text. It accepts the water clock in microseconds. The live path uses simulation time. The reference test supplies the value read at `0x4D4F11` on each sampled update. In play and in PNG captures the standalone HUD can add text and shell overlays. Windows GDI glyphs, display scaling and hardware rendering are outside the pixel checks.

`tools/emulate_picture.py` runs the supplied GOG 1.0 program under Unicorn. It verifies the play against the recorded update hashes and prints only names, update numbers, water times and checksums. The scene pass restores the empty tile masks just before the world is drawn. With `--cockpit` the original keeps the panel and its masks. Use `--only Anub01_fight6` to run one recording.

```sh
python3 tools/emulate_picture.py "$GAME_DIR"
python3 tools/emulate_picture.py "$GAME_DIR" --cockpit
python3 tools/emulate_picture.py "$GAME_DIR" --pair --detail low --jobs 4
python3 tools/emulate_picture_parts.py "$GAME_DIR"
```

When a picture is not the same, `--only NAME --out DIR` writes the whole play and its pictures down, outside the repository. `tools/emulate_game.py compare` then says whether the play is the same.

`test_picture_parts.c` checks synthetic examples without game files. It compares all 32 colour lists of a shared palette, cycling clouds and their lights, and the coordinates, phase and random stream of three lightning bolts. Fourteen mesh cases check clipped coordinates, depth order, texture planes, fog and two water modes before rasterization. An additional pair checks an absent or out-of-range texture. The reference generator needs the GOG executable, sine table and Unicorn 2.x. See also `test_panel.c` for the contacts, gauges and timers.

### The same scene on a graphics card

In **Classic: Direct3D**, a loaded mission at 4:3 draws the polygons that the original gives to its card. `ow_classic_hard` goes through the same scene as the software picture and makes them by the rules of `packet_d3d` (`0x4D7950`). `ow_render_scene_draw_hard` hands them to the active backend. The general renderer still draws for other shapes of the picture, for a camera of one's own and where the scene is missing.

| | What the original does |
| --- | --- |
| Order | From the farthest of the 4,096 steps to the nearest, and within one from the last polygon to the first (`0x4F1564`). No depth buffer, no culling (`0x4F0A8C`). It is the software renderer's order backwards. |
| Corners | Scale and middle of the view are whole dots, 320 and 202 (`0x4C576C`, `0x4C56B0`). A corner stays within 639.9 and 479.9. |
| Fog | One for all three colours, at each corner: 255 − z · 255 / range, in the alpha of the specular colour. The range is the mission's divided by the mean of its three factors, cut to a whole number (`0x4E7EA8`). What lets something through has no fog. |
| Colour | White with a texture, whatever lamps there are, or the polygon's own. |
| Textures | 1, 5, 5 and 5 bits (`0x4D4111`). Index 255 has no alpha. Such a dot takes the mean colour of the solid ones beside it, so that the filter leaves no dark edge (`0x5081B4`). Linear filter, but the nearest dot for textures flagged 0x80. Half a dot is left out all around where there are holes and a filter. |
| Blending | By the texture's alpha where it has holes. Clouds, glows and ribbons cover three quarters of what is under them (alpha `0xC0`), a shadow less than a quarter (`0x3C`). Mode 2, which no polygon of the game's files has, only makes darker (`0x4F0DEC`). |
| Panel | After the scene, and in software before it. The pieces are the same, in the opposite order (`0x4424E0`, `0x43E30C`, `0x43F878`). The port puts [its software cockpit](#drawing-the-cockpit) over the scene. A card counts the dots of a piece between its corners, for example 0 to 198 over 199 dots, so there the panel can lie one dot further to the right and down. |

**The check.** `tools/emulate_direct3d.py` gives the original a card that draws nothing. The game finds it through DirectDraw, sets it up, asks for its texture formats and loads its textures, all with its own code. Only the registry's `Renderer` is told to it. It plays the 54 recordings of `fight.txt` and `wild.txt` with it, and they are the same in every update as with the software renderer. `test_recordings` compares the 182 pictures: **34,011 polygons, their order, every bit of their corners, fog, filter, blending and the dots of their textures**. All are the same. It also compares the cockpit that lies over the scene with the software picture, dot by dot. Only what the software renderer can leave in the first tile (3 [above](#drawing-the-cockpit)) is not there, for a card has nothing of that.

`test_card_picture` looks at the rest of the way, from these polygons to the screen. It draws them a second time with a card of a few lines of C that does what Direct3D says, dot by dot. The two pictures are the same but for rounding, in all 27 missions and in the 182 pictures of the recordings: on average less than 0.5 of 255 off, and at most 3 dots in 1,000 more than 8 off.

Not in the check are the words, a real card with its 16 bits a dot, and what a card of 1998 could not do. For one that takes no more than 256 dots a side the game makes its 512-dot textures smaller, for one without alpha it uses a colour key (`0x5080CC`), and for one without blending a pattern of holes (`0x4F0FDA`).

```sh
python3 tools/emulate_direct3d.py "$GAME_DIR" --jobs 4 > tests/phase4/direct3d_golden.h
python3 tools/emulate_direct3d.py "$GAME_DIR" --only Jug01_fight6 --out DIR
OW_TEST_GAME_DIR="$GAME_DIR" OW_RECORDINGS=Jug01_fight6 OW_POLYGONS_OUT=DIR2 ./test_recordings
OW_TEST_GAME_DIR="$GAME_DIR" OW_CARD_PICTURES=Jug01,Rag06 OW_CARD_OUT=DIR ./test_card_picture
```

The first of these makes the reference. The next two write the polygons as text, one in a line, so that `diff` names one that is not the same. The last keeps both pictures.

Model decoding can be checked before any renderer exists: `tools/dpc_tool.py --obj` exports a model or level with its textures, and `tools/obj_preview.py` draws the export to a PNG.

## Backends

1. **OpenGL 3.3 core, first.** OpenJKDF2 renders this way, and it covers every target: Windows, Linux and macOS, on x64 and arm64. Keep the shaders to the OpenGL ES 3.0 subset. That is what WebGL 2 runs, so the browser build (and any mobile one) can share this renderer. Apple deprecated OpenGL in 2018 and froze it at version 4.1. That is enough for this plan, and the second backend is the insurance if Apple ever removes it.
2. **SDL3's GPU API, second.** It runs natively on Vulkan, Metal and Direct3D 12. Add it when the enhanced mode outgrows OpenGL, or if macOS drops OpenGL. It needs a shader cross-compilation step and newer GPUs, and it adds nothing for parity, which is why it comes second.

Not chosen: bgfx (C++, with its own shader toolchain) and raw Vulkan (a lot of code for a 1998 scene).

Game code talks only to our renderer interface, never to a backend, so the second backend stays a contained job.

## Classic modes (parity)

The original software and Direct3D paths have different rendering rules. OpenOutwars exposes two classic settings (decided with Andrei, 9 December). Both present through the renderer interface.

- **Classic: Direct3D** draws [what the original gives to its card](#the-same-scene-on-a-graphics-card): one fog rate, the mean over the three colour channels, and filtered textures except those flagged 0x80. In 1998 this path's look also depended on each player's card and driver, so this version means the path's rules on today's hardware, not one exact picture.
- **Classic: Software** uses the [software picture](#the-same-picture-without-a-graphics-card) above, including per-channel fog and the original front-to-back tile coverage.

Shared presentation goals for the two classic modes include

- The original resolution, scaled up by whole multiples, at the original 4:3 aspect.
- The original's 30 fps cap, which PCGamingWiki reports.
- The original's texture filtering, colour-key transparency, fog and lighting, with the `.MIS` atmosphere block and the detail level applied as the original applies them (above).
- Optional 16-bit colour dithering for the period look.
- The menus, the HUD and the movies all go through the same layer.

## Enhanced mode

The [standalone gameplay path](enhanced.md#where-the-picture-comes-from) uses the simulation's collected meshes, texture palettes, lamp and haze data. The notes below include longer-term design goals.

- **Picture quality:** any resolution, widescreen with a corrected field of view, multisample anti-aliasing, anisotropic filtering, mipmaps, and a 24- or 32-bit depth buffer against z-fighting.
- **High refresh rates.** The original caps at 30 fps, and its game logic is tied to that rate in places. The Hydrans' motions go on by one frame with each update, their bites hurt with each, and whoever falls gathers speed with each, however long it took ([The other ground classes](reverse-engineering.md#the-other-ground-classes)). So the logic keeps its original rate (the standalone steps every 33 ms), and the extra frames are to be interpolated.
- **Classic switches, one at a time.** Any of the classic modes' switches can be turned on by itself, such as the software path's per-channel fog at any resolution.
- **Later:** per-pixel lighting, normal maps, shadows and bloom, all possible within OpenGL 3.3.

## HD texture replacement

Build this in from the first renderer work:

- **Keyed by content.** When the game uploads a texture, hash its pixels, plus the palette if it has one. Replacements are keyed by that hash rather than by file name, so they work whichever archive the original came from.
- **Dump mode.** It saves every uploaded texture as a PNG named by its hash. That folder is the worklist for artists or an upscaler.
- **Any resolution.** Replacements can be any size, because texture coordinates are relative. Mipmaps are generated, and GPU-compressed formats are used where the card supports them.
- **Fallback.** The original texture stays in use wherever there is no replacement, so a partial pack works.

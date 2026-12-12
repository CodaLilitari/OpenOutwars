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

## What the original draws

Both classic modes (below) have to match each of these; where the original's software and Direct3D paths differ, the list says so. They are read from the code so far; the formats are in [data-files.md](data-files.md#other-formats-preliminary).

- **Scene graph.** `render_hierarchy` culls groups by their bounding spheres and picks a level of detail by distance (scaled by the detail level, below), an animation's current frame and a switch's current state. A zone draws its detailed inside child when the camera is inside one of its volumes, and a coarse stand-in otherwise. Scale nodes change the precision of coordinates by powers of 2, starting from the shift in the `.dpc` header.
- **Meshes.** Triangles and quads, culled when they face away; sprites that face the camera; and vertical sprites that turn only about z, which meshes with special ids 7308 and 7309 animate. Smooth-shaded polygons light each corner from the mesh's vertex normals; some polygons carry a colour per corner instead.
- **Textures.** 8 bits per pixel with a 256-colour palette, up to 512 × 512, in one table of 512 (`g_textures`) that each model's `.tpc` adds to. Colour 0x0000 is see-through in textures flagged for it. Textures flagged 0x80 are drawn without filtering (`d3d_set_texture_filter`, `0x4F0D8C`). Semi-transparent polygons blend in one of two modes, probably half-and-half and additive. Repeating textures wrap.
- **Colour and fog.** Polygon colours are `0x00RRGGBB`, and the renderer blends them with the mission's fog colour (`g_fogColour`, through `0x4D9084`). The fog's distances are below.
- **Still to read:** what the other detail settings below switch; how the software renderer applies its fog factors; the lantern and sensor degradation; the lighting for smooth shading; and the 2D layer for menus, the HUD and movies. (Opcode 15's data turned out to be collision, not rendering: a heightfield, in [data-files.md](data-files.md#other-formats-preliminary).)

### Fog, clip range and detail level

When a mission starts (`0x48B728`), the game hands the `.MIS` atmosphere block ([data-files.md](data-files.md)) to the renderer:

- **Fog** is on only when both the mission's Fog On byte and the player's Fog Enabled setting are: mission start reloads the settings (`0x46D580`), which AND the two (`0x46D6A5`). Each colour channel's fog power p, clamped to at most 1, becomes a factor 2/p (`0x48B810`). The software renderer keeps the three factors (`0x52D41C` to `0x52D424`), so each channel can fog at its own rate. The Direct3D path keeps only their sum divided by 6, the mean of 1/p (`0x52D2B4`, set at `0x4E7F2C`), and sets its fog end to the fog range divided by that mean (`0x4E7EA8`): a power of 1 ends the fog at the range and a power of 0.5 at half of it.
- **The fog range and clip range** are scaled by the detail level, below. The clip range is then cut to a whole number and kept as a float (`0x4D4DEC`, `0x52D1D8`). `render_mesh` copies it into its draw state beside the constant 0.1 (`0x4D5592`), which suggests the far and near planes.
- **The background colour** goes to `0x4E1C1C` (`0x435880`).
- **The lantern and sensor degradation** are read by game code (lantern `0x42ED4B` and `0x42B72A`, sensors `0x472BF9` and `0x473420`) that is not followed yet.

**Detail level.** The setup screen keeps the player's choice at `0xA04628`, 0 to 2, and saves 2 minus it as the registry value `Detail Level` under HKEY_LOCAL_MACHINE (`0x4B9BEC`). At 2, fog and clip reach their full ranges and levels of detail switch furthest out, so 2 draws the most. `0x46CFF4` also switches it during play, on what look like three key bindings (`0x46D0C2`). Mission start applies the level from `0xA04628`, then again from the registry when it reloads the settings. Each level has one function that sets the following:

| Setting | 0 (`0x46D7A8`) | 1 (`0x46D844`) | 2 (`0x46D8D8`) | Read by |
| --- | --- | --- | --- | --- |
| Fog range and clip range | × 0.5 | × 0.75 | × 1 | the fog and clip setters above |
| Level-of-detail divisor (`0x52D21C`) | 2248 | 2248 | 4095 | `render_hierarchy`; at 2248 every band ends at 0.74 of its distance at 4095 ([data-files.md](data-files.md#other-formats-preliminary)) |
| Float at `0x52D1E0` | 5000 | 7500 | 10000 | `render_mesh`, which compares the float at `0x1291D90` with it when `0x52D1DC` is set (`0x4D593D`) |
| `0x52D1DC` | 1 | 1 | 0 | `render_mesh` |
| `0x52D1D4` | 0 | 1 | 2 | `render_mesh` |
| `0x52D1F0` | 0 | 1 | 1 | `render_mesh` and `0x4F9FC4` |
| `0x52D2A4` | 0 | 0 | 1 | `0x4E6E88` |
| `0x52D42C` | 1 | 1 | 0 | the software rasteriser (`0x4FBF38` and three others) |

What the last six rows switch is not read yet.

Model decoding can be checked before any renderer exists: `tools/dpc_tool.py --obj` exports a model or level with its textures, and `tools/obj_preview.py` draws the export to a PNG.

## Backends

1. **OpenGL 3.3 core, first.** OpenJKDF2 renders this way, and it covers every target: Windows, Linux and macOS, on x64 and arm64. Keep the shaders to the OpenGL ES 3.0 subset. That is what WebGL 2 runs, so the browser build (and any mobile one) can share this renderer. Apple deprecated OpenGL in 2018 and froze it at version 4.1. That is enough for this plan, and the second backend is the insurance if Apple ever removes it.
2. **SDL3's GPU API, second.** It runs natively on Vulkan, Metal and Direct3D 12. Add it when the enhanced mode outgrows OpenGL, or if macOS drops OpenGL. It needs a shader cross-compilation step and newer GPUs, and it adds nothing for parity, which is why it comes second.

Not chosen: bgfx (C++, with its own shader toolchain) and raw Vulkan (a lot of code for a 1998 scene).

Game code talks only to our renderer interface, never to a backend, so the second backend stays a contained job.

## Classic modes (parity)

The original has two renderers, a software one and a Direct3D one, and they don't draw the same picture. So classic mode comes in two versions, one for each (decided with Andrei, 9 December). They are settings of our one renderer, not two renderers: each way the original's two paths differ becomes a switch, traced to its address.

- **Classic: Direct3D** follows the hardware path: one fog rate, the mean over the three colour channels, and filtered textures except those flagged 0x80. In 1998 this path's look also depended on each player's card and driver, so this version means the path's rules on today's hardware, not one exact picture.
- **Classic: Software** follows the software rasteriser (`0x4FBF38` and the functions around it): a fog rate for each colour channel, and whatever else it does differently, which is still to read. A software renderer draws the same pixels on every machine, so this version is the better target for automated screenshot comparisons with the original.

Both versions share the rest:

- The original resolution, scaled up by whole multiples, at the original 4:3 aspect.
- The original's 30 fps cap, which PCGamingWiki reports.
- The original's texture filtering, colour-key transparency, fog and lighting, with the `.MIS` atmosphere block and the detail level applied as the original applies them (above).
- Optional 16-bit colour dithering for the period look.
- The menus, the HUD and the movies all go through the same layer.

## Enhanced mode

- **Picture quality:** any resolution, widescreen with a corrected field of view, multisample anti-aliasing, anisotropic filtering, mipmaps, and a 24- or 32-bit depth buffer against z-fighting.
- **High refresh rates.** The original caps at 30 fps; whether its game logic is tied to that rate is not known yet. If it is, the logic keeps its original rate and the extra frames are interpolated.
- **Classic switches, one at a time.** Any of the classic modes' switches can be turned on by itself, such as the software path's per-channel fog at any resolution.
- **Later:** per-pixel lighting, normal maps, shadows and bloom, all possible within OpenGL 3.3.

## HD texture replacement

Build this in from the first renderer work:

- **Keyed by content.** When the game uploads a texture, hash its pixels, plus the palette if it has one. Replacements are keyed by that hash rather than by file name, so they work whichever archive the original came from.
- **Dump mode.** It saves every uploaded texture as a PNG named by its hash. That folder is the worklist for artists or an upscaler.
- **Any resolution.** Replacements can be any size, because texture coordinates are relative. Mipmaps are generated, and GPU-compressed formats are used where the card supports them.
- **Fallback.** The original texture stays in use wherever there is no replacement, so a partial pack works.

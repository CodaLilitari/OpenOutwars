# Renderer plan

Agreed with Andrei on 9 December 2026. The new renderer replaces the game's DirectDraw and Direct3D code, which is behind the Direct3D problems on modern systems that GOG works around with a wrapper.

## Where to cut in

Replace the game's own drawing layer: the functions that hand triangles, textures and 2D images to DirectDraw and Direct3D. GOG's `ddraw.dll` works one level lower, translating DirectX 1–7 calls to Direct3D 9, so it inherits that interface's limits. From one level higher we control resolution, aspect, filtering and which texture gets bound.

Finding that layer is the next reverse-engineering step: first the callers of `DirectDrawCreate`, then the Direct3D interfaces they reach through `QueryInterface`.

## Backends

1. **OpenGL 3.3 core, first.** OpenJKDF2 renders this way, and it covers every target: Windows, Linux and macOS, on x64 and arm64. Keep the shaders to the OpenGL ES 3.0 subset. That is what WebGL 2 runs, so the browser build (and any mobile one) can share this renderer. Apple deprecated OpenGL in 2018 and froze it at version 4.1. That is enough for this plan, and the second backend is the insurance if Apple ever removes it.
2. **SDL3's GPU API, second.** It runs natively on Vulkan, Metal and Direct3D 12. Add it when the enhanced mode outgrows OpenGL, or if macOS drops OpenGL. It needs a shader cross-compilation step and newer GPUs, and it adds nothing for parity, which is why it comes second.

Not chosen: bgfx (C++, with its own shader toolchain) and raw Vulkan (a lot of code for a 1998 scene).

Game code talks only to our renderer interface, never to a backend, so the second backend stays a contained job.

## Classic mode (parity)

- The original resolution, scaled up by whole multiples, at the original 4:3 aspect.
- The original's 30 fps cap, which PCGamingWiki reports.
- The original's texture filtering, colour-key transparency, fog and lighting. The `.MIS` environment block carries per-mission colours and distances that look like fog and ambient light ([data-files.md](data-files.md)), so parity means applying them exactly as the original does.
- Optional 16-bit colour dithering for the period look.
- The menus, the HUD and the movies all go through the same layer.

## Enhanced mode

- **Picture quality:** any resolution, widescreen with a corrected field of view, multisample anti-aliasing, anisotropic filtering, mipmaps, and a 24- or 32-bit depth buffer against z-fighting.
- **High refresh rates.** The original caps at 30 fps; whether its game logic is tied to that rate is not known yet. If it is, the logic keeps its original rate and the extra frames are interpolated.
- **Later:** per-pixel lighting, normal maps, shadows and bloom, all possible within OpenGL 3.3.

## HD texture replacement

Build this in from the first renderer work:

- **Keyed by content.** When the game uploads a texture, hash its pixels, plus the palette if it has one. Replacements are keyed by that hash rather than by file name, so they work whichever archive the original came from.
- **Dump mode.** It saves every uploaded texture as a PNG named by its hash. That folder is the worklist for artists or an upscaler.
- **Any resolution.** Replacements can be any size, because texture coordinates are relative. Mipmaps are generated, and GPU-compressed formats are used where the card supports them.
- **Fallback.** The original texture stays in use wherever there is no replacement, so a partial pack works.

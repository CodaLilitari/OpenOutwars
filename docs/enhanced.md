# Enhanced picture and local sound packs

The standalone engine uses the player's installation as its source. A pack is optional. No game data, replacement audio, screenshots or model weights belong in this repository.

## What to run

Use a desktop build with the renderer, SDL3 audio and FFmpeg. The [standalone build instructions](phase4.md) describe the base build. The optional sound inventory target requires the movie decoder so that a successful run includes spoken briefings and cinematics. Run these commands from an external working directory. Substitute the paths to the installation, build and pack.

```sh
cmake --build /build --target openoutwars ow_sound_catalog
/build/openoutwars --offline --shell --game-dir /game --overlay-dir /saves \
  --renderer gl3 --visual-mode enhanced --width 1920 --height 1080 \
  --sfx-pack /local/HD-Audio --limit-mix
```

Use `--renderer sdl3gpu` for SDL GPU. Omit `--sfx-pack` to hear the original assets. The two settings are independent. A headless CLI run disables audio and cannot demonstrate a working sound pack.

The optional `--limit-mix` switch works with the original recordings too. It protects the combined output when voices, effects and the score overlap. [ow_peak_limiter.c](../src/audio/ow_peak_limiter.c) looks for peaks at four times the output rate, uses the same gain for both ears and keeps a delay of 135 frames (3.06 ms at 44.1 kHz). A quiet signal after release passes unchanged apart from that delay. The pack lookup, simulation, disc clock and source cursors are independent of the limiter. For an offline render, pass 135 frames of silence through the limiter at the end and trim the initial delay. Leave the option off for direct mixer comparisons. [test_audio_mixer.c](../tests/phase3/test_audio_mixer.c) measures the delay, stereo ratio, mute behaviour, inter-sample response and callback boundaries.

## Where the picture comes from

`ow_picture_step` collects poses, scene hierarchy, attachments, shadows and billboards on simulation updates. Once a mission has a collected frame, the Enhanced player camera draws those same objects through `ow_render_scene_draw_picture` in [ow_render_scene.c](../src/standalone/ow_render_scene.c). The original lens still governs the simulation. The presentation pass clips for the output aspect ratio, keeps floating point positions and texture coordinates, and maps face order to depth while preserving distance for perspective interpolation. That allows material batching without running animation or choosing random frames again.

Both [OpenGL](../src/renderer/gl3/ow_gl3_shaders.h) and [SDL GPU](../src/renderer/sdl3gpu/shaders/ow_scene.frag.hlsl) evaluate per-face fog and local lights. A bounded four-neighbour detail filter acts only on magnified opaque textures. The shadow lift leaves black and the fog colour unchanged. Index 255 is transparent on keyed pictures. Multisampled targets can use that coverage at cutout edges. The HUD is composited separately in [ow_hud.c](../src/standalone/ow_hud.c). Switching modes, using an explicit inspection camera, viewing a menu or capturing before the first tick can take other paths. Classic Software has its own rasterizer.

The anisotropic filter uses the same sampling pattern in OpenGL, Vulkan and Direct3D 12. Each pixel covers an area in the source texture. The short axis determines the mip level. Up to 16 trilinear samples cover the long axis. Some SDL GPU drivers leave empty levels when reducing a rectangular texture beyond one row or column. The SDL GPU uploader stops at that strip, and all three shaders sample along its remaining axis. [The rectangular texture test](../tests/phase3/test_renderer_sdl3gpu.c) checks detail across stripes and the average colour at a distance, in both orientations. Nearest and Classic D3D filtering stay separate.

In Enhanced, [ow_shell.c](../src/standalone/ow_shell.c) reads the hangar and suit portraits from the local menu archives. The text controls remain usable if those images are absent. The game transforms button edges and talking portraits back to the same output pixel coordinates used by the mouse. The Enhanced HUD uses 1.5× at 1280 × 720 and 2× at 1920 × 1080. [ow_camera.h](../src/standalone/ow_camera.h) defines the scale shared by the instruments and the camera. The pause dialog overlays the collected view. A return to play before the next tick should show the same pixels.

A finished PNG stores the displayed RGB values with opaque alpha. Texture dumps, masks and low-level renderer readbacks retain their original alpha.

For a single picture, use the CLI or the existing MCP `capture_frame` tool. The CLI reports `PICTURE collected_faces=N` when the collected path ran. The MCP receipt includes `collected_faces`, zero for other paths. This measures the size of the face list before the GPU draws it. Both report the actual renderer backend and the SDL GPU driver when applicable. The comparison rejects a silent fallback to OpenGL.

```sh
/build/openoutwars --offline --headless --game-dir /game --mission Jug01 \
  --frames 60 --seed 1 --renderer gl3 --visual-mode enhanced \
  --width 960 --height 540 --capture-png /checks/jug.png
python -B /source/tools/check_enhanced.py --exe /build/openoutwars --game-dir /game \
  --out /checks/new-run --compare sdl3gpu --max-mae 0.15
```

[check_enhanced.py](../tools/check_enhanced.py) runs serially. Use `--mission Jug01` for a quick check. Use `--gpu-driver vulkan` or `--gpu-driver direct3d12` with SDL GPU to require a particular driver. The script verifies the saved PNG digest and records the state hash, face count, renderer, driver and mean absolute RGB error per channel in 8-bit units. It checks state and counts across backends. The threshold above is an example for the tested Windows GPU. Different drivers can rasterize edges differently. The map starts establish coverage of those frames only. The separate [render shell test](../tests/phase4/test_render_shell.c) checks repeated captures, switches through Classic, and preservation of state and the random stream.

## Inventory and playback

```sh
/build/ow_sound_catalog /game > originals.tsv
/build/ow_sound_catalog /game --export /work/new-pcm-directory > exported.tsv
/build/ow_sound_catalog /game --check /local/HD-Audio > resolved.tsv
```

[ow_sound_catalog.c](../tools/ow_sound_catalog.c) scans the base directory. It emits tab-separated rows with key, relative name, bank wave index, loop hint, sample rate, channel count and frames. The export directory must be new. Keep exports outside the game and the source checkout. The checker asks the mixer to resolve every entry. A missing replacement or decode error makes the check fail. This distinguishes pack coverage from the separate task of listening to the mix.

| Source | Key for `<lowercase SHA-256>.wav` | Path in the engine |
| --- | --- | --- |
| GRY waves, voices, decoded AVI tracks | PCM key | Sound bank or voice slot |
| WAV music and ambience | PCM key | File stream |
| CD tracks in Ogg Vorbis | Hash of the original encoded file | CD stream |

The PCM key in [ow_gry_bank.c](../src/audio/ow_gry_bank.c) covers a little-endian 32-bit rate, 16-bit channel count, 16-bit value 16 and interleaved signed 16-bit little-endian samples. Identical recordings share a file. CD keys are independent of rounding differences between Vorbis decoders. Export leaves Ogg files in place and reports zero in their PCM fields. The CD player measures duration using the source decoder before accepting a replacement. A separately supplied Ogg file has its own key.

Use **44,100 Hz PCM16** for the playback pack. This matches `OW_AUDIO_MIX_RATE` in [ow_audio.h](../src/audio/ow_audio.h), exactly doubles the 22,050 Hz inputs and preserves CD cue positions at 75 frames per second. A higher-rate master can be kept separately. For streamed replacements keep the channel count and duration. The [stream loader](../src/audio/ow_sound_pack.c) checks the RIFF and PCM lengths and format, accepts rates from 8,000 through 192,000 Hz and at most one frame of rounding, and limits a file to 128 MiB. The existing in-memory voice and bank loader retains its format conversion support. A missing or rejected file falls back to the supplied recording. [test_audio_wav_stream.c](../tests/phase3/test_audio_wav_stream.c) exercises acceptance and fallback.

For the supplied GOG 1.0 directory the inventory has 1,176 rows. These comprise 871 voice WAVs, 167 waves in 11 GRY banks, 71 AVI soundtracks, 37 WAV streams and 30 CD tracks. They resolve to 1,163 distinct keys. Other installations, codecs or custom files can change that count.

"""Out-of-tree QA instrumentation builder for Phase 2 live comparisons.

Python 3, standard library only. Never modifies the repository's src/hook/.
Instead, copies src/hook/*.{c,h,asm,ps1} into a caller-supplied build
directory, records SHA-256 manifests (sources.json and built-sources.json),
applies one of three clean instrumentation profiles:

  - mission_qa : All 965 hook sites (964 with OW_CD_FINDER=gog). Direct Mik01
                 launch on care_route.txt, software/D3D selection without
                 modifying the Windows Registry, immediate/buffered keyboard
                 injection, ENTRY/PRESENT/BACKBUFFER/FIXTURE/TILES/PKTYPE/
                 TARGET counters, 16-frame D3D offscreen readback (qapixels.c),
                 and live pre/post-hook 40-case check on 0x452244.
  - tile_ref   : Identical to mission_qa except the 6 software tile hooks
                 (sw_tiles_begin, sw_tiles_init, sw_view_setup, sw_view_select,
                 sw_tiles_pitch, sw_target_set) are omitted so the original
                 outwars.exe tile setup runs as the check_mik01.py --tile-reference
                 baseline.
  - movie_qa   : All 965 hook sites (964 with OW_CD_FINDER=gog). Plays
                 movies\\MIK01B.AVI muted via the hooked movie pipeline and
                 logs CLIP/MCI records matching tools/check_movie.py for both
                 clipcheck (natural completion) and clipcheck-quit (early quit).

Also provides stage_game_copy() to create isolated disposable copies of a
read-only GOG 1.0 Outwars install (optionally overlaying dgVoodoo2 DLLs).
"""

from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

TOOLS_DIR = Path(__file__).resolve().parents[1]
PHASE2_DIR = Path(__file__).resolve().parent
CARE_ROUTE_PATH = PHASE2_DIR / "care_route.txt"

if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import phase2_inventory as _inv  # noqa: E402

TILE_HOOK_NAMES = (
    "sw_tiles_begin",
    "sw_tiles_init",
    "sw_view_setup",
    "sw_view_select",
    "sw_tiles_pitch",
    "sw_target_set",
)

QAPIXELS_C = r"""/* Out-of-tree QA helper only. Summarizes a private D3D render target without
 * writing bitmaps or sampling a primary surface. */
#include <windows.h>
#include <ddraw.h>
#include <string.h>

long qa_pixels(void *target, unsigned *out)
{
    LPDIRECTDRAWSURFACE s = (LPDIRECTDRAWSURFACE)target;
    DDSURFACEDESC desc;
    HRESULT hr;
    int x, y;
    unsigned total = 2166136261u, center = 2166136261u, hud = 2166136261u, count = 0;
    if (!s) return -1;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface_GetSurfaceDesc(s, &desc);
    if (hr != DD_OK) return hr;
    out[0] = desc.ddsCaps.dwCaps;
    out[1] = desc.ddpfPixelFormat.dwRGBBitCount;
    out[2] = desc.dwWidth;
    out[3] = desc.dwHeight;
    if ((out[0] & DDSCAPS_PRIMARYSURFACE) ||
        !(out[0] & (DDSCAPS_3DDEVICE | DDSCAPS_OFFSCREENPLAIN)) ||
        out[2] != 640 || out[3] != 480 || (out[1] != 16 && out[1] != 32))
        return -2;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface_Lock(s, NULL, &desc, DDLOCK_READONLY | DDLOCK_WAIT, NULL);
    if (hr != DD_OK) return hr;
    if (desc.lpSurface && desc.dwWidth == 640 && desc.dwHeight == 480 &&
        desc.lPitch >= (int)(out[1] * 80) && desc.lPitch <= 16384) {
        const int n = (int)(out[1] / 8);
        for (y = 0; y < 480; y++) {
            const unsigned char *p = (const unsigned char *)desc.lpSurface + y * desc.lPitch;
            for (x = 0; x < 640 * n; ++x) {
                unsigned c = p[x];
                if (c) ++count;
                total = (total ^ c) * 16777619u;
                if (y >= 120 && y < 360 && x >= 160 * n && x < 480 * n)
                    center = (center ^ c) * 16777619u;
                if (y >= 400)
                    hud = (hud ^ c) * 16777619u;
            }
        }
        out[4] = total;
        out[5] = center;
        out[6] = hud;
        out[7] = count;
    } else {
        hr = -3;
    }
    if (IDirectDrawSurface_Unlock(s, desc.lpSurface) != DD_OK) return -4;
    return hr;
}

/* IDirect3DDevice2 vtable subset (GetStats at slot 5, GetRenderTarget at slot 16). */
typedef struct { DWORD size, tri, lines, points, spans, vertices; } QaD3dStats;
typedef struct {
    void *unused[5];
    HRESULT (STDMETHODCALLTYPE *GetStats)(void *, QaD3dStats *);
    void *unused2[10];
    HRESULT (STDMETHODCALLTYPE *GetRenderTarget)(void *, LPDIRECTDRAWSURFACE *);
} QaD3dDeviceMethods;

long qa_offscreen(void *dev, void *dd, void *expected, unsigned *out)
{
    QaD3dStats s;
    LPDIRECTDRAWSURFACE actual = NULL, copy = NULL;
    DDSURFACEDESC desc;
    HRESULT hr;
    QaD3dDeviceMethods *api;
    unsigned src[8], dst[8];
    LPDIRECTDRAW2 draw = (LPDIRECTDRAW2)dd;
    memset(src, 0, sizeof(src));
    memset(dst, 0, sizeof(dst));
    if (!dev || !dd || !expected) return -10;
    api = *(QaD3dDeviceMethods **)dev;
    memset(&s, 0, sizeof(s));
    s.size = sizeof(s);
    out[0] = (unsigned)api->GetStats(dev, &s);
    out[1] = s.tri;
    out[2] = s.vertices;
    hr = api->GetRenderTarget(dev, &actual);
    out[3] = (unsigned)hr;
    out[4] = (hr == DD_OK && actual == (LPDIRECTDRAWSURFACE)expected) ? 1u : 0u;
    if (hr != DD_OK || !actual) {
        actual = (LPDIRECTDRAWSURFACE)expected;
        IDirectDrawSurface_AddRef(actual);
    }
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface_GetSurfaceDesc(actual, &desc);
    if (hr != DD_OK || (desc.ddsCaps.dwCaps & DDSCAPS_PRIMARYSURFACE) ||
        !(desc.ddsCaps.dwCaps & DDSCAPS_3DDEVICE) ||
        desc.dwWidth != 640 || desc.dwHeight != 480 ||
        (desc.ddpfPixelFormat.dwRGBBitCount != 16 &&
         desc.ddpfPixelFormat.dwRGBBitCount != 32)) {
        IDirectDrawSurface_Release(actual);
        return -12;
    }
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwWidth = 640;
    desc.dwHeight = 480;
    desc.dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_CAPS;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
    hr = IDirectDraw2_CreateSurface(draw, &desc, &copy, NULL);
    out[5] = (unsigned)hr;
    if (hr == DD_OK && copy) {
        hr = IDirectDrawSurface_Blt(copy, NULL, actual, NULL, DDBLT_WAIT, NULL);
        out[6] = (unsigned)hr;
        if (hr == DD_OK) {
            hr = qa_pixels(copy, dst);
            out[7] = (unsigned)hr;
            out[8] = dst[4];
            out[9] = dst[5];
            out[10] = dst[7];
        }
        IDirectDrawSurface_Release(copy);
    }
    hr = qa_pixels(actual, src);
    out[11] = (unsigned)hr;
    out[12] = src[4];
    out[13] = src[5];
    out[14] = src[7];
    IDirectDrawSurface_Release(actual);
    return hr;
}
"""


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _replace_exact(text: str, target: str, replacement: str, label: str) -> str:
    count = text.count(target)
    if count != 1:
        raise ValueError(f"Expected 1 occurrence of {label!r}, found {count}")
    return text.replace(target, replacement, 1)


def _strip_tile_hooks(proxy_text: str) -> str:
    """Remove the 6 software tile hook rows from ff_hooks for tile_ref control."""
    result = proxy_text
    for name in TILE_HOOK_NAMES:
        pattern = re.compile(
            r"^[ \t]*\{0x[0-9A-Fa-f]+u,\s*\{[^}]+\},\s*\d+,\s*-?\d+,\s*\n"
            r"[ \t]*\(const void \*\)ow_hook_" + re.escape(name) + r",\s*NULL,\s*\""
            + re.escape(name) + r"\"\},\s*\n",
            re.M,
        )
        new_result, n = pattern.subn("", result)
        if n != 1:
            raise ValueError(f"Expected 1 hook entry for {name}, removed {n}")
        result = new_result
    return result


def _instrument_direct_va_calls(proxy_text: str) -> str:
    """Wrap direct typed exe VA invocations in dinput_proxy.c with qa_va_call()."""
    lines = proxy_text.splitlines(keepends=True)
    direct_lines: set[int] = set()
    for _addr, ln in _inv.call_sites(proxy_text):
        direct_lines.add(ln)
    for _addr, ln in _inv.supplemental_sites(proxy_text):
        direct_lines.add(ln)

    va_pat = re.compile(r"\bva\s*\(\s*ow_exe_base\s*,\s*(0[xX][0-9A-Fa-f]+[uU]?|OW_[A-Z0-9_]+)\s*\)")

    def _wrap_code_va(match: re.Match[str]) -> str:
        tok = match.group(1)
        if tok in ("OW_FGETC_VA", "OW_UNGETC_VA", "OW_CD_FIND_VA"):
            return f"qa_va_call({tok})"
        if tok.lower().startswith("0x"):
            val = int(tok.rstrip("uU"), 16)
            if _inv.TEXT_START <= val < _inv.TEXT_END:
                return f"qa_va_call({tok})"
        return match.group(0)

    for idx in sorted(direct_lines):
        line = lines[idx - 1]
        if "game_tu_call_regs(" in line or "ow_local_hud_pass(" in line:
            continue
        if "va(ow_exe_base," in line:
            lines[idx - 1] = va_pat.sub(_wrap_code_va, line)
        elif idx >= 2 and "va(ow_exe_base," in lines[idx - 2]:
            # Two-line invocation such as va(ow_exe_base,\n OW_CD_FIND_VA)
            merged = lines[idx - 2] + line
            replaced = va_pat.sub(_wrap_code_va, merged)
            if replaced != merged:
                lines[idx - 2] = replaced
                lines[idx - 1] = ""
    return "".join(lines)


def _mission_qa_header(route_code: str) -> str:
    return (
        r"""
/* ---- Out-of-tree Phase 2 mission QA instrumentation (never in repo src/hook) ---- */
extern ow_dword OW_STD GetTickCount(void);
extern ow_bool OW_STD DestroyWindow(ow_handle hwnd);
extern long qa_offscreen(void *dev, void *dd, void *expected, unsigned *out);

int qa_enabled;
int qa_d3d;
unsigned qa_entry_texture_pumps;

static char qa_dir[260];
static char qa_mode[64];
static char qa_params[160];
static int qa_flip;
static int qa_buffered;
static int qa_in_mission;
static int qa_phase;
static int qa_suppress_targets;
static ow_dword qa_start_ms;
static unsigned qa_polls;
static unsigned qa_draws;
static int qa_t;
static int qa_mask;
static int qa_prev_mask;
static int qa_countdown_logged;
static int qa_in_kbd_poll;
static int qa_ev_batch_done;

static unsigned qa_blt_count;
static unsigned qa_blt_bad;
static unsigned qa_flip_count;
static unsigned qa_flip_bad;
static unsigned qa_bb_locks;
static unsigned qa_bb_unlocks;
static unsigned qa_bb_bad;
static unsigned qa_fix_immediate;
static unsigned qa_fix_presses;
static unsigned qa_fix_releases;
static unsigned qa_fix_bad;

static unsigned qa_entry_input_poll;
static unsigned qa_entry_input_keyboard;
static unsigned qa_entry_input_pointer;
static unsigned qa_entry_input_joystick;
static unsigned qa_entry_input_merge_keys;
static unsigned qa_entry_input_read_keys;
static unsigned qa_entry_input_read_events;
static unsigned qa_entry_input_sequence;
static unsigned qa_entry_input_tree_init;
static unsigned qa_entry_input_tree_build;
static unsigned qa_entry_message_pump;
static unsigned qa_entry_sw_tiles_begin;
static unsigned qa_entry_sw_tiles_init;
static unsigned qa_entry_sw_view_setup;
static unsigned qa_entry_sw_view_select;
static unsigned qa_entry_sw_tiles_pitch;
static unsigned qa_entry_sw_target_set;
static unsigned qa_entry_backbuffer_lock;
static unsigned qa_entry_backbuffer_unlock;
static unsigned qa_entry_render_begin_scene;
static unsigned qa_entry_render_end_scene;
static unsigned qa_entry_d3d_begin_scene;
static unsigned qa_entry_d3d_end_scene;
static unsigned qa_entry_sw_begin_scene;
static unsigned qa_entry_packet_draw;
static unsigned qa_entry_action_cheat_dispatch;
static unsigned qa_entry_player_body_control_tick;
static unsigned qa_entry_mission_sim_tick;
static unsigned qa_entry_unit_stats_init_by_type;
static unsigned qa_entry_player_local_actions_tick;
static unsigned qa_entry_player_sim_tick;

static unsigned qa_tile_calls;
static int qa_pkt_route = -1;
static unsigned qa_pktype[3][2][256];
static unsigned qa_pkt_sw;
static unsigned qa_pkt_d3;
static unsigned qa_pkt_bad;

#define QA_TARGET_SLOTS 4096u
typedef struct {
    uint32_t va_addr;
    unsigned cnt[3];
} qa_target_slot;
static qa_target_slot qa_targets[QA_TARGET_SLOTS];
static unsigned qa_outside[3];

static int qa_c181_in_fixture;
static unsigned qa_c181_orig_hash[40];
static unsigned qa_c181_inst_hash[40];
static unsigned qa_c181_orig_ok;
static unsigned qa_c181_inst_ok;
static unsigned qa_c181_diff;
static unsigned qa_c181_live_452244;

#define PLAYER 0x0072365Cu
#define I(a) (*(int32_t *)va(ow_exe_base, (uint32_t)(a)))
#define U(a) (*(uint16_t *)va(ow_exe_base, (uint32_t)(a)))
#define B(a) (*(uint8_t *)va(ow_exe_base, (uint32_t)(a)))

static void qa_emit(const char *line)
{
    char path[300];
    ow_handle f;
    ow_dword n = 0;
    size_t len;
    if (!qa_enabled || !qa_dir[0])
        return;
    wsprintfA(path, "%strace.txt", qa_dir);
    f = CreateFileA(path, OW_FILE_APPEND, 1u, NULL, OW_OPEN_ALWAYS, 0x80u, NULL);
    if (f == OW_INVALID_HANDLE)
        return;
    len = strlen(line);
    if (len > 0)
        WriteFile(f, line, (ow_dword)len, &n, NULL);
    WriteFile(f, "\r\n", 2u, &n, NULL);
    CloseHandle(f);
}

static void qa_note_target(uint32_t addr)
{
    uint32_t idx, step;
    int ph;
    if (!qa_enabled || qa_suppress_targets)
        return;
    ph = qa_phase;
    if (ph < 0 || ph > 2)
        ph = 0;
    if (addr < 0x00410000u || addr >= 0x0051DA00u) {
        qa_outside[ph]++;
        return;
    }
    idx = (addr * 2654435761u) & (QA_TARGET_SLOTS - 1u);
    for (step = 0; step < QA_TARGET_SLOTS; step++) {
        uint32_t cur = qa_targets[idx].va_addr;
        if (cur == addr) {
            qa_targets[idx].cnt[ph]++;
            return;
        }
        if (cur == 0u) {
            qa_targets[idx].va_addr = addr;
            qa_targets[idx].cnt[ph] = 1u;
            return;
        }
        idx = (idx + 1u) & (QA_TARGET_SLOTS - 1u);
    }
}

static void *qa_va_call(uint32_t addr)
{
    qa_note_target(addr);
    return va(ow_exe_base, addr);
}

static unsigned qa_fnv_bytes(unsigned h, const uint8_t *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        h = (h ^ (unsigned)p[i]) * 16777619u;
    return h;
}

static void qa_sample_tiles(uint32_t eax_ret)
{
    const uint8_t *view;
    const uint8_t *tiles;
    const uint8_t *steps;
    unsigned h_masks, h_bounds, h_flags, h_pitch, i;
    int32_t w, h;
    uint32_t start;
    unsigned nx, ny;
    char msg[260];

    if (!qa_enabled || qa_d3d)
        return;
    qa_tile_calls++;
    if (qa_tile_calls != 1u && qa_tile_calls != 3u && qa_tile_calls != 12u &&
        qa_tile_calls != 50u && qa_tile_calls != 100u)
        return;

    view = (const uint8_t *)va(ow_exe_base, 0x013A5470u);
    tiles = (const uint8_t *)va(ow_exe_base, 0x013A6DC8u);
    steps = (const uint8_t *)va(ow_exe_base, 0x013FADE8u);
    memcpy(&w, view + 0, 4);
    memcpy(&h, view + 4, 4);
    memcpy(&start, view + 28, 4);
    nx = (unsigned)view[24];
    ny = (unsigned)(uint8_t)(view[12] - view[8] + 1);

    h_masks = 2166136261u;
    h_pitch = 2166136261u;
    {
        static const unsigned stride_offs[8] = {
            0x00u, 0x18u, 0x4Cu, 0x54u, 0x5Cu, 0x60u, 0x64u, 0x68u
        };
        for (i = 0; i < 8u; i++)
            h_pitch = qa_fnv_bytes(h_pitch, steps + stride_offs[i], 4u);
    }
    for (i = 0; i < 5376u; i++) {
        const uint8_t *t = tiles + i * 64u;
        h_masks = qa_fnv_bytes(h_masks, t + 8, 8u);
        h_masks = qa_fnv_bytes(h_masks, t + 0x28, 8u);
        h_pitch = qa_fnv_bytes(h_pitch, t + 0x24, 4u);
    }
    h_bounds = qa_fnv_bytes(2166136261u, view + 0x44, 64u * 16u);
    h_flags = qa_fnv_bytes(2166136261u, view + 0x454, 5376u);

    wsprintfA(msg,
              "TILES n=%u x=%d y=%d nx=%u ny=%u start=%u eax=%08x masks=%08x bounds=%08x flags=%08x pitch=%08x",
              qa_tile_calls, (int)w, (int)h, nx, ny, (unsigned)start,
              (unsigned)eax_ret, h_masks, h_bounds, h_flags, h_pitch);
    qa_emit(msg);
}

static void qa_state(const char *tag)
{
    char msg[360];
    int32_t x = I(PLAYER + 36);
    int32_t y = I(PLAYER + 40);
    int32_t z = I(PLAYER + 44);
    unsigned rx = (unsigned)U(PLAYER + 48);
    unsigned ry = (unsigned)U(PLAYER + 50);
    unsigned rz = (unsigned)U(PLAYER + 52);
    int hp = (int)(int16_t)U(PLAYER + 0x20u);
    int armor = (int)(int16_t)U(PLAYER + 0xC8u);
    int32_t ticks = I(0x00954A28u);
    int32_t qcnt = I(0x00954A20u);
    int32_t qval = qcnt > 0 ? I(0x00954A00u) : 0;
    unsigned w0 = (unsigned)B(0x00A03878u);
    unsigned w1 = (unsigned)(I(0x00A03AB8u) != 0 ? 1u : 0u);
    ow_dword ms = GetTickCount() - qa_start_ms;
    int key_val = (tag[0] == 'E') ? 0 : qa_mask;

    wsprintfA(msg,
              "%s ms=%u f=%u ticks=%d poll=%u draw=%u xy=%d,%d,%d rot=%u,%u,%u hp=%d armor=%d live=%d gate=%d,%d,%d,%d q=%d,%d win=%u,%u key=%d",
              tag, (unsigned)ms, qa_polls, (int)ticks, qa_polls, qa_draws,
              (int)x, (int)y, (int)z, rx, ry, rz, hp, armor,
              (int)I(0x00530010u), (int)I(0x00954B74u), (int)I(0x00954B78u),
              (int)I(0x00954B7Cu), (int)I(0x00954B84u),
              (int)qcnt, (int)qval, w0, w1, key_val);
    qa_emit(msg);
}

static void qa_display_first(void)
{
    char msg[260];
    int32_t flag = I(0x01355BB4u);
    unsigned dev = (unsigned)I(0x01353B60u);
    unsigned view = (unsigned)I(0x01353B64u);
    unsigned surf = (unsigned)I(0x01353B4Cu);
    int32_t w = I(0x01353B38u + 0x58u);
    int32_t h = I(0x01353B38u + 0x5Cu);
    int32_t bpp = I(0x01353B38u + 0x64u);
    int32_t modes = I(0x01353BD8u);
    wsprintfA(msg,
              "DISPLAY first-present at=%u req=%d flag=%d dev=%x view=%x surf=%x %dx%dx%d modes=%d",
              (unsigned)(GetTickCount() - qa_start_ms), qa_d3d, (int)flag,
              dev, view, surf, (int)w, (int)h, (int)bpp, (int)modes);
    qa_emit(msg);
}

static int qa_is_sample_frame(unsigned f)
{
    static const unsigned frames[16] = {
        1u, 2u, 10u, 20u, 40u, 60u, 80u, 100u,
        120u, 140u, 325u, 850u, 1150u, 1495u, 1520u, 1680u
    };
    unsigned i;
    for (i = 0; i < 16u; i++)
        if (frames[i] == f)
            return 1;
    return 0;
}

static void qa_sample_d3d_surface(void)
{
    char msg[420];
    unsigned o[15];
    long hr;
    if (!qa_enabled || !qa_d3d || !qa_flip)
        return;
    if (!I(0x01355BB4u) || !I(0x01353B60u))
        return;
    if (!qa_is_sample_frame(qa_draws))
        return;
    memset(o, 0, sizeof(o));
    hr = qa_offscreen((void *)(uintptr_t)I(0x01353B60u),
                      (void *)(uintptr_t)I(0x01353B40u),
                      (void *)(uintptr_t)I(0x01353B4Cu), o);
    wsprintfA(msg,
              "SAMPLE f=%u hr=%x stats=%x tri=%u vert=%u target=%x same=%u create=%x blt=%x copy=%x,%08x,%08x,%u direct=%x,%08x,%08x,%u",
              qa_draws, (unsigned)hr, o[0], o[1], o[2], o[3], o[4], o[5], o[6],
              o[7], o[8], o[9], o[10], o[11], o[12], o[13], o[14]);
    qa_emit(msg);
}

static void qa_route_step(void)
{
    qa_mask = 0;
    if (strstr(qa_params, "idle") != NULL)
        return;
"""
        + route_code
        + r"""
}

static uint8_t qa_bind_scan(uint8_t action, uint8_t fallback)
{
    const uint8_t *tbl = (const uint8_t *)va(ow_exe_base, 0x01355BC4u);
    uint8_t sc = tbl[2u * (unsigned)action];
    return sc ? sc : fallback;
}

static int32_t qa_sim_key_state(void *obj, int32_t size, void *state)
{
    uint8_t *keys = (uint8_t *)state;
    (void)obj;
    if (!keys || size < 256) {
        qa_fix_bad++;
        return -1;
    }
    memset(keys, 0, (size_t)size);
    if (qa_mask & 1) keys[qa_bind_scan(0x22u, 0xC8u)] = 0x80u;
    if (qa_mask & 4) keys[qa_bind_scan(0x24u, 0xCBu)] = 0x80u;
    if (qa_mask & 8) keys[qa_bind_scan(0x25u, 0xCDu)] = 0x80u;
    qa_fix_immediate++;
    return 0;
}

static int32_t qa_sim_key_events(void *obj, uint32_t *events, uint32_t *count)
{
    uint32_t n = 0;
    uint32_t max_n;
    const uint8_t bits[3] = { 1u, 4u, 8u };
    uint8_t scans[3];
    int i;
    (void)obj;
    if (!events || !count) {
        qa_fix_bad++;
        return -1;
    }
    if (qa_ev_batch_done) {
        *count = 0u;
        return 0;
    }
    max_n = *count;
    scans[0] = qa_bind_scan(0x22u, 0xC8u);
    scans[1] = qa_bind_scan(0x24u, 0xCBu);
    scans[2] = qa_bind_scan(0x25u, 0xCDu);
    for (i = 0; i < 3 && n < max_n; i++) {
        if ((qa_mask & bits[i]) != 0) {
            events[n * 4u + 0u] = scans[i];
            events[n * 4u + 1u] = 0x80u;
            events[n * 4u + 2u] = 0u;
            events[n * 4u + 3u] = 0u;
            n++;
            qa_fix_presses++;
        } else if ((qa_prev_mask & bits[i]) != 0) {
            events[n * 4u + 0u] = scans[i];
            events[n * 4u + 1u] = 0x00u;
            events[n * 4u + 2u] = 0u;
            events[n * 4u + 3u] = 0u;
            n++;
            qa_fix_releases++;
        }
    }
    qa_prev_mask = qa_mask;
    qa_ev_batch_done = 1;
    *count = n;
    return 0;
}

static int32_t qa_sim_key_acquire(void *obj)
{
    (void)obj;
    return 0;
}

static void qa_note_packet_submit(uint32_t addr, const ow_cb_args *a)
{
    const uint8_t *pkt;
    uint8_t raw;
    int ph;
    if (!qa_enabled)
        return;
    if (addr != 0x004F9FC4u && addr != 0x004F15B4u)
        return;
    pkt = (const uint8_t *)(uintptr_t)(addr == 0x004F9FC4u ? a->eax : a->edx);
    if (!pkt) {
        qa_pkt_bad++;
        return;
    }
    raw = pkt[7];
    ph = qa_phase;
    if (ph < 0 || ph > 2) ph = 0;
    if (qa_pkt_route == 0 || qa_pkt_route == 1) {
        qa_pktype[ph][qa_pkt_route][raw]++;
        if (addr == 0x004F9FC4u) qa_pkt_sw++;
        else qa_pkt_d3++;
    } else {
        qa_pkt_bad++;
    }
}

static void qa_emit_entry(const char *name, unsigned val)
{
    char msg[120];
    wsprintfA(msg, "ENTRY %s %u", name, val);
    qa_emit(msg);
}

static void qa_emit_summary(void)
{
    char msg[260];
    unsigned ph, rt, raw;
    unsigned n_targets = 0;
    unsigned tot0 = 0, tot1 = 0, tot2 = 0;
    uint32_t sorted_va[QA_TARGET_SLOTS];
    unsigned sorted_idx[QA_TARGET_SLOTS];
    unsigned i, j;

    wsprintfA(msg, "BACKBUFFER locks=%u unlocks=%u bad=%u",
              qa_bb_locks, qa_bb_unlocks, qa_bb_bad);
    qa_emit(msg);
    wsprintfA(msg, "PRESENT blt=%u bad=%u flip=%u bad=%u",
              qa_blt_count, qa_blt_bad, qa_flip_count, qa_flip_bad);
    qa_emit(msg);
    wsprintfA(msg, "FIXTURE bad=%u immediate=%u presses=%u releases=%u",
              qa_fix_bad, qa_fix_immediate, qa_fix_presses, qa_fix_releases);
    qa_emit(msg);

    qa_emit_entry("input_poll", qa_entry_input_poll);
    qa_emit_entry("input_keyboard", qa_entry_input_keyboard);
    qa_emit_entry("input_pointer", qa_entry_input_pointer);
    qa_emit_entry("input_joystick", qa_entry_input_joystick);
    qa_emit_entry("input_merge_keys", qa_entry_input_merge_keys);
    qa_emit_entry("input_read_keys", qa_entry_input_read_keys);
    qa_emit_entry("input_read_events", qa_entry_input_read_events);
    qa_emit_entry("input_sequence", qa_entry_input_sequence);
    qa_emit_entry("input_tree_init", qa_entry_input_tree_init);
    qa_emit_entry("input_tree_build", qa_entry_input_tree_build);
    qa_emit_entry("message_pump", qa_entry_message_pump);
    qa_emit_entry("texture_pumps", qa_entry_texture_pumps);
    qa_emit_entry("sw_tiles_begin", qa_entry_sw_tiles_begin);
    qa_emit_entry("sw_tiles_init", qa_entry_sw_tiles_init);
    qa_emit_entry("sw_view_setup", qa_entry_sw_view_setup);
    qa_emit_entry("sw_view_select", qa_entry_sw_view_select);
    qa_emit_entry("sw_tiles_pitch", qa_entry_sw_tiles_pitch);
    qa_emit_entry("sw_target_set", qa_entry_sw_target_set);
    qa_emit_entry("backbuffer_lock", qa_entry_backbuffer_lock);
    qa_emit_entry("backbuffer_unlock", qa_entry_backbuffer_unlock);
    qa_emit_entry("render_begin_scene", qa_entry_render_begin_scene);
    qa_emit_entry("render_end_scene", qa_entry_render_end_scene);
    qa_emit_entry("d3d_begin_scene", qa_entry_d3d_begin_scene);
    qa_emit_entry("d3d_end_scene", qa_entry_d3d_end_scene);
    qa_emit_entry("sw_begin_scene", qa_entry_sw_begin_scene);
    qa_emit_entry("packet_draw", qa_entry_packet_draw);
    qa_emit_entry("action_cheat_dispatch", qa_entry_action_cheat_dispatch);
    qa_emit_entry("player_body_control_tick", qa_entry_player_body_control_tick);
    qa_emit_entry("mission_sim_tick", qa_entry_mission_sim_tick);
    qa_emit_entry("unit_stats_init_by_type", qa_entry_unit_stats_init_by_type);
    qa_emit_entry("player_local_actions_tick", qa_entry_player_local_actions_tick);
    qa_emit_entry("player_sim_tick", qa_entry_player_sim_tick);

    for (ph = 0; ph < 3u; ph++) {
        for (rt = 0; rt < 2u; rt++) {
            for (raw = 0; raw < 256u; raw++) {
                unsigned c = qa_pktype[ph][rt][raw];
                if (c != 0u) {
                    wsprintfA(msg, "PKTYPE %u %u %02X %u", ph, rt, raw, c);
                    qa_emit(msg);
                }
            }
        }
    }
    wsprintfA(msg, "PKTOTAL sw=%u d3=%u bad=%u", qa_pkt_sw, qa_pkt_d3, qa_pkt_bad);
    qa_emit(msg);

    for (i = 0; i < QA_TARGET_SLOTS; i++) {
        if (qa_targets[i].va_addr != 0u &&
            (qa_targets[i].cnt[0] || qa_targets[i].cnt[1] || qa_targets[i].cnt[2])) {
            sorted_va[n_targets] = qa_targets[i].va_addr;
            sorted_idx[n_targets] = i;
            n_targets++;
        }
    }
    for (i = 0; i < n_targets; i++) {
        for (j = i + 1u; j < n_targets; j++) {
            if (sorted_va[j] < sorted_va[i]) {
                uint32_t tv = sorted_va[i];
                unsigned ti = sorted_idx[i];
                sorted_va[i] = sorted_va[j];
                sorted_idx[i] = sorted_idx[j];
                sorted_va[j] = tv;
                sorted_idx[j] = ti;
            }
        }
    }
    for (i = 0; i < n_targets; i++) {
        const qa_target_slot *s = &qa_targets[sorted_idx[i]];
        tot0 += s->cnt[0];
        tot1 += s->cnt[1];
        tot2 += s->cnt[2];
        wsprintfA(msg, "TARGET %06X %u %u %u",
                  (unsigned)s->va_addr, s->cnt[0], s->cnt[1], s->cnt[2]);
        qa_emit(msg);
    }
    wsprintfA(msg, "TARGETS %u %u %u %u outside=%u,%u,%u",
              n_targets, tot0, tot1, tot2,
              qa_outside[0], qa_outside[1], qa_outside[2]);
    qa_emit(msg);

    wsprintfA(msg, "CLOSE181_LIVE 452244 original=%u installed=%u diff=%u live=%u",
              qa_c181_orig_ok, qa_c181_inst_ok, qa_c181_diff, qa_c181_live_452244);
    qa_emit(msg);
}

static void qa_init_env(void)
{
    char d3d_buf[16];
    char msg[260];
    qa_dir[0] = '\0';
    qa_mode[0] = '\0';
    qa_params[0] = '\0';
    d3d_buf[0] = '\0';
    if (!GetEnvironmentVariableA("OW_QA_DIR", qa_dir, (uint32_t)sizeof(qa_dir)))
        return;
    if (!qa_dir[0])
        return;
    GetEnvironmentVariableA("OW_QA_MODE", qa_mode, (uint32_t)sizeof(qa_mode));
    GetEnvironmentVariableA("OW_QA_D3D", d3d_buf, (uint32_t)sizeof(d3d_buf));
    GetEnvironmentVariableA("OW_QA_PARAMS", qa_params, (uint32_t)sizeof(qa_params));
    qa_d3d = (d3d_buf[0] == '1') ? 1 : 0;
    qa_flip = (strstr(qa_params, "flip") != NULL) ? 1 : 0;
    qa_buffered = (strstr(qa_params, "repeat") != NULL) ? 1 : 0;
    qa_enabled = 1;
    wsprintfA(msg, "QA mode=%s renderer=%d opts=%s", qa_mode, qa_d3d, qa_params);
    qa_emit(msg);
}
"""
    )


CLOSE181_PRE_POST_HELPER = r"""
/* Live pre/post-hook comparison of unit_stats_init_by_type (0x452244)
 * across all 36 valid unit types + 4 invalid boundary IDs inside DllMain. */
static void qa_close181_run(ow_handle exe, int installed_phase)
{
    static const int32_t ids[40] = {
        0x0064, 0x0096, 0x00C8, 0x00FA, 0x012C, 0x015E, 0x0190, 0x01C2,
        0x03E8, 0x03FC, 0x0406, 0x0410, 0x0424, 0x042E, 0x0438, 0x0442,
        0x044C, 0x0456, 0x0474, 0x047E, 0x0488, 0x0492, 0x04A6, 0x04B0,
        0x04BA, 0x04CE, 0x04D8, 0x04E2, 0x04EC, 0x04F6, 0x0514, 0x1394,
        0x13A4, 0x13B0, 0x13BA, 0x13C4, 0, -1, 0x0063, 0x13C5
    };
    uint8_t **slots;
    uint8_t *saved_slot;
    uint8_t scratch[0x200];
    int i;
    if (!qa_enabled)
        return;
    ow_exe_base = exe;
    slots = (uint8_t **)va(exe, 0x0071B878u);
    saved_slot = slots[0];
    qa_suppress_targets = 1;
    qa_c181_in_fixture = 1;
    for (i = 0; i < 40; i++) {
        ow_cb_args a;
        unsigned h;
        memset(scratch, 0xA5, sizeof(scratch));
        slots[0] = scratch;
        memset(&a, 0, sizeof(a));
        a.eax = 0;
        a.edx = ids[i];
        (void)ow_regs9_neutral(va(exe, 0x00452244u), &a);
        h = qa_fnv_bytes(2166136261u, scratch, sizeof(scratch));
        if (!installed_phase) {
            qa_c181_orig_hash[i] = h;
            qa_c181_orig_ok++;
        } else {
            qa_c181_inst_hash[i] = h;
            qa_c181_inst_ok++;
            if (qa_c181_inst_hash[i] != qa_c181_orig_hash[i])
                qa_c181_diff++;
        }
    }
    slots[0] = saved_slot;
    qa_c181_in_fixture = 0;
    qa_suppress_targets = 0;
}
"""


MOVIE_QA_HEADER = r"""
/* ---- Out-of-tree Phase 2 movie QA instrumentation (never in repo src/hook) ---- */
extern ow_dword OW_STD GetTickCount(void);
extern void OW_STD PostQuitMessage(int32_t exit_code);
extern ow_bool OW_STD DestroyWindow(ow_handle hwnd);

static char qa_dir[260];
static char qa_mode[64];
static char qa_params[160];
static int qa_enabled;
static int qa_clip_quit;
static int qa_clip_active;
static int qa_clip_posted;
static unsigned qa_clip_plays;
static unsigned qa_clip_waits;
static unsigned qa_clip_closes;
static unsigned qa_clip_finished;

int32_t __watcall ow_movie_play_win32(const char *path, int32_t x, int32_t y,
                                      int32_t w, int32_t h, int32_t flags);
#pragma aux ow_movie_play_win32 "*"
int32_t __watcall ow_message_pump_win32(void);
#pragma aux ow_message_pump_win32 "*"

static void qa_emit(const char *line)
{
    char path[300];
    ow_handle f;
    ow_dword n = 0;
    size_t len;
    if (!qa_enabled || !qa_dir[0])
        return;
    wsprintfA(path, "%strace.txt", qa_dir);
    f = CreateFileA(path, OW_FILE_APPEND, 1u, NULL, OW_OPEN_ALWAYS, 0x80u, NULL);
    if (f == OW_INVALID_HANDLE)
        return;
    len = strlen(line);
    if (len > 0)
        WriteFile(f, line, (ow_dword)len, &n, NULL);
    WriteFile(f, "\r\n", 2u, &n, NULL);
    CloseHandle(f);
}

static void qa_init_movie_env(void)
{
    char d3d_buf[16];
    char msg[260];
    qa_dir[0] = '\0';
    qa_mode[0] = '\0';
    qa_params[0] = '\0';
    d3d_buf[0] = '\0';
    if (!GetEnvironmentVariableA("OW_QA_DIR", qa_dir, (uint32_t)sizeof(qa_dir)))
        return;
    if (!qa_dir[0])
        return;
    GetEnvironmentVariableA("OW_QA_MODE", qa_mode, (uint32_t)sizeof(qa_mode));
    GetEnvironmentVariableA("OW_QA_D3D", d3d_buf, (uint32_t)sizeof(d3d_buf));
    GetEnvironmentVariableA("OW_QA_PARAMS", qa_params, (uint32_t)sizeof(qa_params));
    qa_clip_quit = (strcmp(qa_params, "clipcheck-quit") == 0) ? 1 : 0;
    qa_enabled = 1;
    wsprintfA(msg, "QA mode=%s renderer=%s opts=%s", qa_mode,
              d3d_buf[0] ? d3d_buf : "0", qa_params);
    qa_emit(msg);
}
"""


def _apply_mission_qa(temp_hook: Path, route_code: str, strip_tiles: bool) -> list[Path]:
    """Instrument temp_hook/dinput_proxy.c, render.c, build.ps1 and add qapixels.c."""
    proxy_path = temp_hook / "dinput_proxy.c"
    render_path = temp_hook / "render.c"
    build_path = temp_hook / "build.ps1"
    qapixels_path = temp_hook / "qapixels.c"

    proxy = proxy_path.read_text(encoding="utf-8-sig")

    # 1. Include <math.h> and <stdlib.h> for atan2/abs in care_route.txt.
    proxy = "#include <math.h>\n#include <stdlib.h>\n" + proxy

    # 2. Wrap direct exe VA call sites in dinput_proxy.c BEFORE injecting QA helpers.
    proxy = _instrument_direct_va_calls(proxy)

    # 3. Inject QA runtime header right after static ow_handle ow_exe_base;.
    proxy = _replace_exact(
        proxy,
        "static ow_handle ow_exe_base;\n",
        "static ow_handle ow_exe_base;\n" + _mission_qa_header(route_code) + "\n",
        "ow_exe_base declaration",
    )

    # 4. Instrument all 9 dynamic VA bridge dispatchers + packet submit observer + tile sampler.
    proxy = _replace_exact(
        proxy,
        "static int32_t game_tu_call_regs(uint32_t addr, ow_cb_args *a)\n"
        "{\n"
        "    if (addr == 0x4D1EC8u && ow_p3_audio_active() && a != NULL && a->eax != 0)\n"
        "        (void)ow_p3_audio_load_bank(1u, (const char *)(uintptr_t)a->eax);\n"
        "    return ow_regs9_neutral(va(ow_exe_base, addr), a);\n"
        "}\n",
        "static int32_t game_tu_call_regs(uint32_t addr, ow_cb_args *a)\n"
        "{\n"
        "    int32_t r;\n"
        "    if (addr == 0x4D1EC8u && ow_p3_audio_active() && a != NULL && a->eax != 0)\n"
        "        (void)ow_p3_audio_load_bank(1u, (const char *)(uintptr_t)a->eax);\n"
        "    qa_note_target(addr);\n"
        "    qa_note_packet_submit(addr, a);\n"
        "    r = ow_regs9_neutral(va(ow_exe_base, addr), a);\n"
        "    if (addr == 0x004F97D4u)\n"
        "        qa_sample_tiles((uint32_t)r);\n"
        "    return r;\n"
        "}\n",
        "game_tu_call_regs",
    )
    proxy = _replace_exact(
        proxy,
        "static int32_t game_tu_call_regs10(uint32_t addr,\n"
        "                                   struct ow_cb_args10 *a)\n"
        "{\n"
        "    return ow_regs14_neutral(va(ow_exe_base, addr), a);\n"
        "}\n",
        "static int32_t game_tu_call_regs10(uint32_t addr,\n"
        "                                   struct ow_cb_args10 *a)\n"
        "{\n"
        "    qa_note_target(addr);\n"
        "    return ow_regs14_neutral(va(ow_exe_base, addr), a);\n"
        "}\n",
        "game_tu_call_regs10",
    )
    proxy = _replace_exact(
        proxy,
        "static int32_t game_sl_call_regs4(uint32_t addr, ow_cb_args *a)\n"
        "{\n"
        "    return ((ow_regs4_fn)va(ow_exe_base, addr))(\n",
        "static int32_t game_sl_call_regs4(uint32_t addr, ow_cb_args *a)\n"
        "{\n"
        "    qa_note_target(addr);\n"
        "    return ((ow_regs4_fn)va(ow_exe_base, addr))(\n",
        "game_sl_call_regs4",
    )
    proxy = _replace_exact(
        proxy,
        "static int32_t game_sl_call_regs4_s1(uint32_t addr, ow_cb_args *a)\n"
        "{\n"
        "    return ((ow_regs5_fn)va(ow_exe_base, addr))(\n",
        "static int32_t game_sl_call_regs4_s1(uint32_t addr, ow_cb_args *a)\n"
        "{\n"
        "    qa_note_target(addr);\n"
        "    return ((ow_regs5_fn)va(ow_exe_base, addr))(\n",
        "game_sl_call_regs4_s1",
    )
    proxy = _replace_exact(
        proxy,
        "static int32_t game_sl_call_eax_stack6(uint32_t addr,\n"
        "                                       int32_t eax_val,\n"
        "                                       const int32_t vals[6])\n"
        "{\n"
        "    return ((ow_regs10_fn)va(ow_exe_base, addr))(\n",
        "static int32_t game_sl_call_eax_stack6(uint32_t addr,\n"
        "                                       int32_t eax_val,\n"
        "                                       const int32_t vals[6])\n"
        "{\n"
        "    qa_note_target(addr);\n"
        "    return ((ow_regs10_fn)va(ow_exe_base, addr))(\n",
        "game_sl_call_eax_stack6",
    )
    proxy = _replace_exact(
        proxy,
        "static int32_t game_cb_call(uint32_t addr, ow_cb_args *a)\n"
        "{\n"
        "    void *fn = va(ow_exe_base, addr);\n",
        "static int32_t game_cb_call(uint32_t addr, ow_cb_args *a)\n"
        "{\n"
        "    void *fn = va(ow_exe_base, addr);\n"
        "    qa_note_target(addr);\n",
        "game_cb_call",
    )
    proxy = _replace_exact(
        proxy,
        "static void game_ms_call0(uint32_t addr)\n"
        "{\n"
        "    ((ow_void_fn)va(ow_exe_base, addr))();\n"
        "}\n",
        "static void game_ms_call0(uint32_t addr)\n"
        "{\n"
        "    qa_note_target(addr);\n"
        "    ((ow_void_fn)va(ow_exe_base, addr))();\n"
        "}\n",
        "game_ms_call0",
    )
    proxy = _replace_exact(
        proxy,
        "static int32_t game_ms_call_regs(uint32_t addr, ow_cb_args *a)\n"
        "{\n"
        "    return ((ow_regs4_fn)va(ow_exe_base, addr))(\n",
        "static int32_t game_ms_call_regs(uint32_t addr, ow_cb_args *a)\n"
        "{\n"
        "    qa_note_target(addr);\n"
        "    return ((ow_regs4_fn)va(ow_exe_base, addr))(\n",
        "game_ms_call_regs",
    )
    proxy = _replace_exact(
        proxy,
        "static uint64_t game_control_drop_regs(uint32_t addr, uint32_t eax, uint32_t edx)\n"
        "{\n"
        "    return ((ow_control_drop_fn)va(ow_exe_base, addr))(eax, edx);\n"
        "}\n",
        "static uint64_t game_control_drop_regs(uint32_t addr, uint32_t eax, uint32_t edx)\n"
        "{\n"
        "    qa_note_target(addr);\n"
        "    return ((ow_control_drop_fn)va(ow_exe_base, addr))(eax, edx);\n"
        "}\n",
        "game_control_drop_regs",
    )

    # 5. Deterministic registry-free settings load & no-op registry save during QA.
    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_settings_load_win32(void)\n"
        "{\n"
        "    ow_settings_globals g;\n"
        "    game_settings_globals(&g);\n"
        "    return ow_settings_load(&g, &ow_game_settings_ops);\n"
        "}\n"
        "\n"
        "int32_t __watcall ow_settings_save_win32(void);\n"
        "#pragma aux ow_settings_save_win32 \"*\"\n"
        "int32_t __watcall ow_settings_save_win32(void)\n"
        "{\n"
        "    ow_settings_globals g;\n",
        "static int32_t qa_reg_open_ok(void *key)\n"
        "{\n"
        "    (void)game_reg_open_hklm(key);\n"
        "    return 0;\n"
        "}\n"
        "static int32_t qa_reg_read_default(void *key, const char *name, int32_t *out)\n"
        "{\n"
        "    (void)key; (void)name; (void)out;\n"
        "    return 1;\n"
        "}\n"
        "static void qa_reg_close_noop(void *key)\n"
        "{\n"
        "    if (key && *(void **)key != NULL)\n"
        "        game_reg_close(key);\n"
        "}\n"
        "static const ow_settings_ops qa_game_settings_ops = {\n"
        "    game_ms_call0, game_tu_call_regs, game_reg_init_key,\n"
        "    qa_reg_open_ok, qa_reg_read_default, game_reg_write_dword,\n"
        "    game_reg_write_menu, qa_reg_close_noop, game_set_fog_enabled,\n"
        "    game_set_fog_range\n"
        "};\n"
        "int32_t __watcall ow_settings_load_win32(void)\n"
        "{\n"
        "    ow_settings_globals g;\n"
        "    game_settings_globals(&g);\n"
        "    return ow_settings_load(&g, qa_enabled ? &qa_game_settings_ops : &ow_game_settings_ops);\n"
        "}\n"
        "\n"
        "int32_t __watcall ow_settings_save_win32(void);\n"
        "#pragma aux ow_settings_save_win32 \"*\"\n"
        "int32_t __watcall ow_settings_save_win32(void)\n"
        "{\n"
        "    ow_settings_globals g;\n"
        "    if (qa_enabled) return 0;\n",
        "ow_settings_load/save_win32",
    )

    # 6. Track Blt and Flip counts & errors.
    proxy = _replace_exact(
        proxy,
        "static int32_t win_com_surface_blt(void *dst,\n"
        "                                   const void *dst_rect,\n"
        "                                   void *src,\n"
        "                                   const void *src_rect,\n"
        "                                   int32_t flags, const void *fx)\n"
        "{\n"
        "    void **vt = *(void ***)dst;\n"
        "    return ((ow_com_blt_fn)vt[0x14 / 4])(dst, dst_rect, src,\n"
        "                                         src_rect, flags, fx);\n"
        "}\n",
        "static int32_t win_com_surface_blt(void *dst,\n"
        "                                   const void *dst_rect,\n"
        "                                   void *src,\n"
        "                                   const void *src_rect,\n"
        "                                   int32_t flags, const void *fx)\n"
        "{\n"
        "    void **vt = *(void ***)dst;\n"
        "    int32_t r = ((ow_com_blt_fn)vt[0x14 / 4])(dst, dst_rect, src,\n"
        "                                              src_rect, flags, fx);\n"
        "    if (qa_enabled) {\n"
        "        qa_blt_count++;\n"
        "        if (r != 0) qa_blt_bad++;\n"
        "    }\n"
        "    return r;\n"
        "}\n",
        "win_com_surface_blt",
    )
    proxy = _replace_exact(
        proxy,
        "static int32_t win_surface_flip(void *surf, void *override, int32_t flags)\n"
        "{\n"
        "    void **vt = *(void ***)surf;\n"
        "    return ((ow_flip_fn)vt[0x2C / 4])(surf, override, flags);\n"
        "}\n",
        "static int32_t win_surface_flip(void *surf, void *override, int32_t flags)\n"
        "{\n"
        "    void **vt = *(void ***)surf;\n"
        "    int32_t r = ((ow_flip_fn)vt[0x2C / 4])(surf, override, flags);\n"
        "    if (qa_enabled) {\n"
        "        qa_flip_count++;\n"
        "        if (r != 0) qa_flip_bad++;\n"
        "    }\n"
        "    return r;\n"
        "}\n",
        "win_surface_flip",
    )

    # 7. Track display_present, first-present, and D3D offscreen surface readbacks.
    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_display_present_win32(uint8_t *obj, int32_t esi_in)\n"
        "{\n"
        "    int32_t r = ow_display_present(obj, esi_in,\n"
        "            (const int32_t *)va(ow_exe_base, 0x01355BB4u), &ow_game_d3d_ops);\n",
        "int32_t __watcall ow_display_present_win32(uint8_t *obj, int32_t esi_in)\n"
        "{\n"
        "    int32_t r;\n"
        "    if (qa_enabled && qa_in_mission) {\n"
        "        qa_draws++;\n"
        "        if (qa_draws == 1u) qa_display_first();\n"
        "        qa_sample_d3d_surface();\n"
        "    }\n"
        "    r = ow_display_present(obj, esi_in,\n"
        "            (const int32_t *)va(ow_exe_base, 0x01355BB4u), &ow_game_d3d_ops);\n",
        "ow_display_present_win32",
    )

    # 8. Force 640x480x16 and windowed (non-flip) mode in ow_display_set_mode_win32.
    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_display_set_mode_win32(uint8_t *obj, int32_t edx_in, int32_t ebx_in, int32_t ecx_in)\n"
        "{\n"
        "    ow_set_mode_globals g;\n"
        "    ow_d3d_create_globals cg;\n",
        "int32_t __watcall ow_display_set_mode_win32(uint8_t *obj, int32_t edx_in, int32_t ebx_in, int32_t ecx_in)\n"
        "{\n"
        "    ow_set_mode_globals g;\n"
        "    ow_d3d_create_globals cg;\n"
        "    if (qa_enabled) {\n"
        "        edx_in = 640; ebx_in = 480; ecx_in = 16;\n"
        "        if (!qa_flip) *(int32_t *)(obj + 0x70) = 0;\n"
        "    }\n",
        "ow_display_set_mode_win32",
    )

    # 9. Scene & tile ENTRY counters.
    simple_entries = [
        ("int32_t __watcall ow_render_begin_scene_win32(void)\n{\n",
         "if (qa_in_mission) qa_entry_render_begin_scene++;"),
        ("int32_t __watcall ow_render_end_scene_win32(void)\n{\n",
         "if (qa_in_mission) qa_entry_render_end_scene++;"),
        ("int32_t __watcall ow_d3d_begin_scene_win32(uint8_t *obj)\n{\n",
         "if (qa_in_mission) qa_entry_d3d_begin_scene++;"),
        ("int32_t __watcall ow_d3d_end_scene_win32(uint8_t *obj)\n{\n",
         "if (qa_in_mission) qa_entry_d3d_end_scene++;"),
        ("int32_t __watcall ow_sw_begin_scene_win32(void)\n{\n",
         "if (qa_in_mission) qa_entry_sw_begin_scene++;"),
        ("int32_t __watcall ow_sw_tiles_begin_win32(void)\n{\n",
         "if (qa_in_mission) qa_entry_sw_tiles_begin++;"),
        ("int32_t __watcall ow_sw_tiles_init_win32(void)\n{\n",
         "qa_entry_sw_tiles_init++;"),
        ("int32_t __watcall ow_sw_view_setup_win32(uint32_t index, int32_t width,\n"
         "    int32_t height, int32_t left, int32_t right, int32_t top, int32_t bottom)\n{\n",
         "qa_entry_sw_view_setup++;"),
        ("int32_t __watcall ow_sw_view_select_win32(uint32_t index)\n{\n",
         "qa_entry_sw_view_select++;"),
        ("int32_t __watcall ow_sw_tiles_pitch_win32(int32_t pitch)\n{\n",
         "qa_entry_sw_tiles_pitch++;"),
        ("int32_t __watcall ow_sw_target_set_win32(int32_t target)\n{\n",
         "qa_entry_sw_target_set++;"),
        ("int32_t __watcall ow_input_merge_keys_win32(int32_t eax)\n{\n",
         "if (qa_in_mission) qa_entry_input_merge_keys++;"),
        ("int32_t __watcall ow_input_sequence_win32(int32_t eax)\n{\n"
         "    ow_input_sequence_globals g;\n",
         "if (qa_in_mission) qa_entry_input_sequence++;"),
        ("int32_t __watcall ow_input_tree_build_win32(const uint8_t *stream,\n"
         "                                           int32_t length, uint32_t callback)\n{\n"
         "    uint8_t *block = (uint8_t *)va(ow_exe_base, 0x01291E94u);\n",
         "qa_entry_input_tree_build++;"),
        ("int32_t __watcall ow_input_tree_init_win32(void)\n{\n",
         "qa_entry_input_tree_init++;"),
        ("int32_t __watcall ow_message_pump_win32(void)\n{\n"
         "    static const ow_pump_ops win = {\n"
         "        win_pump_peek, win_pump_accelerate, win_pump_translate, win_pump_dispatch\n"
         "    };\n",
         "if (qa_enabled) { qa_entry_message_pump++; I(0x01356468u) = 1; I(0x0052D200u) = 0; }"),
        ("int32_t __watcall ow_action_cheat_dispatch_win32(int32_t action_id)\n{\n"
         "    ow_close181_globals g;\n",
         "qa_entry_action_cheat_dispatch++;"),
        ("void __watcall ow_player_body_control_tick_win32(uint8_t *body, int32_t slot)\n{\n"
         "    ow_close181_globals g;\n",
         "qa_entry_player_body_control_tick++;"),
        ("void __watcall ow_unit_stats_init_by_type_win32(int32_t slot, int32_t type_id)\n{\n",
         "if (!qa_c181_in_fixture) { qa_entry_unit_stats_init_by_type++; qa_c181_live_452244++; }"),
        ("void __watcall ow_player_local_actions_tick_win32(int32_t slot, int32_t dt_ticks)\n{\n"
         "    ow_close181_globals g;\n",
         "qa_entry_player_local_actions_tick++;"),
        ("void __watcall ow_player_sim_tick_win32(void)\n{\n"
         "    ow_close181_globals g;\n",
         "qa_entry_player_sim_tick++;"),
    ]
    for sig, stmt in simple_entries:
        proxy = _replace_exact(proxy, sig, sig + "    " + stmt + "\n", sig.splitlines()[0])

    # 10. mission_sim_tick: count entry + emit SIM on key frames & countdown trigger.
    # The anchor is the replacement path at the end of the wrapper; the trace
    # recorder's original-simulation path above it returns early and is left alone.
    proxy = _replace_exact(
        proxy,
        "    if (ow_trace_enabled())\n"
        "        ow_trace_pre_sim_tick((uint8_t *)ow_exe_base);\n"
        "    game_close181_globals(&g);\n"
        "    ow_mission_sim_tick(&g, &ow_game_close181_ops);\n"
        "    if (ow_trace_enabled())\n"
        "        ow_trace_post_sim_tick((uint8_t *)ow_exe_base);\n"
        "}\n",
        "    if (ow_trace_enabled())\n"
        "        ow_trace_pre_sim_tick((uint8_t *)ow_exe_base);\n"
        "    qa_entry_mission_sim_tick++;\n"
        "    game_close181_globals(&g);\n"
        "    ow_mission_sim_tick(&g, &ow_game_close181_ops);\n"
        "    if (ow_trace_enabled())\n"
        "        ow_trace_post_sim_tick((uint8_t *)ow_exe_base);\n"
        "    if (qa_enabled && qa_in_mission) {\n"
        "        int hit_q = (I(0x00954A20u) != 0 && !qa_countdown_logged);\n"
        "        if (hit_q) qa_countdown_logged = 1;\n"
        "        if (qa_polls <= 3u || qa_polls == 51u || (qa_polls % 100u) == 0u || hit_q)\n"
        "            qa_state(\"SIM\");\n"
        "    }\n"
        "}\n",
        "ow_mission_sim_tick_win32",
    )

    # 11. Backbuffer lock/unlock counters & error check.
    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_backbuffer_lock_win32(void)\n"
        "{\n"
        "    return ow_backbuffer_lock(va(ow_exe_base, 0x01353B38u),\n"
        "                              (uint32_t *)va(ow_exe_base, 0x01329B14u),\n"
        "                              (uint32_t *)va(ow_exe_base, 0x01329B10u),\n"
        "                              &ow_game_bucket_surface, &ow_game_render_ops);\n"
        "}\n",
        "int32_t __watcall ow_backbuffer_lock_win32(void)\n"
        "{\n"
        "    int32_t r = ow_backbuffer_lock(va(ow_exe_base, 0x01353B38u),\n"
        "                                   (uint32_t *)va(ow_exe_base, 0x01329B14u),\n"
        "                                   (uint32_t *)va(ow_exe_base, 0x01329B10u),\n"
        "                                   &ow_game_bucket_surface, &ow_game_render_ops);\n"
        "    if (qa_enabled) {\n"
        "        qa_entry_backbuffer_lock++;\n"
        "        qa_bb_locks++;\n"
        "        if (r != 0) qa_bb_bad++;\n"
        "    }\n"
        "    return r;\n"
        "}\n",
        "ow_backbuffer_lock_win32",
    )
    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_backbuffer_unlock_win32(void)\n"
        "{\n"
        "    if (ow_p3_ren_active())\n"
        "        p3_mirror_locked_backbuffer(va(ow_exe_base, 0x01353B38u));\n"
        "    return ow_backbuffer_unlock(va(ow_exe_base, 0x01353B38u),\n"
        "                                (uint32_t *)va(ow_exe_base, 0x01329B14u),\n"
        "                                &ow_game_bucket_surface);\n"
        "}\n",
        "int32_t __watcall ow_backbuffer_unlock_win32(void)\n"
        "{\n"
        "    int32_t r;\n"
        "    if (ow_p3_ren_active())\n"
        "        p3_mirror_locked_backbuffer(va(ow_exe_base, 0x01353B38u));\n"
        "    r = ow_backbuffer_unlock(va(ow_exe_base, 0x01353B38u),\n"
        "                             (uint32_t *)va(ow_exe_base, 0x01329B14u),\n"
        "                             &ow_game_bucket_surface);\n"
        "    if (qa_enabled) {\n"
        "        qa_entry_backbuffer_unlock++;\n"
        "        qa_bb_unlocks++;\n"
        "        if (r != 0) qa_bb_bad++;\n"
        "    }\n"
        "    return r;\n"
        "}\n",
        "ow_backbuffer_unlock_win32",
    )

    # 12. Packet draw routes (0 = single packet_draw, 1 = grouped buckets_draw).
    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_packet_draw_win32(uint8_t *packet, int32_t ecx_in)\n"
        "{\n"
        "    return ow_packet_draw(packet, va(ow_exe_base, 0x01353B38u),\n"
        "                          ecx_in, &ow_game_render_ops);\n"
        "}\n",
        "int32_t __watcall ow_packet_draw_win32(uint8_t *packet, int32_t ecx_in)\n"
        "{\n"
        "    int prev = qa_pkt_route;\n"
        "    int32_t r;\n"
        "    qa_entry_packet_draw++;\n"
        "    qa_pkt_route = 0;\n"
        "    r = ow_packet_draw(packet, va(ow_exe_base, 0x01353B38u),\n"
        "                       ecx_in, &ow_game_render_ops);\n"
        "    qa_pkt_route = prev;\n"
        "    return r;\n"
        "}\n",
        "ow_packet_draw_win32",
    )
    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_buckets_draw_win32(uint8_t *heads, int32_t edi)\n"
        "{\n"
        "    return ow_buckets_draw(heads, edi, va(ow_exe_base, 0x01353B38u),\n"
        "                           &ow_game_render_ops);\n"
        "}\n",
        "int32_t __watcall ow_buckets_draw_win32(uint8_t *heads, int32_t edi)\n"
        "{\n"
        "    int prev = qa_pkt_route;\n"
        "    int32_t r;\n"
        "    qa_pkt_route = 1;\n"
        "    r = ow_buckets_draw(heads, edi, va(ow_exe_base, 0x01353B38u),\n"
        "                        &ow_game_render_ops);\n"
        "    qa_pkt_route = prev;\n"
        "    return r;\n"
        "}\n",
        "ow_buckets_draw_win32",
    )

    # 13. Input polling, simulated immediate/buffered keyboard ops, neutral async keys.
    proxy = _replace_exact(
        proxy,
        "static int16_t win_keyboard_async(int32_t key)\n"
        "{\n"
        "    return (*(ow_keyboard_async_fn *)va(ow_exe_base, 0x014103DCu))(key);\n"
        "}\n",
        "static int16_t win_keyboard_async(int32_t key)\n"
        "{\n"
        "    if (qa_enabled && qa_in_kbd_poll) return 0;\n"
        "    return (*(ow_keyboard_async_fn *)va(ow_exe_base, 0x014103DCu))(key);\n"
        "}\n",
        "win_keyboard_async",
    )
    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_input_keyboard_win32(int32_t eax)\n"
        "{\n"
        "    return ow_input_keyboard(eax, (uint8_t *)va(ow_exe_base, 0x01355DC4u),\n"
        "                             win_keyboard_async, &ow_game_sound_ops);\n"
        "}\n",
        "int32_t __watcall ow_input_keyboard_win32(int32_t eax)\n"
        "{\n"
        "    int32_t r;\n"
        "    if (qa_in_mission) qa_entry_input_keyboard++;\n"
        "    qa_in_kbd_poll = 1;\n"
        "    r = ow_input_keyboard(eax, (uint8_t *)va(ow_exe_base, 0x01355DC4u),\n"
        "                          win_keyboard_async, &ow_game_sound_ops);\n"
        "    qa_in_kbd_poll = 0;\n"
        "    return r;\n"
        "}\n",
        "ow_input_keyboard_win32",
    )
    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_input_pointer_win32(int32_t eax, int32_t edx)\n"
        "{\n"
        "    ow_input_pointer_globals g;\n",
        "int32_t __watcall ow_input_pointer_win32(int32_t eax, int32_t edx)\n"
        "{\n"
        "    ow_input_pointer_globals g;\n"
        "    if (qa_in_mission) qa_entry_input_pointer++;\n",
        "ow_input_pointer_win32",
    )
    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_input_joystick_win32(void)\n"
        "{\n"
        "    if (ow_p3_input_active()) {\n",
        "int32_t __watcall ow_input_joystick_win32(void)\n"
        "{\n"
        "    if (qa_in_mission) qa_entry_input_joystick++;\n"
        "    if (ow_p3_input_active()) {\n",
        "ow_input_joystick_win32",
    )

    proxy = _replace_exact(
        proxy,
        "static const ow_key_ops win_key_ops = {\n"
        "    win_device_state, win_key_events, win_device_acquire, win_key_sequence\n"
        "};\n"
        "\n"
        "int32_t __watcall ow_input_read_keys_win32(void);\n"
        "#pragma aux ow_input_read_keys_win32 \"*\"\n"
        "int32_t __watcall ow_input_read_keys_win32(void)\n"
        "{\n"
        "    return ow_input_read_keys((uint8_t *)va(ow_exe_base, 0x012B240Cu),\n"
        "            (void *const *)va(ow_exe_base, 0x012B2194u),\n"
        "            ow_p3_input_active() ? &p3_key_ops : &win_key_ops);\n"
        "}\n"
        "\n"
        "int32_t __watcall ow_input_read_events_win32(void);\n"
        "#pragma aux ow_input_read_events_win32 \"*\"\n"
        "int32_t __watcall ow_input_read_events_win32(void)\n"
        "{\n"
        "    return ow_input_read_events((uint8_t *)va(ow_exe_base, 0x012B240Cu),\n"
        "            (void *const *)va(ow_exe_base, 0x012B2194u),\n"
        "            (const uint32_t *)va(ow_exe_base, 0x0052D20Cu),\n"
        "            ow_p3_input_active() ? &p3_key_ops : &win_key_ops);\n"
        "}\n",
        "static const ow_key_ops win_key_ops = {\n"
        "    win_device_state, win_key_events, win_device_acquire, win_key_sequence\n"
        "};\n"
        "static const ow_key_ops qa_key_ops = {\n"
        "    qa_sim_key_state, qa_sim_key_events, qa_sim_key_acquire, win_key_sequence\n"
        "};\n"
        "\n"
        "int32_t __watcall ow_input_read_keys_win32(void);\n"
        "#pragma aux ow_input_read_keys_win32 \"*\"\n"
        "int32_t __watcall ow_input_read_keys_win32(void)\n"
        "{\n"
        "    if (qa_in_mission) qa_entry_input_read_keys++;\n"
        "    return ow_input_read_keys((uint8_t *)va(ow_exe_base, 0x012B240Cu),\n"
        "            (void *const *)va(ow_exe_base, 0x012B2194u),\n"
        "            (qa_enabled && qa_in_mission) ? &qa_key_ops :\n"
        "            (ow_p3_input_active() ? &p3_key_ops : &win_key_ops));\n"
        "}\n"
        "\n"
        "int32_t __watcall ow_input_read_events_win32(void);\n"
        "#pragma aux ow_input_read_events_win32 \"*\"\n"
        "int32_t __watcall ow_input_read_events_win32(void)\n"
        "{\n"
        "    if (qa_in_mission) qa_entry_input_read_events++;\n"
        "    qa_ev_batch_done = 0;\n"
        "    return ow_input_read_events((uint8_t *)va(ow_exe_base, 0x012B240Cu),\n"
        "            (void *const *)va(ow_exe_base, 0x012B2194u),\n"
        "            (const uint32_t *)va(ow_exe_base, 0x0052D20Cu),\n"
        "            (qa_enabled && qa_in_mission) ? &qa_key_ops :\n"
        "            (ow_p3_input_active() ? &p3_key_ops : &win_key_ops));\n"
        "}\n",
        "ow_input_read_keys/events_win32",
    )

    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_input_poll_win32(void)\n"
        "{\n"
        "    return ow_input_poll((int32_t *)va(ow_exe_base, 0x00FA2B54u),\n"
        "                         &ow_game_sound_ops);\n"
        "}\n",
        "int32_t __watcall ow_input_poll_win32(void)\n"
        "{\n"
        "    if (qa_enabled && qa_in_mission) {\n"
        "        uint8_t *src_flags = (uint8_t *)va(ow_exe_base, 0x00FA2B44u);\n"
        "        int32_t *bank_mode = (int32_t *)va(ow_exe_base, 0x0052D204u);\n"
        "        uint8_t saved_src = src_flags[0];\n"
        "        int32_t saved_bank = *bank_mode;\n"
        "        int32_t r;\n"
        "        I(0x01356468u) = 1;\n"
        "        qa_polls++;\n"
        "        qa_entry_input_poll++;\n"
        "        qa_t = (int)(qa_polls - 1u);\n"
        "        qa_route_step();\n"
        "        src_flags[0] = 1u;\n"
        "        *bank_mode = qa_buffered ? 1 : 0;\n"
        "        r = ow_input_poll((int32_t *)va(ow_exe_base, 0x00FA2B54u),\n"
        "                          &ow_game_sound_ops);\n"
        "        src_flags[0] = saved_src;\n"
        "        *bank_mode = saved_bank;\n"
        "        return r;\n"
        "    }\n"
        "    return ow_input_poll((int32_t *)va(ow_exe_base, 0x00FA2B54u),\n"
        "                         &ow_game_sound_ops);\n"
        "}\n",
        "ow_input_poll_win32",
    )

    # 13b. Keep window active and non-blocking inside win_pump_peek during private-desktop D3D init.
    proxy = _replace_exact(
        proxy,
        "static int32_t win_pump_peek(ow_pump_msg *msg)\n"
        "{\n"
        "    typedef int32_t (OW_STD *fn)(ow_pump_msg *, void *, uint32_t, uint32_t,\n"
        "                                 uint32_t);\n"
        "    return (*(fn *)va(ow_exe_base, 0x01410450u))(msg, NULL, 0, 0, 1);\n"
        "}\n",
        "static int32_t win_pump_peek(ow_pump_msg *msg)\n"
        "{\n"
        "    typedef int32_t (OW_STD *fn)(ow_pump_msg *, void *, uint32_t, uint32_t,\n"
        "                                 uint32_t);\n"
        "    if (qa_enabled) { I(0x01356468u) = 1; I(0x0052D200u) = 0; }\n"
        "    return (*(fn *)va(ow_exe_base, 0x01410450u))(msg, NULL, 0, 0, 1);\n"
        "}\n",
        "win_pump_peek",
    )

    # 14. Mission lifecycle: phase 0 -> 1 -> 2, END, RESULT, and direct mik01 load.
    proxy = _replace_exact(
        proxy,
        "    return ow_mission_run(&g, &ow_game_run_ops,\n"
        "                                &ow_game_string_load_ops);\n"
        "}\n",
        "    {\n"
        "        int32_t r;\n"
        "        char msg[120];\n"
        "        if (qa_enabled) {\n"
        "            I(0x01356468u) = 1;\n"
        "            qa_phase = 1;\n"
        "            qa_in_mission = 1;\n"
        "            qa_start_ms = GetTickCount();\n"
        "            qa_polls = 0u; qa_draws = 0u; qa_t = 0;\n"
        "            qa_mask = 0; qa_prev_mask = 0; qa_countdown_logged = 0;\n"
        "        }\n"
        "        r = ow_mission_run(&g, &ow_game_run_ops,\n"
        "                           &ow_game_string_load_ops);\n"
        "        if (qa_enabled) {\n"
        "            qa_in_mission = 0;\n"
        "            qa_phase = 2;\n"
        "            qa_state(\"END\");\n"
        "            wsprintfA(msg, \"RESULT ret=%d AL=%u setup=0\", (int)r, (unsigned)(uint8_t)r);\n"
        "            qa_emit(msg);\n"
        "        }\n"
        "        return r;\n"
        "    }\n"
        "}\n",
        "ow_mission_run_win32 return",
    )

    proxy = _replace_exact(
        proxy,
        "    return ow_mission_loading_screen(argc, argv, &g,\n"
        "                                     &ow_game_loading_ops,\n"
        "                                     &ow_game_string_load_ops);\n"
        "}\n",
        "    {\n"
        "        int32_t r;\n"
        "        if (qa_enabled && qa_mode[0]) {\n"
        "            char msg[120];\n"
        "            g.name_src = qa_mode;\n"
        "            wsprintfA(msg, \"MISSION %s\", qa_mode);\n"
        "            qa_emit(msg);\n"
        "        }\n"
        "        r = ow_mission_loading_screen(argc, argv, &g,\n"
        "                                      &ow_game_loading_ops,\n"
        "                                      &ow_game_string_load_ops);\n"
        "        if (qa_enabled) {\n"
        "            ow_handle hw = *(ow_handle *)va(ow_exe_base, 0x01356430u);\n"
        "            qa_emit_summary();\n"
        "            qa_emit(\"LOADING RETURN\");\n"
        "            if (hw) DestroyWindow(hw);\n"
        "        }\n"
        "        return r;\n"
        "    }\n"
        "}\n",
        "ow_mission_loading_screen_win32 return",
    )

    # 15. Optional tile_ref hook stripping (leaves the 6 software tile hooks in original exe).
    if strip_tiles:
        proxy = _strip_tile_hooks(proxy)

    # 16. Hook qa_init_env + qa_close181_run(0/1) around install_hooks in DllMain.
    proxy = _replace_exact(
        proxy,
        "ow_bool OW_STD DllMain(ow_handle instance, ow_dword reason, void *reserved)\n",
        CLOSE181_PRE_POST_HELPER
        + "\now_bool OW_STD DllMain(ow_handle instance, ow_dword reason, void *reserved)\n",
        "DllMain definition",
    )
    proxy = _replace_exact(
        proxy,
        "            ow_log(\"owhook: GOG 1.0 exe recognised, installing hooks\");\n"
        "            ow_trace_probe_env(ow_log);\n"
        "            install_hooks(exe);\n",
        "            qa_init_env();\n"
        "            qa_close181_run(exe, 0);\n"
        "            ow_log(\"owhook: GOG 1.0 exe recognised, installing hooks\");\n"
        "            ow_trace_probe_env(ow_log);\n"
        "            install_hooks(exe);\n"
        "            qa_close181_run(exe, 1);\n",
        "DllMain install_hooks",
    )

    proxy_path.write_text(proxy, encoding="utf-8")

    # 17. Minimal render.c instrumentation: force obj+0x50 from qa_d3d and count texture_pumps.
    render = render_path.read_text(encoding="utf-8-sig")
    render = (
        "extern int qa_enabled;\n"
        "extern int qa_d3d;\n"
        "extern unsigned qa_entry_texture_pumps;\n"
        + render
    )
    render = _replace_exact(
        render,
        "                    (void)ren_call(ops, 0x4D98D4, 0, 0, 0, 0);\n",
        "                    if (qa_enabled) qa_entry_texture_pumps++;\n"
        "                    (void)ren_call(ops, 0x4D98D4, 0, 0, 0, 0);\n",
        "render.c texture pump",
    )
    render = _replace_exact(
        render,
        "    if (arg == 1 && ren_rd32(obj, 0x50) == 0\n",
        "    if (qa_enabled) ren_wr32f(obj, 0x50, (uint32_t)qa_d3d);\n"
        "    if (arg == 1 && ren_rd32(obj, 0x50) == 0\n",
        "render.c ow_ddraw_init renderer override",
    )
    render_path.write_text(render, encoding="utf-8")

    # 18. Add qapixels.c and wire into temp build.ps1.
    qapixels_path.write_text(QAPIXELS_C, encoding="utf-8")
    build = build_path.read_text(encoding="utf-8-sig")
    build = _replace_exact(
        build,
        '"render", "dinput_proxy"',
        '"render", "qapixels", "dinput_proxy"',
        "build.ps1 modules list",
    )
    build_path.write_text(build, encoding="utf-8")
    return [qapixels_path]


def _apply_movie_qa(temp_hook: Path) -> list[Path]:
    """Instrument temp_hook/dinput_proxy.c and render.c for check_movie.py ClipQA."""
    proxy_path = temp_hook / "dinput_proxy.c"
    render_path = temp_hook / "render.c"

    proxy = proxy_path.read_text(encoding="utf-8-sig")
    proxy = _replace_exact(
        proxy,
        "static ow_handle ow_exe_base;\n",
        "static ow_handle ow_exe_base;\n" + MOVIE_QA_HEADER + "\n",
        "ow_exe_base declaration (movie)",
    )

    # Suppress registry save and force software windowed 640x480x16.
    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_settings_save_win32(void)\n"
        "{\n"
        "    ow_settings_globals g;\n",
        "int32_t __watcall ow_settings_save_win32(void)\n"
        "{\n"
        "    ow_settings_globals g;\n"
        "    if (qa_enabled) return 0;\n",
        "ow_settings_save_win32 (movie)",
    )
    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_display_set_mode_win32(uint8_t *obj, int32_t edx_in, int32_t ebx_in, int32_t ecx_in)\n"
        "{\n"
        "    ow_set_mode_globals g;\n"
        "    ow_d3d_create_globals cg;\n",
        "int32_t __watcall ow_display_set_mode_win32(uint8_t *obj, int32_t edx_in, int32_t ebx_in, int32_t ecx_in)\n"
        "{\n"
        "    ow_set_mode_globals g;\n"
        "    ow_d3d_create_globals cg;\n"
        "    if (qa_enabled) {\n"
        "        edx_in = 640; ebx_in = 480; ecx_in = 16;\n"
        "        *(int32_t *)(obj + 0x70) = 0;\n"
        "    }\n",
        "ow_display_set_mode_win32 (movie)",
    )

    # Neutral async keyboard so no stray key skips MIK01B.AVI during playback.
    proxy = _replace_exact(
        proxy,
        "static int16_t win_keyboard_async(int32_t key)\n"
        "{\n"
        "    return (*(ow_keyboard_async_fn *)va(ow_exe_base, 0x014103DCu))(key);\n"
        "}\n",
        "static int16_t win_keyboard_async(int32_t key)\n"
        "{\n"
        "    if (qa_enabled && qa_clip_active) return 0;\n"
        "    return (*(ow_keyboard_async_fn *)va(ow_exe_base, 0x014103DCu))(key);\n"
        "}\n",
        "win_keyboard_async (movie)",
    )

    # Log every MCI command in win_mci_cmd using exact check_movie.py schema.
    proxy = _replace_exact(
        proxy,
        "static int32_t win_mci_cmd(const char *command, char *reply, uint32_t size,\n"
        "                           int32_t hwnd)\n"
        "{\n"
        "    typedef uint32_t (OW_STD *fn)(const char *, char *, uint32_t, void *);\n"
        "    return (int32_t)(*(fn *)va(ow_exe_base, 0x01410544u))(\n"
        "        command, reply, size, (void *)(uintptr_t)hwnd);\n"
        "}\n",
        "static int32_t win_mci_cmd(const char *command, char *reply, uint32_t size,\n"
        "                           int32_t hwnd)\n"
        "{\n"
        "    typedef uint32_t (OW_STD *fn)(const char *, char *, uint32_t, void *);\n"
        "    int32_t st = (int32_t)(*(fn *)va(ow_exe_base, 0x01410544u))(\n"
        "        command, reply, size, (void *)(uintptr_t)hwnd);\n"
        "    if (qa_enabled && qa_clip_active) {\n"
        "        const int32_t *s = (const int32_t *)va(ow_exe_base, 0x013FB010u);\n"
        "        const char *label = (strncmp(command, \"open \\\"\", 6) == 0) ? \"open path\" : command;\n"
        "        char msg[260];\n"
        "        wsprintfA(msg, \"MCI status=%d playing=%d alias=%d device=%d cmd=%s\",\n"
        "                  (int)st, (int)s[0], (int)s[1], (int)s[3], label);\n"
        "        qa_emit(msg);\n"
        "    }\n"
        "    return st;\n"
        "}\n",
        "win_mci_cmd (movie)",
    )

    # Early-quit trigger in win_movie_wait_message; keep window active on private desktop.
    proxy = _replace_exact(
        proxy,
        "static int32_t win_movie_wait_message(void)\n"
        "{\n"
        "    typedef int32_t (OW_STD *fn)(void);\n"
        "    return (*(fn *)va(ow_exe_base, 0x014104C0u))();\n"
        "}\n",
        "static int32_t win_movie_wait_message(void)\n"
        "{\n"
        "    typedef int32_t (OW_STD *fn)(void);\n"
        "    if (qa_enabled && qa_clip_active) {\n"
        "        const int32_t *s = (const int32_t *)va(ow_exe_base, 0x013FB010u);\n"
        "        *(int32_t *)va(ow_exe_base, 0x01356468u) = 1;\n"
        "        if (qa_clip_quit && !qa_clip_posted && s[0] == 1 && s[1] == 1) {\n"
        "            qa_emit(\"CLIP waiting with active alias\");\n"
        "            qa_emit(\"CLIP posting quit\");\n"
        "            qa_clip_posted = 1;\n"
        "            PostQuitMessage(0);\n"
        "            return 1;\n"
        "        }\n"
        "    }\n"
        "    return (*(fn *)va(ow_exe_base, 0x014104C0u))();\n"
        "}\n",
        "win_movie_wait_message (movie)",
    )

    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_movie_wait_win32(int32_t allow_skip)\n"
        "{\n"
        "    return ow_movie_wait(allow_skip,\n",
        "int32_t __watcall ow_movie_wait_win32(int32_t allow_skip)\n"
        "{\n"
        "    if (qa_enabled && qa_clip_active) {\n"
        "        qa_clip_waits++;\n"
        "        *(int32_t *)va(ow_exe_base, 0x01356468u) = 1;\n"
        "        qa_emit(\"CLIP entered wait\");\n"
        "    }\n"
        "    return ow_movie_wait(allow_skip,\n",
        "ow_movie_wait_win32 (movie)",
    )

    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_movie_finished_win32(int32_t eax)\n"
        "{\n"
        "    return ow_movie_finished(eax, (int32_t *)va(ow_exe_base, 0x013FB010u));\n"
        "}\n",
        "int32_t __watcall ow_movie_finished_win32(int32_t eax)\n"
        "{\n"
        "    if (qa_enabled && qa_clip_active) {\n"
        "        qa_clip_finished++;\n"
        "        qa_emit(\"CLIP completion notification\");\n"
        "    }\n"
        "    return ow_movie_finished(eax, (int32_t *)va(ow_exe_base, 0x013FB010u));\n"
        "}\n",
        "ow_movie_finished_win32 (movie)",
    )

    proxy = _replace_exact(
        proxy,
        "int32_t __watcall ow_movie_close_win32(void)\n"
        "{\n"
        "    return ow_movie_close((int32_t *)va(ow_exe_base, 0x013FB010u),\n"
        "                          win_movie_send);\n"
        "}\n",
        "int32_t __watcall ow_movie_close_win32(void)\n"
        "{\n"
        "    if (qa_enabled && qa_clip_active) {\n"
        "        qa_clip_closes++;\n"
        "        qa_emit(\"CLIP movie_close\");\n"
        "    }\n"
        "    return ow_movie_close((int32_t *)va(ow_exe_base, 0x013FB010u),\n"
        "                          win_movie_send);\n"
        "}\n",
        "ow_movie_close_win32 (movie)",
    )

    # Log CLIP transfer=... right before longjmp(0x12B20B8, 1) at 0x50BCC3,
    # and trigger the MIK01B.AVI clip check right at 0x4DA52C (after graphics/window setup).
    proxy = _replace_exact(
        proxy,
        "static int32_t game_tu_call_regs(uint32_t addr, ow_cb_args *a)\n"
        "{\n"
        "    if (addr == 0x4D1EC8u && ow_p3_audio_active() && a != NULL && a->eax != 0)\n"
        "        (void)ow_p3_audio_load_bank(1u, (const char *)(uintptr_t)a->eax);\n"
        "    return ow_regs9_neutral(va(ow_exe_base, addr), a);\n"
        "}\n",
        "static int32_t game_tu_call_regs(uint32_t addr, ow_cb_args *a)\n"
        "{\n"
        "    if (addr == 0x4D1EC8u && ow_p3_audio_active() && a != NULL && a->eax != 0)\n"
        "        (void)ow_p3_audio_load_bank(1u, (const char *)(uintptr_t)a->eax);\n"
        "    if (qa_enabled && qa_clip_active && addr == 0x0050BCC3u) {\n"
        "        const int32_t *s = (const int32_t *)va(ow_exe_base, 0x013FB010u);\n"
        "        char msg[200];\n"
        "        int ok_jmp = (a->eax == (int32_t)(uintptr_t)va(ow_exe_base, 0x012B20B8u) && a->edx == 1);\n"
        "        wsprintfA(msg,\n"
        "                  \"CLIP transfer=%d state=%d alias=%d device=%d close=%u finished=%u plays=%u waits=%u\",\n"
        "                  ok_jmp ? 1 : 0, (int)s[0], (int)s[1], (int)s[3],\n"
        "                  qa_clip_closes, qa_clip_finished, qa_clip_plays, qa_clip_waits);\n"
        "        qa_emit(msg);\n"
        "        {\n"
        "            ow_handle hw = *(ow_handle *)va(ow_exe_base, 0x01356430u);\n"
        "            if (hw) DestroyWindow(hw);\n"
        "        }\n"
        "    }\n"
        "    if (qa_enabled && !qa_clip_active && addr == 0x004DA52Cu) {\n"
        "        int32_t *vol = (int32_t *)va(ow_exe_base, 0x0052D56Cu);\n"
        "        int32_t *s = (int32_t *)va(ow_exe_base, 0x013FB010u);\n"
        "        ow_dword t0, dt;\n"
        "        int32_t mr;\n"
        "        char msg[160];\n"
        "        *(int32_t *)va(ow_exe_base, 0x01356468u) = 1;\n"
        "        *vol = 0;\n"
        "        s[2] = 0;\n"
        "        qa_clip_active = 1;\n"
        "        qa_clip_plays = 1u;\n"
        "        qa_emit(\"CLIP begin MIK01B\");\n"
        "        t0 = GetTickCount();\n"
        "        mr = ow_movie_play_win32(\"movies\\\\MIK01B.AVI\", 0, 0, 96, 128, 0x0F);\n"
        "        dt = GetTickCount() - t0;\n"
        "        if (dt == 0u) dt = 1u;\n"
        "        wsprintfA(msg, \"CLIP done result=%d state=%d alias=%d device=%d elapsed=%u\",\n"
        "                  (int)mr, (int)s[0], (int)s[1], (int)s[3], (unsigned)dt);\n"
        "        qa_emit(msg);\n"
        "        qa_emit(\"CLIP posting quit\");\n"
        "        qa_clip_posted = 1;\n"
        "        PostQuitMessage(0);\n"
        "        (void)ow_message_pump_win32();\n"
        "    }\n"
        "    return ow_regs9_neutral(va(ow_exe_base, addr), a);\n"
        "}\n",
        "game_tu_call_regs (movie)",
    )

    proxy = _replace_exact(
        proxy,
        "            ow_log(\"owhook: GOG 1.0 exe recognised, installing hooks\");\n",
        "            qa_init_movie_env();\n"
        "            ow_log(\"owhook: GOG 1.0 exe recognised, installing hooks\");\n",
        "DllMain movie init",
    )

    proxy_path.write_text(proxy, encoding="utf-8")

    # Force software renderer in render.c for movie runs regardless of host Registry.
    render = render_path.read_text(encoding="utf-8-sig")
    render = _replace_exact(
        render,
        "    if (arg == 1 && ren_rd32(obj, 0x50) == 0\n",
        "    ren_wr32f(obj, 0x50, 0u);\n"
        "    if (arg == 1 && ren_rd32(obj, 0x50) == 0\n",
        "render.c software override (movie)",
    )
    render_path.write_text(render, encoding="utf-8")
    return []


def prepare_instrumented_tree(repo_root: Path, build_dir: Path, profile: str,
                              route_path: Path = CARE_ROUTE_PATH) -> dict[str, object]:
    """Copy src/hook into build_dir/src/hook and apply the requested QA profile.

    Valid profiles: 'production', 'mission_qa', 'tile_ref', 'movie_qa'.
    Never writes inside repo_root.
    """
    if profile not in ("production", "mission_qa", "tile_ref", "movie_qa"):
        raise ValueError(f"Unknown instrumentation profile: {profile!r}")
    src_hook = (repo_root / "src" / "hook").resolve()
    if not (src_hook / "dinput_proxy.c").is_file():
        raise FileNotFoundError(f"Missing src/hook/dinput_proxy.c under {repo_root}")

    build_dir = build_dir.resolve()
    if build_dir == repo_root.resolve() or repo_root.resolve() in build_dir.parents:
        raise ValueError(f"Refusing to create out-of-tree build inside repo: {build_dir}")

    temp_hook = build_dir / "src" / "hook"
    temp_hook.mkdir(parents=True, exist_ok=False)

    files = sorted(
        f for f in src_hook.iterdir()
        if f.is_file() and f.suffix.lower() in {".c", ".h", ".asm", ".ps1"}
    )
    orig_hashes: dict[str, str] = {}
    for src_file in files:
        dst_file = temp_hook / src_file.name
        shutil.copyfile(src_file, dst_file)
        orig_hashes[src_file.name] = sha256_file(src_file)

    abi_header = (repo_root / "src" / "phase3" / "ow_phase3_abi.h").resolve()
    if abi_header.is_file():
        dst_abi = build_dir / "src" / "phase3" / "ow_phase3_abi.h"
        dst_abi.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(abi_header, dst_abi)
        orig_hashes["../phase3/ow_phase3_abi.h"] = sha256_file(abi_header)

    (build_dir / "sources.json").write_text(
        json.dumps(orig_hashes, indent=2) + "\n", encoding="utf-8"
    )

    extra_files: list[Path] = []
    if profile in ("mission_qa", "tile_ref"):
        route_code = route_path.read_text(encoding="utf-8-sig")
        extra_files = _apply_mission_qa(temp_hook, route_code, strip_tiles=(profile == "tile_ref"))
    elif profile == "movie_qa":
        extra_files = _apply_movie_qa(temp_hook)

    built_hashes = {
        f.name: sha256_file(temp_hook / f.name)
        for f in sorted(files + extra_files, key=lambda p: p.name)
    }
    if abi_header.is_file():
        built_hashes["../phase3/ow_phase3_abi.h"] = sha256_file(
            build_dir / "src" / "phase3" / "ow_phase3_abi.h"
        )
    (build_dir / "built-sources.json").write_text(
        json.dumps(built_hashes, indent=2) + "\n", encoding="utf-8"
    )
    return {
        "profile": profile,
        "build_dir": str(build_dir),
        "temp_hook": str(temp_hook),
        "source_count": len(orig_hashes),
        "built_source_count": len(built_hashes),
    }


def build_hook_dll(build_dir: Path, watcom_dir: Path, *, run_tests: bool = False,
                   sin_table: Path | None = None, timeout: int = 180) -> dict[str, object]:
    """Invoke build.ps1 in build_dir/src/hook with Open Watcom 2.0 on Windows."""
    build_dir = build_dir.resolve()
    ps1 = build_dir / "src" / "hook" / "build.ps1"
    if not ps1.is_file():
        raise FileNotFoundError(f"Missing build.ps1 at {ps1}")

    ps_exe = shutil.which("pwsh") or shutil.which("powershell.exe") or "powershell.exe"
    cmd = [
        ps_exe, "-NoProfile", "-InputFormat", "None",
        "-File", str(ps1),
        "-Watcom", str(watcom_dir.resolve()),
        "-Out", str(build_dir),
    ]
    if sin_table is not None:
        cmd.extend(["-SinTable", str(sin_table.resolve())])
    if run_tests:
        cmd.append("-Test")

    proc = subprocess.run(
        cmd,
        stdin=subprocess.DEVNULL,
        capture_output=True,
        timeout=timeout,
    )
    raw = proc.stdout + proc.stderr
    (build_dir / "build.log").write_bytes(raw)
    text = raw.decode("utf-8", errors="replace")
    lines = text.splitlines()
    warnings = [
        line for line in lines
        if re.search(r"(?i)warning [a-z]\d+|^SKIP|^FAIL", line)
    ]
    suites_passed = sum(
        ("all cases passed" in line or "all checks passed" in line)
        for line in lines
    )
    if proc.returncode != 0:
        tail = "\n".join(lines[-20:])
        raise RuntimeError(f"build.ps1 failed (rc={proc.returncode}):\n{tail}")
    dll_path = build_dir / "dinput.dll"
    if not dll_path.is_file():
        raise FileNotFoundError(f"build.ps1 succeeded but {dll_path} is missing")
    return {
        "returncode": proc.returncode,
        "dll": str(dll_path),
        "dll_sha256": sha256_file(dll_path),
        "warnings": warnings,
        "suites_passed": suites_passed,
        "build_log_sha256": sha256_file(build_dir / "build.log"),
    }


def stage_game_copy(retail_game_dir: Path, dst_game_dir: Path, *,
                    dgvoodoo_dir: Path | None = None) -> dict[str, object]:
    """Create a disposable copy of a read-only GOG 1.0 install for live QA runs.

    Uses hard links where supported (same volume) and falls back to file copy.
    Never modifies retail_game_dir.
    """
    retail_game_dir = retail_game_dir.resolve()
    dst_game_dir = dst_game_dir.resolve()
    if dst_game_dir == retail_game_dir or retail_game_dir in dst_game_dir.parents:
        raise ValueError("Disposable game copy must be outside the retail game directory")
    if dst_game_dir.exists():
        raise FileExistsError(f"Target staging directory already exists: {dst_game_dir}")

    skip_top = {"__redist", "__support", "app", "commonappdata", "dinput.dll", "owhook.log"}
    dst_game_dir.mkdir(parents=True, exist_ok=False)
    copied = 0
    for item in sorted(retail_game_dir.iterdir()):
        if item.name.lower() in skip_top:
            continue
        dst_item = dst_game_dir / item.name
        if item.is_dir():
            shutil.copytree(item, dst_item)
            copied += sum(1 for p in dst_item.rglob("*") if p.is_file())
        elif item.is_file():
            try:
                os.link(item, dst_item)
            except OSError:
                shutil.copyfile(item, dst_item)
            copied += 1

    wrapper_kind = "gog"
    if dgvoodoo_dir is not None:
        dgvoodoo_dir = dgvoodoo_dir.resolve()
        ddraw = dgvoodoo_dir / "DDraw.dll"
        if not ddraw.is_file():
            ddraw = dgvoodoo_dir / "ddraw.dll"
        d3dimm = dgvoodoo_dir / "D3DImm.dll"
        if not d3dimm.is_file():
            d3dimm = dgvoodoo_dir / "d3dimm.dll"
        if not (ddraw.is_file() and d3dimm.is_file()):
            raise FileNotFoundError(
                f"dgVoodoo2 directory must contain DDraw.dll and D3DImm.dll: {dgvoodoo_dir}"
            )
        # Replace GOG's ddraw.dll with dgVoodoo2's pair (never mutating retail copy).
        existing_ddraw = dst_game_dir / "ddraw.dll"
        if existing_ddraw.exists():
            existing_ddraw.unlink()
        shutil.copyfile(ddraw, dst_game_dir / "DDraw.dll")
        shutil.copyfile(d3dimm, dst_game_dir / "D3DImm.dll")
        conf_src = dgvoodoo_dir / "dgVoodoo.conf"
        if conf_src.is_file():
            shutil.copyfile(conf_src, dst_game_dir / "dgVoodoo.conf")
        else:
            (dst_game_dir / "dgVoodoo.conf").write_text(
                "[General]\n"
                "FullScreenMode = false\n"
                "CaptureMouse = false\n"
                "[DirectX]\n"
                "Resolution = unforced\n"
                "Filtering = appdriven\n"
                "Antialiasing = appdriven\n"
                "dgVoodooWatermark = false\n",
                encoding="utf-8",
            )
        wrapper_kind = "dgvoodoo2"

    return {
        "dst_game_dir": str(dst_game_dir),
        "files_staged": copied,
        "wrapper": wrapper_kind,
    }

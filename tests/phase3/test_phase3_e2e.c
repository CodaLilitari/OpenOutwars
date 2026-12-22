#if !defined(_WIN32)
#  if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#    define _DARWIN_C_SOURCE 1
#  endif
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#endif

/* Pure-ABI Phase 3 End-to-End Dynamic Loader Test.
 *
 * Strictly includes ONLY phase3/ow_phase3_abi.h (ZERO private Phase 3 headers,
 * ZERO static linkage against ow_phase3!). Dynamically loads libow_phase3.so
 * (POSIX dlopen) or 32-bit ow_phase3.dll (Win32 LoadLibraryA), resolves
 * ow_phase3_get_api(OW_PHASE3_ABI_VERSION), and verifies EVERY subsystem:
 *   1. VFS (case-insensitive \ and / lookup, overlay write sandboxing, traversal block)
 *   2. Renderer (BOTH GL3 and SDL3 GPU, 2D D3D 0x28 + RGB565 HUD, plus real Mik01
 *      3D D3DTLVERTEX 0x80 packet scene parity across all 3 visual modes)
 *   3. Input (SDL3 init, pump, DIK/events/pointer/gamepad, INI rebind reload)
 *   4. Audio (SDL3 3D QMixer listener/packets, real gry/oc.gry, JetMik.WAV,
 *      OGG Track02 CD music commands, and <sha256>.wav sound pack dump)
 *   5. Networking (none, loopback, AND cross-process WebRTC DTLS+SCTP DataChannels
 *      + sandboxed HTTP .MIS download via spawned --webrtc-guest child process!)
 */

#include "ow_test.h"
#include "phase3/ow_phase3_abi.h"

#ifndef OW_E2E_HAVE_RENDERER
#  define OW_E2E_HAVE_RENDERER 1
#endif
#ifndef OW_E2E_HAVE_SDL3GPU
#  define OW_E2E_HAVE_SDL3GPU 1
#endif
#ifndef OW_E2E_HAVE_INPUT
#  define OW_E2E_HAVE_INPUT 1
#endif
#ifndef OW_E2E_HAVE_AUDIO
#  define OW_E2E_HAVE_AUDIO 1
#endif
#ifndef OW_E2E_HAVE_NET
#  define OW_E2E_HAVE_NET 1
#endif
#ifndef OW_E2E_HAVE_WEBRTC
#  define OW_E2E_HAVE_WEBRTC 1
#endif

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#  include <direct.h>
#  define ow_e2e_mkdir(p) _mkdir(p)
#  define ow_e2e_sleep_ms(ms) Sleep((DWORD)(ms))
typedef HMODULE ow_dynlib_t;
static ow_dynlib_t ow_dynlib_open(const char *path) { return LoadLibraryA(path); }
static void *ow_dynlib_sym(ow_dynlib_t lib, const char *name)
{
    FARPROC p = GetProcAddress(lib, name);
    void *out = NULL;
    memcpy(&out, &p, sizeof(out));
    return out;
}
static void ow_dynlib_close(ow_dynlib_t lib) { if (lib) FreeLibrary(lib); }
static unsigned long ow_e2e_pid(void) { return (unsigned long)GetCurrentProcessId(); }
#else
#  include <dlfcn.h>
#  include <sys/stat.h>
#  include <sys/wait.h>
#  include <time.h>
#  include <unistd.h>
#  define ow_e2e_mkdir(p) mkdir((p), 0755)
static void ow_e2e_sleep_ms(unsigned int ms)
{
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)((ms % 1000u) * 1000000u);
    nanosleep(&ts, NULL);
}
typedef void *ow_dynlib_t;
static ow_dynlib_t ow_dynlib_open(const char *path) { return dlopen(path, RTLD_NOW); }
static void *ow_dynlib_sym(ow_dynlib_t lib, const char *name) { return dlsym(lib, name); }
static void ow_dynlib_close(ow_dynlib_t lib) { if (lib) dlclose(lib); }
static unsigned long ow_e2e_pid(void) { return (unsigned long)getpid(); }
#endif

#if OW_E2E_HAVE_NET && OW_E2E_HAVE_WEBRTC
static const char *g_argv0 = NULL;

static int ow_dynlib_loaded(const char *path)
{
#if defined(_WIN32)
    return GetModuleHandleA(path) != NULL;
#else
    void *lib = dlopen(path, RTLD_NOW | RTLD_NOLOAD);
    ow_dynlib_close(lib);
    return lib != NULL;
#endif
}
#endif

static void copy_str(char *dst, size_t cap, const char *src)
{
    size_t n;
    if (!dst || cap == 0u) return;
    if (!src) { dst[0] = '\0'; return; }
    n = strlen(src);
    if (n >= cap) n = cap - 1u;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void ensure_dir_tree(const char *path)
{
    char tmp[512];
    size_t i, len;
    copy_str(tmp, sizeof(tmp), path);
    len = strlen(tmp);
    for (i = 1u; i < len; i++) {
        if (tmp[i] == '/' || tmp[i] == '\\') {
            char c = tmp[i];
            tmp[i] = '\0';
            (void)ow_e2e_mkdir(tmp);
            tmp[i] = c;
        }
    }
    (void)ow_e2e_mkdir(tmp);
}

static int file_exists_nonempty(const char *path)
{
    FILE *fp = fopen(path, "rb");
    long sz;
    if (!fp) return 0;
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return 0; }
    sz = ftell(fp);
    fclose(fp);
    return sz > 0;
}

#if OW_E2E_HAVE_RENDERER
static uint8_t *read_whole_file(const char *path, size_t *out_sz)
{
    FILE *fp = fopen(path, "rb");
    long sz;
    uint8_t *buf;
    if (!fp) return NULL;
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return NULL; }
    sz = ftell(fp);
    if (sz <= 0) { fclose(fp); return NULL; }
    rewind(fp);
    buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(fp); return NULL; }
    if (fread(buf, 1u, (size_t)sz, fp) != (size_t)sz) {
        free(buf);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    *out_sz = (size_t)sz;
    return buf;
}
#endif

static const char *get_phase3_lib_path(void)
{
    const char *p = getenv("OW_PHASE3_LIB");
    if (p != NULL && p[0] != '\0') {
        return p;
    }
#if defined(_WIN32)
    return "ow_phase3.dll";
#else
    return "./libow_phase3.so";
#endif
}

static void init_cfg_defaults(ow_phase3_config *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->struct_size  = (uint32_t)sizeof(*cfg);
    cfg->visual_mode  = OW_VMODE_CLASSIC_D3D;
    cfg->fog_mode     = OW_FOG_AUTO;
    cfg->filter_mode  = OW_FILTER_AUTO;
    cfg->dither_16bit = -1;
    cfg->fps_cap      = -1;
    cfg->msaa_samples = -1;
    cfg->wide_fov     = -1;
    cfg->hd_textures  = -1;
}

#if OW_E2E_HAVE_RENDERER
static void fill_visual_sw(ow_visual_switches *sw, int32_t preset, int32_t w, int32_t h)
{
    memset(sw, 0, sizeof(*sw));
    sw->struct_size = (uint32_t)sizeof(*sw);
    sw->preset      = preset;
    sw->width       = w;
    sw->height      = h;
    if (preset == OW_VMODE_CLASSIC_SW) {
        sw->fog_mode     = OW_FOG_PER_CHANNEL;
        sw->filter_mode  = OW_FILTER_NEAREST;
        sw->dither_16bit = 1;
        sw->fps_cap      = 30;
        sw->depth_bits   = 16;
    } else if (preset == OW_VMODE_CLASSIC_D3D) {
        sw->fog_mode      = OW_FOG_SCALAR;
        sw->filter_mode   = OW_FILTER_D3D_FLAG80;
        sw->dither_16bit  = 0;
        sw->fps_cap       = 30;
        sw->depth_bits    = 16;
        sw->half_texel_uv = 1;
    } else {
        sw->fog_mode     = OW_FOG_SCALAR;
        sw->filter_mode  = OW_FILTER_ANISO;
        sw->dither_16bit = 0;
        sw->fps_cap      = 0;
        sw->msaa_samples = 4;
        sw->wide_fov     = 1;
        sw->hd_textures  = 1;
        sw->depth_bits   = 24;
    }
}

/* ---------------------------------------------------------------------------
 * Little-endian & parity helpers
 * --------------------------------------------------------------------------- */

static uint16_t rd_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
static int16_t rd_le16s(const uint8_t *p) { return (int16_t)rd_le16(p); }
static uint32_t rd_le32(const uint8_t *p)
{
    return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static int32_t rd_le32s(const uint8_t *p) { return (int32_t)rd_le32(p); }
static void wr_le16s(uint8_t *p, int16_t v)
{
    uint16_t u = (uint16_t)v;
    p[0] = (uint8_t)(u & 0xFFu);
    p[1] = (uint8_t)((u >> 8) & 0xFFu);
}
static void wr_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}
static void wr_f32(uint8_t *p, float f)
{
    uint32_t bits = 0u;
    memcpy(&bits, &f, sizeof(bits));
    wr_le32(p, bits);
}

#if OW_E2E_HAVE_RENDERER && OW_E2E_HAVE_SDL3GPU
typedef struct e2e_parity {
    double mae;
    double psnr_db;
} e2e_parity;

static e2e_parity calc_parity(const uint8_t *a, const uint8_t *b, size_t pixels)
{
    e2e_parity out;
    double sum_abs = 0.0, sum_sq = 0.0, mse;
    size_t i;
    for (i = 0; i < pixels; i++) {
        int dr = abs((int)a[i * 4u + 0u] - (int)b[i * 4u + 0u]);
        int dg = abs((int)a[i * 4u + 1u] - (int)b[i * 4u + 1u]);
        int db = abs((int)a[i * 4u + 2u] - (int)b[i * 4u + 2u]);
        sum_abs += (double)(dr + dg + db);
        sum_sq  += (double)(dr * dr + dg * dg + db * db);
    }
    out.mae = sum_abs / (double)(pixels * 3u);
    mse     = sum_sq  / (double)(pixels * 3u);
    out.psnr_db = (mse <= 1e-12) ? 99.99 : (10.0 * log10((255.0 * 255.0) / mse));
    return out;
}
#endif

/* ---------------------------------------------------------------------------
 * Minimal inline Mik01 TPC + DPC -> Outwars kind 0x80 D3DTLVERTEX projector
 * (uses ONLY ow_phase3_abi.h!)
 * --------------------------------------------------------------------------- */

typedef struct e2e_tpc {
    ow_p3_tex_desc tex[512];
    uint32_t       owner[512];
    uint32_t       count;
} e2e_tpc;

static int e2e_parse_tpc(const uint8_t *data, size_t size, e2e_tpc *out)
{
    uint32_t ver, count, i;
    size_t o = 0x10u;
    memset(out, 0, sizeof(*out));
    if (size < 0x10u || memcmp(data, "TCPM", 4u) != 0) return -1;
    ver   = rd_le32(data + 4u);
    count = rd_le32(data + 12u);
    if (ver != 0x43u || count == 0u || count > 512u) return -1;
    out->count = count;
    for (i = 0; i < count; i++) {
        uint32_t rec_sz, tim_id, flags, img_len;
        uint16_t w_words, h;
        size_t q;
        if (o + 12u > size) return -1;
        rec_sz = rd_le32(data + o);
        tim_id = rd_le32(data + o + 4u);
        flags  = rd_le32(data + o + 8u);
        if (tim_id != 0x10u || (flags & 3u) != 1u) return -1;
        q = o + 12u;
        if (flags & 8u) {
            uint32_t pal_len = rd_le32(data + q);
            if (q + pal_len > size || pal_len < 524u) return -1;
            out->tex[i].palette = (const uint16_t *)(const void *)(data + q + 12u);
            out->owner[i] = i;
            q += pal_len;
        } else {
            out->owner[i] = rd_le32(data + q);
            q += 4u;
        }
        img_len = rd_le32(data + q);
        w_words = rd_le16(data + q + 8u);
        h       = rd_le16(data + q + 10u);
        if (q + img_len > size) return -1;
        out->tex[i].pixels      = data + q + 12u;
        out->tex[i].width       = (uint32_t)w_words * 2u;
        out->tex[i].height      = (uint32_t)h;
        out->tex[i].see_through = (flags & 0x10u) ? 1u : 0u;
        out->tex[i].flag_40     = (flags & 0x40u) ? 1u : 0u;
        out->tex[i].flag_80     = (flags & 0x80u) ? 1u : 0u;
        o += 4u + (size_t)(rec_sz & ~3u);
    }
    for (i = 0; i < count; i++) {
        if (!out->tex[i].palette) out->tex[i].palette = out->tex[out->owner[i]].palette;
    }
    return 0;
}

typedef struct e2e_tri3d {
    float    pos[3][3];
    float    uv[3][2];
    uint8_t  rgb[3];
    int32_t  tex_slot;
} e2e_tri3d;

typedef struct e2e_mesh_list {
    e2e_tri3d *tris;
    uint32_t   count;
    uint32_t   cap;
} e2e_mesh_list;

static void e2e_push_tri(e2e_mesh_list *ml, const e2e_tri3d *t)
{
    if (ml->count >= ml->cap) {
        uint32_t ncap = (ml->cap == 0u) ? 4096u : ml->cap * 2u;
        e2e_tri3d *nt = (e2e_tri3d *)realloc(ml->tris, (size_t)ncap * sizeof(e2e_tri3d));
        if (!nt) return;
        ml->tris = nt;
        ml->cap = ncap;
    }
    ml->tris[ml->count++] = *t;
}

static int e2e_dpc_at(uint32_t ptr, uint32_t base, size_t size, uint32_t *out)
{
    uint32_t off;
    if (ptr < base) return -1;
    off = (ptr - base) & ~3u;
    if ((size_t)off >= size) return -1;
    *out = off;
    return 0;
}

static void e2e_mat3_mul(float a[3][3], float b[3][3], float out[3][3])
{
    int r, c, k;
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            float s = 0.0f;
            for (k = 0; k < 3; k++) s += a[r][k] * b[k][c];
            out[r][c] = s;
        }
    }
}

static void e2e_extract_dpc(const uint8_t *data, size_t size, const e2e_tpc *tpc,
                            e2e_mesh_list *out_ml)
{
    typedef struct { uint32_t off; float rot[3][3]; float move[3]; float scale; uint32_t shift; } sitem;
    uint32_t base, root_shift, roots_off = 0u, root_cnt, i;
    sitem *stk;
    size_t sp = 0u, scap = 256u;

    memset(out_ml, 0, sizeof(*out_ml));
    if (size < 0x18u || memcmp(data, "DCPM", 4u) != 0) return;
    base       = rd_le32(data + 0x0Cu);
    root_shift = rd_le32(data + 0x10u);
    if (e2e_dpc_at(rd_le32(data + 0x14u), base, size, &roots_off) != 0) return;
    root_cnt = rd_le32(data + roots_off);
    stk = (sitem *)calloc(scap, sizeof(sitem));
    if (!stk) return;

    for (i = 0; i < root_cnt; i++) {
        uint32_t roff = 0u;
        if (e2e_dpc_at(rd_le32(data + roots_off + 4u + (root_cnt - 1u - i) * 4u), base, size, &roff) == 0) {
            sitem it;
            memset(&it, 0, sizeof(it));
            it.off = roff;
            it.rot[0][0] = it.rot[1][1] = it.rot[2][2] = 1.0f;
            it.scale = 1.0f;
            it.shift = root_shift;
            stk[sp++] = it;
        }
    }

    while (sp > 0u) {
        sitem cur = stk[--sp];
        uint32_t o = cur.off, kids[256], nkids = 0u;
        uint8_t op;
        if ((size_t)o >= size) continue;
        op = data[o];
        if ((op == 1u && (data[o + 0x15u] & 2u)) || (op == 4u && (data[o + 0x13u] & 2u)) ||
            (op == 5u && (data[o + 0x37u] & 2u)) || (op == 11u && (data[o + 0x04u] & 2u))) {
            continue;
        }
        if (op == 0u) {
            uint32_t vbase = 0u, p = 0u, n_polys, pi;
            if (o + 0x14u <= size &&
                e2e_dpc_at(rd_le32(data + o + 4u), base, size, &vbase) == 0 &&
                e2e_dpc_at(rd_le32(data + o + 0x0Cu), base, size, &p) == 0) {
                n_polys = rd_le32(data + o + 0x10u);
                for (pi = 0; pi < n_polys && (size_t)p + 0x1Cu <= size; pi++) {
                    uint8_t lwords = data[p + 2u];
                    uint8_t kind = data[p + 0x12u] & 7u;
                    uint8_t uv_cnt = data[p] & 0x7Fu;
                    uint16_t slots[4], uvs[4][2];
                    int32_t tex_slot = -1;
                    float nx, ny, nz, shade;
                    uint32_t colour;
                    if (lwords == 0u) break;
                    slots[0] = rd_le16(data + p + 4u);  slots[1] = rd_le16(data + p + 6u);
                    slots[2] = rd_le16(data + p + 8u);  slots[3] = rd_le16(data + p + 10u);
                    colour = rd_le32(data + p + 0x18u) & 0xFFFFFFu;
                    nx = (float)rd_le16s(data + p + 12u) / 4096.0f;
                    ny = (float)rd_le16s(data + p + 14u) / 4096.0f;
                    nz = (float)rd_le16s(data + p + 16u) / 4096.0f;
                    shade = 0.55f + 0.45f * (float)fmax(0.0, (double)(nx * 0.4f + ny * 0.3f + nz * 0.866f));
                    memset(uvs, 0, sizeof(uvs));
                    if (uv_cnt >= 3u && uv_cnt <= 4u) {
                        uint32_t uat = p + 0x18u + 4u * (uint32_t)((data[p + 0x13u] >> 4) & 7u);
                        if ((size_t)uat + (size_t)uv_cnt * 4u + 2u <= size) {
                            uint32_t ui;
                            for (ui = 0; ui < uv_cnt; ui++) {
                                uvs[ui][0] = rd_le16(data + uat + ui * 4u);
                                uvs[ui][1] = rd_le16(data + uat + ui * 4u + 2u);
                            }
                            tex_slot = (int32_t)(rd_le16(data + uat + uv_cnt * 4u) & 0x1FFu);
                            if (tex_slot < 0 || (uint32_t)tex_slot >= tpc->count) tex_slot = -1;
                        }
                    }
                    if (kind == 3u || kind == 4u) {
                        static const int ot[3] = { 0, 2, 1 };
                        static const int oq[4] = { 0, 3, 2, 1 };
                        const int *ord = (kind == 4u) ? oq : ot;
                        int nc = (kind == 4u) ? 4 : 3, ci;
                        float cp[4][3], cuv[4][2];
                        float tw = (tex_slot >= 0) ? (float)tpc->tex[tex_slot].width : 1.0f;
                        float th = (tex_slot >= 0) ? (float)tpc->tex[tex_slot].height : 1.0f;
                        for (ci = 0; ci < nc; ci++) {
                            int si = ord[ci];
                            uint32_t vo = vbase + (uint32_t)slots[si] * 8u;
                            float vx = (float)rd_le16s(data + vo + 0u);
                            float vy = (float)rd_le16s(data + vo + 2u);
                            float vz = (float)rd_le16s(data + vo + 4u);
                            cp[ci][0] = (cur.rot[0][0] * vx + cur.rot[0][1] * vy + cur.rot[0][2] * vz) * cur.scale + cur.move[0];
                            cp[ci][1] = (cur.rot[1][0] * vx + cur.rot[1][1] * vy + cur.rot[1][2] * vz) * cur.scale + cur.move[1];
                            cp[ci][2] = (cur.rot[2][0] * vx + cur.rot[2][1] * vy + cur.rot[2][2] * vz) * cur.scale + cur.move[2];
                            cuv[ci][0] = (tex_slot >= 0 && (uint32_t)si < uv_cnt) ? ((float)uvs[si][0] / tw) : 0.0f;
                            cuv[ci][1] = (tex_slot >= 0 && (uint32_t)si < uv_cnt) ? ((float)uvs[si][1] / th) : 0.0f;
                        }
                        {
                            e2e_tri3d t;
                            uint8_t br = (uint8_t)(tex_slot >= 0 ? 255.0f * shade : ((colour >> 16) & 0xFFu) * shade);
                            uint8_t bg = (uint8_t)(tex_slot >= 0 ? 255.0f * shade : ((colour >> 8) & 0xFFu) * shade);
                            uint8_t bb = (uint8_t)(tex_slot >= 0 ? 255.0f * shade : (colour & 0xFFu) * shade);
                            if (br == 0u && bg == 0u && bb == 0u) br = bg = bb = (uint8_t)(200.0f * shade);
                            t.rgb[0] = br; t.rgb[1] = bg; t.rgb[2] = bb;
                            t.tex_slot = tex_slot;
                            memcpy(t.pos[0], cp[0], 12u); memcpy(t.pos[1], cp[1], 12u); memcpy(t.pos[2], cp[2], 12u);
                            memcpy(t.uv[0], cuv[0], 8u);  memcpy(t.uv[1], cuv[1], 8u);  memcpy(t.uv[2], cuv[2], 8u);
                            e2e_push_tri(out_ml, &t);
                            if (nc == 4) {
                                memcpy(t.pos[1], cp[2], 12u); memcpy(t.pos[2], cp[3], 12u);
                                memcpy(t.uv[1], cuv[2], 8u);  memcpy(t.uv[2], cuv[3], 8u);
                                e2e_push_tri(out_ml, &t);
                            }
                        }
                    }
                    p += (uint32_t)lwords * 4u;
                }
            }
            continue;
        }
        if (op == 1u) {
            uint32_t cnt = data[o + 0x14u];
            for (i = 0; i < cnt && nkids < 256u; i++) {
                uint32_t c = 0u;
                if (e2e_dpc_at(rd_le32(data + o + 0x18u + i * 4u), base, size, &c) == 0) kids[nkids++] = c;
            }
        } else if (op == 2u) {
            uint32_t cnt = rd_le32(data + o + 0x10u), best_n = 0xFFFFFFFFu, best_c = 0u;
            int found = 0;
            for (i = 0; i < cnt; i++) {
                uint32_t rec = 0u, ch = 0u;
                if (e2e_dpc_at(rd_le32(data + o + 0x14u + i * 4u), base, size, &rec) == 0 &&
                    e2e_dpc_at(rd_le32(data + rec + 8u), base, size, &ch) == 0) {
                    uint32_t nd = rd_le32(data + rec + 4u);
                    if (!found || nd < best_n) { best_n = nd; best_c = ch; found = 1; }
                }
            }
            if (found) kids[nkids++] = best_c;
        } else if (op == 3u) {
            uint32_t cnt = data[o + 0x0Bu], sel = data[o + 0x0Cu], c = 0u;
            if (sel < cnt && e2e_dpc_at(rd_le32(data + o + 0x20u + sel * 4u), base, size, &c) == 0) kids[nkids++] = c;
        } else if (op == 4u) {
            uint32_t cnt = data[o + 0x12u];
            float t[3];
            t[0] = (float)rd_le32s(data + o + 4u); t[1] = (float)rd_le32s(data + o + 8u); t[2] = (float)rd_le32s(data + o + 12u);
            for (i = 0; i < 3u; i++) cur.move[i] += cur.scale * (cur.rot[i][0] * t[0] + cur.rot[i][1] * t[1] + cur.rot[i][2] * t[2]);
            for (i = 0; i < cnt && nkids < 256u; i++) {
                uint32_t c = 0u;
                if (e2e_dpc_at(rd_le32(data + o + 0x14u + i * 4u), base, size, &c) == 0) kids[nkids++] = c;
            }
        } else if (op == 5u) {
            float loc[3][3], nr[3][3], t[3];
            uint32_t cnt = data[o + 0x36u];
            int r, c;
            for (c = 0; c < 3; c++) for (r = 0; r < 3; r++) loc[r][c] = (float)rd_le32s(data + o + 4u + (uint32_t)(c * 3 + r) * 4u) / 4096.0f;
            t[0] = (float)rd_le32s(data + o + 0x28u); t[1] = (float)rd_le32s(data + o + 0x2Cu); t[2] = (float)rd_le32s(data + o + 0x30u);
            for (r = 0; r < 3; r++) cur.move[r] += cur.scale * (cur.rot[r][0] * t[0] + cur.rot[r][1] * t[1] + cur.rot[r][2] * t[2]);
            e2e_mat3_mul(cur.rot, loc, nr);
            memcpy(cur.rot, nr, sizeof(nr));
            for (i = 0; i < cnt && nkids < 256u; i++) {
                uint32_t ch = 0u;
                if (e2e_dpc_at(rd_le32(data + o + 0x38u + i * 4u), base, size, &ch) == 0) kids[nkids++] = ch;
            }
        } else if (op == 9u) {
            uint32_t cnt = data[o + 0x06u], sel = data[o + 0x07u], c = 0u;
            if (sel < cnt && e2e_dpc_at(rd_le32(data + o + 0x10u + sel * 4u), base, size, &c) == 0) kids[nkids++] = c;
        } else if (op == 11u) {
            uint32_t c = 0u;
            if (e2e_dpc_at(rd_le32(data + o + 0x0Cu), base, size, &c) == 0) kids[nkids++] = c;
        } else if (op == 12u) {
            uint32_t cs = rd_le16(data + o + 4u), cnt = rd_le16(data + o + 6u);
            cur.scale *= powf(2.0f, (float)((int32_t)cur.shift - (int32_t)cs));
            cur.shift = cs;
            for (i = 0; i < cnt && nkids < 256u; i++) {
                uint32_t c = 0u;
                if (e2e_dpc_at(rd_le32(data + o + 0x08u + i * 4u), base, size, &c) == 0) kids[nkids++] = c;
            }
        } else if (op == 15u) {
            uint32_t cnt = data[o + 0x0Au];
            for (i = 0; i < cnt && nkids < 256u; i++) {
                uint32_t c = 0u;
                if (e2e_dpc_at(rd_le32(data + o + 0x0Cu + i * 4u), base, size, &c) == 0) kids[nkids++] = c;
            }
        }
        if (sp + nkids > scap) {
            scap = (sp + nkids) * 2u;
            stk = (sitem *)realloc(stk, scap * sizeof(sitem));
            if (!stk) return;
        }
        for (i = 0; i < nkids; i++) {
            sitem nxt = cur;
            nxt.off = kids[nkids - 1u - i];
            stk[sp++] = nxt;
        }
    }
    free(stk);
}

static void e2e_build_mvp(const float eye[3], const float target[3],
                          int32_t w, int32_t h, int wide_fov,
                          float znear, float zfar, float out_mvp[16])
{
    float fx = target[0] - eye[0], fy = target[1] - eye[1], fz = target[2] - eye[2];
    float fl = sqrtf(fx * fx + fy * fy + fz * fz);
    float rx, ry, rz, rl, ux, uy, uz;
    float v[16], p[16];
    float aspect = wide_fov ? ((float)w / (float)h) : (4.0f / 3.0f);
    float f = 1.0f / tanf(1.0471975f * 0.5f);
    int c, r, k;

    fx /= fl; fy /= fl; fz /= fl;
    rx = fy; ry = -fx; rz = 0.0f;
    rl = sqrtf(rx * rx + ry * ry);
    rx /= rl; ry /= rl;
    ux = ry * fz - rz * fy;
    uy = rz * fx - rx * fz;
    uz = rx * fy - ry * fx;

    memset(v, 0, sizeof(v));
    v[0] = rx; v[4] = ry; v[8]  = rz; v[12] = -(rx * eye[0] + ry * eye[1] + rz * eye[2]);
    v[1] = ux; v[5] = uy; v[9]  = uz; v[13] = -(ux * eye[0] + uy * eye[1] + uz * eye[2]);
    v[2] = -fx; v[6] = -fy; v[10] = -fz; v[14] = (fx * eye[0] + fy * eye[1] + fz * eye[2]);
    v[15] = 1.0f;

    memset(p, 0, sizeof(p));
    p[0] = f / aspect; p[5] = f;
    p[10] = (zfar + znear) / (znear - zfar);
    p[11] = -1.0f;
    p[14] = (2.0f * zfar * znear) / (znear - zfar);

    for (c = 0; c < 4; c++) {
        for (r = 0; r < 4; r++) {
            float s = 0.0f;
            for (k = 0; k < 4; k++) s += p[k * 4 + r] * v[c * 4 + k];
            out_mvp[c * 4 + r] = s;
        }
    }
}

static uint32_t e2e_submit_mik01_0x80(const ow_phase3_api *api, const e2e_mesh_list *ml,
                                      const float mvp[16], int32_t w, int32_t h)
{
    uint32_t i, submitted = 0u;
    uint8_t pkt[0x14u + 3u * 32u];

    api->renderer.begin_frame();
    for (i = 0; i < ml->count; i++) {
        const e2e_tri3d *t = &ml->tris[i];
        float sx[3], sy[3], sz[3], rhw[3];
        int ci, ok = 1;
        uint32_t diffuse;

        for (ci = 0; ci < 3; ci++) {
            float x = t->pos[ci][0], y = t->pos[ci][1], z = t->pos[ci][2];
            float cx = mvp[0] * x + mvp[4] * y + mvp[8]  * z + mvp[12];
            float cy = mvp[1] * x + mvp[5] * y + mvp[9]  * z + mvp[13];
            float cz = mvp[2] * x + mvp[6] * y + mvp[10] * z + mvp[14];
            float cw = mvp[3] * x + mvp[7] * y + mvp[11] * z + mvp[15];
            if (cw <= 16.0f) { ok = 0; break; }
            sx[ci]  = ((cx / cw) * 0.5f + 0.5f) * (float)w;
            sy[ci]  = (0.5f - (cy / cw) * 0.5f) * (float)h;
            sz[ci]  = ((cz / cw) * 0.5f + 0.5f);
            rhw[ci] = 1.0f / cw;
            if (sz[ci] < 0.0f || sz[ci] > 1.0f) { ok = 0; break; }
        }
        if (!ok) continue;

        memset(pkt, 0, sizeof(pkt));
        pkt[4] = (t->tex_slot >= 0) ? 0x41u : 0x40u; /* bit0=textured, bit6=no-fog */
        pkt[6] = 3u;
        pkt[7] = 0x80u;
        if (t->tex_slot >= 0) {
            wr_le32(pkt + 8u, (uint32_t)t->tex_slot);
        }
        diffuse = (0xFFu << 24) | ((uint32_t)t->rgb[0] << 16) |
                  ((uint32_t)t->rgb[1] << 8) | (uint32_t)t->rgb[2];
        for (ci = 0; ci < 3; ci++) {
            uint8_t *vp = pkt + 0x14u + (size_t)ci * 32u;
            wr_f32(vp + 0u,  sx[ci]);
            wr_f32(vp + 4u,  sy[ci]);
            wr_f32(vp + 8u,  sz[ci]);
            wr_f32(vp + 12u, rhw[ci]);
            wr_le32(vp + 16u, diffuse);
            wr_le32(vp + 20u, 0xFF000000u);
            wr_f32(vp + 24u, t->uv[ci][0]);
            wr_f32(vp + 28u, t->uv[ci][1]);
        }
        if (api->renderer.submit_d3d_packet(pkt, (uint32_t)sizeof(pkt)) == 0) {
            submitted++;
        }
    }
    api->renderer.end_frame();
    return submitted;
}

static size_t e2e_non_black(const uint8_t *rgba, size_t pixels)
{
    size_t i, n = 0u;
    for (i = 0; i < pixels; i++) {
        if (rgba[i * 4u + 0u] > 4u || rgba[i * 4u + 1u] > 4u || rgba[i * 4u + 2u] > 4u) n++;
    }
    return n;
}
#endif /* OW_E2E_HAVE_RENDERER */

/* ---------------------------------------------------------------------------
 * Child-process WebRTC guest helper (--webrtc-guest <addr> <dl_dir> <mis_url>)
 * --------------------------------------------------------------------------- */

static int run_webrtc_guest_mode(const char *host_addr, const char *dl_dir, const char *mis_url)
{
    ow_dynlib_t lib = ow_dynlib_open(get_phase3_lib_path());
    ow_phase3_get_api_fn get_api;
    const ow_phase3_api *api;
    ow_phase3_config cfg;
    ow_p3_net_event evs[16];
    int got_ack = 0, step;
    char dl_path[512];

    if (!lib) { fprintf(stderr, "guest: dlopen failed\n"); return 2; }
    {
        void *sym = ow_dynlib_sym(lib, "ow_phase3_get_api");
        memcpy(&get_api, &sym, sizeof(get_api));
    }
    if (!get_api) { ow_dynlib_close(lib); return 3; }
    api = get_api(OW_PHASE3_ABI_VERSION);
    if (!api) { ow_dynlib_close(lib); return 4; }

    init_cfg_defaults(&cfg);
    cfg.net = OW_NET_WEBRTC;
    copy_str(cfg.net_signal, sizeof(cfg.net_signal), "lan-ephemeral");
    copy_str(cfg.custom_misn_dir, sizeof(cfg.custom_misn_dir), dl_dir);

    if (api->init(&cfg) != 0) { ow_dynlib_close(lib); return 5; }
    if (api->net.init(OW_NET_WEBRTC) != 0) { api->shutdown(); ow_dynlib_close(lib); return 6; }
    if (api->net.join(host_addr, NULL) != 0) {
        fprintf(stderr, "guest: join(%s) failed\n", host_addr);
        api->shutdown(); ow_dynlib_close(lib); return 7;
    }
    if (api->net.local_peer_id() < 2u) {
        api->shutdown(); ow_dynlib_close(lib); return 8;
    }

    /* Send reliable + unreliable test packets to host (peer 1). */
    if (api->net.send(1u, "HELLO_REL_VESPERA", 17u, 1u) != 0) {
        api->shutdown(); ow_dynlib_close(lib); return 9;
    }
    if (api->net.send(1u, "HELLO_UNREL_VESPERA", 19u, 0u) != 0) {
        api->shutdown(); ow_dynlib_close(lib); return 10;
    }

    /* Download mission from host HTTP signaling server into sandboxed dl_dir. */
    if (mis_url && mis_url[0] != '\0') {
        if (api->net.download_mission(mis_url, "e2e_dl.mis") != 0) {
            fprintf(stderr, "guest: download_mission(%s) failed\n", mis_url);
            api->shutdown(); ow_dynlib_close(lib); return 11;
        }
        snprintf(dl_path, sizeof(dl_path), "%s/e2e_dl.mis", dl_dir);
        if (!file_exists_nonempty(dl_path)) {
            fprintf(stderr, "guest: downloaded mission missing at %s\n", dl_path);
            api->shutdown(); ow_dynlib_close(lib); return 12;
        }
    }

    /* Wait for host ACK over DTLS+SCTP DataChannel. */
    for (step = 0; step < 300 && !got_ack; step++) {
        uint32_t n = api->net.poll(evs, 16u), j;
        for (j = 0; j < n; j++) {
            if (evs[j].type == 3u && evs[j].data_len == 11u &&
                memcmp(evs[j].data, "HOST_ACK_P3", 11u) == 0) {
                got_ack = 1;
            }
        }
        if (!got_ack) ow_e2e_sleep_ms(10u);
    }

    api->net.leave();
    api->shutdown();
    ow_dynlib_close(lib);
    return got_ack ? 0 : 13;
}

#if OW_E2E_HAVE_NET && OW_E2E_HAVE_WEBRTC
#if defined(_WIN32)
typedef PROCESS_INFORMATION ow_child_proc;
static int spawn_guest_child(const char *addr, const char *dl_dir, const char *mis_url,
                             ow_child_proc *out_child)
{
    STARTUPINFOA si;
    char cmd[2048];
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    memset(out_child, 0, sizeof(*out_child));
    snprintf(cmd, sizeof(cmd), "\"%s\" --webrtc-guest \"%s\" \"%s\" \"%s\"",
             g_argv0, addr, dl_dir, mis_url);
    return CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, out_child) ? 0 : -1;
}
static int wait_guest_child(ow_child_proc *child)
{
    DWORD code = 99u;
    WaitForSingleObject(child->hProcess, 15000u);
    GetExitCodeProcess(child->hProcess, &code);
    CloseHandle(child->hProcess);
    CloseHandle(child->hThread);
    return (int)code;
}
#else
typedef pid_t ow_child_proc;
static int spawn_guest_child(const char *addr, const char *dl_dir, const char *mis_url,
                             ow_child_proc *out_child)
{
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        char *args[6];
        args[0] = (char *)(uintptr_t)g_argv0;
        args[1] = (char *)(uintptr_t)"--webrtc-guest";
        args[2] = (char *)(uintptr_t)addr;
        args[3] = (char *)(uintptr_t)dl_dir;
        args[4] = (char *)(uintptr_t)mis_url;
        args[5] = NULL;
        execv(g_argv0, args);
        _exit(99);
    }
    *out_child = pid;
    return 0;
}
static int wait_guest_child(ow_child_proc *child)
{
    int status = 0;
    if (waitpid(*child, &status, 0) < 0) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
#endif
#endif /* OW_E2E_HAVE_NET && OW_E2E_HAVE_WEBRTC */

/* ---------------------------------------------------------------------------
 * Full End-to-End Test Suite (strictly via dlopen / LoadLibraryA + ABI)
 * --------------------------------------------------------------------------- */

static void test_phase3_dynamic_e2e(void)
{
    const char *lib_path = get_phase3_lib_path();
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    const char *tmp_root = getenv("OW_TEST_TEMP_DIR");
    char work_dir[384], ov_dir[448], sfx_dump[448], tex_dump[448], dl_dir[448], syn_base[448];
    char ini_path[480], resolved[512], out_w[512];
    ow_dynlib_t lib;
    ow_phase3_get_api_fn get_api = NULL;
    const ow_phase3_api *api;
    ow_phase3_config cfg;
    ow_visual_switches sw;
    int32_t is_ov = 0;
    int has_gog = (game_dir != NULL && game_dir[0] != '\0');

    snprintf(work_dir, sizeof(work_dir), "%s/e2e_%lu",
             (tmp_root && tmp_root[0]) ? tmp_root : ".", ow_e2e_pid());
    snprintf(ov_dir,   sizeof(ov_dir),   "%s/overlay",  work_dir);
    snprintf(sfx_dump, sizeof(sfx_dump), "%s/sfx_dump", work_dir);
    snprintf(tex_dump, sizeof(tex_dump), "%s/tex_dump", work_dir);
    snprintf(dl_dir,   sizeof(dl_dir),   "%s/dl_misn",  work_dir);
    snprintf(syn_base, sizeof(syn_base), "%s/syn_base", work_dir);
    ensure_dir_tree(ov_dir);
    ensure_dir_tree(sfx_dump);
    ensure_dir_tree(tex_dump);
    ensure_dir_tree(dl_dir);
    ensure_dir_tree(syn_base);

    /* 1. Dynamic load + ABI version & full vtable verification */
    lib = ow_dynlib_open(lib_path);
    OW_ASSERT(lib != NULL);
    {
        void *sym = ow_dynlib_sym(lib, "ow_phase3_get_api");
        OW_ASSERT(sym != NULL);
        memcpy(&get_api, &sym, sizeof(get_api));
    }
    OW_ASSERT(get_api(9999u) == NULL);
    api = get_api(OW_PHASE3_ABI_VERSION);
    OW_ASSERT(api != NULL);
    OW_ASSERT_EQ_U32(api->abi_version, OW_PHASE3_ABI_VERSION);
    OW_ASSERT_EQ_U32(api->struct_size, (uint32_t)sizeof(ow_phase3_api));
    OW_ASSERT(api->version_string != NULL && api->version_string[0] != '\0');
    OW_ASSERT(api->init != NULL && api->shutdown != NULL);
    OW_ASSERT(api->vfs.mount != NULL && api->vfs.resolve != NULL && api->vfs.resolve_write != NULL);
    OW_ASSERT(api->renderer.init != NULL && api->renderer.submit_d3d_packet != NULL && api->renderer.readback_rgba != NULL);
    OW_ASSERT(api->input.init != NULL && api->input.pump_events != NULL && api->input.reload_bindings != NULL);
    OW_ASSERT(api->audio.init != NULL && api->audio.start_packet != NULL && api->audio.cd_command != NULL);
    OW_ASSERT(api->net.init != NULL && api->net.host != NULL && api->net.download_mission != NULL);
    printf("Loaded %s -> %s (ABI v%u, %u bytes)\n",
           lib_path, api->version_string, api->abi_version, api->struct_size);

    /* Prepare synthetic base when OW_TEST_GAME_DIR is unset. */
    if (!has_gog) {
        char sub[512], fp_path[600];
        FILE *f;
        snprintf(sub, sizeof(sub), "%s/STRUCTS", syn_base);
        ensure_dir_tree(sub);
        snprintf(fp_path, sizeof(fp_path), "%s/HELLO.TXT", sub);
        f = fopen(fp_path, "wb");
        OW_ASSERT(f != NULL);
        fputs("OpenOutwars Phase 3 E2E", f);
        fclose(f);

        snprintf(sub, sizeof(sub), "%s/misn", syn_base);
        ensure_dir_tree(sub);
        snprintf(fp_path, sizeof(fp_path), "%s/SynTest.mis", sub);
        f = fopen(fp_path, "wb");
        OW_ASSERT(f != NULL);
        {
            uint8_t mbuf[1024];
            size_t mpos = 0u;
            int mi;
#define E_W8(v)  do { mbuf[mpos++] = (uint8_t)(v); } while (0)
#define E_W16(v) do { uint16_t _x = (uint16_t)(v); mbuf[mpos++] = (uint8_t)(_x & 0xFFu); mbuf[mpos++] = (uint8_t)(_x >> 8u); } while (0)
#define E_W32(v) do { uint32_t _x = (uint32_t)(v); mbuf[mpos++] = (uint8_t)(_x & 0xFFu); mbuf[mpos++] = (uint8_t)((_x >> 8u) & 0xFFu); mbuf[mpos++] = (uint8_t)((_x >> 16u) & 0xFFu); mbuf[mpos++] = (uint8_t)((_x >> 24u) & 0xFFu); } while (0)
#define E_WP(s)  do { size_t _n = strlen(s); E_W8(_n); memcpy(mbuf + mpos, (s), _n); mpos += _n; } while (0)
#define E_WZ(n)  do { memset(mbuf + mpos, 0, (n)); mpos += (n); } while (0)
            E_WP("Mission Builder v1.8");
            E_WP("E2E Synth");
            E_W32(0);
            E_WP("E2EOp");
            E_W32(4); E_W32(0); E_W8(0x1Fu); E_W32(1);
            E_W32((uint32_t)-1); E_W32((uint32_t)-1); E_W32((uint32_t)-1);
            E_W32(1);
            for (mi = 0; mi < 5; mi++) E_W32(0);
            E_WP("synth.dpc"); E_W16(1); E_W32(0); E_WZ(12);
            E_W32(0); E_W32(0); E_W32(0);
            E_W32(2000); E_W32(2000); E_W32(0);
            for (mi = 0; mi < 6; mi++) { E_W32((mi % 2 == 0) ? 32000u : (uint32_t)-32000); E_W32(0); }
            E_WZ(48);
            E_WP("");
            E_W32(2000); E_W32(2000); E_W32(0); E_W32(0); E_WP("");
            E_WZ(12);
            E_WP("E2E"); E_WP(""); E_WP(""); E_WP(""); E_WP("");
            E_W32(0); E_W32(0); E_W32(0); E_W32(0); E_W32(0); E_W32(0); E_W32(0); E_W32(0);
#undef E_W8
#undef E_W16
#undef E_W32
#undef E_WP
#undef E_WZ
            OW_ASSERT_EQ_SIZE(fwrite(mbuf, 1u, mpos, f), mpos);
        }
        fclose(f);
    }

    init_cfg_defaults(&cfg);
    cfg.renderer = OW_REN_GL3;
    cfg.input    = OW_INPUT_SDL3;
    cfg.audio    = OW_AUDIO_SDL3;
    cfg.net      = OW_NET_WEBRTC;
    cfg.vfs      = OW_VFS_CASEFOLD;
    copy_str(cfg.game_dir,        sizeof(cfg.game_dir),        has_gog ? game_dir : syn_base);
    copy_str(cfg.tex_dump_dir,    sizeof(cfg.tex_dump_dir),    tex_dump);
    copy_str(cfg.sfx_dump_dir,    sizeof(cfg.sfx_dump_dir),    sfx_dump);
    copy_str(cfg.custom_misn_dir, sizeof(cfg.custom_misn_dir), dl_dir);
    copy_str(cfg.net_signal,      sizeof(cfg.net_signal),      "lan-ephemeral");

    OW_ASSERT_EQ_INT(api->init(&cfg), 0);

    /* 2. VFS via ABI */
    OW_ASSERT_EQ_INT(api->vfs.mount(has_gog ? game_dir : syn_base, ov_dir), 0);
    if (has_gog) {
        OW_ASSERT_EQ_INT(api->vfs.resolve("STRUCTS\\MIK01.TPC", resolved, (uint32_t)sizeof(resolved), &is_ov), 1);
        OW_ASSERT_EQ_INT(is_ov, 0);
        OW_ASSERT_EQ_INT(api->vfs.resolve("structs/mik01.dpc",  resolved, (uint32_t)sizeof(resolved), &is_ov), 1);
        OW_ASSERT_EQ_INT(api->vfs.resolve("MISN\\MIK01.MIS",    resolved, (uint32_t)sizeof(resolved), &is_ov), 1);
        OW_ASSERT_EQ_INT(api->vfs.resolve("GRY\\OC.GRY",        resolved, (uint32_t)sizeof(resolved), &is_ov), 1);
        OW_ASSERT_EQ_INT(api->vfs.resolve("MUSIC\\TRACK02.OGG", resolved, (uint32_t)sizeof(resolved), &is_ov), 1);
    } else {
        OW_ASSERT_EQ_INT(api->vfs.resolve("structs\\hello.txt", resolved, (uint32_t)sizeof(resolved), &is_ov), 1);
        OW_ASSERT_EQ_INT(is_ov, 0);
    }
    OW_ASSERT_EQ_INT(api->vfs.resolve_write("custom/e2e_probe.txt", out_w, (uint32_t)sizeof(out_w)), 0);
    OW_ASSERT(strstr(out_w, "overlay") != NULL);
    OW_ASSERT(api->vfs.resolve_write("../escape.txt", out_w, (uint32_t)sizeof(out_w)) < 0);

    /* 3. Renderer via ABI: Synthetic 2D 0x28 + RGB565 HUD parity across GL3 & SDL3GPU */
#if OW_E2E_HAVE_RENDERER
    {
        uint8_t pkt28[24];
        uint16_t hud565[64 * 64];
        uint8_t *buf_gl3 = (uint8_t *)malloc(64u * 64u * 4u);
        int x, y;

        OW_ASSERT(buf_gl3 != NULL);
        memset(pkt28, 0, sizeof(pkt28));
        pkt28[4] = 0u; pkt28[5] = 220u; pkt28[6] = 220u; pkt28[7] = 0x28u;
        wr_le16s(pkt28 + 8,  20); wr_le16s(pkt28 + 10, 20);
        wr_le16s(pkt28 + 12, 60); wr_le16s(pkt28 + 14, 20);
        wr_le16s(pkt28 + 16, 20); wr_le16s(pkt28 + 18, 60);
        wr_le16s(pkt28 + 20, 60); wr_le16s(pkt28 + 22, 60);

        memset(hud565, 0, sizeof(hud565));
        for (y = 2; y < 14; y++) {
            for (x = 2; x < 14; x++) {
                hud565[y * 64 + x] = 0xFFE0u;
            }
        }

        fill_visual_sw(&sw, OW_VMODE_CLASSIC_D3D, 64, 64);

        /* GL3 */
        cfg.renderer = OW_REN_GL3;
        OW_ASSERT_EQ_INT(api->init(&cfg), 0);
        OW_ASSERT_EQ_INT(api->vfs.mount(has_gog ? game_dir : syn_base, ov_dir), 0);
        OW_ASSERT_EQ_INT(api->renderer.init(NULL, &sw), 0);
        api->renderer.upload_2d_rgb565(hud565, 64, 64, 64 * 2, 1);
        api->renderer.begin_frame();
        OW_ASSERT_EQ_INT(api->renderer.submit_d3d_packet(pkt28, (uint32_t)sizeof(pkt28)), 0);
        api->renderer.end_frame();
        OW_ASSERT_EQ_INT(api->renderer.readback_rgba(buf_gl3, 64, 64), 0);
        api->renderer.shutdown();

        /* Cyan quad at (40,40), yellow HUD at (8,8) */
        OW_ASSERT(buf_gl3[(40 * 64 + 40) * 4 + 1] > 200u && buf_gl3[(40 * 64 + 40) * 4 + 2] > 200u);
        OW_ASSERT(buf_gl3[(8  * 64 +  8) * 4 + 0] > 240u && buf_gl3[(8  * 64 +  8) * 4 + 1] > 240u);

#if OW_E2E_HAVE_SDL3GPU
        {
            uint8_t *buf_gpu = (uint8_t *)malloc(64u * 64u * 4u);
            e2e_parity pm;
            OW_ASSERT(buf_gpu != NULL);

            /* SDL3 GPU */
            cfg.renderer = OW_REN_SDL3GPU;
            OW_ASSERT_EQ_INT(api->init(&cfg), 0);
            OW_ASSERT_EQ_INT(api->vfs.mount(has_gog ? game_dir : syn_base, ov_dir), 0);
            OW_ASSERT_EQ_INT(api->renderer.init(NULL, &sw), 0);
            api->renderer.upload_2d_rgb565(hud565, 64, 64, 64 * 2, 1);
            api->renderer.begin_frame();
            OW_ASSERT_EQ_INT(api->renderer.submit_d3d_packet(pkt28, (uint32_t)sizeof(pkt28)), 0);
            api->renderer.end_frame();
            OW_ASSERT_EQ_INT(api->renderer.readback_rgba(buf_gpu, 64, 64), 0);
            api->renderer.shutdown();

            /* Cyan quad at (40,40), yellow HUD at (8,8), byte-level GL3 vs SDL3GPU parity */
            OW_ASSERT(buf_gpu[(40 * 64 + 40) * 4 + 1] > 200u && buf_gpu[(40 * 64 + 40) * 4 + 2] > 200u);
            OW_ASSERT(buf_gpu[(8  * 64 +  8) * 4 + 0] > 240u && buf_gpu[(8  * 64 +  8) * 4 + 1] > 240u);
            pm = calc_parity(buf_gl3, buf_gpu, 64u * 64u);
            printf("E2E 2D+HUD GL3 vs SDL3GPU parity: MAE=%.4f PSNR=%.2f dB\n", pm.mae, pm.psnr_db);
            OW_ASSERT(pm.mae < 0.5);
            OW_ASSERT(pm.psnr_db > 45.0);
            free(buf_gpu);
        }
#else
        cfg.renderer = OW_REN_SDL3GPU;
        OW_ASSERT_EQ_INT(api->init(&cfg), 0);
        OW_ASSERT_EQ_INT(api->vfs.mount(has_gog ? game_dir : syn_base, ov_dir), 0);
        OW_ASSERT(api->renderer.init(NULL, &sw) != 0);
        cfg.renderer = OW_REN_GL3;
        OW_ASSERT_EQ_INT(api->init(&cfg), 0);
        OW_ASSERT_EQ_INT(api->vfs.mount(has_gog ? game_dir : syn_base, ov_dir), 0);
        printf("SKIP E2E 2D+HUD SDL3GPU parity (OW_ENABLE_SDL3GPU=OFF)\n");
#endif

        free(buf_gl3);
    }

    /* 3b. Real Mik01 3D render via kind 0x80 D3DTLVERTEX packets on GL3 (and SDL3GPU if enabled) */
    if (has_gog) {
        char tpc_path[512], dpc_path[512];
        size_t tpc_sz = 0u, dpc_sz = 0u;
        uint8_t *tpc_buf, *dpc_buf;
        e2e_tpc tpc;
        e2e_mesh_list ml;
        const float eye[3]    = { 23090.0f, 22241.0f, 3179.0f + 220.0f };
        const float target[3] = { 20673.0f, 22241.0f, 2900.0f };
        float mvp640[16], mvp1280[16];
        ow_visual_switches sw_sw, sw_d3d, sw_enh;
        uint8_t *gl3_sw, *gl3_d3d, *gl3_enh;
        uint32_t i;

        OW_ASSERT_EQ_INT(api->vfs.resolve("STRUCTS\\MIK01.TPC", tpc_path, (uint32_t)sizeof(tpc_path), NULL), 1);
        OW_ASSERT_EQ_INT(api->vfs.resolve("STRUCTS\\MIK01.DPC", dpc_path, (uint32_t)sizeof(dpc_path), NULL), 1);
        tpc_buf = read_whole_file(tpc_path, &tpc_sz);
        dpc_buf = read_whole_file(dpc_path, &dpc_sz);
        OW_ASSERT(tpc_buf && dpc_buf);
        OW_ASSERT_EQ_INT(e2e_parse_tpc(tpc_buf, tpc_sz, &tpc), 0);
        OW_ASSERT_EQ_U32(tpc.count, 184u);
        e2e_extract_dpc(dpc_buf, dpc_sz, &tpc, &ml);
        OW_ASSERT(ml.count > 1000u);

        e2e_build_mvp(eye, target, 640, 480, 0, 16.0f, 64000.0f, mvp640);
        e2e_build_mvp(eye, target, 1280, 720, 1, 16.0f, 64000.0f, mvp1280);
        fill_visual_sw(&sw_sw,  OW_VMODE_CLASSIC_SW,  640, 480);
        fill_visual_sw(&sw_d3d, OW_VMODE_CLASSIC_D3D, 640, 480);
        fill_visual_sw(&sw_enh, OW_VMODE_ENHANCED,    1280, 720);

        gl3_sw  = (uint8_t *)malloc(640u * 480u * 4u);
        gl3_d3d = (uint8_t *)malloc(640u * 480u * 4u);
        gl3_enh = (uint8_t *)malloc(1280u * 720u * 4u);
        OW_ASSERT(gl3_sw && gl3_d3d && gl3_enh);

        /* Render all 3 visual modes through GL3 via ABI */
        cfg.renderer = OW_REN_GL3;
        OW_ASSERT_EQ_INT(api->init(&cfg), 0);
        OW_ASSERT_EQ_INT(api->vfs.mount(game_dir, ov_dir), 0);
        OW_ASSERT_EQ_INT(api->renderer.init(NULL, &sw_sw), 0);
        for (i = 0; i < tpc.count; i++) {
            OW_ASSERT_EQ_INT(api->renderer.upload_texture(i, &tpc.tex[i]), 0);
        }
        OW_ASSERT(e2e_submit_mik01_0x80(api, &ml, mvp640, 640, 480) > 100u);
        OW_ASSERT_EQ_INT(api->renderer.readback_rgba(gl3_sw, 640, 480), 0);

        OW_ASSERT_EQ_INT(api->renderer.set_visual_mode(&sw_d3d), 0);
        OW_ASSERT(e2e_submit_mik01_0x80(api, &ml, mvp640, 640, 480) > 100u);
        OW_ASSERT_EQ_INT(api->renderer.readback_rgba(gl3_d3d, 640, 480), 0);

        OW_ASSERT_EQ_INT(api->renderer.set_visual_mode(&sw_enh), 0);
        OW_ASSERT(e2e_submit_mik01_0x80(api, &ml, mvp1280, 1280, 720) > 100u);
        OW_ASSERT_EQ_INT(api->renderer.readback_rgba(gl3_enh, 1280, 720), 0);
        api->renderer.shutdown();

        OW_ASSERT(e2e_non_black(gl3_sw,  640u * 480u)  > 20000u);
        OW_ASSERT(e2e_non_black(gl3_d3d, 640u * 480u)  > 20000u);
        OW_ASSERT(e2e_non_black(gl3_enh, 1280u * 720u) > 60000u);

#if OW_E2E_HAVE_SDL3GPU
        {
            uint8_t *gpu_sw  = (uint8_t *)malloc(640u * 480u * 4u);
            uint8_t *gpu_d3d = (uint8_t *)malloc(640u * 480u * 4u);
            uint8_t *gpu_enh = (uint8_t *)malloc(1280u * 720u * 4u);
            e2e_parity pm_sw, pm_d3d, pm_enh;
            OW_ASSERT(gpu_sw && gpu_d3d && gpu_enh);

            /* Render all 3 visual modes through SDL3 GPU via ABI */
            cfg.renderer = OW_REN_SDL3GPU;
            OW_ASSERT_EQ_INT(api->init(&cfg), 0);
            OW_ASSERT_EQ_INT(api->vfs.mount(game_dir, ov_dir), 0);
            OW_ASSERT_EQ_INT(api->renderer.init(NULL, &sw_sw), 0);
            for (i = 0; i < tpc.count; i++) {
                OW_ASSERT_EQ_INT(api->renderer.upload_texture(i, &tpc.tex[i]), 0);
            }
            OW_ASSERT(e2e_submit_mik01_0x80(api, &ml, mvp640, 640, 480) > 100u);
            OW_ASSERT_EQ_INT(api->renderer.readback_rgba(gpu_sw, 640, 480), 0);

            OW_ASSERT_EQ_INT(api->renderer.set_visual_mode(&sw_d3d), 0);
            OW_ASSERT(e2e_submit_mik01_0x80(api, &ml, mvp640, 640, 480) > 100u);
            OW_ASSERT_EQ_INT(api->renderer.readback_rgba(gpu_d3d, 640, 480), 0);

            OW_ASSERT_EQ_INT(api->renderer.set_visual_mode(&sw_enh), 0);
            OW_ASSERT(e2e_submit_mik01_0x80(api, &ml, mvp1280, 1280, 720) > 100u);
            OW_ASSERT_EQ_INT(api->renderer.readback_rgba(gpu_enh, 1280, 720), 0);
            api->renderer.shutdown();

            OW_ASSERT(e2e_non_black(gpu_sw,  640u * 480u)  > 20000u);
            OW_ASSERT(e2e_non_black(gpu_d3d, 640u * 480u)  > 20000u);
            OW_ASSERT(e2e_non_black(gpu_enh, 1280u * 720u) > 60000u);

            pm_sw  = calc_parity(gl3_sw,  gpu_sw,  640u * 480u);
            pm_d3d = calc_parity(gl3_d3d, gpu_d3d, 640u * 480u);
            pm_enh = calc_parity(gl3_enh, gpu_enh, 1280u * 720u);
            printf("E2E Mik01 0x80 ABI Parity — SW: MAE=%.4f PSNR=%.2fdB | D3D: MAE=%.4f PSNR=%.2fdB | ENH: MAE=%.4f PSNR=%.2fdB\n",
                   pm_sw.mae, pm_sw.psnr_db, pm_d3d.mae, pm_d3d.psnr_db, pm_enh.mae, pm_enh.psnr_db);
            OW_ASSERT(pm_sw.mae  < 2.0 && pm_sw.psnr_db  > 35.0);
            OW_ASSERT(pm_d3d.mae < 2.0 && pm_d3d.psnr_db > 35.0);
            OW_ASSERT(pm_enh.mae < 3.0 && pm_enh.psnr_db > 32.0);
            free(gpu_sw); free(gpu_d3d); free(gpu_enh);
        }
#else
        printf("SKIP E2E Mik01 0x80 SDL3GPU parity (OW_ENABLE_SDL3GPU=OFF; GL3 3-mode verified)\n");
#endif

        free(gl3_sw); free(gl3_d3d); free(gl3_enh);
        free(ml.tris);
        free(tpc_buf);
        free(dpc_buf);
    }
#else
    (void)sw;
    printf("SKIP E2E renderer (OW_ENABLE_RENDERER=OFF)\n");
#endif

    /* 4. Input via ABI (including OW_INPUT_CONFIG / cfg.input_config auto-load on init) */
#if OW_E2E_HAVE_INPUT
    {
        uint8_t dik[256];
        ow_p3_dik_event evs[8];
        ow_p3_pointer_state ptr;
        ow_p3_gamepad_state pad;
        char bad_ini_path[512];
        char missing_ini_path[512];
        ow_phase3_config icfg;
        FILE *f;

        snprintf(ini_path, sizeof(ini_path), "%s/e2e_input.ini", work_dir);
        f = fopen(ini_path, "wb");
        OW_ASSERT(f != NULL);
        fputs("[bindings]\nfire_primary = KEY:SPACE, MOUSE_BTN:LEFT\njumpjet = KEY:LSHIFT, PAD_BTN:SOUTH\n", f);
        fclose(f);

        /* Valid cfg.input_config auto-loads cleanly during api->input.init() */
        icfg = cfg;
        snprintf(icfg.input_config, sizeof(icfg.input_config), "%s", ini_path);
        OW_ASSERT_EQ_INT(api->init(&icfg), 0);
        OW_ASSERT_EQ_INT(api->input.init(), 0);
        OW_ASSERT_EQ_INT(api->input.pump_events(), 1);
        api->input.read_dik_state(dik);
        (void)api->input.read_dik_events(evs, 8u);
        api->input.read_pointer(&ptr);
        api->input.read_gamepad(&pad);
        OW_ASSERT(pad.pov_angle >= -1 && pad.pov_angle < 36000);
        OW_ASSERT_EQ_INT(api->input.reload_bindings(ini_path), 0);
        api->input.shutdown();

        /* Malformed existing cfg.input_config fails api->input.init() (proving auto-load ran) */
        snprintf(bad_ini_path, sizeof(bad_ini_path), "%s/e2e_bad_input.ini", work_dir);
        f = fopen(bad_ini_path, "wb");
        OW_ASSERT(f != NULL);
        fputs("[bindings]\nfire_primary = BOGUS_INVALID_TOKEN\n", f);
        fclose(f);
        snprintf(icfg.input_config, sizeof(icfg.input_config), "%s", bad_ini_path);
        OW_ASSERT_EQ_INT(api->init(&icfg), 0);
        OW_ASSERT(api->input.init() != 0);

        /* Nonexistent first-run cfg.input_config falls back cleanly to defaults */
        snprintf(missing_ini_path, sizeof(missing_ini_path), "%s/e2e_missing_input.ini", work_dir);
        snprintf(icfg.input_config, sizeof(icfg.input_config), "%s", missing_ini_path);
        OW_ASSERT_EQ_INT(api->init(&icfg), 0);
        OW_ASSERT_EQ_INT(api->input.init(), 0);
        api->input.shutdown();

        /* Restore base cfg (remounting VFS as before) */
        OW_ASSERT_EQ_INT(api->init(&cfg), 0);
        OW_ASSERT_EQ_INT(api->vfs.mount(has_gog ? game_dir : syn_base, ov_dir), 0);
    }
#else
    (void)ini_path;
    printf("SKIP E2E input (OW_ENABLE_INPUT=OFF)\n");
#endif

    /* 5. Audio via ABI (3D QMixer math + .gry + MS-ADPCM + OGG CD music + HD dump) */
#if OW_E2E_HAVE_AUDIO
    {
        ow_p3_listener lis;
        memset(&lis, 0, sizeof(lis));
        lis.basis[0] = 4096; lis.basis[4] = 4096; lis.basis[8] = 4096;
        lis.master_vol = 200;

        OW_ASSERT_EQ_INT(api->audio.init(), 0);
        api->audio.refresh_listener(&lis);
        api->audio.flush_channels(-1);

        if (has_gog) {
            ow_p3_sound_packet pkt;
            char manifest_path[512];
            int32_t vslot;

            OW_ASSERT_EQ_INT(api->audio.load_gry_bank(0u, "gry\\oc.gry"), 0);

            memset(&pkt, 0, sizeof(pkt));
            pkt.bank_sfx_id = 1;
            pkt.key         = 101;
            pkt.logical_ch  = 0;
            pkt.vol_pct     = 80;
            pkt.min_dist    = 0;
            pkt.max_dist    = -1;
            pkt.scale_f32   = 1.0f;
            pkt.has_pos     = 1;
            pkt.pos[0]      = 1200;
            OW_ASSERT(api->audio.start_packet(&pkt) >= 0);
            api->audio.update_packet(&pkt);
            api->audio.stop_packet(&pkt);
            api->audio.flush_channels(-1);

            vslot = api->audio.voice_load("voices\\jet\\JetMik.WAV", 1);
            OW_ASSERT(vslot >= 0);
            OW_ASSERT_EQ_INT(api->audio.voice_play(1), 0);
            api->audio.voice_stop();
            api->audio.voice_free(vslot);

            /* OGG CD music commands (0=OPEN, 1=PLAY_TRACK, 4=PAUSE, 3=RESUME, 5=STOP, 8=CLOSE, 9=STATUS) */
            OW_ASSERT_EQ_INT(api->audio.cd_command(0u, 0), 0);
            OW_ASSERT_EQ_INT(api->audio.cd_command(1u, 2), 0);
            OW_ASSERT_EQ_INT(api->audio.cd_command(9u, 0), 2); /* PLAYING */
            OW_ASSERT_EQ_INT(api->audio.cd_command(4u, 0), 0);
            OW_ASSERT_EQ_INT(api->audio.cd_command(9u, 0), 3); /* PAUSED */
            OW_ASSERT_EQ_INT(api->audio.cd_command(3u, 0), 0);
            OW_ASSERT_EQ_INT(api->audio.cd_command(9u, 0), 2); /* PLAYING */
            OW_ASSERT_EQ_INT(api->audio.cd_command(5u, 0), 0);
            OW_ASSERT_EQ_INT(api->audio.cd_command(8u, 0), 0);

            api->audio.unload_gry_bank(0u);
            snprintf(manifest_path, sizeof(manifest_path), "%s/manifest.csv", sfx_dump);
            OW_ASSERT(file_exists_nonempty(manifest_path));
        }
        api->audio.shutdown();
    }
#else
    printf("SKIP E2E audio (OW_ENABLE_AUDIO=OFF)\n");
#endif

    /* 6. Networking via ABI: none, loopback, AND cross-process WebRTC + HTTP .MIS */
#if OW_E2E_HAVE_NET
    {
        ow_p3_net_session_desc desc, found[4];
        uint32_t found_cnt = 0u;

        /* 6a. none */
        OW_ASSERT_EQ_INT(api->net.init(OW_NET_NONE), 0);
        OW_ASSERT_EQ_U32(api->net.local_peer_id(), 0u);
        api->net.shutdown();

        /* 6b. loopback */
        OW_ASSERT_EQ_INT(api->net.init(OW_NET_LOOPBACK), 0);
        memset(&desc, 0, sizeof(desc));
        copy_str(desc.name, sizeof(desc.name), "Vespera Loopback E2E");
        copy_str(desc.mission, sizeof(desc.mission), "Mik01.mis");
        desc.max_players = 4u;
        OW_ASSERT_EQ_INT(api->net.host(&desc), 0);
        OW_ASSERT_EQ_U32(api->net.local_peer_id(), 1u);
        OW_ASSERT_EQ_INT(api->net.discover(found, 4u, &found_cnt), 0);
        OW_ASSERT(found_cnt >= 1u);
        api->net.leave();
        api->net.shutdown();

        /* 6c. Real cross-process libdatachannel WebRTC + HTTP .MIS download */
#if OW_E2E_HAVE_WEBRTC
        {
            uint32_t port = 28500u + (uint32_t)(ow_e2e_pid() % 1000u);
            char host_addr[64], mis_url[256];
            ow_child_proc child;
            int got_join = 0, got_rel = 0, got_unrel = 0, step, child_rc;
            ow_p3_net_event evs[16];

            OW_ASSERT_EQ_INT(api->net.init(OW_NET_WEBRTC), 0);
            memset(&desc, 0, sizeof(desc));
            copy_str(desc.name, sizeof(desc.name), "Vespera WebRTC E2E");
            copy_str(desc.mission, sizeof(desc.mission), has_gog ? "Mik01.mis" : "SynTest.mis");
            desc.max_players = 4u;
            desc.port        = port;
            OW_ASSERT_EQ_INT(api->net.host(&desc), 0);
            OW_ASSERT_EQ_U32(api->net.local_peer_id(), 1u);

            snprintf(host_addr, sizeof(host_addr), "127.0.0.1:%u", port);
            snprintf(mis_url, sizeof(mis_url), "http://127.0.0.1:%u/mission/%s",
                     port, has_gog ? "Mik01.mis" : "SynTest.mis");

            OW_ASSERT_EQ_INT(spawn_guest_child(host_addr, dl_dir, mis_url, &child), 0);

            for (step = 0; step < 500 && !(got_join && got_rel && got_unrel); step++) {
                uint32_t n = api->net.poll(evs, 16u), j;
                for (j = 0; j < n; j++) {
                    if (evs[j].type == 1u && evs[j].peer_id >= 2u) {
                        got_join = 1;
                    } else if (evs[j].type == 3u) {
                        if (evs[j].reliable && evs[j].data_len == 17u &&
                            memcmp(evs[j].data, "HELLO_REL_VESPERA", 17u) == 0) {
                            got_rel = 1;
                        } else if (!evs[j].reliable && evs[j].data_len == 19u &&
                                   memcmp(evs[j].data, "HELLO_UNREL_VESPERA", 19u) == 0) {
                            got_unrel = 1;
                        }
                    }
                }
                if (!(got_join && got_rel && got_unrel)) ow_e2e_sleep_ms(10u);
            }
            OW_ASSERT_EQ_INT(got_join, 1);
            OW_ASSERT_EQ_INT(got_rel, 1);
            OW_ASSERT_EQ_INT(got_unrel, 1);

            OW_ASSERT_EQ_INT(api->net.send(0xFFFFFFFFu, "HOST_ACK_P3", 11u, 1u), 0);
            child_rc = wait_guest_child(&child);
            OW_ASSERT_EQ_INT(child_rc, 0);

            api->net.leave();
            api->net.shutdown();
            printf("E2E WebRTC cross-process DTLS+SCTP + HTTP .MIS PASS (port=%u)\n", port);
        }
#else
        OW_ASSERT(api->net.init(OW_NET_WEBRTC) != 0);
        printf("SKIP E2E WebRTC cross-process DTLS+SCTP (OW_ENABLE_WEBRTC=OFF)\n");
#endif
    }
#else
    OW_ASSERT(api->net.init(OW_NET_NONE) != 0);
    printf("SKIP E2E networking (OW_ENABLE_NET=OFF)\n");
#endif

    api->shutdown();
    ow_dynlib_close(lib);
#if OW_E2E_HAVE_NET && OW_E2E_HAVE_WEBRTC
    /* libdatachannel's last thread can still be running in it */
    OW_ASSERT_EQ_INT(ow_dynlib_loaded(get_phase3_lib_path()), 1);
#endif
}

int main(int argc, char **argv)
{
#if OW_E2E_HAVE_NET && OW_E2E_HAVE_WEBRTC
    g_argv0 = (argc > 0) ? argv[0] : "test_phase3_e2e";
#endif
    if (argc >= 5 && strcmp(argv[1], "--webrtc-guest") == 0) {
        return run_webrtc_guest_mode(argv[2], argv[3], argv[4]);
    }
    OW_RUN_TEST(test_phase3_dynamic_e2e);
    OW_TEST_FINISH("test_phase3_e2e");
}

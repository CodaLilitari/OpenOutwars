/* Parity checks for render.c (depth_quantize 0x4D5DD0,
 * colour_lerp 0x4D9084) against hand-computed cases from
 * the disassembly. Exit code is the number of failures. */
#include "owhook.h"
#include <stdio.h>
#include <string.h>

static int failures;

static void expect_i(const char *name, int32_t got, int32_t want)
{
    if (got != want) {
        printf("FAIL %-30s got %d want %d\n", name, (int)got,
               (int)want);
        failures++;
    } else {
        printf("ok   %-30s\n", name);
    }
}

static void expect_str(const char *name, const char *got,
                       const char *want)
{
    if (strcmp(got, want) != 0) {
        printf("FAIL %-30s got '%s' want '%s'\n", name, got,
               want);
        failures++;
    } else {
        printf("ok   %-30s\n", name);
    }
}

static void expect_u(const char *name, uint32_t got, uint32_t want)
{
    if (got != want) {
        printf("FAIL %-30s got 0x%06X want 0x%06X\n", name,
               (unsigned)got, (unsigned)want);
        failures++;
    } else {
        printf("ok   %-30s\n", name);
    }
}

static int32_t d_mode;
static int32_t d_bias;
static uint8_t d_flags;
static int32_t tex_d3d;
static int tex_frees;
static int tex_upload_calls;
static int32_t tex_up_eax, tex_up_edx, tex_up_ebx, tex_up_ecx;

static void tex_wr32(uint8_t *p, size_t at, uint32_t v)
{
    memcpy(p + at, &v, 4);
}
static uint8_t tex_table[0x6010];
static ow_tex_globals TG;

static int32_t tex_regs(uint32_t va, ow_cb_args *a)
{
    (void)a;
    if (va == 0x4E729Cu)
        return tex_d3d;
    if (va == 0x4FEE5Cu)
        tex_frees++;
    if (va == 0x507C34u) {
        tex_upload_calls++;
        tex_up_eax = a->eax;
        tex_up_edx = a->edx;
        tex_up_ebx = a->ebx;
        tex_up_ecx = a->ecx;
        return 4242;
    }
    return 0;
}
static const ow_render_ops tex_ops = { tex_regs };

static int ren_calls;
static int32_t ren_vas[8];
static int32_t ren_mode;
static int ren_frees;
static int32_t ren_free_ptrs[8];
static int32_t ren_conv_eax, ren_conv_edx, ren_conv_ebx, ren_conv_ecx;
static int32_t ren_conv_s0, ren_conv_s1, ren_conv_s2, ren_conv_s3;

static int32_t ren_regs(uint32_t va, ow_cb_args *a)
{
    (void)a;
    if (ren_calls < 8)
        ren_vas[ren_calls] = (int32_t)va;
    ren_calls++;
    if (va == 0x4F0A24u)
        return ren_mode;
    if (va == 0x4F4BAFu) {
        if (ren_frees < 8)
            ren_free_ptrs[ren_frees] = a->eax;
        ren_frees++;
        return 0;
    }
    if (va == 0x4FEDB8u) {
        ren_conv_eax = a->eax;
        ren_conv_edx = a->edx;
        ren_conv_ebx = a->ebx;
        ren_conv_ecx = a->ecx;
        ren_conv_s0 = a->stack[0];
        ren_conv_s1 = a->stack[1];
        ren_conv_s2 = a->stack[2];
        ren_conv_s3 = a->stack[3];
        return 777;
    }
    return 0;
}
static const ow_render_ops ren_ops = { ren_regs };

static uint32_t tex_rd32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}

static ow_depth_globals DG;

static int32_t dq(int32_t mode, int32_t bias, uint8_t flags,
                  int32_t depth)
{
    d_mode = mode;
    d_bias = bias;
    d_flags = flags;
    DG.mode = &d_mode;
    DG.bias = &d_bias;
    DG.flags = &d_flags;
    return ow_depth_quantize(depth, &DG);
}

/* batch 109: COM wrapper fakes + cases */
static int32_t rs_states[6], rs_values[6], rs_rets[6];
static void *rs_devs[6];
static int rs_n;
static int32_t fake_set_rs(void *dev, int32_t state, int32_t value)
{
    int32_t r = rs_rets[rs_n < 5 ? rs_n : 5];
    if (rs_n < 6) {
        rs_devs[rs_n] = dev;
        rs_states[rs_n] = state;
        rs_values[rs_n] = value;
    }
    rs_n++;
    return r;
}
static void *rel_seen[8];
static int rel_n;
static int32_t fake_release(void *com)
{
    if (rel_n < 8)
        rel_seen[rel_n] = com;
    rel_n++;
    return 1;
}
static void *delvp_dev, *delvp_vp;
static int32_t fake_del_vp(void *dev, void *vp)
{
    delvp_dev = dev;
    delvp_vp = vp;
    return 3;
}
static int32_t caps_ret;
static uint8_t caps_fill[8];
static int32_t fake_get_caps(void *dd, void *c1, void *c2)
{
    (void)dd;
    (void)c2;
    if (caps_ret == 0)
        memcpy((uint8_t *)c1 + 4, caps_fill, 8);
    return caps_ret;
}
static int32_t regs_eax, regs_va_ok;
static int regs_n;
static int32_t fake_regs109(uint32_t va, ow_cb_args *a)
{
    regs_n++;
    regs_va_ok = va == 0x4D470C;
    regs_eax = a->eax;
    return 0;
}
static int32_t cs_desc[0x6C / 4];
static int32_t cs_caps_seen[8], cs_back_seen[8];
static int32_t cs_ret;
static int cs_null;
static int cs_n;
static int32_t fake_create_surface(void *dd, const void *desc,
                                   void *out_slot)
{
    const int32_t *d = (const int32_t *)desc;
    (void)dd;
    memcpy(cs_desc, desc, sizeof cs_desc);
    if (cs_n < 8) {
        cs_caps_seen[cs_n] = d[0x68 / 4];
        cs_back_seen[cs_n] = d[0x14 / 4];
    }
    *(int32_t *)out_slot = cs_null ? 0 : 0x5111;
    cs_n++;
    return cs_ret;
}
static int32_t clip_ret;
static int32_t clip_outer_seen;
static int32_t fake_create_clipper(void *dd, void *out_slot,
                                   int32_t outer)
{
    (void)dd;
    clip_outer_seen = outer;
    if (clip_ret == 0)
        *(int32_t *)out_slot = 0xC111;
    return clip_ret;
}
static void *hwnd_seen;
static int32_t fake_set_hwnd(void *clip, void *hwnd)
{
    (void)clip;
    hwnd_seen = hwnd;
    return clip_ret;
}
static void *setclip_surf, *setclip_clip;
static int setclip_n;
static int32_t fake_set_clipper(void *surf, void *clip)
{
    setclip_surf = surf;
    setclip_clip = clip;
    setclip_n++;
    return 7;
}
static int32_t getclip_ret;
static int32_t fake_get_clipper(void *surf, void *out_slot)
{
    (void)surf;
    *(int32_t *)out_slot = 0xC222;
    return getclip_ret;
}
static int32_t msg_which[4], msg_arg[4];
static int msg_n;
static int32_t fake_msg_res(int32_t which, int32_t arg)
{
    if (msg_n < 4) {
        msg_which[msg_n] = which;
        msg_arg[msg_n] = arg;
    }
    msg_n++;
    return 0;
}
static const void *cdev_guid;
static void *cdev_surf;
static int32_t cdev_first, cdev_retry;
static int cdev_n, cdev_null;
static int32_t fake_create_device(void *d3d, const void *guid,
                                  void *surf, void *out_slot)
{
    int32_t hr = cdev_n++ == 0 ? cdev_first : cdev_retry;
    (void)d3d;
    cdev_guid = guid;
    cdev_surf = surf;
    *(int32_t *)out_slot = hr != 0 || cdev_null ? 0 : 0xD111;
    return hr;
}
static int32_t fake_create_viewport(void *d3d, void *out_slot)
{
    (void)d3d;
    *(int32_t *)out_slot = 0xD222;
    return 0;
}
static void *addvp_vp;
static int32_t fake_add_viewport(void *dev, void *vp)
{
    (void)dev;
    addvp_vp = vp;
    return 0;
}
static uint8_t vpdata_seen[0x2C];
static int32_t setvp_ret;
static int32_t fake_set_viewport2(void *vp, const void *data)
{
    (void)vp;
    memcpy(vpdata_seen, data, sizeof vpdata_seen);
    return setvp_ret;
}
static int32_t fake_set_current_viewport(void *dev, void *vp)
{
    (void)dev;
    (void)vp;
    return setvp_ret;
}
static int32_t fake_set_coop(void *dd, void *hwnd, int32_t flags);
static int32_t fake_restore(void *dd);
static int32_t fake_get_wl(void *hwnd, int32_t index);
static int32_t fake_set_wl(void *hwnd, int32_t index, int32_t value);
static int32_t fake_show_cursor(int32_t show);
static int32_t fake_set_dmode(void *dd, int32_t w, int32_t h,
                              int32_t bpp);
static int32_t fake_get_attached(void *surf, const void *caps,
                                 void *out_slot);
static int32_t fake_get_desc(void *surf, void *desc);
static int32_t fake_msg_res3(int32_t which, int32_t a, int32_t b,
                             int32_t c);
static int32_t fake_create_material(void *d3d, void *out_slot);
static int32_t fake_get_handle(void *mat, void *dev,
                               void *out_slot);
static int32_t fake_material_set(void *mat, const void *data);
static int32_t fake_set_bg(void *vp, int32_t handle);
static int32_t fake_set_session_desc(void *dp, const void *desc);
static int32_t fake_dp_open(void *dp, const void *desc,
                            int32_t flags);
static int32_t fake_dp_close(void *dp);
static int32_t fake_get_sdesc(void *dp, void *buf, int32_t *size);
static int32_t fake_qi(void *com, const void *iid, void *out_slot);
static int32_t fake_get_dev_caps(void *dev, void *pair);
/* batch 127 fakes */
static int dd_rect_n, dd_screen_n, dd_dc_n, dd_metrics_n;
static int dd_enum_cb_n, dd_create_n, dd_modes_n;
static int32_t dd_create_ret_seq[2];
static int dd_create_pos;
static const void *dd_create_guid_seen[2];
static int32_t fake_get_client_rect(void *hwnd, void *rect)
{
    (void)hwnd; (void)rect;
    dd_rect_n++;
    return 1;
}
static int32_t fake_client_to_screen(void *hwnd, void *point)
{
    (void)hwnd; (void)point;
    dd_screen_n++;
    return 1;
}
static void *fake_get_dc(void *hwnd)
{
    (void)hwnd;
    dd_dc_n++;
    return (void *)(uintptr_t)0xDC00;
}
static int32_t fake_get_metrics(int32_t index)
{
    (void)index;
    dd_metrics_n++;
    return 640;
}
static int32_t fake_get_caps_gdi(void *hdc, int32_t index)
{
    (void)hdc;
    expect_i("ddi caps idx", index, 0xC);
    return 16;
}
static int32_t fake_release_dc(void *hwnd, void *hdc)
{
    (void)hwnd; (void)hdc;
    return 1;
}
static int32_t fake_dd_enumerate(void *callback, void *ctx)
{
    (void)callback; (void)ctx;
    dd_enum_cb_n++;
    return 0;
}
static int32_t fake_dd_create(const void *guid, void *out_slot,
                              void *outer)
{
    int i = dd_create_pos++;
    (void)outer;
    dd_create_n++;
    if (i < 2)
        dd_create_guid_seen[i] = guid;
    if (dd_create_ret_seq[i & 1] == 0)
        *(int32_t *)out_slot = 0xDD01;
    return dd_create_ret_seq[i & 1];
}
static int32_t fake_enum_modes(void *dd, int32_t flags, void *desc,
                               void *ctx, void *callback)
{
    (void)dd; (void)flags; (void)desc; (void)ctx;
    (void)callback;
    dd_modes_n++;
    return 0;
}
static int pr_blt_n;
static void *pr_blt_dst[4];
static int32_t pr_blt_dstrect[4][4], pr_blt_srcrect[4][4];
static int32_t pr_blt_flags[4];
static int32_t pr_cursor[2];
static int pr_find_n;
static int32_t pr_find_ret;
static uint8_t pr_desc_byte;
static int32_t fake_surface_blt(void *dst, const void *dr,
                                void *src, const void *sr,
                                int32_t flags, const void *fx)
{
    int i = pr_blt_n++;
    (void)src; (void)fx;
    if (i < 4) {
        pr_blt_dst[i] = dst;
        pr_blt_flags[i] = flags;
        memcpy(pr_blt_dstrect[i], dr, 16);
        memcpy(pr_blt_srcrect[i], sr, 16);
    }
    return 0;
}
static int32_t fake_set_rect(void *rect, int32_t l, int32_t t,
                             int32_t r, int32_t b)
{
    int32_t *p = (int32_t *)rect;
    p[0] = l; p[1] = t; p[2] = r; p[3] = b;
    return 1;
}
static int32_t fake_offset_rect(void *rect, int32_t dx, int32_t dy)
{
    int32_t *p = (int32_t *)rect;
    p[0] += dx; p[2] += dx;
    p[1] += dy; p[3] += dy;
    return 1;
}
static int32_t fake_intersect_rect(void *dst, const void *a,
                                   const void *b)
{
    const int32_t *x = (const int32_t *)a;
    const int32_t *y = (const int32_t *)b;
    int32_t *d = (int32_t *)dst;
    d[0] = x[0] > y[0] ? x[0] : y[0];
    d[1] = x[1] > y[1] ? x[1] : y[1];
    d[2] = x[2] < y[2] ? x[2] : y[2];
    d[3] = x[3] < y[3] ? x[3] : y[3];
    if (d[2] <= d[0] || d[3] <= d[1]) {
        d[0] = d[1] = d[2] = d[3] = 0;
        return 0;
    }
    return 1;
}
static int32_t fake_get_cursor_pos(void *point)
{
    memcpy(point, pr_cursor, 8);
    return 1;
}
static int32_t fake_screen_to_client(void *hwnd, void *point)
{
    int32_t *p = (int32_t *)point;
    (void)hwnd;
    p[0] -= 100;
    p[1] -= 50;
    return 1;
}
static int32_t fake_find_device(void *d3d, void *search,
                                void *out_desc)
{
    (void)d3d; (void)search;
    pr_find_n++;
    ((uint8_t *)out_desc)[0x21] = pr_desc_byte;
    return pr_find_ret;
}
/* batch 131 fakes (defined with upload131_cases) */
static int32_t up_addref(void *com);
static int32_t up_get40(void *dev, void *out_slot);
static int32_t up_get90(void *surf, void *out_slot);
static int32_t up_crpal(void *dd, int32_t flags,
                        const void *entries, void *out_slot);
static int32_t up_setpal(void *surf, void *pal);
static int32_t up_setck(void *surf, int32_t flags,
                        const void *key);
static int32_t up_gethandle(void *tex, void *dev, void *out);
static int32_t up_load14(void *tex, void *src);
static int32_t up_regs10(uint32_t va, struct ow_cb_args10 *a);
static const ow_d3d_ops d3d_test_ops = {
    fake_set_rs, fake_release, fake_del_vp, fake_get_caps,
    fake_create_surface, fake_create_clipper, fake_set_hwnd,
    fake_set_clipper, fake_get_clipper, fake_create_device,
    fake_create_viewport, fake_add_viewport, fake_set_viewport2,
    fake_set_current_viewport, fake_set_coop, fake_restore,
    fake_get_wl, fake_set_wl, fake_show_cursor,
    fake_set_dmode, fake_get_attached, fake_get_desc,
    fake_create_material, fake_get_handle, fake_material_set,
    fake_set_bg, fake_set_session_desc,
    fake_dp_open, fake_dp_close, NULL, fake_get_sdesc,
    fake_qi, fake_get_dev_caps,
    fake_msg_res, fake_msg_res3, fake_regs109,
    fake_get_client_rect, fake_client_to_screen, fake_get_dc,
    fake_get_metrics, fake_get_caps_gdi, fake_release_dc,
    fake_dd_enumerate, fake_dd_create, fake_enum_modes,
    fake_surface_blt, fake_set_rect, fake_offset_rect,
    fake_intersect_rect, fake_get_cursor_pos,
    fake_screen_to_client, fake_find_device,
    up_addref, up_get40, up_get90, up_crpal, up_setpal,
    up_setck, up_gethandle, up_load14, up_regs10,
    NULL, NULL, NULL
};

static void wr32(uint8_t *p, int32_t off, uint32_t v)
{
    memcpy(p + off, &v, 4);
}
static uint32_t rd32(const uint8_t *p, int32_t off)
{
    uint32_t v;
    memcpy(&v, p + off, 4);
    return v;
}

static void d3d109_cases(void)
{
    static uint8_t obj[0x60];
    static uint8_t out[0x460];
    int32_t cached;
    memset(obj, 0, sizeof obj);
    wr32(obj, 0x28, (uint32_t)(uintptr_t)obj + 0x1000);
    cached = 0;
    rs_n = 0;
    rs_rets[0] = 11;
    rs_rets[1] = 22;
    expect_i("filter first ret",
             ow_d3d_set_texture_filter(obj, 1, &cached,
                                       &d3d_test_ops), 22);
    expect_i("filter states", rs_states[0] * 100 + rs_states[1],
             1718);
    expect_i("filter linear", rs_values[0] + rs_values[1], 4);
    expect_i("filter cached stored", cached, 1);
    expect_i("filter cached ret",
             ow_d3d_set_texture_filter(obj, 1, &cached,
                                       &d3d_test_ops), 0);
    expect_i("filter cached ncalls", rs_n, 2);
    rs_n = 0;
    (void)ow_d3d_set_texture_filter(obj, 0, &cached,
                                    &d3d_test_ops);
    expect_i("filter nearest", rs_values[0] + rs_values[1], 2);
    /* release device */
    memset(obj, 0, sizeof obj);
    wr32(obj, 0x44, (uint32_t)(uintptr_t)obj + 0x2000);
    wr32(obj, 0x48, (uint32_t)(uintptr_t)obj + 0x3000);
    wr32(obj, 0x2C, (uint32_t)(uintptr_t)obj + 0x4000);
    wr32(obj, 0x28, (uint32_t)(uintptr_t)obj + 0x1000);
    rel_n = 0;
    regs_n = 0;
    expect_i("release ret", ow_d3d_release_device(obj,
                                                  &d3d_test_ops),
             0);
    expect_i("release count", rel_n, 4);
    expect_i("release order 1",
             (int32_t)(uintptr_t)rel_seen[0],
             (int32_t)(uintptr_t)obj + 0x2000);
    expect_i("release vp third",
             (int32_t)(uintptr_t)rel_seen[2],
             (int32_t)(uintptr_t)obj + 0x4000);
    expect_i("release dev last",
             (int32_t)(uintptr_t)rel_seen[3],
             (int32_t)(uintptr_t)obj + 0x1000);
    expect_i("release delvp dev",
             (int32_t)(uintptr_t)delvp_dev,
             (int32_t)(uintptr_t)obj + 0x1000);
    expect_i("release zeroed",
             (int32_t)(rd32(obj, 0x28) + rd32(obj, 0x2C) +
                       rd32(obj, 0x44) + rd32(obj, 0x48)), 0);
    expect_i("release middle call", regs_n, 1);
    expect_i("release middle va", regs_va_ok, 1);
    expect_i("release residue", regs_eax, 1);
    memset(obj, 0, sizeof obj);
    rel_n = 0;
    expect_i("release empty ret",
             ow_d3d_release_device(obj, &d3d_test_ops), 0);
    expect_i("release empty count", rel_n, 0);
    /* get caps */
    memset(out, 0x5A, sizeof out);
    memset(caps_fill, 0, sizeof caps_fill);
    caps_fill[0] = 1; /* +0x170 bit0 */
    caps_fill[1] = 0; /* +0x171 bit1 clear */
    caps_fill[3] = 8; /* +0x173 bit3 */
    caps_fill[4] = 2; /* +0x174 bit1 */
    wr32(obj, 8, (uint32_t)(uintptr_t)obj + 0x9000);
    caps_ret = 0;
    expect_i("caps ret", ow_ddraw_get_caps(obj, out,
                                            &d3d_test_ops), 0);
    expect_i("caps size1", (int32_t)rd32(out, 0x16C), 0x16C);
    expect_i("caps size2", (int32_t)rd32(out, 0x2D8), 0x16C);
    expect_i("caps f444", (int32_t)rd32(out, 0x444), 1);
    expect_i("caps f448", (int32_t)rd32(out, 0x448), 1);
    expect_i("caps f44c", (int32_t)rd32(out, 0x44C), 0);
    expect_i("caps f450", (int32_t)rd32(out, 0x450), 1);
    caps_ret = -5;
    expect_i("caps err passthrough",
             ow_ddraw_get_caps(obj, out, &d3d_test_ops), -5);
}

/* batch 110: surface/clipper/device creation */
static void d3d110_cases(void)
{
    static uint8_t obj[0x80];
    int32_t slot = 0;
    int32_t counter = 10;
    float f;
    memset(obj, 0, sizeof obj);
    wr32(obj, 8, (uint32_t)(uintptr_t)obj + 0x9000);
    cs_ret = 0;
    cs_n = 0;
    expect_i("cs ret",
             ow_ddraw_create_surface(obj, &slot, 640, 480, 0x40,
                                     2, &counter, &d3d_test_ops), 0);
    expect_i("cs size", cs_desc[0], 0x6C);
    expect_i("cs flags", cs_desc[1], 7 | 0x20);
    expect_i("cs h", cs_desc[2], 480);
    expect_i("cs w", cs_desc[3], 640);
    expect_i("cs backbuf", cs_desc[0x14 / 4], 2);
    expect_i("cs caps", cs_desc[0x68 / 4], 0x40);
    expect_i("cs counter inc", counter, 11);
    expect_i("cs slot", slot, 0x5111);
    expect_i("cs plain flags",
             ow_ddraw_create_surface(obj, &slot, 0, 0, 1, 0,
                                     &counter, &d3d_test_ops), 0);
    expect_i("cs plain flags val", cs_desc[1], 1);
    wr32(obj, 8, (uint32_t)(uintptr_t)obj + 0x9000);
    rel_n = 0;
    expect_i("rel surf ret",
             ow_ddraw_release_surface_4ef050(obj, &slot, &counter,
                                             &d3d_test_ops), 1);
    expect_i("rel surf counter", counter, 11);
    expect_i("rel surf slot zero", slot, 0);
    expect_i("rel surf empty",
             ow_ddraw_release_surface_4ef050(obj, &slot, &counter,
                                             &d3d_test_ops), 0);
    wr32(obj, 8, 0);
    slot = 0x5111;
    expect_i("rel surf nodev",
             ow_ddraw_release_surface_4ef050(obj, &slot, &counter,
                                             &d3d_test_ops), 0);
    expect_i("rel surf nodev keeps", slot, 0x5111);
    /* clipper attach: create + sethwnd + attach */
    memset(obj, 0, sizeof obj);
    wr32(obj, 8, (uint32_t)(uintptr_t)obj + 0x9000);
    wr32(obj, 0x54, 0x4848);
    wr32(obj, 0x0C, (uint32_t)(uintptr_t)obj + 0x8000);
    clip_ret = 0;
    msg_n = 0;
    setclip_n = 0;
    expect_i("clip attach ret",
             ow_surface_attach_clipper(obj, 0xEE, 0x5151,
                                       &d3d_test_ops), 7);
    expect_i("clip created", (int32_t)rd32(obj, 0x20), 0xC111);
    expect_i("clip outer fwd", clip_outer_seen, 0xEE);
    expect_i("clip hwnd", (int32_t)(uintptr_t)hwnd_seen, 0x4848);
    expect_i("clip setclip surf",
             (int32_t)(uintptr_t)setclip_surf,
             (int32_t)(uintptr_t)obj + 0x8000);
    /* clipper create failure -> message 0xB */
    wr32(obj, 0x20, 0);
    clip_ret = (int32_t)0x800700AA;
    msg_n = 0;
    expect_i("clip fail ret",
             ow_surface_attach_clipper(obj, 0, 0x5151,
                                       &d3d_test_ops),
             (int32_t)0x800700AA);
    expect_i("clip fail msg", msg_which[0], 0xB);
    expect_i("clip fail arg masked", msg_arg[0], 0x0AA);
    /* pre-existing clipper + no surface -> ESI residue */
    clip_ret = 0;
    wr32(obj, 0x20, 0xC333);
    wr32(obj, 0x0C, 0);
    expect_i("clip residue",
             ow_surface_attach_clipper(obj, 0, 0x5151,
                                       &d3d_test_ops), 0x5151);
    /* detach */
    wr32(obj, 0x0C, (uint32_t)(uintptr_t)obj + 0x8000);
    getclip_ret = 0;
    setclip_n = 0;
    rel_n = 0;
    expect_i("detach ret",
             ow_surface_detach_clipper_4ef3d4(obj, 0x5151,
                                              &d3d_test_ops), 7);
    expect_i("detach null set",
             (int32_t)(uintptr_t)setclip_clip, 0);
    expect_i("detach released",
             (int32_t)(uintptr_t)rel_seen[0], 0xC333);
    expect_i("detach zeroed", (int32_t)rd32(obj, 0x20), 0);
    /* create device */
    memset(obj, 0, sizeof obj);
    wr32(obj, 0x24, (uint32_t)(uintptr_t)obj + 0xA000);
    wr32(obj, 0x14, (uint32_t)(uintptr_t)obj + 0xB000);
    wr32(obj, 0x58, 640);
    wr32(obj, 0x5C, 480);
    {
        ow_d3d_create_globals cg;
        cg.helper_arg = (const void *)(uintptr_t)0x1355958;
        regs_n = 0;
        setvp_ret = 0;
        expect_i("cdev ret",
                 ow_d3d_create_device(obj, &cg, &d3d_test_ops), 0);
        expect_i("cdev guid", (int32_t)(uintptr_t)cdev_guid,
                 (int32_t)(uintptr_t)(obj + 0x34));
        expect_i("cdev surf", (int32_t)(uintptr_t)cdev_surf,
                 (int32_t)(uintptr_t)obj + 0xB000);
        expect_i("cdev dev stored", (int32_t)rd32(obj, 0x28),
                 0xD111);
        expect_i("cdev vp stored", (int32_t)rd32(obj, 0x2C),
                 0xD222);
        expect_i("cdev addvp", (int32_t)(uintptr_t)addvp_vp,
                 0xD222);
        expect_i("cdev vp w", (int32_t)rd32(vpdata_seen, 0x0C),
                 640);
        memcpy(&f, vpdata_seen + 0x1C, 4);
        expect_i("cdev vp wf", f == 640.0f, 1);
        memcpy(&f, vpdata_seen + 0x28, 4);
        expect_i("cdev vp one", f == 1.0f, 1);
        expect_i("cdev regs calls", regs_n, 3);
        setvp_ret = -9;
        expect_i("cdev setvp err",
                 ow_d3d_create_device(obj, &cg, &d3d_test_ops), -9);
        setvp_ret = 0;
        regs_n = cdev_n = 0;
        wr32(obj, 0x2C, 0);
        cdev_first = (int32_t)0x887602EBu;
        expect_i("cdev preserves CreateDevice error",
                 ow_d3d_create_device(obj, &cg, &d3d_test_ops),
                 cdev_first);
        expect_i("cdev no caps after failure", regs_n, 0);
        expect_i("cdev no viewport after failure", rd32(obj, 0x2C), 0);
        cdev_first = 0;
        cdev_null = 1;
        expect_i("cdev missing device",
                 ow_d3d_create_device(obj, &cg, &d3d_test_ops),
                 (int32_t)0x80004005u);
        expect_i("cdev no caps on null", regs_n, 0);
        cdev_null = 0;
    }
}

/* batch 111: display_set_mode */
static uint32_t sm_vas[32];
static int sm_n;
static int32_t sm_ret_fullscreen, sm_ret_dialog, sm_ret_2b8;
static int32_t sm_regs(uint32_t va, ow_cb_args *a)
{
    (void)a;
    if (sm_n < 32)
        sm_vas[sm_n] = va;
    sm_n++;
    if (va == 0x4EF420)
        return sm_ret_fullscreen;
    if (va == 0x4D94F8)
        return sm_ret_dialog;
    if (va == 0x4EF2B8)
        return sm_ret_2b8;
    return 0;
}
static int sm_has_va(uint32_t va)
{
    int i;
    for (i = 0; i < sm_n && i < 32; i++)
        if (sm_vas[i] == va)
            return 1;
    return 0;
}
static int32_t coop_ret;
static int coop_n;
static int32_t fake_set_coop(void *dd, void *hwnd, int32_t flags)
{
    (void)dd;
    (void)hwnd;
    (void)flags;
    coop_n++;
    return coop_ret;
}
static int restore_n;
static int32_t fake_restore(void *dd)
{
    (void)dd;
    restore_n++;
    return 0;
}
static int32_t fake_get_wl(void *hwnd, int32_t index)
{
    (void)hwnd;
    (void)index;
    return -1;
}
static int32_t setwl_value;
static int32_t fake_set_wl(void *hwnd, int32_t index, int32_t value)
{
    (void)hwnd;
    (void)index;
    setwl_value = value;
    return 0x1111;
}
static int32_t cursor_seen;
static int cursor_n;
static int32_t fake_show_cursor(int32_t show)
{
    cursor_seen = show;
    cursor_n++;
    return 0;
}

static void setmode111_cases(void)
{
    static uint8_t obj[0x100];
    static const int32_t modes[9] = {
        800, 600, 16, 640, 480, 16, 320, 240, 8
    };
    ow_set_mode_globals g;
    int32_t surfaces = 2;
    const int32_t need_video = (int32_t)0x887602EBu;
    static int32_t dd_vtable = 0x1234;
    ow_d3d_create_globals cg;
    ow_d3d_ops ops = d3d_test_ops;
    int32_t mcount = 3;
    int32_t d3d_flag = 0;
    int32_t coop_cache = 0;
    int32_t armed = 0;
    ops.call_regs = sm_regs;
    ops.set_cooperative_level = fake_set_coop;
    ops.restore_display_mode = fake_restore;
    ops.get_window_long = fake_get_wl;
    ops.set_window_long = fake_set_wl;
    ops.show_cursor = fake_show_cursor;
    cg.helper_arg = (const void *)(uintptr_t)0x1355958;
    g.mode_count = &mcount;
    g.mode_table = modes;
    g.d3d_flag = &d3d_flag;
    g.coop_cache = &coop_cache;
    g.disc_armed = &armed;
    g.disc_jmp = NULL;
    g.create_g = &cg;
    g.surf_counter = &surfaces;
    /* windowed happy path */
    memset(obj, 0, sizeof obj);
    wr32(obj, 8, (uint32_t)(uintptr_t)&dd_vtable);
    wr32(obj, 0x54, 0x4848);
    wr32(obj, 0x78, 5);
    wr32(obj, 0x7C, 7);
    sm_n = 0;
    sm_ret_2b8 = 7;
    coop_ret = 0;
    coop_n = 0;
    restore_n = 0;
    msg_n = 0;
    setclip_n = 0;
    expect_i("sm ret edi",
             ow_display_set_mode(obj, 640, 480, 16, &g, &ops), 7);
    expect_i("sm index", (int32_t)rd32(obj, 0), 1);
    expect_i("sm w stored", (int32_t)rd32(obj, 0x58), 640);
    expect_i("sm h stored", (int32_t)rd32(obj, 0x5C), 480);
    expect_i("sm bpp stored", (int32_t)rd32(obj, 0x64), 16);
    expect_i("sm x extent", (int32_t)rd32(obj, 0x80), 645);
    expect_i("sm y extent", (int32_t)rd32(obj, 0x84), 487);
    expect_i("sm style", setwl_value,
             (int32_t)(0x7F35FFFFu | 0x00CA0000u));
    expect_i("sm coop set", coop_n, 1);
    expect_i("sm coop cache", coop_cache, 8);
    expect_i("sm restore", restore_n, 1);
    expect_i("sm no msg", msg_n, 0);
    expect_i("sm clipper no aggregation", clip_outer_seen, 0);
    expect_i("sm tail 40350", sm_has_va(0x4F0350), 1);
    /* coop failure -> message + insert_disc (disarmed) */
    coop_cache = 0;
    coop_ret = 0x1234;
    msg_n = 0;
    (void)ow_display_set_mode(obj, 640, 480, 16, &g, &ops);
    expect_i("sm coop fail msg", msg_which[0], 9);
    expect_i("sm coop fail arg", msg_arg[0], 0x234);
    /* fullscreen path */
    wr32(obj, 0x70, 1);
    sm_ret_fullscreen = 0;
    sm_ret_dialog = 0;
    sm_n = 0;
    cursor_n = 0;
    expect_i("sm fs ret",
             ow_display_set_mode(obj, 640, 480, 16, &g, &ops), 0);
    expect_i("sm fs cursor flag", (int32_t)rd32(obj, 0x90), 1);
    expect_i("sm fs showcursor", cursor_seen, 1);
    expect_i("sm fs corrections", sm_has_va(0x4E1024), 1);
    sm_ret_fullscreen = 5;
    expect_i("sm fs fail ret",
             ow_display_set_mode(obj, 640, 480, 16, &g, &ops), 5);
    /* d3d path: release first, create at tail */
    wr32(obj, 0x70, 0);
    d3d_flag = 1;
    wr32(obj, 0x24, (uint32_t)(uintptr_t)obj + 0xA000);
    wr32(obj, 0x14, (uint32_t)(uintptr_t)obj + 0xB000);
    setvp_ret = 0;
    sm_ret_2b8 = 0;
    expect_i("sm d3d ret",
             ow_display_set_mode(obj, 640, 480, 16, &g, &ops), 0);
    expect_i("sm d3d dev created", (int32_t)rd32(obj, 0x28),
             0xD111);
    expect_i("sm d3d fitmem", sm_has_va(0x4D4024), 1);

    /* Windowed HAL can reject a system-memory target. The old surface
     * stays live until the replacement device owns the new one. */
    wr32(obj, 0x28, 0);
    wr32(obj, 0x2C, 0);
    wr32(obj, 0x14, 0xA111);
    cdev_n = cs_n = rel_n = sm_n = 0;
    cdev_first = need_video;
    cdev_retry = -17;
    expect_i("sm retry bind failed",
             ow_display_set_mode(obj, 640, 480, 16, &g, &ops), -17);
    expect_i("sm two attempts", cdev_n, 2);
    expect_i("sm retry preserves target", rd32(obj, 0x14), 0xA111);
    expect_i("sm retry discarded only candidate", rel_n, 1);
    expect_i("sm released candidate", (int32_t)(uintptr_t)rel_seen[0], 0x5111);
    expect_i("sm failed retry count", surfaces, 2);
    expect_i("sm no caps", sm_has_va(0x4F06EC), 0);
    expect_i("sm no fitmem", sm_has_va(0x4D4024), 0);
    expect_i("sm no tail", sm_has_va(0x4F0350), 0);

    cs_ret = -18;
    cdev_retry = 0;
    cdev_n = cs_n = rel_n = 0;
    expect_i("sm target allocation failed",
             ow_display_set_mode(obj, 640, 480, 16, &g, &ops), -18);
    expect_i("sm failed allocation no release", rel_n, 0);
    expect_i("sm failed allocation no bind", cdev_n, 1);
    expect_i("sm allocation preserves target", rd32(obj, 0x14), 0xA111);
    expect_i("sm failed allocation count", surfaces, 2);

    cs_ret = 0;
    cs_null = 1;
    cdev_n = 0;
    expect_i("sm empty surface",
             ow_display_set_mode(obj, 640, 480, 16, &g, &ops),
             (int32_t)0x80004005u);
    expect_i("sm empty surface count", surfaces, 2);
    expect_i("sm empty surface no bind", cdev_n, 1);
    cs_null = 0;
    cdev_null = 1;
    cdev_n = rel_n = 0;
    expect_i("sm empty retry device",
             ow_display_set_mode(obj, 640, 480, 16, &g, &ops),
             (int32_t)0x80004005u);
    expect_i("sm empty retry discard", rel_n, 1);
    expect_i("sm empty retry count", surfaces, 2);
    expect_i("sm empty retry target", rd32(obj, 0x14), 0xA111);
    cdev_null = 0;
    wr32(obj, 0x10, 0xA111);
    cdev_n = cs_n = rel_n = 0;
    expect_i("sm shared surface",
             ow_display_set_mode(obj, 640, 480, 16, &g, &ops), need_video);
    expect_i("sm shared no retry", cs_n, 0);
    expect_i("sm shared no release", rel_n, 0);
    wr32(obj, 0x10, 0);
    cdev_first = -19;
    cdev_n = cs_n = 0;
    expect_i("sm unrelated error",
             ow_display_set_mode(obj, 640, 480, 16, &g, &ops), -19);
    expect_i("sm unrelated error no retry", cs_n, 0);
    wr32(obj, 0x70, 1);
    sm_ret_fullscreen = 0;
    cdev_first = need_video;
    cdev_n = 0;
    expect_i("sm flip error",
             ow_display_set_mode(obj, 640, 480, 16, &g, &ops), need_video);
    expect_i("sm flip no retry", cs_n, 0);

    wr32(obj, 0x70, 0);
    cdev_n = cs_n = rel_n = sm_n = 0;
    expect_i("sm video target retry",
             ow_display_set_mode(obj, 640, 480, 16, &g, &ops), 0);
    expect_i("sm retry once", cdev_n, 2);
    expect_i("sm one video target", cs_n, 1);
    expect_i("sm video caps", cs_caps_seen[0], 0x6000);
    expect_i("sm video width", cs_desc[3], 640);
    expect_i("sm video height", cs_desc[2], 480);
    expect_i("sm video bound", (int32_t)(uintptr_t)cdev_surf, 0x5111);
    expect_i("sm video published", rd32(obj, 0x14), 0x5111);
    expect_i("sm old released once", rel_n, 1);
    expect_i("sm old target", (int32_t)(uintptr_t)rel_seen[0], 0xA111);
    expect_i("sm surface count", surfaces, 2);
    expect_i("sm caps ran", sm_has_va(0x4F06EC), 1);
    expect_i("sm fitmem ran", sm_has_va(0x4D4024), 1);
    cdev_first = 0;
}

/* batch 112: flip chain / fullscreen / windowed / pair */
static int32_t dmode_ret;
static int32_t dmode_w, dmode_h, dmode_bpp;
static int32_t fake_set_dmode(void *dd, int32_t w, int32_t h,
                              int32_t bpp)
{
    (void)dd;
    dmode_w = w;
    dmode_h = h;
    dmode_bpp = bpp;
    return dmode_ret;
}
static int32_t attached_ret;
static int32_t fake_get_attached(void *surf, const void *caps,
                                 void *out_slot)
{
    (void)surf;
    (void)caps;
    *(int32_t *)out_slot = 0xBB;
    return attached_ret;
}
static uint8_t desc_byte1;
static int32_t fake_get_desc(void *surf, void *desc)
{
    (void)surf;
    memset(desc, 0, 0x6C);
    ((uint8_t *)desc)[1] = desc_byte1;
    return 0;
}
static int32_t msg3_which, msg3_width, msg3_height, msg3_depth;
static int32_t fake_msg_res3(int32_t which, int32_t a, int32_t b,
                             int32_t c)
{
    msg3_which = which;
    msg3_width = a;
    msg3_height = b;
    msg3_depth = c;
    return 0;
}

static void flip112_cases(void)
{
    static uint8_t obj[0x100];
    ow_display_globals g;
    ow_d3d_ops ops = d3d_test_ops;
    int32_t d3d = 1, f4028 = 0, f5ba4 = 0, f4020 = 1;
    int32_t coop = 0, counter = 0, armed = 0;
    ops.call_regs = sm_regs;
    ops.set_cooperative_level = fake_set_coop;
    ops.restore_display_mode = fake_restore;
    ops.get_window_long = fake_get_wl;
    ops.set_window_long = fake_set_wl;
    ops.show_cursor = fake_show_cursor;
    g.d3d_flag = &d3d;
    g.coop_cache = &coop;
    g.surf_counter = &counter;
    g.flag_1354028 = &f4028;
    g.flag_1355ba4 = &f5ba4;
    g.flag_1354020 = &f4020;
    g.disc_armed = &armed;
    g.disc_jmp = NULL;
    /* flip chain happy path with complex back buffer */
    memset(obj, 0, sizeof obj);
    wr32(obj, 8, (uint32_t)(uintptr_t)obj + 0x9000);
    wr32(obj, 0x58, 640);
    wr32(obj, 0x5C, 480);
    cs_ret = 0;
    cs_n = 0;
    attached_ret = 0;
    desc_byte1 = 0x40;
    expect_i("flip ret",
             ow_display_create_flip_chain(obj, &g, &ops), 0);
    expect_i("flip caps", cs_caps_seen[0], 0x2000 | 0x4218);
    expect_i("flip backbuf", cs_back_seen[0], 2);
    expect_i("flip surf", (int32_t)rd32(obj, 0x0C), 0x5111);
    expect_i("flip marker 3", obj[0x74], 3);
    /* gated: E_FAIL unique path still attaches */
    f4028 = 1;
    cs_n = 0;
    expect_i("flip gated ret",
             ow_display_create_flip_chain(obj, &g, &ops), 0);
    expect_i("flip gated tries", cs_n, 2);
    f4028 = 0;
    /* surface pair (windowed) */
    memset(obj, 0, sizeof obj);
    wr32(obj, 8, (uint32_t)(uintptr_t)obj + 0x9000);
    wr32(obj, 0x58, 320);
    wr32(obj, 0x5C, 200);
    wr32(obj, 0x70, 1);
    expect_i("pair ret",
             ow_display_surface_pair_4ef2b8(obj, &g, &ops), 0);
    expect_i("pair second caps", cs_desc[0x68 / 4], 0x2800);
    expect_i("pair byte74", obj[0x74], 1);
    /* fullscreen */
    memset(obj, 0, sizeof obj);
    wr32(obj, 8, (uint32_t)(uintptr_t)obj + 0x9000);
    wr32(obj, 0x54, 0x4848);
    wr32(obj, 0x58, 640);
    wr32(obj, 0x5C, 480);
    wr32(obj, 0x64, 16);
    wr32(obj, 0x0C, (uint32_t)(uintptr_t)obj + 0x8000);
    coop_ret = 0;
    coop_n = 0;
    dmode_ret = 0;
    setclip_n = 0;
    expect_i("fs ret", ow_display_set_fullscreen(obj, &g, &ops),
             0);
    expect_i("fs flag70", (int32_t)rd32(obj, 0x70), 1);
    expect_i("fs style", setwl_value,
             (int32_t)(0x7F35FFFFu | 0x80000000u));
    expect_i("fs coop 13", coop, 0x13);
    expect_i("fs mode w", dmode_w, 640);
    expect_i("fs mode bpp", dmode_bpp, 16);
    expect_i("fs attached", setclip_n, 1);
    /* Native Mik01 on an isolated desktop: DDERR_UNSUPPORTEDMODE. */
    dmode_ret = (int32_t)0x8876024E;
    msg3_which = 0;
    (void)ow_display_set_fullscreen(obj, &g, &ops);
    expect_i("fs fail msg5", msg3_which, 5);
    expect_i("fs rejected width", msg3_width, 640);
    expect_i("fs rejected height", msg3_height, 480);
    expect_i("fs rejected depth", msg3_depth, 16);
    dmode_ret = 0;
    /* windowed twin */
    coop = 0;
    expect_i("win ret",
             ow_display_set_windowed_4ef210(obj, &g, &ops), 0);
    expect_i("win flag70", (int32_t)rd32(obj, 0x70), 0);
    expect_i("win coop 8", coop, 8);
    /* cursor gate */
    cursor_n = 0;
    wr32(obj, 0x90, 0);
    expect_i("cursor old",
             ow_display_set_cursor_4ef1f0(obj, 1, &ops), 0);
    expect_i("cursor shown", cursor_seen, 1);
    expect_i("cursor same no call",
             ow_display_set_cursor_4ef1f0(obj, 1, &ops), 1);
    expect_i("cursor call count", cursor_n, 1);
}

/* batch 113: d3d_viewport_setup */
static int32_t cmat_ret;
static int cmat_n;
static int32_t fake_create_material(void *d3d, void *out_slot)
{
    (void)d3d;
    cmat_n++;
    if (cmat_ret == 0)
        *(int32_t *)out_slot = 0xAA00 + cmat_n;
    return cmat_ret;
}
static int32_t handle_val;
static int32_t fake_get_handle(void *mat, void *dev,
                               void *out_slot)
{
    (void)mat;
    (void)dev;
    *(int32_t *)out_slot = handle_val;
    return 0;
}
static uint8_t mat_seen[0x50];
static uint8_t mat_first[0x50];
static int mat_n;
static int32_t fake_material_set(void *mat, const void *data)
{
    (void)mat;
    if (mat_n == 0)
        memcpy(mat_first, data, sizeof mat_first);
    memcpy(mat_seen, data, sizeof mat_seen);
    mat_n++;
    return 0;
}
static int32_t bg_handle;
static int32_t fake_set_bg(void *vp, int32_t handle)
{
    (void)vp;
    bg_handle = handle;
    return 0;
}
static int32_t fake_set_session_desc(void *dp, const void *desc)
{
    (void)dp;
    (void)desc;
    return 0;
}
static int32_t fake_dp_open(void *dp, const void *desc,
                            int32_t flags)
{
    (void)dp;
    (void)desc;
    (void)flags;
    return 0;
}
static int32_t fake_dp_close(void *dp)
{
    (void)dp;
    return 0;
}
static int32_t fake_get_sdesc(void *dp, void *buf, int32_t *size)
{
    (void)dp;
    (void)buf;
    *size = 0x50;
    return 0;
}
static int32_t qi_ret;
static const void *qi_iid_seen;
static int32_t fake_qi(void *com, const void *iid, void *out_slot)
{
    (void)com;
    qi_iid_seen = iid;
    if (qi_ret == 0)
        *(int32_t *)out_slot = 0xD3D0;
    return qi_ret;
}
static uint8_t caps_src[0x198];
static int32_t devcaps_ret;
static int32_t fake_get_dev_caps(void *dev, void *pair)
{
    (void)dev;
    if (devcaps_ret == 0)
        memcpy(pair, caps_src, 0x198);
    return devcaps_ret;
}
static int32_t query_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4E7E84) {
        *(uint8_t *)(uintptr_t)(a->eax) = 0x7F;
        return 0;
    }
    return fake_regs109(va, a);
}

static void query118_cases(void)
{
    static uint8_t obj[0x80];
    static uint8_t state[0x90];
    static uint8_t dest[0x1D8];
    ow_d3d_ops ops = d3d_test_ops;
    ops.call_regs = query_regs;
    memset(obj, 0x5A, sizeof obj);
    memset(state, 0x5A, sizeof state);
    wr32(obj, 8, (uint32_t)(uintptr_t)obj + 0x9000);
    qi_ret = 0;
    expect_i("query ret",
             ow_d3d_query(obj, state,
                          (const void *)(uintptr_t)0x526644, &ops),
             0);
    expect_i("query d3d stored", (int32_t)rd32(obj, 0x24), 0xD3D0);
    expect_i("query dev zeroed", (int32_t)rd32(obj, 0x28), 0);
    expect_i("query filter cache", (int32_t)rd32(state, 4), 1);
    expect_i("query fog byte", (int32_t)rd32(state, 0x2C), 0x7F);
    expect_i("query magic", (int32_t)rd32(state, 0x40),
             (int32_t)0x3B79096C);
    expect_i("query iid fwd", (int32_t)(uintptr_t)qi_iid_seen,
             0x526644);
    /* release all */
    wr32(obj, 0x28, (uint32_t)(uintptr_t)obj + 0x1000);
    wr32(obj, 0x2C, (uint32_t)(uintptr_t)obj + 0x2000);
    wr32(obj, 0x44, (uint32_t)(uintptr_t)obj + 0x3000);
    wr32(obj, 0x48, (uint32_t)(uintptr_t)obj + 0x4000);
    wr32(obj, 0x30, (uint32_t)(uintptr_t)obj + 0x5000);
    /* [obj+0x24] still holds 0xD3D0 from query (int, not ptr) */
    rel_n = 0;
    expect_i("relall ret",
             ow_d3d_release_all_4f06ac(obj, &ops), 0);
    expect_i("relall count", rel_n, 6);
    expect_i("relall zeroed30", (int32_t)rd32(obj, 0x30), 0);
    /* device caps: second struct chosen when first is empty */
    memset(caps_src, 0, sizeof caps_src);
    caps_src[0xCC + 0x6D] = 0x81;
    caps_src[0xCC + 0x81] = 0x70;
    memset(dest, 0x5A, sizeof dest);
    devcaps_ret = 0;
    expect_i("devcaps ret",
             ow_d3d_get_device_caps_4f06ec(obj, dest, state,
                                           &ops), 0);
    expect_i("devcaps pick second", (int32_t)rd32(dest, 0x198), 0);
    expect_i("devcaps flag19c", (int32_t)rd32(dest, 0x19C), 1);
    expect_i("devcaps defaults", (int32_t)rd32(dest, 0x1B4), 0x20);
    expect_i("devcaps def100", (int32_t)rd32(dest, 0x1AC), 0x100);
    expect_i("devcaps state5c", (int32_t)rd32(state, 0x5C), 1);
    expect_i("devcaps state78", (int32_t)rd32(state, 0x78), 0);
    devcaps_ret = -3;
    expect_i("devcaps err",
             ow_d3d_get_device_caps_4f06ec(obj, dest, state,
                                           &ops), -3);
}
static int32_t vp_regs(uint32_t va, ow_cb_args *a)
{
    if (sm_n < 32)
        sm_vas[sm_n] = va;
    sm_n++;
    if (va == 0x4E1C5C)
        return 0x112233;
    if (va == 0x4F11A0) {
        regs_eax = a->edx * 65536 + a->ebx * 256 + a->ecx;
        return 0;
    }
    return 0;
}

static const double vp_byte_scale = 0.00392156862745098;

static void vp113_cases(void)
{
    static uint8_t obj[0x80];
    ow_d3d_ops ops = d3d_test_ops;
    ops.call_regs = vp_regs;
    memset(obj, 0, sizeof obj);
    wr32(obj, 0x24, (uint32_t)(uintptr_t)obj + 0xA000);
    wr32(obj, 0x28, (uint32_t)(uintptr_t)obj + 0x1000);
    wr32(obj, 0x2C, (uint32_t)(uintptr_t)obj + 0x2000);
    cmat_ret = 0;
    cmat_n = 0;
    mat_n = 0;
    handle_val = 0xBEEF;
    sm_n = 0;
    expect_i("vp ret",
             ow_d3d_viewport_setup(obj, &vp_byte_scale, &ops), 0);
    expect_i("vp mat44", (int32_t)rd32(obj, 0x44), 0xAA01);
    expect_i("vp mat48", (int32_t)rd32(obj, 0x48), 0xAA02);
    {
        float fr, fg;
        memcpy(&fr, mat_first + 4, 4);
        memcpy(&fg, mat_first + 8, 4);
        expect_i("vp colour bytes",
                 fr > 0.066f && fr < 0.067f &&
                 fg > 0.133f && fg < 0.134f, 1);
    }
    expect_i("vp bg handle", bg_handle, 0xBEEF);
    expect_i("vp handle stored", (int32_t)rd32(obj, 0x4C),
             0xBEEF);
    expect_i("vp mat size", (int32_t)rd32(mat_seen, 0), 0x50);
    expect_i("vp mat ramp", (int32_t)rd32(mat_seen, 0x4C), 0x10);
    {
        float f;
        memcpy(&f, mat_seen + 4, 4);
        expect_i("vp mat diffuse", f == 1.0f, 1);
    }
    cmat_ret = -4;
    expect_i("vp create fail",
             ow_d3d_viewport_setup(obj, &vp_byte_scale, &ops), -4);
    /* batch 114: background colour setter */
    memset(obj, 0, sizeof obj);
    expect_i("bg no material",
             ow_d3d_set_background_colour_4f11a0(
                 obj, 255, 128, 0, &vp_byte_scale, &ops),
             (int32_t)0x80004005);
    wr32(obj, 0x44, (uint32_t)(uintptr_t)obj + 0x3000);
    expect_i("bg no viewport",
             ow_d3d_set_background_colour_4f11a0(
                 obj, 255, 128, 0, &vp_byte_scale, &ops), 0);
    wr32(obj, 0x2C, (uint32_t)(uintptr_t)obj + 0x2000);
    expect_i("bg set ret",
             ow_d3d_set_background_colour_4f11a0(
                 obj, 255, 128, 0, &vp_byte_scale, &ops), 0);
    {
        float f;
        memcpy(&f, mat_seen + 4, 4);
        expect_i("bg red 1.0", f == 1.0f, 1);
        memcpy(&f, mat_seen + 8, 4);
        expect_i("bg green half", f > 0.501f && f < 0.502f, 1);
        memcpy(&f, mat_seen + 0x0C, 4);
        expect_i("bg blue 0", f == 0.0f, 1);
    }
    expect_i("bg ramp", (int32_t)rd32(mat_seen, 0x4C), 1);
}

/* batch 127: ddraw_init over scripted COM/VA fakes */
static int ddi_rel_n, ddi_msg_n;
static int32_t ddi_msg_which[4], ddi_msg_arg[4];
static int32_t ddi_cfg_ret, ddi_renderer;
static int ddi_guid_fill;
static uint32_t ddi_va_log[32];
static int ddi_va_n;
static int32_t ddi_release(void *com)
{
    (void)com;
    ddi_rel_n++;
    return 0;
}
static int32_t ddi_regs(uint32_t va, ow_cb_args *a)
{
    if (ddi_va_n < 32)
        ddi_va_log[ddi_va_n] = va;
    ddi_va_n++;
    if (va == 0x4F76A0)
        return ddi_cfg_ret;
    if (va == 0x4F7870 && ddi_guid_fill)
        memset((void *)(uintptr_t)(uint32_t)a->ebx, 0x11, 16);
    if (va == 0x4F7848)
        *(int32_t *)(uintptr_t)(uint32_t)a->ebx = ddi_renderer;
    if (va == 0x5023B0) {
        if (ddi_msg_n < 4) {
            ddi_msg_which[ddi_msg_n] = a->stack[0];
            ddi_msg_arg[ddi_msg_n] = a->stack[1];
        }
        ddi_msg_n++;
    }
    return 0;
}
static int ddi_find(uint32_t va)
{
    int i;
    for (i = 0; i < ddi_va_n && i < 32; i++)
        if (ddi_va_log[i] == va)
            return 1;
    return 0;
}
static uint8_t ddi_obj[0x100];
static uint8_t ddi_caps[0x460];
static uint8_t ddi_state[0x80];
static int32_t ddi_gate, ddi_d3dflag, ddi_ba4, ddi_coop, ddi_modes;
static int32_t ddi_hal_iid[4] = { 1, 2, 3, 4 };
static ow_ddraw_init_globals ddi_g;
static ow_d3d_ops ddi_ops;

static void ddi_setup(void)
{
    static uint8_t window[4];
    memset(ddi_obj, 0, sizeof ddi_obj);
    memset(ddi_caps, 0, sizeof ddi_caps);
    memset(ddi_state, 0, sizeof ddi_state);
    ddi_gate = 1;
    ddi_d3dflag = 0;
    ddi_ba4 = -7;
    ddi_coop = 0;
    ddi_modes = 99;
    dd_rect_n = dd_screen_n = dd_dc_n = dd_metrics_n = 0;
    dd_enum_cb_n = dd_create_n = dd_modes_n = 0;
    dd_create_pos = 0;
    dd_create_ret_seq[0] = 0;
    dd_create_ret_seq[1] = 0;
    dd_create_guid_seen[0] = (const void *)1;
    dd_create_guid_seen[1] = (const void *)1;
    ddi_rel_n = 0;
    ddi_msg_n = 0;
    ddi_cfg_ret = 1;
    ddi_renderer = 0;
    ddi_guid_fill = 0;
    ddi_va_n = 0;
    caps_ret = 0;
    qi_ret = 0;
    coop_n = 0;
    coop_ret = 0;
    ddi_ops = d3d_test_ops;
    ddi_ops.call_regs = ddi_regs;
    ddi_ops.release = ddi_release;
    ddi_g.gate_135402c = &ddi_gate;
    ddi_g.d3d_flag = &ddi_d3dflag;
    ddi_g.flag_1355ba4 = &ddi_ba4;
    ddi_g.coop_cache = &ddi_coop;
    ddi_g.mode_count = &ddi_modes;
    ddi_g.caps_out = ddi_caps;
    ddi_g.state = ddi_state;
    ddi_g.hal_iid = ddi_hal_iid;
    ddi_g.dd2_iid = (const void *)(uintptr_t)0x5265C4;
    ddi_g.d3d_iid = (const void *)(uintptr_t)0x526644;
    wr32(window, 0, 0xCAFE);
    ddi_g.window = window;
    ddi_g.enum_callback = (void *)(uintptr_t)0x4F2DFC;
    ddi_g.modes_callback = (void *)(uintptr_t)0x4F0304;
    ddi_g.sort_key = 0x4F0224;
    ddi_g.cfg_guid_name = "DirectDraw GUID";
    ddi_g.cfg_renderer_name = "Renderer";
}

static void ddinit127_cases(void)
{
    /* fresh success, no config (cfg open fails) */
    ddi_setup();
    expect_i("ddi fresh ret",
             ow_ddraw_init(ddi_obj, 0, &ddi_g, &ddi_ops), 0);
    expect_i("ddi hwnd", (int32_t)rd32(ddi_obj, 0x54), 0xCAFE);
    expect_i("ddi bpp", (int32_t)rd32(ddi_obj, 0x88), 16);
    expect_i("ddi rect calls", dd_rect_n, 1);
    expect_i("ddi screen calls", dd_screen_n, 2);
    expect_i("ddi metrics calls", dd_metrics_n, 2);
    expect_i("ddi enum cb", dd_enum_cb_n, 1);
    expect_i("ddi create null guid",
             dd_create_guid_seen[0] == NULL, 1);
    expect_i("ddi dd2 from qi", (int32_t)rd32(ddi_obj, 8),
             0xD3D0);
    expect_i("ddi dd1 released zero", (int32_t)rd32(ddi_obj, 4),
             0);
    expect_i("ddi hal copied", (int32_t)rd32(ddi_obj, 0x34), 1);
    expect_i("ddi modes reset", ddi_modes, 0);
    expect_i("ddi modes enum", dd_modes_n, 1);
    expect_i("ddi coop final 8", ddi_coop, 8);
    expect_i("ddi coop calls", coop_n, 2);
    expect_i("ddi ba4 zero", ddi_ba4, 0);
    expect_i("ddi d3dflag zero", ddi_d3dflag, 0);
    expect_i("ddi eeb28 va", ddi_find(0x4EEB28), 1);
    /* closed gate returns DDERR before creating */
    ddi_setup();
    ddi_gate = 0;
    expect_i("ddi gate ret",
             ow_ddraw_init(ddi_obj, 0, &ddi_g, &ddi_ops),
             (int32_t)0x887600DEu);
    expect_i("ddi gate no create", dd_create_n, 0);
    /* create error 0x887600DE shows message 0xE */
    ddi_setup();
    dd_create_ret_seq[0] = (int32_t)0x887600DEu;
    expect_i("ddi de ret",
             ow_ddraw_init(ddi_obj, 0, &ddi_g, &ddi_ops),
             (int32_t)0x887600DEu);
    expect_i("ddi de msg", ddi_msg_which[0], 0xE);
    /* generic create error shows message 4 with low bits */
    ddi_setup();
    dd_create_ret_seq[0] = (int32_t)0x88760123u;
    expect_i("ddi gen ret",
             ow_ddraw_init(ddi_obj, 0, &ddi_g, &ddi_ops),
             (int32_t)0x88760123u);
    expect_i("ddi gen msg", ddi_msg_which[0], 4);
    expect_i("ddi gen msg arg", ddi_msg_arg[0], 0x123);
    /* config GUID + renderer: fallback to NULL on failure */
    ddi_setup();
    ddi_cfg_ret = 0;
    ddi_guid_fill = 1;
    ddi_renderer = 1;
    dd_create_ret_seq[0] = 0x55;
    dd_create_ret_seq[1] = 0;
    expect_i("ddi fb ret",
             ow_ddraw_init(ddi_obj, 1, &ddi_g, &ddi_ops), 0);
    expect_i("ddi fb creates", dd_create_n, 2);
    expect_i("ddi fb guid first",
             dd_create_guid_seen[0] != NULL, 1);
    expect_i("ddi fb guid null",
             dd_create_guid_seen[1] == NULL, 1);
    expect_i("ddi fb ba4 kept", ddi_ba4, 1);
    expect_i("ddi fb d3dflag", ddi_d3dflag, 1);
    expect_i("ddi fb f70", (int32_t)rd32(ddi_obj, 0x70), 1);
    /* software early-out: existing device, arg 1, renderer 0 */
    ddi_setup();
    wr32(ddi_obj, 8, 0xDD22);
    expect_i("ddi soft ret",
             ow_ddraw_init(ddi_obj, 1, &ddi_g, &ddi_ops), 0);
    expect_i("ddi soft no create", dd_create_n, 0);
    expect_i("ddi soft no rect", dd_rect_n, 0);
    /* re-init releases the old interfaces first
     * (d3d flag preset so the arg-0 early-out at
     * [0x1355BB4]==0 does not skip it, as in game) */
    ddi_setup();
    ddi_d3dflag = 1;
    wr32(ddi_obj, 8, 0xDD22);
    wr32(ddi_obj, 4, 0xDD11);
    wr32(ddi_obj, 0x24, 0xD323);
    wr32(ddi_obj, 0x28, 0xD828);
    wr32(ddi_obj, 0x2C, 0xDC2C);
    wr32(ddi_obj, 0x30, 0xD330);
    wr32(ddi_obj, 0x44, 0xD444);
    wr32(ddi_obj, 0x48, 0xD848);
    expect_i("ddi reinit ret",
             ow_ddraw_init(ddi_obj, 0, &ddi_g, &ddi_ops), 0);
    expect_i("ddi reinit releases", ddi_rel_n >= 6, 1);
    expect_i("ddi reinit created", dd_create_n, 1);
}

/* batch 128: surface present + enum probe callback */
static uint8_t pr_obj[0x100];
static int32_t pr_surf, pr_recta[4], pr_rectb[4], pr_coop2;
static int32_t pr_count;
static uint8_t pr_devices[6 * 0x508];
static uint8_t pr_device[0x100];
static ow_present_globals pr_g;
static int32_t pr_guid[4] = { 9, 8, 7, 6 };
static int32_t pr_hal[4] = { 1, 1, 1, 1 };
static int32_t pr_d3d_mode;
static int32_t pr_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4E729C)
        return pr_d3d_mode;
    return ddi_regs(va, a);
}

static void pr_setup(void)
{
    memset(pr_obj, 0, sizeof pr_obj);
    memset(pr_devices, 0, sizeof pr_devices);
    memset(pr_device, 0, sizeof pr_device);
    memset(pr_recta, 0, sizeof pr_recta);
    memset(pr_rectb, 0, sizeof pr_rectb);
    pr_surf = 0;
    pr_coop2 = 0;
    pr_count = 0;
    pr_d3d_mode = 0;
    pr_blt_n = 0;
    pr_find_n = 0;
    pr_find_ret = 0;
    pr_desc_byte = 0;
    pr_cursor[0] = 0;
    pr_cursor[1] = 0;
    dd_create_n = 0;
    dd_create_pos = 0;
    dd_create_ret_seq[0] = 0;
    dd_create_ret_seq[1] = 0;
    qi_ret = 0;
    coop_n = 0;
    coop_ret = 0;
    rel_n = 0;
    wr32(pr_obj, 0xC, 0x5F0C);
    wr32(pr_obj, 0x18, 0x5F18);
    wr32(pr_obj, 0x1C, 0x5F1C);
    wr32(pr_obj, 0x54, 0xCAFE);
    wr32(pr_obj, 0x58, 640);
    wr32(pr_obj, 0x5C, 480);
    wr32(pr_obj, 0x94, 640);
    wr32(pr_obj, 0x98, 480);
    wr32(pr_obj, 0x9C, 0);
    pr_g.surf_slot = &pr_surf;
    pr_g.rect_a = pr_recta;
    pr_g.rect_b = pr_rectb;
    pr_g.coop_cache = &pr_coop2;
    pr_g.device_count = &pr_count;
    pr_g.devices = pr_devices;
    pr_g.device = pr_device;
    pr_g.dd2_iid = (const void *)(uintptr_t)0x5265C4;
    pr_g.d3d2_iid = (const void *)(uintptr_t)0x526644;
    pr_g.hal_guid = pr_hal;
    pr_g.modes_callback = (void *)(uintptr_t)0x4F0304;
    pr_g.enum_callback = (void *)(uintptr_t)0x4F2DFC;
    pr_g.sort_key = 0x4F0224;
}

static void present128_cases(void)
{
    ow_d3d_ops ops = d3d_test_ops;
    ops.call_regs = pr_regs;
    ops.release = ddi_release;
    /* explicit origin: intersected blit + rect stamps */
    pr_setup();
    ow_surface_present_4f2bf4(pr_obj, 0, 10, 20, &pr_g, &ops);
    expect_i("pr blt n", pr_blt_n, 1);
    expect_i("pr blt dst", (int32_t)(uintptr_t)pr_blt_dst[0],
             0x5F0C);
    expect_i("pr blt flags", pr_blt_flags[0], 0x1008000);
    expect_i("pr recta l", pr_recta[0], 10);
    expect_i("pr recta r", pr_recta[2], 640);
    expect_i("pr rectb l", pr_rectb[0], 0);
    expect_i("pr rectb r", pr_rectb[2], 630);
    expect_i("pr surf stamp", pr_surf, 0x5F0C);
    /* cursor origin on a foreign surface (screen->client) */
    pr_setup();
    pr_cursor[0] = 130;
    pr_cursor[1] = 80;
    ow_surface_present_4f2bf4(pr_obj, 0xBEEF, -1, -1, &pr_g,
                              &ops);
    expect_i("pr cursor recta l", pr_recta[0], 30);
    expect_i("pr cursor recta t", pr_recta[1], 30);
    expect_i("pr cursor surf", pr_surf, 0xBEEF);
    /* pre-blit runs with f9C set and a live rect */
    pr_setup();
    wr32(pr_obj, 0x9C, 1);
    pr_surf = 0x1111;
    pr_recta[2] = 5;
    ow_surface_present_4f2bf4(pr_obj, 0, 0, 0, &pr_g, &ops);
    expect_i("pr preblit n", pr_blt_n, 3);
    expect_i("pr preblit flags", pr_blt_flags[0], 0x1000000);
    /* no destination surface at all: early, silent */
    pr_setup();
    wr32(pr_obj, 0xC, 0);
    ow_surface_present_4f2bf4(pr_obj, 0, 0, 0, &pr_g, &ops);
    expect_i("pr nosurf n", pr_blt_n, 0);
    /* enum probe wrapper forwards the callback */
    pr_setup();
    expect_i("pr enum ret",
             ow_dd_enumerate_probe_4f2de8(&pr_g, &ops), 0);
    expect_i("pr enum once", dd_enum_cb_n, 1);
    /* probe callback: primary device, no HAL found */
    pr_setup();
    pr_desc_byte = 0;
    expect_i("pr cb cont",
             ow_dd_enum_probe_callback_4f2dfc(
                 NULL, "desc-text", "name-text", NULL, &pr_g,
                 &ops), 1);
    expect_i("pr cb find", pr_find_n, 1);
    expect_i("pr cb count", pr_count, 1);
    expect_i("pr cb hwflag",
             (int32_t)rd32(pr_devices, 0xB0), 0);
    expect_str("pr cb name", (const char *)(pr_devices + 0x10),
               "name-text");
    expect_str("pr cb desc", (const char *)(pr_devices + 0x60),
               "desc-text");
    /* probe callback: GUID device with HAL records Guid+flag */
    pr_setup();
    pr_desc_byte = 0x13;
    expect_i("pr cb hal cont",
             ow_dd_enum_probe_callback_4f2dfc(
                 pr_guid, "d2", "n2", NULL, &pr_g, &ops), 1);
    expect_i("pr cb hal count", pr_count, 1);
    expect_i("pr cb hal flag",
             (int32_t)rd32(pr_devices, 0xB0), 1);
    expect_i("pr cb hal guid", (int32_t)rd32(pr_devices, 0), 9);
    /* probe callback: GUID device without HAL skipped in D3D */
    pr_setup();
    pr_desc_byte = 0x04; /* outside the & 0x13 hardware mask */
    pr_d3d_mode = 1;
    expect_i("pr cb soft cont",
             ow_dd_enum_probe_callback_4f2dfc(
                 pr_guid, "d3", "n3", NULL, &pr_g, &ops), 1);
    expect_i("pr cb soft count", pr_count, 0);
    /* probe callback: DDERR create stops enumeration */
    pr_setup();
    dd_create_ret_seq[0] = (int32_t)0x887600DEu;
    expect_i("pr cb dderr stop",
             ow_dd_enum_probe_callback_4f2dfc(
                 NULL, "d4", "n4", NULL, &pr_g, &ops), 0);
}

/* batch 131: texture_upload_507c34 over scripted COM fakes */
static uint8_t up_dest[0x18], up_texs[0x30 * 16], up_disp[0x30];
static uint8_t up_tmpl[32], up_iid1[4], up_iid2[4];
static uint16_t up_pal[0x100];
static ow_tex_upload_globals up_g;
static int up_79_n, up_8d_n, up_rel_n, up_add_n, up_qi_n;
static int up_cs_n, up_pal_n, up_setpal_n, up_setck_n, up_load_n;
static int32_t up_hr40, up_hrqi, up_hrcs[2], up_hr10, up_hrgh;
static int32_t up_8d_ecx[4];
static void *up_qi_outs[3];
static int32_t up_cs_caps[2], up_desc[0x6C / 4];
static uint32_t up_entries[0x100];
static void *up_setpal_surf[2], *up_setck_surf[2];
static int32_t up_setck_key[2][2];
static struct ow_cb_args10 up_a10;
static float up_sbx, up_scx;
#define UP_DEV ((void *)(uintptr_t)0xDE0)
#define UP_OBJA ((void *)(uintptr_t)0xA0A)
#define UP_OBJB ((void *)(uintptr_t)0xB0B)
#define UP_OBJC ((void *)(uintptr_t)0xC0C)
#define UP_SURF1 ((void *)(uintptr_t)0x5111)
#define UP_SURF2 ((void *)(uintptr_t)0x5222)
#define UP_TEX ((void *)(uintptr_t)0x7E57)
#define UP_TEMP ((void *)(uintptr_t)0x7E58)
#define UP_PALH ((void *)(uintptr_t)0x9A1)

static int32_t up_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x5079B8)
        up_79_n++;
    if (va == 0x508D8C) {
        if (up_8d_n < 4)
            up_8d_ecx[up_8d_n] = a->ecx;
        up_8d_n++;
    }
    return 0;
}
static int32_t up_regs10(uint32_t va, struct ow_cb_args10 *a)
{
    if (va == 0x5081B4)
        up_a10 = *a;
    return up_hr10;
}
static int32_t up_rel(void *com)
{
    (void)com;
    up_rel_n++;
    return 1;
}
static int32_t up_addref(void *com)
{
    (void)com;
    up_add_n++;
    return 2;
}
static int32_t up_qi(void *com, const void *iid, void *out)
{
    int i = up_qi_n++;
    (void)com;
    (void)iid;
    if (up_hrqi == 0 && i < 3)
        *(void **)out = up_qi_outs[i];
    return up_hrqi;
}
static int32_t up_get40(void *dev, void *out_slot)
{
    (void)dev;
    if (up_hr40 == 0)
        *(void **)out_slot = UP_OBJA;
    return up_hr40;
}
static int32_t up_get90(void *surf, void *out_slot)
{
    (void)surf;
    *(void **)out_slot = UP_OBJC;
    return 0;
}
static int32_t up_csurf(void *dd, const void *desc, void *out)
{
    int i = up_cs_n++;
    (void)dd;
    memcpy(up_desc, desc, sizeof up_desc);
    if (i < 2)
        up_cs_caps[i] = ((const int32_t *)desc)[0x68 / 4];
    if (up_hrcs[i < 2 ? i : 1] == 0)
        *(void **)out = i == 0 ? UP_SURF1 : UP_SURF2;
    return up_hrcs[i < 2 ? i : 1];
}
static int32_t up_crpal(void *dd, int32_t flags,
                        const void *entries, void *out_slot)
{
    (void)dd;
    (void)flags;
    up_pal_n++;
    memcpy(up_entries, entries, sizeof up_entries);
    *(void **)out_slot = UP_PALH;
    return 0;
}
static int32_t up_setpal(void *surf, void *pal)
{
    (void)pal;
    if (up_setpal_n < 2)
        up_setpal_surf[up_setpal_n] = surf;
    up_setpal_n++;
    return 0;
}
static int32_t up_setck(void *surf, int32_t flags,
                        const void *key)
{
    (void)flags;
    if (up_setck_n < 2) {
        up_setck_surf[up_setck_n] = surf;
        memcpy(up_setck_key[up_setck_n], key, 8);
    }
    up_setck_n++;
    return 0;
}
static int32_t up_gethandle(void *tex, void *dev, void *out)
{
    (void)tex;
    (void)dev;
    if (up_hrgh == 0)
        *(int32_t *)out = 0x77;
    return up_hrgh;
}
static int32_t up_load14(void *tex, void *src)
{
    (void)tex;
    (void)src;
    up_load_n++;
    return 0;
}

static void up_setup(int32_t index, uint32_t tmpl54,
                     uint32_t tmpl64)
{
    memset(up_dest, 0xEE, sizeof up_dest);
    memset(up_texs, 0, sizeof up_texs);
    memset(up_disp, 0, sizeof up_disp);
    memset(up_tmpl, 0, sizeof up_tmpl);
    memset(caps_src, 0, sizeof caps_src);
    wr32(up_disp, 0x28, (uint32_t)(uintptr_t)UP_DEV);
    wr32(up_texs + index * 0x30, 0, 0xABCD);
    wr32(up_texs + index * 0x30, 4, 100);
    wr32(up_texs + index * 0x30, 8, 50);
    wr32(up_texs + index * 0x30, 0xC,
         (uint32_t)(uintptr_t)up_pal);
    wr32(up_texs + index * 0x30, 0x20, 5);
    wr32(up_tmpl, 0xC, tmpl54);
    wr32(up_tmpl, 0x10, 0xA1);
    wr32(up_tmpl, 0x14, 0xA2);
    wr32(up_tmpl, 0x18, 0xA3);
    wr32(up_tmpl, 0x1C, tmpl64);
    up_pal[0] = 0xFFFF;
    up_pal[1] = 0x0000;
    up_pal[2] = 0x8000;
    up_pal[3] = 0x0421;
    wr32(caps_src, 8, 1);
    up_g.textures = up_texs;
    up_g.display = up_disp;
    up_g.surf_iid = up_iid1;
    up_g.tex_iid = up_iid2;
    up_g.desc_template = up_tmpl;
    up_sbx = 2.0f;
    up_scx = 4.0f;
    up_hr40 = up_hrqi = up_hr10 = up_hrgh = 0;
    up_hrcs[0] = up_hrcs[1] = 0;
    up_79_n = up_8d_n = up_rel_n = up_add_n = up_qi_n = 0;
    up_cs_n = up_pal_n = up_setpal_n = up_setck_n = 0;
    up_load_n = 0;
    up_qi_outs[0] = UP_OBJB;
    up_qi_outs[1] = UP_TEX;
    up_qi_outs[2] = UP_TEMP;
    qi_ret = 0;
    devcaps_ret = 0;
}
static ow_d3d_ops up_ops(void)
{
    ow_d3d_ops ops = d3d_test_ops;
    ops.call_regs = up_regs;
    ops.query_interface = up_qi;
    ops.release = up_rel;
    ops.create_surface = up_csurf;
    return ops;
}
static int32_t up_run(int32_t index)
{
    ow_d3d_ops ops = up_ops();
    return ow_texture_upload_507c34(up_dest, index, &up_sbx,
                                    &up_scx, &up_g, &ops);
}

static void upload131_cases(void)
{
    /* A: caps path, palette + FF colour key, full tail */
    up_setup(3, 4, 0xF0F0);
    wr32(up_texs + 3 * 0x30, 0x10, 1);
    expect_i("up A ret", up_run(3), 0);
    expect_i("up A 79 calls", up_79_n, 1);
    expect_i("up A 8d calls", up_8d_n, 1);
    expect_i("up A 8d ecx8", up_8d_ecx[0], 8);
    expect_i("up A popcount", (int32_t)rd32(up_dest, 4), 8);
    expect_i("up A desc size", up_desc[0], 0x6C);
    expect_i("up A desc flags", up_desc[1], 0x1007);
    expect_i("up A desc h", up_desc[2], 12);
    expect_i("up A desc w", up_desc[3], 50);
    expect_i("up A caps 1st", up_cs_caps[0], 0x1800);
    expect_i("up A caps 2nd", up_cs_caps[1], 0x4005000);
    expect_i("up A surf count", up_cs_n, 2);
    expect_i("up A flag14", (int32_t)rd32(up_dest, 0x14), 1);
    expect_i("up A surf2", (int32_t)rd32(up_dest, 0xC),
             (int32_t)(uintptr_t)UP_SURF2);
    expect_i("up A tex", (int32_t)rd32(up_dest, 8),
             (int32_t)(uintptr_t)UP_TEX);
    expect_i("up A handle", (int32_t)rd32(up_dest, 0), 0x77);
    expect_i("up A palh", (int32_t)rd32(up_dest, 0x10),
             (int32_t)(uintptr_t)UP_PALH);
    expect_i("up A pal n", up_pal_n, 1);
    expect_u("up A pal w0", up_entries[0], 0xFFF8F8F8u);
    expect_u("up A pal w1", up_entries[1], 0);
    expect_u("up A pal w2", up_entries[2], 0xFF000000u);
    expect_u("up A pal w3", up_entries[3],
             (0x1u << 19) | (0x20u << 6) | (0x400u >> 7));
    expect_i("up A setpal n", up_setpal_n, 2);
    expect_i("up A setpal s1",
             (int32_t)(uintptr_t)up_setpal_surf[0],
             (int32_t)(uintptr_t)UP_SURF1);
    expect_i("up A setck n", up_setck_n, 2);
    expect_i("up A key0", up_setck_key[0][0], 0xFF);
    expect_i("up A load", up_load_n, 1);
    expect_i("up A rels", up_rel_n, 5);
    expect_i("up A a10 dest", up_a10.eax,
             (int32_t)(uintptr_t)up_dest);
    expect_i("up A a10 surf", up_a10.edx,
             (int32_t)(uintptr_t)UP_SURF1);
    expect_i("up A a10 pix", up_a10.ebx, 0xABCD);
    expect_i("up A a10 pal", up_a10.ecx,
             (int32_t)(uintptr_t)up_pal);
    expect_i("up A a10 s0 mode", up_a10.stack[0], 5);
    expect_i("up A a10 pixel depth", up_a10.stack[1], 4);
    expect_i("up A a10 s2", up_a10.stack[2], 0xA1);
    expect_i("up A a10 s5", up_a10.stack[5], 0xF0F0);
    expect_i("up A a10 s6 w", up_a10.stack[6], 50);
    expect_i("up A a10 s7 h", up_a10.stack[7], 12);
    expect_i("up A a10 s8", up_a10.stack[8], 0x40000000);
    expect_i("up A a10 s9", up_a10.stack[9], 0x40800000);
    /* B: an 8-bit texture requires a palette even at index 9. */
    up_setup(9, 8, 0);
    expect_i("up indexed ret", up_run(9), 0);
    expect_i("up indexed pixel depth", up_a10.stack[1], 8);
    expect_i("up indexed palette", up_pal_n, 1);
    /* Conversely, a 16-bit surface at index zero needs no palette. */
    up_setup(0, 16, 0xF0F0);
    wr32(caps_src, 8, 0);
    wr32(up_dest, 0x10, 0x5EED);
    expect_i("up B ret", up_run(0), 0);
    expect_i("up B pixel depth", up_a10.stack[1], 16);
    expect_i("up B surf count", up_cs_n, 1);
    expect_i("up B flag14", (int32_t)rd32(up_dest, 0x14), 0);
    expect_i("up B surf", (int32_t)rd32(up_dest, 0xC),
             (int32_t)(uintptr_t)UP_SURF1);
    expect_i("up B addref", up_add_n, 1);
    expect_i("up B no pal", up_pal_n, 0);
    expect_i("up B palh kept", (int32_t)rd32(up_dest, 0x10),
             0x5EED);
    expect_i("up B no ck", up_setck_n, 0);
    expect_i("up B no load", up_load_n, 0);
    expect_i("up B rels", up_rel_n, 4);
    /* C: no device */
    up_setup(3, 4, 0xF0F0);
    wr32(up_disp, 0x28, 0);
    expect_i("up C ret", up_run(3), 0);
    expect_i("up C 79 once", up_79_n, 1);
    expect_i("up C no surf", up_cs_n, 0);
    /* D: get-target fails */
    up_setup(3, 4, 0xF0F0);
    up_hr40 = -5;
    expect_i("up D ret", up_run(3), 0);
    expect_i("up D no qi", up_qi_n, 0);
    /* E: first CreateSurface fails -> cleaner + hr */
    up_setup(3, 4, 0xF0F0);
    up_hrcs[0] = (int32_t)0x80004005;
    expect_i("up E ret", up_run(3), (int32_t)0x80004005);
    expect_i("up E 8d calls", up_8d_n, 2);
    expect_i("up E 8d fail ecx", up_8d_ecx[1],
             (int32_t)0x80004005);
    /* F: pixel copy fails */
    up_setup(3, 4, 0xF0F0);
    up_hr10 = -9;
    expect_i("up F ret", up_run(3), -9);
    expect_i("up F 8d calls", up_8d_n, 2);
    /* G: GetHandle fails */
    up_setup(3, 4, 0xF0F0);
    up_hrgh = -7;
    expect_i("up G ret", up_run(3), -7);
    expect_i("up G no load", up_load_n, 0);
    expect_i("up G rels", up_rel_n, 3);
    /* H1: colour key zero when caps54 > 8 and popcount 0 */
    up_setup(3, 9, 0);
    wr32(up_texs + 3 * 0x30, 0x10, 1);
    expect_i("up H1 ret", up_run(3), 0);
    expect_i("up H1 ck n", up_setck_n, 2);
    expect_i("up H1 key", up_setck_key[0][1], 0);
    /* H2: no colour key when popcount nonzero */
    up_setup(3, 9, 0x10);
    wr32(up_texs + 3 * 0x30, 0x10, 1);
    expect_i("up H2 ret", up_run(3), 0);
    expect_i("up H2 ck none", up_setck_n, 0);
}

/* batch 132: light_accumulate over fake globals */
static uint8_t lt_lights[16 * 0x7C], lt_obj[32], lt_norm[0x200];
static uint8_t lt_norm2[0x200], lt_vhdr[0x40];
static float lt_v0[3], lt_v1[3];
static int32_t lt_sin[0x400];
static float lt_a0, lt_a1, lt_a2;
static int32_t lt_chosen_v, lt_flags_v, lt_mode_v, lt_poly_v;
static int32_t lt_o5c, lt_o60;
static float lt_f918, lt_f94c, lt_f980, lt_fd80;
static float lt_fa8;
static double lt_da0;
static const uint8_t *lt_objslot;
static int16_t lt_curdata[8];
static const int16_t *lt_cursor;

static void expect_f(const char *name, float got, float want)
{
    int32_t a, b;
    memcpy(&a, &got, 4);
    memcpy(&b, &want, 4);
    expect_i(name, a, b);
}
static void lt_wrf(uint8_t *p, int32_t off, float f)
{
    memcpy(p + off, &f, 4);
}
static void lt_wri16(uint8_t *p, int32_t off, int16_t v)
{
    memcpy(p + off, &v, 2);
}
static uint8_t *lt_rec(int i)
{
    return lt_lights + i * 0x7C;
}
static void lt_setup(void)
{
    int i;
    memset(lt_lights, 0, sizeof lt_lights);
    memset(lt_obj, 0, sizeof lt_obj);
    memset(lt_norm, 0, sizeof lt_norm);
    memset(lt_norm2, 0, sizeof lt_norm2);
    memset(lt_vhdr, 0, sizeof lt_vhdr);
    for (i = 0; i < 0x400; i++)
        lt_sin[i] = i;
    lt_a0 = lt_a1 = lt_a2 = 7.0f;
    lt_chosen_v = -1;
    lt_flags_v = 0;
    lt_mode_v = 1;
    lt_poly_v = 0;
    lt_o5c = 1;
    lt_o60 = 2;
    lt_f918 = 1.0f;
    lt_f94c = 1.0f;
    lt_f980 = 1.0f;
    lt_fd80 = 4.0f;
    lt_fa8 = 0.0001220703125f;
    lt_da0 = 0.000244140625;
    lt_objslot = lt_obj;
    lt_cursor = lt_curdata;
}
static void lt_run(void)
{
    ow_light_globals g;
    g.lights = lt_lights;
    g.sin_table = lt_sin;
    g.acc0 = &lt_a0;
    g.acc1 = &lt_a1;
    g.acc2 = &lt_a2;
    g.chosen = &lt_chosen_v;
    g.render_flags = &lt_flags_v;
    g.mode_dcc = &lt_mode_v;
    g.poly_78 = &lt_poly_v;
    g.obj_88 = &lt_objslot;
    g.normals = lt_norm;
    g.off_5c = &lt_o5c;
    g.off_60 = &lt_o60;
    g.f_918 = &lt_f918;
    g.f_94c = &lt_f94c;
    g.f_980 = &lt_f980;
    g.f_d80 = &lt_fd80;
    g.cursor = &lt_cursor;
    g.normals2 = lt_norm2;
    g.vlist = lt_vhdr;
    g.f_const_a8 = &lt_fa8;
    g.d_const_a0 = &lt_da0;
    ow_light_accumulate(&g);
}
static void lt_active(int i, int type)
{
    uint8_t *L = lt_rec(i);
    L[0] = (uint8_t)type;
    wr32(L, 4, 1);
    wr32(L, 8, 1);
    wr32(L, 0x48, 1);
}

static void light132_cases(void)
{
    /* no active lights: accumulators zeroed only */
    lt_setup();
    lt_run();
    expect_f("lt none a0", lt_a0, 0.0f);
    expect_i("lt none flags", lt_flags_v, 0);
    expect_i("lt none chosen", lt_chosen_v, -1);
    /* point light best distance, farther light loses */
    lt_setup();
    lt_active(0, 0);
    wr32(lt_rec(0), 0xC, 1);
    lt_active(1, 0);
    wr32(lt_rec(1), 0xC, 1);
    lt_wrf(lt_rec(1), 0x54, 100.0f);
    lt_v0[0] = 30.0f;
    lt_v1[0] = 3.0f;
    lt_v1[1] = 4.0f;
    wr32(lt_vhdr, 0, 2);
    wr32(lt_vhdr, 4, (uint32_t)(uintptr_t)lt_v0);
    wr32(lt_vhdr, 8, (uint32_t)(uintptr_t)lt_v1);
    lt_run();
    expect_i("lt pt chosen", lt_chosen_v, 0);
    expect_i("lt pt flags", lt_flags_v, 0x4000);
    /* in-range early return skips the rest */
    lt_setup();
    lt_active(0, 0);
    wr32(lt_rec(0), 0xC, 1);
    wr32(lt_rec(0), 0x50, 1);
    lt_wrf(lt_rec(0), 0x6C, 10.0f);
    lt_active(1, 1);
    lt_v1[0] = 3.0f;
    lt_v1[1] = 4.0f;
    wr32(lt_vhdr, 0, 1);
    wr32(lt_vhdr, 4, (uint32_t)(uintptr_t)lt_v1);
    lt_run();
    expect_i("lt hit chosen", lt_chosen_v, 0);
    expect_i("lt hit flags", lt_flags_v, 0x4000);
    expect_f("lt hit a0", lt_a0, 0.0f);
    /* face form */
    lt_setup();
    lt_active(0, 1);
    lt_wrf(lt_rec(0), 0x60, -1.0f);
    lt_wrf(lt_rec(0), 0x64, -2.0f);
    lt_wrf(lt_rec(0), 0x68, -3.0f);
    lt_wrf(lt_rec(0), 0x70, 2.0f);
    lt_wri16(lt_obj, 0xC, 100);
    lt_wri16(lt_obj, 0xE, 200);
    wr32(lt_obj, 0x10, 300);
    lt_run();
    expect_f("lt face a0", lt_a0, 0.5126953125f);
    expect_f("lt face a1", lt_a1, 0.5126953125f);
    expect_f("lt face a2", lt_a2, 0.5126953125f);
    expect_i("lt face flags", lt_flags_v, 0x80);
    /* face form vetoed by renderFlags 0x20 */
    lt_setup();
    lt_flags_v = 0x20;
    lt_active(0, 1);
    lt_wrf(lt_rec(0), 0x60, -1.0f);
    lt_wri16(lt_obj, 0xC, 100);
    lt_run();
    expect_f("lt veto a0", lt_a0, 0.0f);
    expect_i("lt veto flags", lt_flags_v, 0x20);
    /* per-corner form: middle gate fails */
    lt_setup();
    lt_mode_v = 2;
    lt_f94c = 9.0f;
    lt_active(0, 1);
    lt_wrf(lt_rec(0), 0x60, -1.0f);
    lt_wrf(lt_rec(0), 0x68, 2.0f);
    lt_wrf(lt_rec(0), 0x70, 2.0f);
    lt_curdata[0] = 10;
    lt_curdata[1] = 20;
    lt_curdata[2] = 30;
    lt_wri16(lt_norm2, 10 * 8, 100);
    lt_wri16(lt_norm2, 30 * 8 + 4, -50);
    lt_run();
    expect_f("lt corner a1", lt_a1, 0.048828125f);
    expect_f("lt corner a2", lt_a2, 0.0f);
    expect_f("lt corner a0", lt_a0, 0.048828125f);
    expect_i("lt corner cursor",
             (int32_t)(lt_cursor - lt_curdata), 2);
    /* The next light starts on the previous light's third index. */
    lt_setup();
    lt_mode_v = 2;
    lt_active(0, 1);
    lt_active(1, 1);
    lt_wrf(lt_rec(1), 0x60, -1.0f);
    lt_wrf(lt_rec(1), 0x70, 2.0f);
    memset(lt_curdata, 0, sizeof lt_curdata);
    lt_curdata[2] = 10;
    lt_curdata[4] = 30;
    lt_wri16(lt_norm2, 10 * 8, 100);
    lt_wri16(lt_norm2, 30 * 8, 200);
    lt_run();
    expect_f("lt shared a1", lt_a1, 0.048828125f);
    expect_f("lt shared a2", lt_a2, 0.0f);
    expect_f("lt shared a0", lt_a0, 0.09765625f);
    expect_i("lt shared cursor",
             (int32_t)(lt_cursor - lt_curdata), 4);
    /* sin-table blocks */
    lt_setup();
    lt_poly_v = 0x1C84;
    lt_active(0, 1);
    lt_wrf(lt_rec(0), 0x70, 8192.0f);
    lt_wri16(lt_obj, 4, 2);
    lt_wri16(lt_obj, 6, 3);
    lt_wri16(lt_obj, 8, 4);
    wr32(lt_norm, 2 * 8, (5u << 16) | 10u);
    wr32(lt_norm, 3 * 8, (6u << 16) | 20u);
    wr32(lt_norm, 4 * 8, (7u << 16) | 30u);
    lt_run();
    expect_f("lt sin a1", lt_a1, 219.0f);
    expect_f("lt sin a2", lt_a2, 399.0f);
    expect_f("lt sin a0", lt_a0, 576.0f);
    expect_i("lt sin flags", lt_flags_v, 0x80);
    /* sin clamp by bit pattern */
    lt_setup();
    lt_poly_v = 0x1C85;
    lt_active(0, 1);
    lt_wrf(lt_rec(0), 0x70, 8192.0f);
    {
        int i;
        for (i = 0; i < 0x400; i++)
            lt_sin[i] = 8000;
    }
    lt_run();
    expect_f("lt clamp a1", lt_a1, 8191.0f);
    expect_f("lt clamp a0", lt_a0, 8191.0f);
}

/* batch 135: textures_fit_memory over scripted fakes */
static uint8_t fit_texs[0x6000], fit_srcs[0x3000],
    fit_loaded[0x3000];
static int32_t fit_budget_v, fit_lastw, fit_lasth, fit_maxw,
    fit_maxh;
static float fit_shrink_v, fit_scale_v;
static ow_tex_fit_globals FG;
static int fit_d3d, fit_flag, fit_calls, fit_qsorts,
    fit_frees84, fit_bars, fit_restore1, fit_net_v;
static int fit_ups, fit_up_idx[16], fit_up_script[16];
static int32_t fit_str_id, fit_str_len;

static void fit_scales(uint8_t *row, float x, float y)
{
    memcpy(row + 0xC, &x, 4);
    memcpy(row + 0x10, &y, 4);
}

static void fit_compare_cases(void)
{
    uint8_t a[0x18] = {0}, b[0x18] = {0};
    expect_i("fit empty pair", ow_texture_fit_compare(a, b), 0);
    tex_wr32(a, 8, 50);
    expect_i("fit empty last", ow_texture_fit_compare(a, b), -1);
    expect_i("fit empty first", ow_texture_fit_compare(b, a), 1);
    tex_wr32(b, 8, 30);
    fit_scales(a, 1.5f, 1.5f);
    fit_scales(b, 1.75f, 1.0f);
    expect_i("fit chop after subtract", ow_texture_fit_compare(a, b), -20);
    expect_i("fit reversed tie", ow_texture_fit_compare(b, a), 20);
    fit_scales(a, 4097.0f, 4097.0f);
    fit_scales(b, 4096.0f, 4098.0f);
    expect_i("fit full precision", ow_texture_fit_compare(a, b), 1);
    expect_i("fit reverse precision", ow_texture_fit_compare(b, a), -1);
    fit_scales(a, 2.5f, 2.5f);
    fit_scales(b, 1.25f, 1.5f);
    expect_i("fit signed difference", ow_texture_fit_compare(b, a), -4);
    expect_i("fit equal", ow_texture_fit_compare(a, a), 0);
}

static int32_t fit_regs(uint32_t va, ow_cb_args *a)
{
    fit_calls++;
    if (va == 0x4E729Cu)
        return fit_d3d;
    if (va == 0x4E7B1Cu) {
        if (a->eax == 1)
            fit_restore1++;
        return fit_flag;
    }
    if (va == 0x4D9BB4u) {
        fit_str_id = a->stack[1];
        fit_str_len = a->stack[3];
        return 0;
    }
    if (va == 0x4E72C8u)
        return 640;
    if (va == 0x4E72D4u)
        return 480;
    if (va == 0x507BFCu)
        return 32;
    if (va == 0x509431u) {
        uint8_t *base = (uint8_t *)(uintptr_t)a->eax;
        int i, j;
        expect_i("fit sort base", a->eax, (int32_t)(uintptr_t)fit_loaded);
        expect_i("fit sort count", a->edx, 0x200);
        expect_i("fit sort stride", a->ebx, 0x18);
        expect_i("fit callback", a->ecx, (int32_t)(uintptr_t)FG.fit_cmp);
        fit_qsorts++;
        for (i = 1; i < 0x200; i++) {
            uint8_t tmp[0x18];
            memcpy(tmp, base + (size_t)i * 0x18, 0x18);
            j = i - 1;
            while (j >= 0
                   && FG.fit_cmp(base + (size_t)j * 0x18, tmp) > 0) {
                memcpy(base + (size_t)(j + 1) * 0x18,
                       base + (size_t)j * 0x18, 0x18);
                j--;
            }
            memcpy(base + (size_t)(j + 1) * 0x18, tmp, 0x18);
        }
        return 0;
    }
    if (va == 0x508D84u)
        fit_frees84++;
    if (va == 0x4ED7C0u)
        return 10;
    if (va == 0x455578u)
        return fit_net_v;
    if (va == 0x509148u)
        fit_bars++;
    if (va == 0x507C34u) {
        int32_t r = 0;
        if (fit_ups < 16) {
            fit_up_idx[fit_ups] = a->edx;
            r = fit_up_script[fit_ups];
        }
        fit_ups++;
        return r;
    }
    return 0;
}
static const ow_render_ops fit_ops = { fit_regs };

static void fit_reset(void)
{
    memset(fit_texs, 0, sizeof fit_texs);
    memset(fit_srcs, 0, sizeof fit_srcs);
    memset(fit_loaded, 0, sizeof fit_loaded);
    memset(fit_up_script, 0, sizeof fit_up_script);
    fit_budget_v = 0;
    fit_lastw = 640;
    fit_lasth = 480;
    fit_maxw = 4096;
    fit_maxh = 4096;
    fit_shrink_v = 2.0f;
    fit_scale_v = 100.0f;
    fit_d3d = 1;
    fit_flag = 1;
    fit_calls = fit_qsorts = fit_frees84 = fit_bars = 0;
    fit_restore1 = fit_net_v = fit_ups = 0;
    fit_str_id = fit_str_len = 0;
    FG.textures = fit_texs;
    FG.srcs = fit_srcs;
    FG.loaded = fit_loaded;
    FG.budget = &fit_budget_v;
    FG.bar_ctx = (void *)(uintptr_t)0xB0B0;
    FG.last_w = &fit_lastw;
    FG.last_h = &fit_lasth;
    FG.max_w = &fit_maxw;
    FG.max_h = &fit_maxh;
    FG.shrink = &fit_shrink_v;
    FG.prog_scale = &fit_scale_v;
    FG.string_handle = (void *)(uintptr_t)0x5150;
    FG.fit_cmp = ow_texture_fit_compare;
    FG.net_obj = (void *)(uintptr_t)0xD0D0;
}

static void fit_tex(int i, int32_t w, int32_t h, int32_t keep)
{
    tex_wr32(fit_texs, (size_t)i * 0x30, 1);
    tex_wr32(fit_texs, (size_t)i * 0x30 + 4, (uint32_t)w);
    tex_wr32(fit_texs, (size_t)i * 0x30 + 8, (uint32_t)h);
    tex_wr32(fit_texs, (size_t)i * 0x30 + 0x28,
             (uint32_t)keep);
    tex_wr32(fit_srcs, (size_t)i * 0x18, 1);
}

static float fit_ldflt(int entry, size_t at)
{
    float v;
    memcpy(&v, fit_loaded + (size_t)entry * 0x18 + at, 4);
    return v;
}

static void fit135_cases(void)
{
    /* D3D off: frame init + gate only */
    fit_reset();
    fit_d3d = 2;
    expect_i("fit135 off ret",
             ow_textures_fit_memory(&FG, &fit_ops), 0);
    expect_i("fit135 off calls", fit_calls, 2);

    /* no textures: entries built, early out, no restore */
    fit_reset();
    expect_i("fit135 none ret",
             ow_textures_fit_memory(&FG, &fit_ops), 0);
    expect_i("fit135 none qsort", fit_qsorts, 0);
    expect_i("fit135 none restore", fit_restore1, 0);
    expect_i("fit135 none idx3",
             (int32_t)tex_rd32(fit_loaded, 3 * 0x18), 3);
    expect_u("fit135 none sx3",
             tex_rd32(fit_loaded, 3 * 0x18 + 0xC),
             0x3F800000u);
    expect_i("fit135 str id", fit_str_id, 0x7941);
    expect_i("fit135 str len", fit_str_len, 100);

    /* two textures fit at once, largest uploaded first */
    fit_reset();
    fit_tex(0, 16, 16, 0);
    fit_tex(1, 32, 32, 0);
    fit_budget_v = 0x8000000;
    expect_i("fit135 two ret",
             ow_textures_fit_memory(&FG, &fit_ops), 0);
    expect_i("fit135 two ups", fit_ups, 2);
    expect_i("fit135 two order0", fit_up_idx[0], 1);
    expect_i("fit135 two order1", fit_up_idx[1], 0);
    expect_i("fit135 two frees", fit_frees84, 2);
    expect_i("fit135 two bars", fit_bars, 5);
    expect_i("fit135 two restore", fit_restore1, 1);
    expect_i("fit135 two budget", fit_budget_v, 0x8000000);
    expect_i("fit135 size1",
             (int32_t)tex_rd32(fit_loaded, 4), 4096);

    /* over budget: shrink unkept, skip kept */
    fit_reset();
    fit_tex(0, 256, 16, 0);
    fit_tex(1, 256, 16, 1);
    fit_budget_v = 20000;
    fit_maxw = 64;
    (void)ow_textures_fit_memory(&FG, &fit_ops);
    {
        int e0 = (int32_t)tex_rd32(fit_loaded, 0) == 0
            ? 0 : 1;
        int e1 = 1 - e0;
        expect_i("fit135 shrink sx",
                 (int32_t)fit_ldflt(e0, 0xC), 4);
        expect_i("fit135 shrink fit",
                 (int32_t)tex_rd32(fit_loaded,
                                   (size_t)e0 * 0x18 + 8),
                 4096);
        expect_i("fit135 kept sx",
                 (int32_t)fit_ldflt(e1, 0xC), 1);
    }

    /* OOM on first upload: budget recomputed, retry ok */
    fit_reset();
    fit_tex(0, 16, 16, 0);
    fit_tex(1, 32, 32, 0);
    fit_budget_v = 0x8000000;
    fit_up_script[0] = (int32_t)0x8876017C;
    (void)ow_textures_fit_memory(&FG, &fit_ops);
    expect_i("fit135 oom budget", fit_budget_v, -512);
    expect_i("fit135 oom ups", fit_ups, 3);
    expect_i("fit135 oom frees", fit_frees84, 4);
}

/* batch 136: render_mesh over scripted fakes */
static uint8_t rm_state[0x400], rm_pool[0x800], rm_texs[0x6000];
static uint8_t rm_a0[0x8010], rm_ctx[0x20], rm_meshes[0x20],
    rm_rec[0x30], rm_obj5[0x180], rm_norms[0x40], rm_poly[0x60],
    rm_pix[0x100], rm_pal[0x200];
static uint8_t *rm_ping, *rm_pong;
static uint32_t rm_flags_v;
static float rm_clip = 77.0f, rm_f414 = 2.0f, rm_f1e0 = 1.0f;
static int32_t rm_fog = 0xF06, rm_v410 = 1, rm_v1ec = 7,
    rm_v1f0, rm_v1d4, rm_v1dc, rm_v2a0 = 1;
static double rm_k868 = 0.5, rm_k870 = 1.0, rm_k878 = 1.0,
    rm_k880 = 1.0;
static ow_render_mesh_globals RG;
static int rm_d3d_v, rm_clips, rm_draws, rm_draw2, rm_proj,
    rm_binds, rm_gate_mode, rm_lights;

static void rm_wrptr(uint8_t *p, size_t at, const void *v)
{
    uint32_t u = (uint32_t)(uintptr_t)v;
    memcpy(p + at, &u, 4);
}

static int32_t rm_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4E06B0u)
        return (int32_t)(uintptr_t)rm_ctx;
    if (va == 0x4CC318u)
        return 0x989 * 10;
    if (va == 0x4E729Cu)
        return rm_d3d_v;
    if (va == 0x4C5554u)
        rm_binds++;
    if (va == 0x4E1AE4u)
        return rm_gate_mode
            ? (int32_t)(uintptr_t)rm_obj5 : 999;
    if (va == 0x4C5FF8u) {
        float *d = (float *)(uintptr_t)a->edx;
        d[0] = 1.0f;
        d[1] = 2.0f;
        d[2] = 3.0f;
        return 0;
    }
    if (va == 0x4D5BD4u) {
        uint8_t *dst = (uint8_t *)(uintptr_t)a->edx;
        if (rm_clips == 0)
            expect_u("mesh136 first free vertex", tex_rd32(rm_state, 0x118),
                     (uint32_t)(uintptr_t)(rm_pool + tex_rd32(rm_state, 0x11C) * 0x34));
        rm_clips++;
        tex_wr32(dst, 0, 3);
        rm_wrptr(dst, 4, rm_pool);
        rm_wrptr(dst, 8, rm_pool + 0x34);
        rm_wrptr(dst, 0xC, rm_pool + 0x68);
        return 0;
    }
    if (va == 0x4C623Cu)
        rm_proj++;
    if (va == 0x4E813Cu)
        return a->eax | 0x10000;
    if (va == 0x4D9084u)
        return 0xABC;
    if (va == 0x4D6884u)
        rm_lights++;
    if (va == 0x4D638Cu)
        rm_draws++;
    if (va == 0x4D7950u) {
        expect_u("mesh136 d3d context", (uint32_t)a->eax,
                 (uint32_t)(uintptr_t)rm_a0);
        rm_draw2++;
    }
    if (va == 0x4D6F40u || va == 0x4D6E10u) {
        tex_wr32(rm_state, 0x11C, 4);
        return 1;
    }
    if (va == 0x4D7270u)
        return 1;
    return 0;
}
static const ow_render_ops rm_ops = { rm_regs };

static void rm_reset(void)
{
    memset(rm_state, 0, sizeof rm_state);
    memset(rm_pool, 0, sizeof rm_pool);
    memset(rm_texs, 0, sizeof rm_texs);
    memset(rm_a0, 0, sizeof rm_a0);
    memset(rm_ctx, 0, sizeof rm_ctx);
    memset(rm_meshes, 0, sizeof rm_meshes);
    memset(rm_rec, 0, sizeof rm_rec);
    memset(rm_obj5, 0, sizeof rm_obj5);
    memset(rm_norms, 0, sizeof rm_norms);
    memset(rm_poly, 0, sizeof rm_poly);
    memset(rm_pix, 0, sizeof rm_pix);
    memset(rm_pal, 0, sizeof rm_pal);
    tex_wr32(rm_a0, 0x8008, 0x1234);
    tex_wr32(rm_ctx, 0, 100);
    tex_wr32(rm_ctx, 8, 50);
    rm_ping = rm_pong = NULL;
    rm_flags_v = 0;
    rm_v1f0 = rm_v1d4 = rm_v1dc = 0;
    rm_d3d_v = 0;
    rm_clips = rm_draws = rm_draw2 = rm_proj = rm_binds = 0;
    rm_gate_mode = rm_lights = 0;
    RG.state = rm_state;
    RG.pool = rm_pool;
    RG.textures = rm_texs;
    RG.ping = &rm_ping;
    RG.pong = &rm_pong;
    RG.flags = &rm_flags_v;
    RG.clip_range = &rm_clip;
    RG.fog_colour = &rm_fog;
    RG.f_52d414 = &rm_f414;
    RG.v_52d410 = &rm_v410;
    RG.v_52d1ec = &rm_v1ec;
    RG.v_52d1f0 = &rm_v1f0;
    RG.v_52d1d4 = &rm_v1d4;
    RG.v_52d1dc = &rm_v1dc;
    RG.f_52d1e0 = &rm_f1e0;
    RG.v_52d2a0 = &rm_v2a0;
    RG.k868 = &rm_k868;
    RG.k870 = &rm_k870;
    RG.k878 = &rm_k878;
    RG.k880 = &rm_k880;
    /* one mesh entry -> rec -> one polygon */
    rm_wrptr(rm_meshes, 0, rm_rec);
    tex_wr32(rm_meshes, 4, 1);
    rm_wrptr(rm_meshes, 0x14, rm_obj5);
    tex_wr32(rm_meshes, 0x18, 5);
    tex_wr32(rm_rec, 2, 0x1C00);
    rm_wrptr(rm_rec, 4, rm_norms);
    rm_wrptr(rm_rec, 0xC, rm_poly);
    tex_wr32(rm_rec, 0x10, 1);
    /* polygon: tri, textured, backface sum -1 */
    rm_poly[0] = 3;
    tex_wr32(rm_poly, 2, 0x10);
    tex_wr32(rm_poly, 0xC, 0xFFFF);
    tex_wr32(rm_poly, 0x10, 0x30000);
    tex_wr32(rm_poly, 0x18, 0x00020001);
    tex_wr32(rm_poly, 0x18 + 4, 0x00040003);
    tex_wr32(rm_poly, 0x18 + 8, 0x00060005);
    tex_wr32(rm_poly, 0x18 + 0xC, 0x2002);
    /* texture 2: pix[2]=9 -> pal word */
    rm_wrptr(rm_texs, 2 * 0x30, rm_pix);
    rm_wrptr(rm_texs, 2 * 0x30 + 0xC, rm_pal);
    rm_pix[2] = 9;
    tex_wr32(rm_pal, 9 * 2, 0x1234);
}

static float rm_stflt(size_t at)
{
    float v;
    memcpy(&v, rm_state + at, 4);
    return v;
}

static void mesh136_cases(void)
{
    /* count 0: prologue only */
    rm_reset();
    expect_i("mesh136 none ret",
             ow_render_mesh(rm_a0, rm_meshes, 0, rm_texs, 0,
                            &RG, &rm_ops),
             0x1234);
    expect_i("mesh136 none d5c",
             (int32_t)tex_rd32(rm_state, 0x3C), 50);
    expect_i("mesh136 none d60",
             (int32_t)tex_rd32(rm_state, 0x40), 34);
    expect_i("mesh136 none d38",
             (int32_t)rm_stflt(0x18), 50);
    expect_u("mesh136 none save", tex_rd32(rm_a0, 0x8008),
             0x1234u);

    /* one textured tri through to the software draw */
    rm_reset();
    expect_i("mesh136 tri ret",
             ow_render_mesh(rm_a0, rm_meshes, 1, rm_texs, 0,
                            &RG, &rm_ops),
             0x1234);
    expect_i("mesh136 tri binds", rm_binds, 1);
    expect_i("mesh136 tri clips", rm_clips, 6);
    expect_i("mesh136 tri proj", rm_proj, 3);
    expect_i("mesh136 tri draw", rm_draws, 1);
    expect_i("mesh136 tri d3d draw", rm_draw2, 0);
    expect_i("mesh136 tri depth",
             (int32_t)tex_rd32(rm_state, 0x94), 3);
    expect_i("mesh136 tri dd8",
             (int32_t)tex_rd32(rm_state, 0xB8), 2);
    expect_i("mesh136 tri fogcol",
             (int32_t)tex_rd32(rm_state, 0x90), 0xF06);
    expect_i("mesh136 tri vtx u",
             (int32_t)rm_stflt(0x120 - 0x120), 0);
    {
        float u;
        memcpy(&u, rm_pool + 0xC, 4);
        expect_i("mesh136 tri pool u", (int32_t)u, 0x1800);
    }

    /* The same clipped triangle must go to exactly one renderer.
     * 0x4E729C returns its decision in AL. Ignore the upper bytes. */
    rm_reset();
    rm_d3d_v = 0x1201;
    expect_i("mesh136 d3d ret",
             ow_render_mesh(rm_a0, rm_meshes, 1, rm_texs, 0,
                            &RG, &rm_ops),
             0x1234);
    expect_i("mesh136 d3d clips", rm_clips, 6);
    expect_i("mesh136 d3d software draws", rm_draws, 0);
    expect_i("mesh136 d3d draws", rm_draw2, 1);
    expect_u("mesh136 d3d save", tex_rd32(rm_a0, 0x8008), 0x1234);

    rm_reset();
    rm_d3d_v = 0x1200;
    (void)ow_render_mesh(rm_a0, rm_meshes, 1, rm_texs, 0,
                         &RG, &rm_ops);
    expect_i("mesh136 zero AL software draws", rm_draws, 1);
    expect_i("mesh136 zero AL d3d draws", rm_draw2, 0);

    /* Both sprite helpers expand the command to a quad before clipping. */
    {
        int kind;
        for (kind = 0; kind < 2; kind++) {
            rm_reset();
            rm_poly[0] = 4;
            tex_wr32(rm_poly, 0x18 + 0xC, 0x00080007);
            tex_wr32(rm_poly, 0x18 + 0x10, 0x2002);
            tex_wr32(rm_poly, 0x10, (uint32_t)kind << 16);
            (void)ow_render_mesh(rm_a0, rm_meshes, 1, rm_texs, 0,
                                 &RG, &rm_ops);
            expect_i("mesh136 sprite clips", rm_clips, 6);
        }
    }
    /* backface: sum +1 skips the polygon */
    rm_reset();
    tex_wr32(rm_poly, 0xC, 1);
    (void)ow_render_mesh(rm_a0, rm_meshes, 1, rm_texs, 0,
                         &RG, &rm_ops);
    expect_i("mesh136 back clips", rm_clips, 0);
    expect_i("mesh136 back draw", rm_draws, 0);

    /* type gate: equal + no flag skips the mesh */
    rm_reset();
    rm_gate_mode = 1;
    (void)ow_render_mesh(rm_a0, rm_meshes, 1, rm_texs, 0,
                         &RG, &rm_ops);
    expect_i("mesh136 gate clips", rm_clips, 0);
    expect_i("mesh136 gate draw", rm_draws, 0);
}

/* batch 137: render_hierarchy over scripted fakes */
static uint8_t hr_work[0x8000], hr_draws[0x8000],
    hr_dptrs[0x2000], hr_mat[4][0x5000], hr_obj[0x100];
static uint8_t hr_n1[0x80], hr_n2[0x80], hr_n3[0x80],
    hr_n4[0x80], hr_band[2][0x20], hr_zone[0x80];
static int32_t hr_stack_n, hr_draw_n, hr_depth, hr_cnt24,
    hr_lodsh, hr_m48, hr_m50, hr_rshift, hr_loddiv = 1,
    hr_b220;
static ow_hierarchy_globals HG;
static int hr_vis = 1, hr_viscalls;

static int32_t hr_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4DE950u) {
        hr_viscalls++;
        return hr_vis;
    }
    if (va == 0x4C6610u) {
        memcpy((void *)(uintptr_t)a->ebx,
               (const void *)(uintptr_t)a->edx, 0xC);
        return 0;
    }
    return 0;
}
static const ow_render_ops hr_ops = { hr_regs };

static void hr_reset(void)
{
    memset(hr_work, 0, sizeof hr_work);
    memset(hr_draws, 0, sizeof hr_draws);
    memset(hr_dptrs, 0, sizeof hr_dptrs);
    memset(hr_mat, 0, sizeof hr_mat);
    memset(hr_obj, 0, sizeof hr_obj);
    memset(hr_n1, 0, sizeof hr_n1);
    memset(hr_n2, 0, sizeof hr_n2);
    memset(hr_n3, 0, sizeof hr_n3);
    memset(hr_n4, 0, sizeof hr_n4);
    memset(hr_band, 0, sizeof hr_band);
    memset(hr_zone, 0, sizeof hr_zone);
    hr_stack_n = hr_draw_n = hr_depth = hr_cnt24 = 0;
    hr_lodsh = hr_m48 = hr_m50 = hr_rshift = hr_b220 = 0;
    hr_loddiv = 1;
    hr_vis = 1;
    hr_viscalls = 0;
    HG.work = hr_work;
    HG.draws = hr_draws;
    HG.depth_ptrs = hr_dptrs;
    HG.mat_a = hr_mat[0];
    HG.mat_b = hr_mat[1];
    HG.mat_c = hr_mat[2];
    HG.mat_d = hr_mat[3];
    HG.stack_n = &hr_stack_n;
    HG.draw_n = &hr_draw_n;
    HG.depth = &hr_depth;
    HG.counter24 = &hr_cnt24;
    HG.lod_shift = &hr_lodsh;
    HG.mode48 = &hr_m48;
    HG.mode50 = &hr_m50;
    HG.render_shift = &hr_rshift;
    HG.lod_divisor = &hr_loddiv;
    HG.byte220 = &hr_b220;
    tex_wr32(hr_obj, 0x18, 10);
    tex_wr32(hr_obj, 0x1C, 20);
    tex_wr32(hr_obj, 0x20, 30);
}

static void hier137_cases(void)
{
    /* group of two meshes: LIFO draw order */
    hr_reset();
    hr_n1[0] = 1;
    hr_n1[0x14] = 2;
    rm_wrptr(hr_n1, 0x18, hr_n2);
    rm_wrptr(hr_n1, 0x1C, hr_n3);
    expect_i("hier137 grp ret",
             ow_render_hierarchy(hr_obj, hr_n1, &HG,
                                 &hr_ops),
             0);
    expect_i("hier137 grp draws", hr_draw_n, 2);
    expect_i("hier137 grp drained", hr_stack_n, -1);
    expect_u("hier137 grp first", tex_rd32(hr_draws, 0),
             (uint32_t)(uintptr_t)hr_n3);
    expect_u("hier137 grp second",
             tex_rd32(hr_draws, 0x20),
             (uint32_t)(uintptr_t)hr_n2);
    expect_u("hier137 grp obj",
             tex_rd32(hr_draws, 0x14),
             (uint32_t)(uintptr_t)hr_obj);
    expect_i("hier137 grp posx",
             (int32_t)tex_rd32(hr_draws, 4), 10);

    /* translate accumulates into the child draw */
    hr_reset();
    hr_n1[0] = 4;
    hr_n1[0x12] = 1;
    tex_wr32(hr_n1, 4, 100);
    tex_wr32(hr_n1, 8, 200);
    tex_wr32(hr_n1, 0xC, 300);
    rm_wrptr(hr_n1, 0x14, hr_n2);
    (void)ow_render_hierarchy(hr_obj, hr_n1, &HG, &hr_ops);
    expect_i("hier137 tr draws", hr_draw_n, 1);
    expect_i("hier137 tr posx",
             (int32_t)tex_rd32(hr_draws, 4), 110);
    expect_i("hier137 tr posz",
             (int32_t)tex_rd32(hr_draws, 0xC), 330);
    expect_i("hier137 tr cnt24", hr_cnt24, 1);

    /* LOD picks the matching band */
    hr_reset();
    tex_wr32(hr_obj, 0x18, 0);
    tex_wr32(hr_obj, 0x1C, 0);
    tex_wr32(hr_obj, 0x20, 0);
    hr_n1[0] = 2;
    tex_wr32(hr_n1, 0x10, 2);
    rm_wrptr(hr_n1, 0x14, hr_band[0]);
    rm_wrptr(hr_n1, 0x18, hr_band[1]);
    tex_wr32(hr_band[0], 0, 200);
    tex_wr32(hr_band[0], 4, 100);
    rm_wrptr(hr_band[0], 8, hr_n2);
    tex_wr32(hr_band[1], 0, 50);
    rm_wrptr(hr_band[1], 8, hr_n3);
    (void)ow_render_hierarchy(hr_obj, hr_n1, &HG, &hr_ops);
    expect_i("hier137 lod draws", hr_draw_n, 1);
    expect_u("hier137 lod node", tex_rd32(hr_draws, 0),
             (uint32_t)(uintptr_t)hr_n3);

    /* scale shifts the position left */
    hr_reset();
    tex_wr32(hr_obj, 0x18, 3);
    tex_wr32(hr_obj, 0x1C, 4);
    tex_wr32(hr_obj, 0x20, 5);
    hr_n1[0] = 0xC;
    tex_wr32(hr_n1, 4, 1);
    tex_wr32(hr_n1, 6, 1);
    rm_wrptr(hr_n1, 8, hr_n2);
    (void)ow_render_hierarchy(hr_obj, hr_n1, &HG, &hr_ops);
    expect_i("hier137 scale draws", hr_draw_n, 1);
    expect_i("hier137 scale posx",
             (int32_t)tex_rd32(hr_draws, 4), 6);
    expect_i("hier137 scale shift",
             (int32_t)tex_rd32(hr_draws, 0x10), 1);

    /* zone: outside child when a plane test hits */
    hr_reset();
    tex_wr32(hr_obj, 0x18, 5);
    tex_wr32(hr_obj, 0x1C, 5);
    tex_wr32(hr_obj, 0x20, 5);
    hr_n1[0] = 0xB;
    hr_n1[6] = 1;
    rm_wrptr(hr_n1, 8, hr_n2);
    rm_wrptr(hr_n1, 0xC, hr_n3);
    rm_wrptr(hr_n1, 0x10, hr_zone);
    hr_zone[0] = 3;
    tex_wr32(hr_zone, 0x28, 10);
    tex_wr32(hr_zone, 0x2C, 10);
    tex_wr32(hr_zone, 0x30, 10);
    (void)ow_render_hierarchy(hr_obj, hr_n1, &HG, &hr_ops);
    expect_i("hier137 zone out draws", hr_draw_n, 1);
    expect_u("hier137 zone out node",
             tex_rd32(hr_draws, 0),
             (uint32_t)(uintptr_t)hr_n3);

    /* zone: inside child when no plane test hits */
    hr_reset();
    tex_wr32(hr_obj, 0x18, 5);
    tex_wr32(hr_obj, 0x1C, 5);
    tex_wr32(hr_obj, 0x20, 5);
    hr_n1[0] = 0xB;
    hr_n1[6] = 1;
    rm_wrptr(hr_n1, 8, hr_n2);
    rm_wrptr(hr_n1, 0xC, hr_n3);
    rm_wrptr(hr_n1, 0x10, hr_zone);
    hr_zone[0] = 3;
    tex_wr32(hr_zone, 0x28, 1);
    tex_wr32(hr_zone, 0x2C, 1);
    tex_wr32(hr_zone, 0x30, 1);
    (void)ow_render_hierarchy(hr_obj, hr_n1, &HG, &hr_ops);
    expect_u("hier137 zone in node",
             tex_rd32(hr_draws, 0),
             (uint32_t)(uintptr_t)hr_n2);
}

/* Record the surface used at each step. The fake handles 1, 2 and 3
 * stand for primary, attached back buffer and render target. */
static char present_seq[32];
static unsigned present_n;
static int32_t present_before, present_copy, present_flip_result;
static void *present_rect;
static uint8_t present_obj[0x98];

static void present_log(char op)
{
    if (present_n + 1 < sizeof present_seq) {
        present_seq[present_n++] = op;
        present_seq[present_n] = 0;
    }
}

static int32_t present_lost(void *surf)
{
    present_log(surf == (void *)1 ? 'L' : '?');
    return present_before;
}

static int32_t present_restore(void *surf)
{
    present_log(surf == (void *)1 ? 'P' : surf == (void *)3 ? 'T' : '?');
    return surf == (void *)1 ? -1 : -2;
}

static int32_t present_fit(uint32_t addr, ow_cb_args *args)
{
    (void)args;
    present_log(addr == 0x4D4024 ? 'D' : '?');
    return 30;
}

static int32_t present_blt(void *dst, const void *dr, void *src,
                            const void *sr, int32_t flags, const void *fx)
{
    if (src != (void *)3 || sr || fx || flags != 0x01000000 ||
        dr != present_rect)
        present_log('?');
    present_log(dst == (void *)1 ? 'B' : dst == (void *)2 ? 'A' : '?');
    return present_copy;
}

static int32_t present_flip(void *surf, void *override, int32_t flags)
{
    present_log(surf == (void *)1 && !override && flags == 1 ? 'F' : '?');
    return present_flip_result;
}

static int32_t present_drop(void *surf)
{
    present_log(surf == (void *)1 ? 'p' : surf == (void *)3 ? 't' :
                surf == (void *)4 ? 'c' : '?');
    return surf == (void *)1 ? present_before : 8;
}

static int32_t present_get_clip(void *surf, void *slot)
{
    (void)slot;
    present_log(surf == (void *)1 ? 'G' : '?');
    return 0;
}

static int32_t present_set_clip(void *surf, void *clip)
{
    present_log(surf == (void *)1 && !clip ? 'S' : '?');
    return -5;
}

static int fill_calls;
static const int32_t *fill_expected_rect;
static uint32_t fill_pixel;

static int32_t fill_blt(void *dst, const void *dr, void *src,
                        const void *sr, int32_t flags, const void *fx)
{
    uint8_t want[0x64];
    ++fill_calls;
    memset(want, 0, sizeof want);
    wr32(want, 0, 0x64);
    wr32(want, 0x50, fill_pixel);
    expect_i("fill destination", dst == (void *)3, 1);
    expect_i("fill no source", !src && !sr, 1);
    expect_i("fill flags", flags, 0x01000400);
    expect_i("fill fx bytes", fx && !memcmp(fx, want, sizeof want), 1);
    if (fill_expected_rect)
        expect_i("fill view rect", dr && !memcmp(dr, fill_expected_rect, 16), 1);
    else
        expect_i("fill full surface", dr == NULL, 1);
    return -51;
}

static int node_draw_count, node_draw_first, node_draw_second;

static int32_t node_regs(uint32_t va, ow_cb_args *a)
{
    (void)a;
    if (va != 0x4C65D9u)
        expect_u("node random VA", va, 0x4C65D9u);
    return node_draw_count++ ? node_draw_second : node_draw_first;
}

static int32_t view_setup_call(uint32_t va, int32_t index, const int32_t args[6])
{
    int i;
    expect_u("view setup target", va, 0x4E1498);
    expect_i("view setup index", index, 1);
    for (i = 0; i < 6; ++i)
        expect_i("view setup argument", args[i], i + 1);
    return -31;
}

static int effects_matrices, effects_lights;

static int32_t effects_regs(uint32_t va, ow_cb_args *a)
{
    uint8_t *src = (uint8_t *)(uintptr_t)a->eax;
    uint8_t *dst = (uint8_t *)(uintptr_t)a->edx;
    if (va == 0x4C5DB0) {
        ++effects_matrices;
        wr32(dst, 0, rd32(src, 0) & 0xFFFF);
    } else if (va == 0x4CCA30) {
        expect_i("retire part", a->edx, 0);
        wr32(src, 0xC, a->edx);
    } else if (va == 0x4C6084) {
        ++effects_lights;
        memcpy(dst, src, 12); /* inject the three camera-space floats */
    } else {
        expect_u("unexpected effect call", va, 0);
    }
    return 0;
}

static void effects_cases(void)
{
    static const ow_render_ops ops = { effects_regs };
    static const ow_screen_load_ops setup = { NULL, NULL, view_setup_call };
    static uint8_t parts[8 * 0x24], groups[4 * 0x2B0], obj[0xF8];
    static uint8_t lights[16 * 0x7C];
    uint8_t *p = parts + 7 * 0x24, *g = groups + 3 * 0x2B0;
    uint8_t *last = lights + 15 * 0x7C;
    int32_t modes[2 * 37], *args = modes + 37 + 0x74 / 4;
    int32_t i, visible = 99, enabled = 0;
    float scale = 0.5f;
    for (i = 0; i < 6; ++i)
        args[i] = i + 1;
    expect_i("view setup skip", ow_view_setup(2, NULL, NULL, NULL), 2);
    expect_i("view setup result", ow_view_setup(1, args, (uint8_t *)modes,
                                                &setup), -31);
    expect_i("view clear first", args[2], 0);
    expect_i("view clear second", args[3], 0);
    expect_i("view clear bounded", args[4], 5);

    wr32(p, 0, 3);
    wr32(p, 8, 1);
    lt_wri16(p, 0xC, 5);
    wr32(p, 0x14, (uint32_t)(uintptr_t)obj);
    wr32(p, 0x18, 1);
    wr32(obj, 0xC, 1);
    lt_wri16(obj, 0xE4, -1);
    wr32(obj, 0xEC, 0xFFFFFFFFu);
    wr32(g, 0, 1);
    wr32(g, 4, 9);
    wr32(g, 0xC, 0xFFFFFFFFu);
    wr32(g, 0x6C, 7);
    wr32(g, 0xCC, 3);
    wr32(g, 0x17C, 100);
    lt_wri16(g, 0x130, 2);
    lt_wri16(g, 0x132, -1);
    expect_i("part effects EAX", ow_part_effects(parts, groups, &ops), 4);
    expect_i("part matrix calls", effects_matrices, 9);
    expect_u("part wrapped angle", rd32(obj, 0xB4), 4);
    expect_u("part wrapped position", rd32(obj, 0xEC), 2);
    expect_u("part gravity", rd32(p, 8), 0xFFFFFFFFu);
    expect_u("part age equals limit", rd32(p, 0x18), 1);
    expect_u("group cleared", rd32(g, 0) | rd32(g, 4), 0);
    expect_u("group age once", rd32(g, 8), 1);
    expect_u("group last velocity", rd32(g, 0x6C), 5);
    expect_u("group last position", rd32(g, 0xCC), 10);
    expect_u("group last world", rd32(g, 0x12C), 110);
    expect_u("group rotation", rd32(g, 0x138), 0xFFF80010u);
    expect_u("group last matrix", rd32(g, 0x140), 16);
    (void)ow_part_effects(parts, groups, &ops);
    expect_u("part retired", rd32(obj, 0xC) | rd32(p, 0x18), 0);
    expect_u("part final age", rd32(p, 0x1C), 2);
    expect_i("group no revisit", effects_matrices, 10);

    ow_prepare_lights(lights, &visible, &enabled, &scale, &ops);
    expect_i("disabled light reset", visible, 0);
    expect_u("disabled lights intact", rd32(lights, 0xC), 0);
    enabled = 1;
    wr32(lights, 4, 2);
    wr32(lights, 8, 1);
    wr32(last, 4, 1);
    wr32(last, 8, 1);
    lt_wrf(last, 0x14, -5.5f);
    lt_wrf(last, 0x18, 3.75f);
    lt_wrf(last, 0x1C, 2.0f);
    lt_wrf(last, 0x6C, 1.75f);
    ow_prepare_lights(lights, &visible, &enabled, &scale, &ops);
    expect_i("light exact enables", effects_lights, 1);
    expect_u("light default flag", rd32(lights, 0xC), 1);
    expect_i("light boundary inside", visible, 1);
    expect_i("light x chop", (int32_t)rd32(last, 0x20), -5);
    expect_i("light y chop", (int32_t)rd32(last, 0x24), 3);
    expect_u("light z chop", rd32(last, 0x28), 2);
    expect_u("light scaled x", rd32(last, 0x54), 0xC0300000u);
    expect_u("light scaled y", rd32(last, 0x58), 0x3FF00000u);
    expect_u("light scaled z", rd32(last, 0x5C), 0x3F800000u);
    lt_wrf(last, 0x18, -6.0f);
    ow_prepare_lights(lights, &visible, &enabled, &scale, &ops);
    expect_i("light outside y", visible, 0);
    expect_u("light rejected", rd32(last, 0xC), 0);
    lights[0] = 1;
    wr32(lights, 4, 1);
    lt_wrf(last, 0x1C, -9.0f);
    ow_prepare_lights(lights, &visible, &enabled, &scale, &ops);
    expect_i("type one stays visible", visible, 1);
    expect_u("light behind", rd32(last, 0xC), 0);
}

static struct {
    uint8_t state[0x244], control[0x24], draws[0x80], a[0x30], b[5 * 0x30];
    uint8_t root[0x170], payload[0x6C], mesh[0x170], list[3][0x170];
    uint8_t switches[3][0x20];
    int pass, roots, transforms, dispatches, updates;
} collect;

static int32_t collect_regs(uint32_t va, ow_cb_args *a)
{
    uint8_t *s = collect.state;
    switch (va) {
    case 0x4D4E00:
        expect_u("collect reset tail", rd32(s, 0x3C), 0);
        return 77;
    case 0x4CC834:
        expect_u("collect initial control", rd32(collect.control, 0x10), 77);
        return (int32_t)(uintptr_t)collect.root;
    case 0x4E1AE4:
        expect_i("collect mesh index", a->eax, 1);
        return collect.pass ? (int32_t)(uintptr_t)collect.mesh : 0;
    case 0x4CC82C:
        expect_u("collect restored control", rd32(collect.control, 0x10), 33);
        expect_u("collect nonforced pass", rd32(s, 0x4C), 1);
        return collect.pass ? (int32_t)(uintptr_t)collect.list : 0;
    case 0x4CC630:
        ++collect.transforms;
        expect_i("collect forced mesh only", a->ebx, collect.transforms == 1);
        expect_i("collect matrix depth", a->edx,
                 (int32_t)(uintptr_t)(collect.b + 0x30 * (1 + collect.transforms)));
        if (a->eax == (int32_t)(uintptr_t)collect.list[2])
            lt_wri16(collect.list[2], 0x16A, 1);
        break;
    case 0x4CCB00:
        ++collect.dispatches;
        expect_i("collect callback code", a->edx, 19);
        expect_u("collect callback position", (uint32_t)a->ebx,
                 (uint32_t)a->eax + 0x18u);
        expect_i("collect callback node", a->ecx, a->eax);
        lt_wri16(collect.list[2], 0x16C, 101);
        wr32(collect.list[2], 0x160, 104);
        break;
    case 0x4DDB1C:
        ++collect.roots;
        expect_i("collect root order", a->edx, 100 + collect.roots);
        expect_u("collect LOD override", rd32(s, 0x40), collect.roots == 4 ? 8 : 0);
        wr32(s, 0x1C, collect.roots);
        break;
    case 0x4D4E58:
        expect_u("collect restored LOD", rd32(s, 0x40), 0);
        expect_u("collect mode reset", rd32(s, 0x4C), 0);
        expect_i("collect context", a->eax, 0x7890);
        expect_i("collect draw list", a->edx, (int32_t)(uintptr_t)collect.draws);
        expect_i("collect draw count", a->ebx, collect.pass ? 4 : 0);
        expect_i("collect mat A", a->ecx, (int32_t)(uintptr_t)collect.a);
        expect_i("collect mat B", a->stack[0], (int32_t)(uintptr_t)collect.b);
        return 91;
    case 0x4DEF30:
        ++collect.updates;
        expect_i("collect switch", a->eax, (int32_t)(uintptr_t)collect.switches[0]);
        break;
    default:
        expect_u("unexpected collect call", va, 0);
    }
    return 0;
}

static uint64_t collect_run(void)
{
    static const ow_render_ops ops = { collect_regs };
    collect.roots = collect.transforms = collect.dispatches = collect.updates = 0;
    memset(collect.state + 0x1C, 0x55, 0x24);
    return ow_render_collect(0x7890, 1, collect.state, collect.control,
                             collect.draws, collect.a, collect.b, &ops);
}

static void collect_cases(void)
{
    uint8_t *s = collect.state;
    uint64_t pair;
    int i;
    wr32(collect.control, 0x14, 33);
    pair = collect_run();
    expect_u("empty collect EAX", (uint32_t)pair, 91);
    expect_u("empty collect EDX", (uint32_t)(pair >> 32), 0x7890);
    collect.pass = 1;
    wr32(collect.root, 8, (uint32_t)(uintptr_t)collect.payload);
    wr32(collect.root, 0x160, 101);
    wr32(s, 0xA8, 102); /* twentieth optional root */
    wr32(collect.mesh, 0x160, 103);
    for (i = 0; i < 12; ++i)
        wr32(collect.payload, 0x3C + 4 * i, 71 + i);
    for (i = 0; i < 3; ++i) {
        uint8_t *p = collect.list[i];
        wr32(p, 0xC, i); /* disabled, rejected, then visible */
        wr32(p, 0x160, 999);
        wr32(p, 0x15C, 19);
        if (i < 2)
            wr32(p, 0x164, (uint32_t)(uintptr_t)collect.list[i + 1]);
        wr32(s, 0xAC + 4 * i, (uint32_t)(uintptr_t)collect.switches[i]);
        collect.switches[i][0x10] = 1;
    }
    collect.switches[1][0x11] = 1;
    collect.switches[2][0xA] = 9;
    wr32(s, 0x48, 1);
    wr32(s, 0x23C, 3);
    wr32(s, 0x240, 1);
    pair = collect_run();
    expect_u("collect depth incl rejected", rd32(s, 0x20), 4);
    expect_u("collect counted objects", rd32(s, 0x24), 2);
    expect_i("collect callback once", collect.dispatches, 1);
    expect_i("collect root matrix", !memcmp(collect.b, collect.payload + 0x3C, 0x30), 1);
    expect_i("collect extra matrix", !memcmp(collect.b + 0x30, collect.b, 0x30), 1);
    expect_i("collect mode updates", collect.updates, 1);
    expect_u("collect final count", (uint32_t)pair, 3);
    expect_u("collect marked EDX", (uint32_t)(pair >> 32),
             (uint32_t)(uintptr_t)(collect.switches[2] + 1));
    for (i = 0; i < 3; ++i) {
        expect_i("collect previous clear", collect.switches[i][0x10], 0);
        expect_i("collect current set", collect.switches[i][0x11], 1);
    }
    /* The second pass visits already-marked nodes and leaves EDX
     * pointing at the last node without adding the parity offset. */
    pair = collect_run();
    expect_i("collect repeat skips", collect.updates, 0);
    expect_u("collect skipped EDX", (uint32_t)(pair >> 32),
             (uint32_t)(uintptr_t)collect.switches[2]);
}

static void node_cases(void)
{
    static const ow_render_ops ops = { node_regs };
    static const uint8_t weighted[] = { 1, 1, 1, 1, 2, 2, 2, 3, 3, 4, 1 };
    static uint8_t n[0x20], child[0x10], tail[0x10];
    uint32_t np = (uint32_t)(uintptr_t)n;
    uint32_t cp = (uint32_t)(uintptr_t)child;
    uint32_t tp = (uint32_t)(uintptr_t)tail;
    uint64_t pair;
    size_t i;
    memset(n, 0, sizeof n);
    n[0] = 3;
    lt_wri16(n, 0x14, 4);
    lt_wri16(n, 0x16, 5);
    lt_wri16(n, 0x18, 0x1234);
    lt_wri16(n, 0x1A, 0x1235);
    node_draw_count = 0;
    pair = ow_node_delay(n, 1, &ops);
    expect_u("delay short EAX", (uint32_t)pair, 5);
    expect_u("delay short EDX", (uint32_t)(pair >> 32), 4);
    expect_u("delay low stored", rd32(n, 6) & 0xFFFF, 4);
    lt_wri16(n, 0xE, 3);
    expect_u("cycle equal limit", (uint32_t)ow_node_cycle(n, 1, &ops),
             (np & 0xFFFF0000u) | 1);
    lt_wri16(n, 0xE, -1);
    (void)ow_node_bounce(n, 2, &ops);
    expect_u("bounce timer wraps", rd32(n, 0xE) & 0xFFFF, 1);
    n[9] = 1;
    expect_i("cycle from zero", ow_node_cycle(n, 4, &ops), 1);
    expect_u("cycle clears timer", rd32(n, 0xE) & 0xFFFF, 0);
    child[0] = 9;
    child[6] = 5;
    wr32(n, 0x1C, cp);
    n[0x13] = 2;
    expect_i("cycle zero delay EAX", ow_node_cycle(n, 5, &ops), 0x1235);
    expect_i("cycle fired link", child[7], 4);
    expect_u("cycle inactive delay", rd32(n, 6) & 0xFFFF, 0x1234);
    n[5] = 2;
    n[0xD] = 1;
    expect_i("bounce to upper", ow_node_bounce(n, 0x1235, &ops), 1);
    expect_i("bounce reverse", n[0xD], 255);
    expect_i("bounce zero AL", ow_node_bounce(n, 5, &ops), 0x1200);
    expect_i("bounce forward", n[0xD], 1);
    expect_i("short delays no draw", node_draw_count, 0);

    lt_wri16(n, 0x14, 10);
    lt_wri16(n, 0x16, 12);
    node_draw_first = 5;
    pair = ow_node_delay(n, 2, &ops);
    expect_u("delay inclusive high", (uint32_t)pair, 12);
    expect_u("delay remainder", (uint32_t)(pair >> 32), 2);
    wr32(n, 0x1C, 0);
    n[0xB] = 5;
    node_draw_count = 0;
    node_draw_first = 7;
    node_draw_second = 4;
    expect_i("random delay return", ow_node_random(n, 13, &ops), 11);
    expect_i("random excludes last", n[0xC], 3);
    expect_i("random draw order", node_draw_count, 2);
    wr32(n, 0x1C, cp);
    node_draw_count = 0;
    node_draw_first = 4;
    expect_i("random link miss AL", ow_node_random(n, 12, &ops), 0x1200);
    expect_i("random inactive", node_draw_count, 1);

    wr32(n, 0x1C, 0);
    lt_wri16(n, 6, 1);
    lt_wri16(n, 0xE, 1);
    for (i = 0; i < sizeof weighted; ++i) {
        node_draw_count = 0;
        node_draw_first = (int)i;
        expect_i("weighted bucket", ow_node_weighted(n, 1, &ops), weighted[i]);
        expect_i("weighted one draw", node_draw_count, 1);
    }
    expect_u("weighted keeps delay", rd32(n, 6) & 0xFFFF, 1);
    expect_u("weighted timer runs", rd32(n, 0xE) & 0xFFFF, 12);
    n[0xB] = 1;
    expect_i("weighted invalid count", ow_node_weighted(n, 1, &ops), 0);

    pair = ow_node_command(child, 1, 0, &ops);
    expect_i("selector wraps", child[7], 0);
    expect_u("selector pre-wrap AH", (uint32_t)pair, (cp & ~0xFF00u) | 0x500);
    expect_u("selector EDX", (uint32_t)(pair >> 32), cp);
    pair = ow_node_command(child, 2, 0, &ops);
    expect_u("selector last AL", (uint32_t)pair, (cp & ~255u) | 4);
    wr32(n, 0x1C, cp);
    n[0xB] = 3;
    n[5] = 2;
    n[0x13] = 1;
    child[9] = 0;
    wr32(child, 0xC, tp);
    tail[0] = 7;
    pair = ow_node_command(n, 2, 0, &ops);
    expect_i("command last frame", n[0xC], 2);
    expect_u("command resets timer", rd32(n, 0xE) & 0xFFFF, 0);
    expect_u("command chain EAX", (uint32_t)pair, tp);
    expect_u("command chain EDX", (uint32_t)(pair >> 32), 7);
    n[5] = 1;
    (void)ow_node_command(n, 0, 0, &ops);
    pair = ow_node_command(n, 1, 0, &ops);
    expect_i("advance fires link once", child[7], 1);
    expect_u("advance EAX", (uint32_t)pair, 1);
    expect_u("advance EDX", (uint32_t)(pair >> 32), np);
}

static void fill_cases(void)
{
    static const int32_t expected[4] = { -3, 5, 0, 8 };
    static const uint32_t pixels[3] = { 0x7E07, 0xFC07, 0 };
    int32_t map[(0x9C + 3 * 0x94) / 4], rect[4];
    uint8_t *views = (uint8_t *)map;
    uint8_t *mode = views + 0x9C + 2 * 0x94;
    uint8_t obj[0x18];
    ow_d3d_ops ops = d3d_test_ops;
    int i;
    ops.surface_blt = fill_blt;
    memset(map, 0, sizeof map);
    memset(obj, 0, sizeof obj);
    map[1] = 2;
    wr32(mode, 0, 10);
    wr32(mode, 4, 14);
    lt_wrf(mode, 0x18, -0.375f);
    lt_wrf(mode, 0x1C, 0.375f);
    lt_wrf(mode, 0x20, 0.25f);
    lt_wrf(mode, 0x24, 0.25f);
    /* L=chop(-3.75), R=chop(L+2.5). Chopping the width first
     * or keeping an unrounded left coordinate would give -1. */
    expect_i("view null output", ow_view_rect(7, NULL, NULL), 7);
    expect_i("view mode times 37", ow_view_rect(1, rect, views), 74);
    expect_i("view chopped edges", !memcmp(rect, expected, sizeof rect), 1);
    wr32(views, 0x80, 0x112233FFu);
    wr32(views, 0x84, 0x44556681u);
    wr32(views, 0x88, 0x7788993Au);
    expect_u("fog component bytes", ow_fog_rgb(views + 0x80), 0xFF813Au);
    fill_calls = 0;
    expect_u("fill missing surface",
             (uint32_t)ow_display_fill_rect(obj, rect, NULL, 0, &ops),
             0x80004005u);
    expect_i("fill no blit", fill_calls, 0);
    wr32(obj, 0x14, 3);
    fill_expected_rect = expected;
    for (i = 0; i < 3; ++i) {
        fill_pixel = pixels[i];
        expect_i("fill result",
                 ow_display_fill_view(1, obj, views, (uint8_t)i, &ops), -51);
    }
    fill_expected_rect = NULL;
    fill_pixel = pixels[0];
    expect_i("full result", ow_display_fill_rect(obj, NULL, views + 0x80,
                                               0, &ops), -51);
    expect_i("fill call count", fill_calls, 4);

    mode = views + 0x9C;
    wr32(mode, 0, 0x40000000);
    wr32(mode, 4, (uint32_t)-9);
    lt_wrf(mode, 0x18, 2.0f);
    lt_wrf(mode, 0x1C, 0.5f);
    (void)ow_view_rect(0, rect, views);
    expect_u("view indefinite", (uint32_t)rect[0], 0x80000000u);
    expect_i("view signed height", rect[1], -4);

    /* The first output selects mode 2. Subsequent scales change,
     * while width and height still come from the original mode. */
    wr32(mode, 0, 8);
    wr32(mode, 4, 12);
    lt_wrf(mode, 0x18, 0.25f);
    expect_i("view reloaded mode", ow_view_rect(0, map, views), 74);
    expect_i("view alias left", map[0], 2);
    expect_i("view alias top", map[1], 4);
    expect_i("view alias right", map[2], 4);
    expect_i("view alias bottom", map[3], 7);
}

static void present_cases(void)
{
    static const char * const routes[2][6] = {
        { "LB", "LB", "L", "LB", "LB", "L" },
        { "LB", "LB", "L", "LAF", "LF", "L" }
    };
    const int32_t lost = (int32_t)0x887601C2u;
    uint8_t *obj = present_obj;
    ow_d3d_ops ops = d3d_test_ops;
    int32_t d3d = 0, flip, mode, expected;
    uint32_t count = 5;
    ops.surface_blt = present_blt;
    ops.surface_flip = present_flip;
    ops.surface_is_lost = present_lost;
    ops.surface_restore = present_restore;
    ops.call_regs = present_fit;
    ops.release = present_drop;
    ops.surface_set_clipper = present_set_clip;
    ops.surface_get_clipper = present_get_clip;
    memset(obj, 0, sizeof present_obj);
    present_n = 0;
    expect_i("empty frame", ow_display_present(obj, 77, &d3d, &ops), 0);
    expect_i("empty restore EDX", ow_display_restore(obj, -12, &d3d, &ops), -12);
    expect_i("empty release ESI",
             ow_display_release_surfaces(obj, 0, 77, &count, &ops), 77);
    expect_i("empty no COM", present_n, 0);
    wr32(obj, 0x0C, 1);
    wr32(obj, 0x10, 2);
    wr32(obj, 0x14, 3);
    present_before = -9;
    present_copy = 31;
    present_flip_result = 32;
    for (flip = 0; flip < 2; ++flip) {
        wr32(obj, 0x6C, flip ? 0x100 : 0);
        for (mode = 0; mode < 6; ++mode) {
            present_n = 0;
            obj[0x74] = mode == 5 ? 255 : (uint8_t)mode;
            present_rect = mode == 0 ? obj + 0x78 : NULL;
            expected = mode == 2 || mode == 5 ? 77 :
                       flip && mode >= 3 ? 32 : 31;
            expect_i("present return",
                     ow_display_present(obj, 77, &d3d, &ops), expected);
            expect_str("present order", present_seq, routes[flip][mode]);
        }
    }
    obj[0x74] = 3;
    present_before = present_copy = lost;
    present_n = 0;
    d3d = 0x100;
    expect_i("pre-restore then flip",
             ow_display_present(obj, 77, &d3d, &ops), 32);
    expect_str("ignore lost staging blit", present_seq, "LPTDAF");
    present_flip_result = lost;
    present_n = 0;
    expect_i("retain lost flip", ow_display_present(obj, 77, &d3d, &ops), lost);
    expect_str("restore twice", present_seq, "LPTDAFPTD");
    present_before = 0;
    present_n = 0;
    obj[0x74] = 2;
    expect_i("skip checks ESI", ow_display_present(obj, lost, &d3d, &ops), lost);
    expect_str("skip restore", present_seq, "LPTD");
    present_n = 0;
    expect_i("fit result", ow_display_restore(obj, 5, &d3d, &ops), 30);
    d3d = 0;
    expect_i("last restore", ow_display_restore(obj, 5, &d3d, &ops), -2);
    wr32(obj, 0x14, 2);
    expect_i("alias restore", ow_display_restore(obj, 5, &d3d, &ops), -1);
    expect_str("skip attached buffer", present_seq, "PTDPTP");
    wr32(obj, 0x20, 4);
    present_n = 0;
    present_before = 9;
    expect_i("refs remain",
             ow_display_release_surfaces(obj, 0, 0, &count, &ops), 9);
    expect_str("detach then release", present_seq, "GScp");
    expect_i("clip cleared", rd32(obj, 0x20), 0);
    expect_i("alias retained", rd32(obj, 0x14), 2);
    expect_i("release one", count, 4);
    present_n = 0;
    present_before = 0;
    wr32(obj, 0x14, 3);
    expect_i("last ref", ow_display_release_surfaces(obj, 9, 0, &count, &ops), 0);
    expect_str("target before primary", present_seq, "GStp");
    expect_i("clear triple", rd32(obj, 12) | rd32(obj, 16) | rd32(obj, 20), 0);
    expect_i("release two", count, 2);
}

/* Scene dispatch through the real cores with fake game and COM calls. */
static uint8_t scene_obj[0x50];
static uint32_t scene_steps[8], scene_toggle, scene_before;
static uint16_t scene_mask[2], scene_seen;
static int32_t scene_mode, scene_565;
static int scene_n;

static void scene_step(uint32_t va)
{
    if (scene_n < 8)
        scene_steps[scene_n] = va;
    scene_n++;
}

static int32_t scene_light(void *dev, int32_t state, int32_t value)
{
    scene_step(0x64);
    expect_u("scene light dev", (uint32_t)(uintptr_t)dev, 0x1111);
    expect_i("scene light state", state, 1);
    expect_u("scene material handle", (uint32_t)value, 0x87654321u);
    wr32(scene_obj, 0x28, 0x2222);
    return -7;
}

static int32_t scene_begin(void *dev)
{
    scene_step(0x28);
    expect_u("scene device reloaded", (uint32_t)(uintptr_t)dev,
             0x2222);
    return -8;
}

static int32_t scene_end(void *dev)
{
    scene_step(0x2C);
    expect_u("scene end dev", (uint32_t)(uintptr_t)dev, 0x3333);
    return -9;
}

static const ow_scene_ops scene_com = {
    scene_light, scene_begin, scene_end
};

static int32_t scene_regs(uint32_t va, ow_cb_args *a);
static const ow_render_ops scene_ops = { scene_regs };

static int32_t scene_regs(uint32_t va, ow_cb_args *a)
{
    scene_step(va);
    switch (va) {
    case 0x4F0A24:
        return scene_mode;
    case 0x4F0A58:
    case 0x4F0A7C:
        expect_u("scene display EAX", (uint32_t)a->eax,
                 (uint32_t)(uintptr_t)scene_obj);
        if (va == 0x4F0A58)
            return ow_d3d_begin_scene(scene_obj, &scene_com);
        return ow_d3d_end_scene(scene_obj, &scene_com);
    case 0x4F9F98:
        expect_i("scene software EDX", a->edx, 0);
        return ow_sw_begin_scene(scene_mask, &scene_toggle,
                                 &scene_ops);
    case 0x4E7C28:
        return scene_565;
    case 0x4F97D4:
        scene_seen = scene_mask[0];
        scene_before = scene_toggle;
        if (scene_before == 0)
            scene_toggle = 0x12345678u;
        return 73;
    default:
        expect_u("unexpected scene call", va, 0);
        return -1;
    }
}

static void scene_cases(void)
{
    /* The dword is nonzero even with AL clear. The failed light
     * call must not suppress BeginScene or override its result. */
    scene_mode = 0x100;
    scene_n = 0;
    wr32(scene_obj, 0x28, 0x1111);
    wr32(scene_obj, 0x4C, 0x87654321u);
    expect_i("scene D3D begin",
             ow_render_begin_scene(scene_obj, &scene_ops), -8);
    wr32(scene_obj, 0x28, 0x3333);
    expect_i("scene D3D end",
             ow_render_end_scene(scene_obj, &scene_ops), -9);
    expect_i("scene D3D count", scene_n, 7);
    expect_u("scene begin query", scene_steps[0], 0x4F0A24);
    expect_u("scene D3D branch", scene_steps[1], 0x4F0A58);
    expect_u("scene set light first", scene_steps[2], 0x64);
    expect_u("scene begin second", scene_steps[3], 0x28);
    expect_u("scene end query", scene_steps[4], 0x4F0A24);
    expect_u("scene D3D end branch", scene_steps[5], 0x4F0A7C);
    expect_u("scene end alone", scene_steps[6], 0x2C);

    scene_mode = 0;
    scene_565 = 0x101;
    scene_n = 0;
    scene_mask[1] = 0xAAAA;
    scene_toggle = 0;
    expect_i("scene software begin",
             ow_render_begin_scene(scene_obj, &scene_ops), 0);
    expect_i("scene software end",
             ow_render_end_scene(scene_obj, &scene_ops), 0);
    expect_i("scene software count", scene_n, 5);
    expect_u("scene software query", scene_steps[0], 0x4F0A24);
    expect_u("scene software branch", scene_steps[1], 0x4F9F98);
    expect_u("scene display format", scene_steps[2], 0x4E7C28);
    expect_u("scene software helper", scene_steps[3], 0x4F97D4);
    expect_u("scene software end query", scene_steps[4], 0x4F0A24);
    expect_u("scene 565 before helper", scene_seen, 0xF7DE);
    expect_u("scene adjacent word", scene_mask[1], 0xAAAA);
    expect_u("scene toggle after helper", scene_before, 0);
    expect_u("scene live dword NOT", scene_toggle, 0xEDCBA987u);

    /* mission_run can call 0x4F9F98 again at 0x47AA5E. */
    scene_565 = 2;
    expect_i("scene direct EAX",
             ow_sw_begin_scene(scene_mask, &scene_toggle,
                               &scene_ops), 73);
    expect_i("scene direct two calls", scene_n, 7);
    expect_u("scene exact AL compare", scene_seen, 0x7BDE);
    expect_u("scene second toggle", scene_toggle, 0x12345678u);
}

static int32_t test_flip_gdi(void *dd)
{
    expect_u("GDI surface interface", (uint32_t)(uintptr_t)dd, 0x1234u);
    return -8;
}

static void movie_display_cases(void)
{
    uint8_t obj[0x60] = { 0 };
    expect_i("movie no DD", ow_display_flip_gdi(obj, test_flip_gdi), 0);
    wr32(obj, 8, 0x1234u);
    wr32(obj, 0x58, 640);
    wr32(obj, 0x5C, 480);
    expect_i("movie DD failure", ow_display_flip_gdi(obj, test_flip_gdi), -8);
    expect_i("movie width", ow_display_width(obj), 640);
    expect_i("movie height", ow_display_height(obj), 480);
}

static int32_t display_flip_count;
static int32_t *display_state;
static uint8_t *display_obj;

static int32_t check_flip_mode(void *dd)
{
    ++display_flip_count;
    expect_u("mode zero device", (uint32_t)(uintptr_t)dd, 0x7788u);
    expect_i("mode already zero", *display_state, 0);
    expect_i("present switch clear", rd32(display_obj, 0x6C), 0);
    expect_i("cursor last", rd32(display_obj, 0x90), 0);
    return -9;
}

static void transform_cases(void)
{
    int32_t m[12] = { 4096, -2048, 3, 4, -5, 6, 7, 8, -9, 17, -21, 33 };
    int32_t t[12], slots[3] = { -1, 42, 16 };
    static const int32_t overlap[9] = { 4096, 4, 7, 4, -5, 8, 7, 8, -9 };
    float f[12];
    int i;
    uint8_t obj[0x98] = { 0 };
    int32_t mode = 7;
    memset(t, 0, sizeof t);
    expect_i("basis eax", ow_transform_basis(m, t), -9);
    expect_i("offset eax", ow_transform_offset(m, t + 9), 33);
    expect_i("basis and translation", memcmp(t, m, sizeof m), 0);
    expect_i("transpose eax", ow_transform_transpose(m, t),
             (int32_t)(uintptr_t)t);
    for (i = 0; i < 9; ++i)
        expect_i("transpose component", t[i], m[i % 3 * 3 + i / 3]);
    expect_i("untouched translation", t[9], 17);
    memcpy(t, m, sizeof m);
    (void)ow_transform_transpose(t, t);
    expect_i("transpose alias", memcmp(t, overlap, sizeof overlap), 0);
    memcpy(t, m, sizeof m);
    expect_i("basis final pair", ow_transform_basis(t, t + 1), -9);
    expect_i("basis sequential", t[8], 4096);
    expect_i("float basis eax", ow_transform_float_basis(m, f),
             (int32_t)(uintptr_t)m);
    expect_i("float offset eax", ow_transform_float_offset(m + 9, f + 9),
             (int32_t)(uintptr_t)(m + 9));
    for (i = 0; i < 12; ++i)
        expect_i("transform units", (int32_t)(f[i] * (i < 9 ? 4096 : 1)), m[i]);
    expect_i("mesh signed index", ow_mesh_slot(-1, slots + 1), -1);
    expect_i("mesh first", ow_mesh_slot(0, slots + 1), 42);
    expect_i("mesh second", ow_mesh_slot(1, slots + 1), 16);
    expect_i("mesh fallback", ow_mesh_slot(2, slots + 1), 42);

    display_state = &mode;
    display_obj = obj;
    cursor_n = display_flip_count = 0;
    wr32(obj, 8, 0x7788u);
    wr32(obj, 0x90, 1);
    expect_i("flip raw eax", ow_display_flip_set(-2, obj),
             (int32_t)(uintptr_t)obj);
    expect_i("invalid negative", ow_display_change(-1, &mode, obj,
             &d3d_test_ops, check_flip_mode), -1);
    expect_i("invalid high", ow_display_change(3, &mode, obj,
             &d3d_test_ops, check_flip_mode), 3);
    expect_i("invalid no mode change", mode, 7);
    expect_u("invalid no flag change", rd32(obj, 0x6C), 0xFFFFFFFEu);
    expect_i("mode two cursor unchanged", ow_display_change(2, &mode, obj,
             &d3d_test_ops, check_flip_mode), 1);
    expect_i("mode two state", mode, 2);
    expect_i("mode two presentation", rd32(obj, 0x6C), 1);
    expect_i("mode two no call", cursor_n, 0);
    expect_i("mode one cursor", ow_display_change(1, &mode, obj,
             &d3d_test_ops, check_flip_mode), 1);
    expect_i("mode one state", mode, 1);
    expect_i("cursor hidden", cursor_seen, 0);
    expect_i("mode zero cursor", ow_display_change(0, &mode, obj,
             &d3d_test_ops, check_flip_mode), 0);
    expect_i("cursor shown", cursor_seen, 1);
    expect_i("cursor transitions", cursor_n, 2);
    expect_i("flips", display_flip_count, 1);
}

/* As in render_mesh the pointers occupy four
 * bytes. Static buffers keep the synthetic inputs off the stack. */
static void clipplane_cases(void)
{
    static uint8_t src[16], dst[24], state[0x120];
    static uint8_t v[3][0x34], pool[3 * 0x34];
    float range = 80.0f;
    int32_t r;
    int i;
    memset(state, 0, sizeof state);
    memset(v, 0, sizeof v);
    memset(pool, 0xA5, sizeof pool);
    memset(dst, 0x5A, sizeof dst);
    wr32(src, 0, 3);
    for (i = 0; i < 3; ++i)
        rm_wrptr(src, 4 + 4 * i, v[i]);
    lt_wrf(v[0], 4, 10.0f);
    lt_wrf(v[1], 4, 25.0f);
    lt_wrf(v[2], 4, 1.0f);
    lt_wrf(v[0], 8, 1.0f);
    lt_wrf(v[1], 8, 1.0f);
    lt_wrf(v[2], 8, -2.0f);
    lt_wrf(v[0], 12, 12.0f);
    lt_wrf(v[2], 12, 3.0f);
    wr32(state, 0xC0, 0x1F);
    rm_wrptr(state, 0x118, pool);
    r = ow_clip_plane(src, dst, 2, 0, 1, state, &range);
    expect_i("clip polygon EAX", r, (int32_t)(uintptr_t)(src + 12));
    expect_i("clip polygon count", rd32(dst, 0), 4);
    expect_i("clip entering", rd32(dst, 4), (int32_t)(uintptr_t)pool);
    expect_i("clip first", rd32(dst, 8), (int32_t)(uintptr_t)v[0]);
    expect_i("clip second", rd32(dst, 12), (int32_t)(uintptr_t)v[1]);
    expect_i("clip leaving", rd32(dst, 16), (int32_t)(uintptr_t)(pool + 0x34));
    expect_i("clip list tail", rd32(dst, 20), 0x5A5A5A5A);
    expect_i("clip flag", rd32(state, 0xBC), 1);
    expect_i("clip pool next", rd32(state, 0x118),
             (int32_t)(uintptr_t)(pool + 0x68));
    expect_i("clip entering Y", rd32(pool, 4), 0x40E00000); /* 7 */
    expect_i("clip leaving Y", rd32(pool, 0x38), 0x41880000); /* 17 */
    /* 1 - 3 * binary32(1/3) = -2^-25 if the product stays wide. */
    expect_i("clip entering Z", rd32(pool, 8), (int32_t)0xB3000000u);
    expect_i("clip leaving Z", rd32(pool, 0x3C), (int32_t)0xB3000000u);
    expect_i("clip U", rd32(pool, 12), 0x41100000); /* 9 */
    expect_i("clip masked field", rd32(pool, 20), (int32_t)0xA5A5A5A5u);
    expect_i("clip near", rd32(pool, 0x28), 0x3DCCCCCD);
    expect_i("clip far", rd32(pool, 0x2C), 0x42A00000);
    expect_i("clip reciprocal untouched", rd32(pool, 0x30), (int32_t)0xA5A5A5A5u);

    /* A line processes just one edge. The crossing comes first even
     * if the first input point lies inside. */
    wr32(src, 0, 2);
    wr32(state, 0xC0, 7);
    for (i = 0; i < 2; ++i) {
        rm_wrptr(src, 4, i ? v[2] : v[0]);
        rm_wrptr(src, 8, i ? v[0] : v[2]);
        rm_wrptr(state, 0x118, pool + 0x68);
        (void)ow_clip_plane(src, dst, 2, 0, 1, state, &range);
        expect_i("clip line count", rd32(dst, 0), 2);
        expect_i("clip line crossing", rd32(dst, 4),
                 (int32_t)(uintptr_t)(pool + 0x68));
        expect_i("clip line endpoint", rd32(dst, 8), (int32_t)(uintptr_t)v[0]);
        expect_i("clip line cursor", rd32(state, 0x118),
                 (int32_t)(uintptr_t)(pool + sizeof pool));
        expect_i("clip line skips U", rd32(pool, 0x74), (int32_t)0xA5A5A5A5u);
    }
    /* z+x on the plane, then z-x with both endpoints inside. */
    rm_wrptr(state, 0x118, pool);
    lt_wrf(v[0], 0, -1.0f);
    (void)ow_clip_plane(src, dst, 2, 0, -1, state, &range);
    expect_i("clip boundary once", rd32(dst, 0), 1);
    expect_i("clip boundary point", rd32(dst, 4), (int32_t)(uintptr_t)v[0]);
    expect_i("clip no boundary allocation", rd32(state, 0x118),
             (int32_t)(uintptr_t)pool);
    expect_i("clip previous flag survives", rd32(state, 0xBC), 1);
    wr32(state, 0xBC, 0);
    lt_wrf(v[2], 0, -3.0f);
    (void)ow_clip_plane(src, dst, 2, 0, 1, state, &range);
    expect_i("clip both endpoints inside", rd32(dst, 0), 2);
    expect_i("clip line retains order", rd32(dst, 4), (int32_t)(uintptr_t)v[2]);
    expect_i("clip inside leaves flag", rd32(state, 0xBC), 0);
    wr32(src, 0, 1);
    (void)ow_clip_plane(src, dst, 2, 0, -1, state, &range);
    expect_i("clip point outside", rd32(dst, 0), 0);
    (void)ow_clip_plane(src, dst, 2, 0, 1, state, &range);
    expect_i("clip point inside", rd32(dst, 0), 1);
    wr32(src, 0, 0);
    (void)ow_clip_plane(src, dst, 2, 0, 1, state, &range);
    expect_i("clip empty clears output", rd32(dst, 0), 0);
}

static void sw_tiles_cases(void)
{
    static uint8_t views[3 * OW_SW_VIEW + 1];
    static uint8_t tiles[OW_SW_COUNT * OW_SW_TILE + 1];
    uint8_t steps[0x6D], *clip = views + OW_SW_VIEW, *full = clip + OW_SW_VIEW;
    uint32_t current[2], cursor[2], result, last;
    int32_t slot = 0;
    int i, j, x, y, bad = 0;

    memset(views, 0xAA, sizeof views);
    expect_i("sw view result", ow_sw_view_setup(views, 1, 17, 9,
             8, 15, 8, 8), 84);
    expect_i("sw clip span", rd32(clip, 24) == 1 && rd32(clip, 28) == 255 &&
             rd32(clip, 32) == 255, 1);
    expect_i("sw full span", rd32(full, 24) == 3 && rd32(full, 28) == 170 &&
             rd32(full, 32) == 256, 1);
    expect_i("sw fixed edges", rd32(clip, 0x34) == 768 &&
             rd32(clip, 0x38) == 992 && rd32(full, 0x40) == 800, 1);
    expect_i("sw outside span", rd32(clip, 0x44) == 4 &&
             rd32(clip, 0x48) == 2 && rd32(clip, 0x438) == 5294, 1);
    expect_i("sw adjacent fields", views[0] == 0xAA &&
             clip[0x4C] == 0xAA && full[0x1954] == 0xAA &&
             views[3 * OW_SW_VIEW] == 0xAA, 1);
    for (i = 0; i < OW_SW_COUNT; ++i) {
        if (clip[0x454 + i] != (i == 255) ||
            full[0x454 + i] != ((i >= 170 && i <= 172) ||
                                (i >= 254 && i <= 256)))
            ++bad;
    }
    expect_i("sw exact clip flags", bad, 0);
    expect_i("sw select shift", ow_sw_view_select(2, 0x13A21C0,
             current, cursor), 32);
    expect_i("sw select slot", current[0] == 2 && current[1] == 0x13A5470 &&
             cursor[0] == 0x13A54D4 && cursor[1] == 0x13A58C6, 1);
    expect_i("sw target", ow_sw_target_set(-7, &slot) == -7 && slot == -7, 1);

    memset(tiles, 0x55, sizeof tiles);
    memset(steps, 0x55, sizeof steps);
    expect_i("sw init extent", ow_sw_tiles_init(tiles), 0x54000);
    expect_i("sw odd stride", ow_sw_tiles_pitch(1283, tiles, steps), 5128);
    expect_i("sw stride layout", rd32(steps, 0) == 160 &&
             rd32(steps, 0x18) == 633 && rd32(steps, 0x4C) == 320 &&
             rd32(steps, 0x54) == 1266 && rd32(steps, 0x5C) == 641 &&
             rd32(steps, 0x60) == 5128 && rd32(steps, 0x64) == 2564 &&
             rd32(steps, 0x68) == 1282 && steps[0x6C] == 0x55, 1);
    bad = 0;
    for (i = 0; i < OW_SW_COUNT; ++i) {
        x = i % 84 - 2;
        y = i / 84 - 2;
        for (j = 0; j < OW_SW_TILE; j += 4) {
            uint32_t want = 0x55555555u;
            if (j == 16 || j == 20 || j == 32)
                want = ~0u;
            if (j == 36 && x >= 0 && x < 80 && y >= 0 && y < 60)
                want = y * 8 * 1283 + x * 16;
            if (rd32(tiles, i * OW_SW_TILE + j) != want)
                ++bad;
        }
    }
    expect_i("sw entire padded grid", bad, 0);
    expect_i("sw negative pitch", ow_sw_tiles_pitch(-15, tiles, steps) == -56 &&
             (int32_t)rd32(steps, 0) == -1 && (int32_t)rd32(steps, 0x4C) == -3, 1);

    /* Check each pixel of the bottom-right tile, including aligned
     * dimensions. EAX retains the last address except for partial Y. */
    bad = 0;
    last = (uint32_t)(uintptr_t)(tiles + 256 * OW_SW_TILE);
    for (y = 0; y < 8; ++y) {
        for (x = 0; x < 8; ++x) {
            (void)ow_sw_view_setup(views, 2, 16 + x, 8 + y, 0, 0, 0, 0);
            result = (uint32_t)ow_sw_tiles_begin(full, tiles);
            if (result != (y ? last | 255u : last))
                ++bad;
            for (j = 0; j < 64; ++j) {
                uint8_t b = tiles[256 * OW_SW_TILE + 8 + j / 8];
                if (((b >> (j % 8)) & 1) !=
                    ((!x || j % 8 < x) && (!y || j / 8 < y)))
                    ++bad;
            }
        }
    }
    expect_i("sw 64 edge combinations", bad, 0);
    expect_i("sw right edge only", rd32(tiles, 172 * 64 + 8) == 0x7F7F7F7Fu &&
             rd32(tiles, 172 * 64 + 12) == 0x7F7F7F7Fu, 1);
    expect_i("sw bottom edge only", rd32(tiles, 254 * 64 + 8) == ~0u &&
             rd32(tiles, 254 * 64 + 12) == 0x00FFFFFFu, 1);
    expect_i("sw scratch only", rd32(tiles, 170 * 64 + 0x28) == 0 &&
             rd32(tiles, 256 * 64 + 0x2C) == 0 &&
             rd32(tiles, 173 * 64 + 8) == 0x55555555u &&
             (int32_t)rd32(tiles, 256 * 64 + 0x24) == -88, 1);
    (void)ow_sw_view_setup(views, 0, 640, 480, 0, 639, 0, 479);
    expect_i("sw padded high edge", rd32(views, 24) == 80 &&
             rd32(full, 24) == 81 && rd32(full, 32) == 5290, 1);
    expect_u("sw full result", (uint32_t)ow_sw_tiles_begin(full, tiles),
             (uint32_t)(uintptr_t)(tiles + 5290 * OW_SW_TILE));
    expect_i("sw last column", rd32(tiles, 5290 * 64 + 8) == ~0u &&
             rd32(tiles, 5291 * 64 + 8) == 0x55555555u, 1);
    wr32(full, 28, OW_SW_COUNT - 1);
    expect_i("sw invalid extent", ow_sw_tiles_begin(full, tiles), 0);
    expect_i("sw end sentinel", tiles[OW_SW_COUNT * OW_SW_TILE], 0x55);
}

static void corner156_cases(void)
{
    static uint8_t s[0x180], node[0x50], obj[0x18], base[0xF8];
    static int16_t poly[12], points[8] = { 0, 0, 0, 0, 2, -3, 9, 0 };
    static float view[12] = { 1,0,0, 0,1,0, 0,0,1, 1,-2,3 };
    static const int32_t m[9] = { 2621,-2458,1966, 1966,3277,1475,
                                  -2458,0,3277 };
    static const int32_t m2[9] = { 4096,0,4, 0,4096,0, 0,0,4096 };
    uint32_t out[13], before[13];
    memset(out, 0xCD, sizeof out);
    memcpy(before, out, sizeof out);
    rm_wrptr(s, 0x68, poly);
    rm_wrptr(s, 0x124, out);
    lt_wrf(s, 0x18, 4);
    lt_wrf(s, 0x1C, 2);
    lt_wrf(s, 0x24, 0.25f);
    lt_wrf(s, 0x20, 0.5f);
    memcpy(node + 0x24, m, sizeof m);
    expect_i("corner reject normal", ow_project_corner(1, s, node, view), 0);
    rm_wrptr(s, 0x88, obj);
    rm_wrptr(obj, 0x14, base);
    poly[6] = 5;
    poly[7] = -9;
    poly[8] = 17;
    expect_i("corner reject offset", ow_project_corner(1, s, node, view), 0);
    expect_i("corner rejects preserve vertex", memcmp(out, before, sizeof out), 0);
    rm_wrptr(s, 4, points);
    poly[3] = 1;
    wr32(node, 0x18, 0xFFFFFFFEu);
    wr32(base, 0xEC, 7);
    wr32(base, 0xF0, (uint32_t)-7);
    wr32(node, 0x20, (uint32_t)-13);
    expect_i("corner oblique", ow_project_corner(1, s, node, view), 1);
    expect_u("corner projected X", out[0], 0xC23C3601u);
    expect_u("corner projected Y", out[1], 0xC22A2F06u);
    expect_u("corner projected Z", out[2], 0xC28EE4B6u);
    expect_i("corner preserves tail", memcmp(out + 3, before + 3, 40), 0);

    /* The first dot is just positive. Rounding the direction's
     * first component to binary32 before multiplying loses the hit. */
    lt_wrf(s, 0x18, 3);
    lt_wrf(s, 0x24, 1.0f / 3.0f);
    memcpy(node + 0x24, m2, sizeof m2);
    memset(node + 0x18, 0, 12);
    memset(base, 0, sizeof base);
    wr32(base, 0xF4, 0xFFFFFFFFu);
    poly[6] = 12285;
    poly[7] = 0;
    poly[8] = -1;
    expect_i("corner wide test", ow_project_corner(1, s, node, view), 1);
    expect_u("corner small dot X", out[0], 0x403F100Cu);
    expect_u("corner small dot Y", out[1], 0xC0A00000u);
    expect_u("corner small dot Z", out[2], 0xC0FFB757u);
}

static uint8_t bq_owner[0x800C], bq_heads[0x4000], bq_items[4][12];
static uint8_t bq_display[0x80];
static int bq_mode, bq_n, bq_locks, bq_unlocks, bq_redirect;
static int bq_pitch, bq_result, bq_surface;
static uint8_t *bq_seen[6];

static int32_t bq_call(uint32_t addr, ow_cb_args *a)
{
    uint8_t *item;
    switch (addr) {
    case 0x4E729C:
        return bq_mode != 0;
    case 0x4F0A24:
        return bq_mode;
    case 0x4E7B5C:
        ++bq_locks;
        return -1;
    case 0x4E7B78:
        ++bq_unlocks;
        return 0x135;
    case 0x4F9EB0:
        bq_pitch = a->eax;
        return 1;
    case 0x4F15B4:
        expect_i("bucket display", a->eax, (int32_t)(uintptr_t)bq_display);
        item = (uint8_t *)(uintptr_t)a->edx;
        if (item == bq_items[3])
            expect_i("single ecx", a->ecx, 0x164);
        break;
    case 0x4F9FC4:
        item = (uint8_t *)(uintptr_t)a->eax;
        break;
    default:
        expect_i("unexpected bucket call", addr, 0);
        return 0;
    }
    if (bq_n < 6)
        bq_seen[bq_n] = item;
    ++bq_n;
    if (bq_redirect && item == bq_items[0])
        rm_wrptr(item, 0, bq_items[1]);
    return 0x321;
}

static int32_t bq_lock(void *surface, void *rect, uint32_t *desc)
{
    unsigned i;
    expect_i("default lock rect", rect == NULL, 1);
    expect_i("lock surface", (int32_t)(uintptr_t)surface, bq_surface);
    expect_i("desc size", desc[0], 108);
    for (i = 1; i < 27; ++i)
        expect_i("desc clear", desc[i], 0);
    desc[4] = 1920;
    desc[9] = 0x440000;
    return bq_result;
}

static int32_t bq_unlock(void *surface, void *address)
{
    expect_i("default unlock address", address == NULL, 1);
    expect_i("unlock surface", (int32_t)(uintptr_t)surface, bq_surface);
    return -3;
}

/* 0x4F0DEC. Check the cache visible at the device call, including
 * the failing first call in each sequence. */
static uint8_t blend163_state[0x5C];
static int blend163_bad;

static int32_t blend163_rs(void *dev, int32_t which, int32_t value)
{
    int32_t offset = which == 0x13 ? 0x50 : which == 0x14 ? 0x54 : 0;
    if ((uintptr_t)dev != 0xB163u
        || rd32(blend163_state, offset) != (uint32_t)value)
        blend163_bad++;
    return fake_set_rs(dev, which, value);
}

static void edge164_cases(void)
{
    /* Distinct fractional offsets at both ends. The last word of
     * each expected record is a canary for the unused +0x3C. */
    static const int32_t start[2] = { 0x541, 0x68F };
    static const struct {
        const char *name;
        int32_t end[2], edx, ebx, record[16];
    } cases[] = {
        { "edge octant 0", {0x793,0x7B8}, 0x8F0000, 0x541,
          {0,32768,1,0,84,1,1,0, 5,6,7,7,595,0xEE8000,0x800000,73} },
        { "edge octant 1", {0x2EF,0x7B8}, 0xAF8000, 0,
          {1,32768,1,0,84,-1,1,0, 5,6,2,7,590,0xAF8000,0x800000,73} },
        { "edge octant 2", {0x793,0x566}, 0x660000, 0,
          {2,32768,1,1,84,-1,1,0, 7,5,5,6,509,0xAF8000,0x800000,73} },
        { "edge octant 3", {0x2EF,0x566}, 0x6E8000, 1,
          {3,32768,1,1,84,1,1,0, 2,5,5,6,509,0x6E8000,0x800000,73} },
        { "edge octant 4", {0x66A,0x8E1}, 0x798000, 1,
          {4,32768,0,0,1,84,0,1, 5,6,6,8,678,0x798000,0x800000,73} },
        { "edge octant 5", {0x418,0x8E1}, 0xF78000, 1,
          {5,32768,0,0,-1,84,0,1, 5,6,4,8,676,0xF78000,0x800000,73} },
        { "edge octant 6", {0x66A,0x43D}, 0xF78000, 0x66A,
          {6,32768,0,1,-1,84,0,1, 6,4,5,6,509,0xF78000,0x800000,73} },
        { "edge octant 7", {0x418,0x43D}, 0x798000, 1,
          {7,32768,0,1,1,84,0,1, 4,4,5,6,509,0x798000,0x800000,73} }
    };
    static const int32_t neg[2] = { -1, -257 }, diag[2] = { 255, -1 };
    static const int32_t zero[2] = { 0, 0 }, wide[2] = { 0x8000, 0 };
    int32_t edge[16], ebx;
    uint64_t r;
    size_t i;

    r = ow_edge_ratio(1, 3, 0);
    expect_u("edge quotient", (uint32_t)r, 21845);
    expect_u("edge remainder", (uint32_t)(r >> 32), 1);
    r = ow_edge_ratio(0x8001, 3, 0);
    expect_i("edge SHL then sign extend", (int32_t)r, -715806037);
    expect_i("edge signed remainder", (int32_t)(r >> 32), -1);
    r = ow_edge_ratio(0, 0, 7);
    expect_u("edge zero before tie", (uint32_t)r, 65535);
    expect_u("edge zero raw EDX", (uint32_t)(r >> 32), 7);
    r = ow_edge_ratio(4, 4, 1);
    expect_u("edge vertical tie", (uint32_t)r, 0);
    expect_u("edge tie raw EDX", (uint32_t)(r >> 32), 1);

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        memset(edge, 0xA5, sizeof edge);
        edge[15] = 73;
        ebx = -1;
        r = ow_edge_prepare((uint8_t *)edge, (const uint8_t *)start,
                            (const uint8_t *)cases[i].end, &ebx);
        expect_i(cases[i].name, memcmp(edge, cases[i].record, sizeof edge), 0);
        expect_u("edge EAX", (uint32_t)r, 0x800000);
        expect_i("edge EDX", (int32_t)(r >> 32), cases[i].edx);
        expect_i("edge EBX", ebx, cases[i].ebx);
    }
    r = ow_edge_prepare((uint8_t *)edge, (const uint8_t *)neg,
                        (const uint8_t *)diag, &ebx);
    expect_i("edge negative start Y", edge[9], -2);
    expect_i("edge negative end tile", edge[12], -84);
    expect_i("edge tie fraction", edge[13], 0xFFFFFF);
    expect_u("edge horizontal tie", (uint32_t)r, 0xFFFF00);
    r = ow_edge_prepare((uint8_t *)edge, (const uint8_t *)zero,
                        (const uint8_t *)zero, &ebx);
    expect_u("edge point", (uint32_t)r, 0);
    expect_i("edge point octant", edge[0], 0);
    (void)ow_edge_prepare((uint8_t *)edge, (const uint8_t *)zero,
                          (const uint8_t *)wide, &ebx);
    expect_i("edge direction bit 15", edge[0], 5);
    expect_i("edge full tile distances", edge[13], 0x1FFFF00);
}

static void scan164_cases(void)
{
    static const int32_t a[2] = { 0x200, 0x180 }, b[2] = { 0x400, 0x280 };
    static const int32_t c[2] = { 0x280, 0x100 }, d[2] = { 0x380, 0x300 };
    static const uint32_t offsets[4] = { 0, 84, 168, 252 };
    static uint32_t masks[0x1000][2];
    uint32_t tiles[4 * OW_SW_COLS][16], rows[4][4], bounds[5][4];
    uint8_t flags[4 * OW_SW_COLS + 1];
    uint32_t view[4] = { 0, 0, 1, 2 }, covered = 0, edge[16];
    int32_t lo = 1000, hi = 0, ebx;
    ow_edge_scan_globals g;
    g.tiles = (uint8_t *)tiles;
    g.rows = (uint8_t *)rows;
    g.offsets = (const uint8_t *)offsets;
    g.masks = (const uint8_t *)masks;
    g.bounds = (const uint8_t *)(bounds + 1);
    g.flags = flags + 1;
    g.view = (const uint8_t *)view;
    g.stamp = 9;
    g.min_y = &lo;
    g.max_y = &hi;
    g.covered = &covered;
    memset(tiles, 0xFF, sizeof tiles);
    memset(rows, 0, sizeof rows);
    memset(bounds, 0, sizeof bounds);
    memset(flags, 0, sizeof flags);

    /* Four visits. EAX at 0x510844 is 3,3,2,1 for tiles
     * 86,87,171,172. Only tile 171 falls outside its row bounds. */
    bounds[2][0] = bounds[2][1] = 3;
    bounds[3][0] = bounds[3][1] = 1;
    flags[1 + 86] = flags[1 + 87] = flags[1 + 171] = flags[1 + 172] = 1;
    masks[0x810][0] = 0xA55A00FFu;
    masks[0x810][1] = 0x8765FEDCu;
    tiles[171][4] = 0xF0F0F0F0u;
    tiles[171][5] = 0x0F0F0F0Fu;
    (void)ow_edge_prepare((uint8_t *)edge, (const uint8_t *)a,
                          (const uint8_t *)b, &ebx);
    expect_i("scan EAX", ow_edge_scan((uint8_t *)edge, &g) == (uint8_t *)edge, 1);
    expect_u("scan skip first", tiles[86][4], 0xFFFFFFFFu);
    expect_u("scan skip row stamp", rows[1][3], 0);
    expect_u("scan mask low", tiles[171][4], 0xA05000F0u);
    expect_u("scan mask high", tiles[171][5], 0x07050E0Cu);
    expect_u("scan adjacent word", tiles[171][6], 0xFFFFFFFFu);
    expect_u("scan skip last", tiles[172][4], 0xFFFFFFFFu);
    expect_u("scan covered", covered, 255);
    expect_u("scan right", rows[2][1], 171);
    expect_u("scan right stamp", rows[2][3], 9);
    expect_i("scan lower Y", lo, 2);
    expect_i("scan upper Y", hi, 2);

    /* Exactly 1.0 takes the primary step to 87. At 1.5 the
     * secondary step reaches 171 with an accumulator of 0.5. */
    memset(bounds, 0, sizeof bounds);
    masks[0x820][0] = 31;
    masks[0x830][0] = 47;
    (void)ow_edge_scan((uint8_t *)edge, &g);
    expect_u("scan exact threshold", tiles[86][4], 31);
    expect_u("scan over threshold", tiles[87][4], 47);
    expect_u("scan extend right", rows[2][1], 172);
    expect_u("scan final accumulator", edge[13], 0x1000000);

    /* The reversed edge writes left limits, even on unflagged
     * cells. Keep a more extreme same-stamp value on row one. */
    memset(flags, 0, sizeof flags);
    covered = 0;
    rows[1][0] = 80;
    rows[1][2] = 9;
    rows[2][0] = 150;
    rows[2][2] = 8;
    (void)ow_edge_prepare((uint8_t *)edge, (const uint8_t *)b,
                          (const uint8_t *)a, &ebx);
    (void)ow_edge_scan((uint8_t *)edge, &g);
    expect_u("scan no coverage", covered, 0);
    expect_u("scan keep stamped left", rows[1][0], 80);
    expect_u("scan replace stale left", rows[2][0], 171);
    expect_u("scan new left stamp", rows[2][2], 9);
    expect_u("scan preserve right", rows[2][1], 172);

    /* The vertical edge processes out-of-view rows 1 and 3,
     * then clamps the Y extrema to the single visible row. */
    view[2] = 2;
    g.stamp = 10;
    lo = 1000;
    hi = 0;
    (void)ow_edge_prepare((uint8_t *)edge, (const uint8_t *)c,
                          (const uint8_t *)d, &ebx);
    (void)ow_edge_scan((uint8_t *)edge, &g);
    expect_u("scan vertical start", rows[1][1], 86);
    expect_u("scan vertical middle", rows[2][1], 171);
    expect_u("scan vertical end", rows[3][1], 255);
    expect_i("scan top clamp", lo, 2);
    expect_i("scan bottom clamp", hi, 2);

    /* No endpoint match. The horizontal budget permits n == width
     * and rejects the next visit. */
    view[2] = 1;
    g.stamp = 11;
    (void)ow_edge_prepare((uint8_t *)edge, (const uint8_t *)a,
                          (const uint8_t *)a, &ebx);
    edge[12] = 200;
    bounds[2][1] = 1;
    (void)ow_edge_scan((uint8_t *)edge, &g);
    expect_u("scan inclusive width", rows[1][1], 87);
    expect_u("scan width stamp", rows[1][3], 11);
}

static void solid165_cases(void)
{
    uint32_t tiles[6][16], spans[3][4], view[34], list[6], n;
    uint32_t ink[2] = {0x22221111u, 0x44443333u};
    uint8_t image[8 * 23 + 4];
    ow_solid_queue_globals g;
    int i, wide;
    memset(tiles, 0, sizeof(tiles));
    memset(view, 0, sizeof(view));
    memset(list, 0, sizeof(list));
    memset(spans, 0, sizeof(spans));
    g.tiles = (uint8_t *)tiles;
    g.rows = (uint8_t *)spans;
    g.view = (const uint8_t *)view;
    g.queue = list;
    g.count = &n;
    g.min_y = 5;
    g.max_y = 1;
    g.stamp = 15;
    n = 1;
    expect_u("solid empty", ow_solid_queue(&g), 5);
    expect_u("solid retained", n, 1);
    g.min_y = 0;
    view[17] = 2;
    view[18] = 0;
    view[21] = 3;
    view[22] = 1;
    view[25] = 5;
    view[26] = 2;
    spans[0][3] = g.stamp;
    spans[1][2] = spans[1][3] = g.stamp;
    spans[2][2] = spans[2][3] = g.stamp;
    spans[2][0] = 0;
    spans[2][1] = 5;
    tiles[1][2] = 3;
    tiles[3][2] = 0xF5;
    tiles[3][3] = 0x4C;
    tiles[3][4] = 0x55;
    tiles[3][5] = 0x2E;
    tiles[4][2] = 0x33;
    tiles[4][4] = 0x44;
    expect_u("solid tile end", ow_solid_queue(&g), (uintptr_t)tiles[5]);
    expect_u("stale reset", tiles[1][4], ~0u);
    expect_u("stale retains coverage", tiles[1][2], 3);
    expect_u("skip adjacent row", spans[1][0], 0);
    expect_u("clip left", spans[2][0], 3);
    expect_u("clip right", spans[2][1], 4);
    expect_u("low intersection", tiles[3][6], 0x55);
    expect_u("high intersection", tiles[3][7], 0x0C);
    expect_u("low remaining", tiles[3][2], 0xA0);
    expect_u("high remaining", tiles[3][3], 0x40);
    expect_u("solid mask reset", tiles[4][4], ~0u);
    expect_u("solid empty tile excluded", n, 2);
    expect_u("solid append", list[1], (uintptr_t)tiles[3]);
    expect_u("solid prefix", list[0], 0);
    g.max_y = 0;
    expect_u("solid stale end", ow_solid_queue(&g), (uintptr_t)tiles[2]);
    spans[0][2] = g.stamp;
    spans[0][0] = 4;
    expect_u("crossed limits", ow_solid_queue(&g), (uintptr_t)tiles[4]);
    expect_u("solid crossed empty", n, 2);

    list[0] = (uint32_t)(uintptr_t)tiles[3];
    tiles[3][9] = 3;
    for (wide = 0; wide <= 1; ++wide) {
        tiles[3][6] = ~0u;
        tiles[3][7] = 0x0000FFE9u;
        memset(image, 0xCC, sizeof(image));
        ow_solid_fill(image, 23, list, 1, (uint8_t *)ink, wide);
        for (i = 0; i < 4; ++i) {
            const uint8_t *row = image + 3 + i * 23;
            expect_u("full first", rd32(row, 0), ink[0]);
            expect_u("full second", rd32(row, 4), ink[wide]);
            expect_u("full last", rd32(row, 12), ink[wide]);
            expect_i("solid padding", row[16], 0xCC);
        }
        expect_u("partial low", rd32(image, 3 + 4 * 23), 0xCCCC1111u);
        expect_u("partial high", rd32(image, 7 + 4 * 23), 0x1111CCCCu);
        expect_u("partial pair", rd32(image, 15 + 4 * 23), ink[0]);
        expect_u("partial full byte", rd32(image, 7 + 5 * 23), ink[0]);
        expect_u("partial blank", rd32(image, 3 + 6 * 23), 0xCCCCCCCCu);
        tiles[3][6] = 0;
        tiles[3][7] = 0x80000000u;
        memset(image, 0, sizeof(image));
        ow_solid_fill(image, 23, list, 1, (uint8_t *)ink, wide);
        expect_u("zero half", rd32(image, 3), 0);
        expect_u("last pixel", rd32(image, 15 + 7 * 23), 0x11110000u);
    }
}

static uint32_t tq165_draw, tq165_calls;
static ow_cb_args tq165_args;

static int32_t texqueue165_draw(uint32_t va, ow_cb_args *a)
{
    tq165_draw = va;
    ++tq165_calls;
    tq165_args = *a;
    return a->eax; /* The four draw routines save and restore EAX. */
}

static void texqueue165_cases(void)
{
    static const ow_render_ops ops = { texqueue165_draw };
    static const uint32_t offsets[] = { 0, 83 };
    static uint32_t tile[3 * OW_SW_COLS][16];
    uint32_t row[2][4] = { { 1, 2, 7, 6 }, { 86, 87, 6, 7 } };
    uint32_t view[0x64 / 4], p[0x174 / 4], *span = view + 0x44 / 4;
    uint32_t queue[4] = { 11, 22, 33, 44 }, count = 1;
    ow_textured_queue_globals g;
    int32_t result;
    memset(tile, 0x5A, sizeof tile);
    memset(view, 0, sizeof view);
    memset(p, 0, sizeof p);
    g.tiles = (uint8_t *)tile;
    g.rows = (uint8_t *)row;
    g.offsets = (const uint8_t *)offsets;
    g.view = (const uint8_t *)view;
    g.params = (const uint8_t *)p;
    g.queue = queue;
    g.count = &count;
    g.stamp = 7;
    g.mmx = g.mode = 0;
    g.min_y = 7;
    g.max_y = 4;
    tq165_calls = 0;
    result = ow_textured_queue(&g, &ops);
    expect_u("queue empty draw", tq165_draw, 0x512FB0);
    expect_i("queue empty EAX", result, 7);
    expect_i("queue empty EDX", tq165_args.edx, 4);
    expect_u("queue empty count", count, 1);

    /* Each row lacks a different endpoint stamp. Clear only tiles
     * 1..2 and 86..87, keeping the old intersections and row data. */
    span[0] = 3;
    span[1] = 0;
    span[4] = 88;
    span[5] = 85;
    g.mode = 0x100;
    g.min_y = 0;
    g.max_y = 1;
    result = ow_textured_queue(&g, &ops);
    expect_u("queue stale draw", tq165_draw, 0x512400);
    expect_u("queue stale EAX", (uint32_t)result, (uint32_t)(uintptr_t)(row + 2));
    expect_u("queue stale EDX", (uint32_t)tq165_args.edx,
             (uint32_t)(uintptr_t)(span + 8));
    expect_u("queue missing right", tile[1][4], 0xFFFFFFFFu);
    expect_u("queue stale last", tile[2][5], 0xFFFFFFFFu);
    expect_u("queue missing left", tile[86][10], 0);
    expect_u("queue stale second clear", tile[87][11], 0);
    expect_u("queue stale intersection", tile[1][6], 0x5A5A5A5Au);
    expect_u("queue stale left guard", tile[85][10], 0x5A5A5A5Au);
    expect_u("queue stale right guard", tile[88][4], 0x5A5A5A5Au);
    expect_u("queue stale row preserved", row[1][2], 6);
    expect_u("queue stale count", count, 1);

    /* Clamp 85..89 to 86..88. The row offset is deliberately 83.
     * dx=-3, dy=5 gives (10,22) with unsigned wrap. Horizontal and
     * vertical increments are independent of the per-pixel slopes. */
    memset(tile, 0, sizeof tile);
    span[4] = 89;
    row[1][0] = 85;
    row[1][1] = 89;
    row[1][2] = 7;
    g.min_y = 1;
    g.mmx = 2;
    g.mode = 0;
    p[0] = 11;
    p[1] = 0u - 5;
    p[2] = 7;
    p[3] = 3;
    p[0x34 / 4] = 0x1234ABCD;
    p[0xA0 / 4] = 27;
    p[0xAC / 4] = 3;
    p[0xB0 / 4] = 80;
    p[0xBC / 4] = 0xFFFFFFF0u;
    p[0x154 / 4] = 19;
    p[0x158 / 4] = 37;
    p[0x16C / 4] = 31;
    p[0x170 / 4] = 17;
    tile[86][2] = 0xAAAB0000u;
    tile[86][4] = 0xFFFE000Fu;
    tile[87][2] = 0xAA;
    tile[87][3] = 0xF0;
    tile[87][4] = 0x55;
    tile[87][5] = 0x0F;
    tile[87][6] = tile[87][7] = tile[87][10] = 123;
    tile[88][3] = 0x0FC3;
    tile[88][5] = 0x033F;
    result = ow_textured_queue(&g, &ops);
    expect_u("queue valid draw", tq165_draw, 0x511980);
    expect_u("queue valid EAX", (uint32_t)result, (uint32_t)(uintptr_t)(span + 8));
    expect_u("queue valid EDX", (uint32_t)tq165_args.edx,
             (uint32_t)(uintptr_t)tile[90]);
    expect_i("queue draw EBX", tq165_args.ebx, 16);
    expect_i("queue draw ECX", tq165_args.ecx, 8);
    expect_u("queue clamp left", row[1][0], 86);
    expect_u("queue clamp right", row[1][1], 88);
    expect_u("queue appended", count, 3);
    expect_u("queue existing entry", queue[0], 11);
    expect_u("queue low only", queue[1], (uint32_t)(uintptr_t)tile[86]);
    expect_u("queue high only", queue[2], (uint32_t)(uintptr_t)tile[88]);
    expect_u("queue tail", queue[3], 44);
    expect_u("queue low AND", tile[86][6], 0xAAAA0000u);
    expect_u("queue high AND", tile[88][7], 0x0303);
    expect_u("queue retained mask", tile[86][4], 0xFFFE000Fu);
    expect_u("queue rejected coverage", tile[87][6] | tile[87][7], 0);
    expect_u("queue rejected masks", tile[87][4] & tile[87][5], 0xFFFFFFFFu);
    expect_u("queue rejected keep +28", tile[87][10], 123);
    expect_u("queue U", tile[86][0], 10);
    expect_u("queue V", tile[86][1], 22);
    expect_u("queue stamp", tile[86][8], 7);
    expect_u("queue texture", tile[86][14], 0x1234ABCD);
    expect_u("queue right U", tile[87][0], 27);
    expect_u("queue right V", tile[87][1], 41);
    expect_u("queue skip advances U", tile[88][0], 44);
    expect_u("queue skip advances V", tile[88][1], 60);
    expect_u("queue beyond endpoint", tile[89][0], 61);
    expect_u("queue right texture", tile[89][14], 0x1234ABCD);
    expect_u("queue below U", tile[170][0], 41);
    expect_u("queue below V", tile[170][1], 59);
    expect_u("queue below skipped", tile[171][8], 0);
    expect_u("queue below stamp", tile[172][8], 7);
    expect_u("queue below texture", tile[172][14], 0x1234ABCD);

    /* A fully clipped but correctly stamped row takes the valid
     * cursor exit. Its initial right-neighbor pointer survives. */
    row[1][0] = row[1][1] = 85;
    g.mode = 0x10000;
    result = ow_textured_queue(&g, &ops);
    expect_u("queue clipped draw", tq165_draw, 0x510D20);
    expect_u("queue clipped EAX", (uint32_t)result, (uint32_t)(uintptr_t)(span + 8));
    expect_u("queue clipped EDX", (uint32_t)tq165_args.edx,
             (uint32_t)(uintptr_t)tile[87]);
    expect_u("queue clipped left", row[1][0], 86);
    expect_u("queue clipped right", row[1][1], 85);
    expect_u("queue clipped count", count, 3);
    expect_u("queue one draw per call", tq165_calls, 4);
}

static void lines165_cases(void)
{
    static uint8_t tiles[36 * OW_SW_TILE], want_tiles[sizeof tiles];
    uint16_t pixels[258], want[258], ink = 0xA56B;
    uint8_t view[0x34], offsets[8];
    ow_sw_line_globals g;
    uint64_t r;
    int a = 3 * OW_SW_TILE + 15, b = 7 * OW_SW_TILE + 8;

    memset(&g, 0, sizeof g);
    g.target = (uint8_t *)pixels;
    g.pitch = 21;
    g.color = (const uint8_t *)&ink;
    memset(pixels, 0, sizeof pixels);
    memset(want, 0, sizeof want);
    /* 4FE084 needs no view or masks. Pitch 21 truncates to ten words. */
    r = ow_sw_line_alt(0, 0, 4, 2, &g);
    want[0] = want[1] = want[12] = want[13] = want[24] = ink;
    expect_i("sw direct shallow", memcmp(pixels, want, sizeof want), 0);
    expect_i("sw direct terminal xy", (uint32_t)r == 4 && (r >> 32) == 2, 1);
    memset(pixels, 0, sizeof pixels);
    memset(want, 0, sizeof want);
    ow_sw_line_alt(4, 2, 0, 0, &g);
    want[24] = want[23] = want[12] = want[11] = want[0] = ink;
    expect_i("sw direct reverse tie", memcmp(pixels, want, sizeof want), 0);
    memset(pixels, 0, sizeof pixels);
    memset(want, 0, sizeof want);
    g.target = (uint8_t *)(pixels + 40);
    g.pitch = -21;
    r = ow_sw_line_alt(2, 4, 0, 0, &g);
    want[2] = want[12] = want[21] = want[31] = want[40] = ink;
    expect_i("sw direct steep negative pitch", memcmp(pixels, want, sizeof want), 0);
    expect_i("sw direct zero end", r == 0, 1);

    g.target = (uint8_t *)pixels;
    g.pitch = 20;
    g.view = view;
    g.offsets = offsets;
    g.tiles = tiles;
    wr32(view, 0x24, 7);
    wr32(view, 0x28, 8);
    wr32(view, 0x2C, 7);
    wr32(view, 0x30, 8);
    wr32(offsets, 0, 1);
    wr32(offsets, 4, 4);
    memset(tiles, 0xFF, sizeof tiles);
    memset(want_tiles, 0xFF, sizeof want_tiles);
    memset(pixels, 0, sizeof pixels);
    memset(want, 0, sizeof want);
    r = ow_sw_line(6, 6, 8, 8, &g);
    want[77] = want[88] = ink;
    want_tiles[a] = 0x7F;
    want_tiles[b] = 0xFE;
    expect_i("sw mask diagonal clip", memcmp(pixels, want, sizeof want), 0);
    expect_i("sw mask row and column crossing",
             memcmp(tiles, want_tiles, sizeof tiles), 0);
    expect_u("sw mask drawn AL", (uint32_t)r, 0xFE);
    expect_u("sw mask drawn EDX", (uint32_t)(r >> 32),
             (uint32_t)(uintptr_t)(tiles + b));
    ink = 0x37C2;
    r = ow_sw_line(8, 8, 7, 7, &g);
    expect_i("sw mask no second write", memcmp(pixels, want, sizeof want), 0);
    expect_u("sw mask unavailable", (uint32_t)r, 0);
    expect_u("sw mask unavailable EDX", (uint32_t)(r >> 32),
             (uint32_t)(uintptr_t)(tiles + a));

    r = ow_sw_line(6, 7, 9, 7, &g);
    want[78] = ink;
    want_tiles[4 * OW_SW_TILE + 15] = 0xFE;
    expect_i("sw mask shallow clipped", memcmp(pixels, want, sizeof want), 0);
    expect_u("sw mask clipped view", (uint32_t)r, (uint32_t)(uintptr_t)view);
    expect_u("sw mask retained EDX", (uint32_t)(r >> 32),
             (uint32_t)(uintptr_t)(tiles + 4 * OW_SW_TILE + 15));
    r = ow_sw_line(8, 8, 7, 9, &g);
    expect_u("sw mask clipped step", (uint32_t)(r >> 32), 0xFFFFFFFFu);
    r = ow_sw_line(-3, 7, -3, 7, &g);
    expect_u("sw mask clipped initial EDX", (uint32_t)(r >> 32), 7);
    expect_i("sw mask skipped pixels", memcmp(pixels, want, sizeof want), 0);
    expect_i("sw mask skipped bits", memcmp(tiles, want_tiles, sizeof tiles), 0);

    wr32(view, 0x24, 256);
    wr32(view, 0x28, 256);
    wr32(view, 0x2C, 0);
    wr32(view, 0x30, 0);
    r = ow_sw_line(256, 0, 256, 0, &g);
    want[256] = ink;
    want_tiles[35 * OW_SW_TILE + 8] = 0xFE;
    expect_u("sw mask high X retained", (uint32_t)r, 0x1FE);
    expect_i("sw mask single point", memcmp(pixels, want, sizeof want), 0);
    ow_sw_line_alt(0, 0, 0, 0, &g);
    want[0] = ink;
    expect_i("sw direct ignores clip", memcmp(pixels, want, sizeof want), 0);
    expect_i("sw direct leaves masks", memcmp(tiles, want_tiles, sizeof tiles), 0);
}

static uint32_t persp165_calls, persp165_va[2];
static ow_cb_args persp165_args[2];

static int32_t persp165_draw(uint32_t va, ow_cb_args *a)
{
    if (persp165_calls < 2) {
        persp165_va[persp165_calls] = va;
        persp165_args[persp165_calls] = *a;
    }
    ++persp165_calls;
    if (va == 0x4FD83C)
        return 0x1357;
    if (va == 0x4FD404)
        return 0x2468;
    if (va == 0x4FDCA4)
        return 0x777;
    return a->eax;
}

static void persp165_cases(void)
{
    static const ow_render_ops ops = { persp165_draw };
    static const uint32_t offsets[2] = { 0, 83 };
    static const uint32_t tail[4] = { 0x512FB0, 0x512400, 0x511980, 0x510D20 };
    static uint32_t tile[3 * OW_SW_COLS][16];
    uint32_t rows[2][4] = { {0}, {85, 89, 7, 6} };
    uint32_t view[0x64 / 4], p[0x188 / 4], settings[0x54 / 4];
    uint32_t regular[6] = { 11, 22, 33 }, overlap[6] = { 44, 55, 66, 77 };
    ow_sw_perspective_globals g;
    unsigned i;
    int32_t result;

    memset(tile, 0x5A, sizeof tile);
    memset(view, 0, sizeof view);
    memset(p, 0, sizeof p);
    memset(settings, 0, sizeof settings);
    g.state = (uint8_t *)p;
    g.settings = (const uint8_t *)settings;
    g.tiles = (uint8_t *)tile;
    g.rows = (uint8_t *)rows;
    g.offsets = (const uint8_t *)offsets;
    g.view = (const uint8_t *)view;
    g.regular = regular;
    g.overlap = overlap;
    settings[0x10 / 4] = 7;
    view[0x54 / 4] = 89;
    view[0x58 / 4] = 85;
#define P165(a) p[((a) - 0xDD0) / 4]
#define F165(a, v) lt_wrf(g.state, (a) - 0xDD0, (v))
    P165(0xF10) = 3;
    P165(0xF4C) = 1;
    persp165_calls = 0;
    expect_i("persp empty lit", ow_sw_perspective_lit(&g, &ops), 3);
    expect_i("persp empty simple", ow_sw_perspective_simple(&g, &ops), 3);
    expect_i("persp empty mask", ow_sw_perspective_mask(&g, &ops), 3);
    P165(0xF10) = 1;
    result = ow_sw_perspective_mask(&g, &ops);
    expect_u("persp missing end", result, (uint32_t)(uintptr_t)tile[89]);
    expect_u("persp stale mask", tile[86][4] & tile[88][5], ~0u);
    expect_u("persp mask retains overlap", tile[86][10], 0x5A5A5A5A);
    (void)ow_sw_perspective_lit(&g, &ops);
    expect_u("persp lit clears overlap", tile[86][10] | tile[88][11], 0);
    expect_u("persp stale guards", tile[85][4] & tile[89][5], 0x5A5A5A5A);
    rows[1][3] = 7;
    rows[1][1] = 85;
    result = ow_sw_perspective_simple(&g, &ops);
    expect_u("persp clipped EAX", result, (uint32_t)(uintptr_t)rows[1]);
    expect_u("persp no draws", persp165_calls, 0);

    /* Clip to 86..88. X=3 and Y=5 give initial planes
     * (2,21,-23,2,2,4), below (4,34,-18,4,4,0). Light radius
     * squared is 6 here and 2 below. Tile 87 has no coverage.
     * Tile 88 belongs entirely to the overlap pass. */
    memset(tile, 0, sizeof tile);
    rows[1][0] = 85;
    rows[1][1] = 89;
    tile[86][2] = 0xFF;
    tile[86][4] = 0x3F;
    tile[86][10] = 0x0F;
    tile[87][2] = 0x10;
    tile[87][4] = 0x20;
    tile[87][6] = tile[87][7] = tile[87][10] = 123;
    tile[88][3] = 0xF3;
    tile[88][5] = tile[88][11] = 0xFF;
    tile[170][8] = 7;
    P165(0xF18) = P165(0xF50) = 1;
    P165(0xE08) = 0x100000;
    P165(0xE24) = 0x4000;
    F165(0xEA4, 765); F165(0xEA0, 251);
    F165(0xE88, 0.125f); F165(0xE5C, 2);
    F165(0xDD0, 1024); F165(0xE8C, 8);
    F165(0xE70, 0.125f); F165(0xE94, 1024);
    F165(0xF08, 1);  F165(0xF54, -1); F165(0xEEC, 2);  F165(0xEF0, 2);
    F165(0xF34, 2);  F165(0xF38, 3);  F165(0xEE8, 5);  F165(0xEE4, 13);
    F165(0xF1C, -4); F165(0xF20, -2); F165(0xEDC, -7); F165(0xEE0, 5);
    F165(0xED8, 1);  F165(0xED4, -1); F165(0xEC0, 10); F165(0xEB4, 2);
    F165(0xEF8, 1);  F165(0xEF4, -2); F165(0xEB8, 20); F165(0xEBC, 2);
    F165(0xF00, 1);  F165(0xEFC, -2); F165(0xEC8, -10); F165(0xEC4, -4);
    F165(0xF04, 2); F165(0xEA8, 3); F165(0xE64, 3); F165(0xE78, 5);
    settings[0x30 / 4] = 1;
    result = ow_sw_perspective_lit(&g, &ops);
    expect_i("persp helper return", result, 0x2468);
    expect_i("persp helper order", persp165_calls == 2 &&
             persp165_va[0] == 0x4FD83C && persp165_va[1] == 0x4FD404, 1);
    expect_u("persp draw EAX", persp165_args[0].eax, (uint32_t)(uintptr_t)rows[1]);
    expect_u("persp draw EDX", persp165_args[0].edx, (uint32_t)(uintptr_t)(rows + 2));
    expect_i("persp draw EBX", persp165_args[0].ebx, 512);
    expect_i("persp draw ECX", persp165_args[0].ecx, 8);
    expect_i("persp chained EAX", persp165_args[1].eax, 0x1357);
    expect_i("persp clipped bounds", rows[1][0] == 86 && rows[1][1] == 88, 1);
    expect_i("persp regular list", P165(0xF18) == 2 && regular[0] == 11 &&
             regular[1] == (uint32_t)(uintptr_t)tile[86] && regular[2] == 33, 1);
    expect_i("persp overlap list", P165(0xF50) == 3 && overlap[0] == 44 &&
             overlap[1] == (uint32_t)(uintptr_t)tile[86] &&
             overlap[2] == (uint32_t)(uintptr_t)tile[88] && overlap[3] == 77, 1);
    expect_u("persp remainder", tile[86][6], 0x30);
    expect_u("persp all overlap", tile[88][7], 0);
    expect_u("persp no intersection", tile[87][6] | tile[87][7], 0);
    expect_u("persp reset", tile[87][4] & tile[87][5], ~0u);
    expect_u("persp rejected overlap", tile[87][10], 123);
    expect_i("persp first UV", tile[86][0] == 10 && (int32_t)tile[86][1] == -12, 1);
    expect_u("persp light", tile[86][13], 4352);
    expect_u("persp palette", tile[86][14], 0x100200);
    expect_i("persp below UV", tile[170][0] == 8 && (int32_t)tile[170][1] == -4, 1);
    expect_u("persp below light", tile[170][13], 3584);
    expect_u("persp below palette", tile[170][14], 0xFFC00);
    expect_u("persp blank below", tile[171][8], 0);
    expect_i("persp advance over gap", tile[88][0] == 5 && tile[88][13] == 4267, 1);
    expect_i("persp overlap corners", tile[172][0] == 6 && tile[89][0] == 4 &&
             (int32_t)tile[89][1] == -6 && tile[89][8] == 7, 1);

    /* Mask-only mode queues overlaps but skips the overlap draw
     * when flag 2 sends the entire intersection to 4FDCA4. */
    rows[1][1] = 86;
    tile[86][10] = 0xFF;
    tile[86][0] = 41;
    tile[87][0] = 42;
    tile[170][0] = 43;
    P165(0xE24) = 2;
    P165(0xF18) = P165(0xF50) = persp165_calls = 0;
    result = ow_sw_perspective_mask(&g, &ops);
    expect_i("persp mask draw", result == 0x777 && persp165_calls == 1 &&
             persp165_va[0] == 0x4FDCA4, 1);
    expect_i("persp mask queues", P165(0xF18) == 1 && P165(0xF50) == 1 &&
             tile[86][6] == 0x3F, 1);
    expect_i("persp cached corners", tile[86][0] == 41 && tile[87][0] == 42, 1);
    expect_i("persp forced below", tile[170][0] == 8 &&
             tile[170][13] == 3584 && tile[170][14] == 0x100000, 1);
    P165(0xE24) = 0x40;
    P165(0xF18) = P165(0xF50) = persp165_calls = 0;
    result = ow_sw_perspective_mask(&g, &ops);
    expect_i("persp overlap only", result == 0x1357 && persp165_calls == 1 &&
             persp165_va[0] == 0x4FD83C && P165(0xF18) == 0, 1);

    /* For X = 768 - 2^-18 the lit path uses the wide X for D
     * and 768 for U. The other paths keep the same wide X for both.
     * U/D lands on opposite sides of the first rounding boundary. */
    memset(p, 0, sizeof p);
    P165(0xF10) = P165(0xF4C) = 1;
    F165(0xEA4, 1.0f / 262144);
    F165(0xF54, 1); F165(0xEB0, -767);
    F165(0xF38, 1); F165(0xF04, -767.5f);
    F165(0xE5C, 2);
    tile[86][8] = 0;
    tile[86][10] = 0;
    (void)ow_sw_perspective_lit(&g, &ops);
    expect_i("persp spilled X", tile[86][0], 1);
    tile[86][8] = 0;
    P165(0xF18) = 0;
    (void)ow_sw_perspective_simple(&g, &ops);
    expect_i("persp wide X", tile[86][0], 0);

    /* f32(1/6)*3 is just above 0.5. A vertical offset of 2^-23
     * keeps V just inside the tie, a horizontal step spills to -3. */
    F165(0xF54, 0); F165(0xEB0, 6);
    F165(0xF38, 0); F165(0xF04, 3); F165(0xEA8, -3);
    F165(0xEE0, 1.0f / 8388608); F165(0xEDC, 1.0f / 8388608);
    tile[86][8] = tile[87][8] = 0;
    tile[86][10] = 0xFF;
    for (i = 0; i < 4; ++i) {
        settings[0] = i & 2;
        settings[0x50 / 4] = i & 1;
        P165(0xF18) = persp165_calls = 0;
        result = ow_sw_perspective_simple(&g, &ops);
        expect_i("persp simple route", persp165_calls == 1 &&
                 persp165_va[0] == tail[i] && P165(0xF50) == 0 &&
                 tile[86][6] == 0x3F && (uint32_t)result == (uint32_t)(uintptr_t)rows[1], 1);
    }
    expect_i("persp wide products", tile[86][0] == 1 && (int32_t)tile[86][1] == -1, 1);
    expect_i("persp step precision", tile[170][1] == 0 && (int32_t)tile[87][1] == -1, 1);
    tile[86][8] = tile[87][8] = 0;
    P165(0xF18) = 0;
    F165(0xE88, 0.25f); F165(0xEEC, -5.875f); F165(0xDD0, 4096);
    (void)ow_sw_perspective_simple(&g, &ops);
    expect_i("persp lower limit", tile[86][13], 5120);
    expect_i("persp upper limits", tile[87][0] == 6 && tile[87][13] == 8191 &&
             tile[87][14] == 0x1E00, 1);
#undef P165
#undef F165
}

static void texel166_cases(void)
{
    static uint32_t tile[OW_SW_COLS + 1][16];
    uint16_t image[9 * 12], pal[256];
    uint32_t *t = tile[0], list[2];
    uint8_t tex[64];
    int i, mmx, repeat;
    ow_sw_texel_globals g;
    memset(tile, 0, sizeof tile);
    for (i = 0; i < 64; ++i)
        tex[i] = (uint8_t)i;
    for (i = 0; i < 256; ++i)
        pal[i] = (uint16_t)(0x7000 + i);
    t[9] = 2;
    t[14] = (uint32_t)(uintptr_t)pal;
    list[0] = (uint32_t)(uintptr_t)t;
    g.target = (uint8_t *)image;
    g.queue = list;
    g.count = -1;
    g.texture = tex;
    g.pitch = 24;
    g.after = 8;
    g.skip = 96;
    g.keyed = 0;
    g.u_mask = 7u << 12;
    g.v_mask = 56u << 12;
    t[4] = 0x12345678u;
    ow_sw_draw_texture(&g, 1, 0);
    expect_u("texel negative count", t[4], 0x12345678u);
    g.count = 1;

    for (mmx = 0; mmx <= 1; ++mmx) {
        for (repeat = 0; repeat <= 1; ++repeat) {
            memset(image, 0xCC, sizeof image);
            g.keyed = 0;
            tile[1][0] = 8u << 12;
            tile[OW_SW_COLS][1] = 64u << 12;
            t[2] = t[3] = ~0u;
            t[4] = t[6] = 0x000100FF;
            t[5] = t[7] = 0x8000FF00u;
            ow_sw_draw_texture(&g, mmx, repeat);
            for (i = 0; i < 8; ++i) {
                expect_u("texel row 0", image[i + 1], pal[i]);
                expect_u("texel duplicate", image[13 + i],
                         repeat ? pal[i] : 0xCCCCu);
                expect_u("texel odd row", image[61 + i], pal[40 + i]);
                expect_u("texel odd successor", image[73 + i], 0xCCCCu);
            }
            expect_u("texel leading", image[0], 0xCCCCu);
            expect_u("texel padding", image[9], 0xCCCCu);
            expect_u("texel row 2", image[25], pal[16]);
            expect_u("texel last pixel", image[92], pal[63]);
            expect_u("texel low mask", t[2], ~0x000100FFu);
            expect_u("texel high mask", t[3], ~0x8000FF00u);
            expect_u("texel reset low", t[4], ~0u);
            expect_u("texel reset high", t[5], ~0u);
            expect_u("texel leave draw bits", t[7], 0x8000FF00u);

            /* Keyed full rows use index 255. A scalar partial row
             * uses a zero palette word, including on a complete pair. */
            g.keyed = 1;
            tex[0] = tex[3] = tex[9] = 255;
            pal[2] = 0;
            memset(image, 0xCC, sizeof image);
            t[2] = t[3] = ~0u;
            t[4] = t[6] = 0xFF0D;
            t[5] = t[7] = 0;
            ow_sw_draw_texture(&g, mmx, repeat);
            expect_u("partial key", image[1], mmx ? 0xCCCC : pal[255]);
            expect_u("pair zero color", image[3], mmx ? 0 : 0xCCCC);
            expect_u("pair index 255", image[4], mmx ? 0xCCCC : pal[255]);
            expect_u("full key", image[14], 0xCCCC);
            expect_u("full key next", image[15], pal[10]);
            expect_u("keyed coverage", t[2], ~(mmx ? 0xFD04u : 0xFD09u));

            /* Direct-draw stress case: an intentionally wider
             * consume mask makes the single-pixel asymmetry visible. */
            pal[255] = 0;
            t[2] = t[4] = 255;
            t[6] = 9;
            ow_sw_draw_texture(&g, mmx, repeat);
            expect_u("lone key bits", t[2], mmx ? 0x0D : 0x0F);
            pal[255] = 0x70FF;
            pal[2] = 0x7002;
            tex[0] = 0; tex[3] = 3; tex[9] = 9;
        }

        memset(image, 0xCC, sizeof image);
        g.keyed = 0;
        g.skip = 98;
        t[0] = tile[OW_SW_COLS][0] = 0x1001;
        tile[1][0] = 0xFF8;
        t[2] = t[3] = ~0u;
        t[4] = 0xC0;
        t[6] = 0;
        t[5] = t[7] = 3;
        ow_sw_draw_texture(&g, mmx, 0);
        expect_u("empty half still consumes", t[2], ~0xC0u);
        expect_u("half skip", image[50], pal[33]);
        expect_u("negative delta", image[51], pal[32]);
        g.skip = 96;
        t[0] = tile[1][0] = tile[OW_SW_COLS][0] = 0;

        /* Carry from two fractional lanes exists only in the
         * scalar address calculation. */
        t[0] = t[1] = 0x800;
        g.u_mask = g.v_mask = 0xFFF;
        t[4] = t[6] = 1;
        t[5] = t[7] = 0;
        ow_sw_draw_texture(&g, mmx, 0);
        expect_u("masked carry", image[1], pal[mmx ? 0 : 1]);
        t[0] = t[1] = 0;
        g.u_mask = 7u << 12;
        g.v_mask = 56u << 12;
    }
}

static void raster166_cases(void)
{
    static uint32_t tile[2 * OW_SW_COLS][16];
    static uint16_t palette[0x4000], dither[68];
    static uint8_t texels[64];
    static const unsigned drawn[6] = {7, 8, 29, 33, 49, 63};
    static const uint16_t expected[4][2] = {
        {0x5322, 0x5123}, {0x3981, 0x3881},
        {0x5022, 0x5023}, {0x5024, 0x5024}
    };
    uint16_t image[100], ref[100];
    uint32_t p[0x1A0 / 4], settings[0x38 / 4];
    uint32_t regular[2], overlap[1], result;
    uint32_t *t = tile[0], *right = tile[1], *below = tile[OW_SW_COLS];
    ow_sw_raster_globals g;
    unsigned i;

    memset(p, 0, sizeof p);
    memset(settings, 0, sizeof settings);
    memset(tile, 0, sizeof tile);
    memset(image, 0xCD, sizeof image);
    memset(ref, 0xCD, sizeof ref);
    regular[0] = (uint32_t)(uintptr_t)tile[2];
    regular[1] = overlap[0] = (uint32_t)(uintptr_t)t;
    g.state = (uint8_t *)p;
    g.settings = (const uint8_t *)settings;
    g.target = (uint8_t *)image;
    g.regular = regular;
    g.overlap = overlap;
    g.dither = NULL;
#define R166(a) p[((a) - 0xDD0) / 4]
    R166(0xF50) = ~0u;
    expect_u("raster empty lit", ow_sw_draw_lit(0x87654321u, &g), 0x87654321u);
    expect_u("raster negative count", ow_sw_draw_overlap(42, &g), 42);
    expect_u("raster empty mask", ow_sw_draw_mask(63, &g), 63);

    /* One blank tile then one spanning eight rows. The second tile
     * samples texels 8*y+x, skips two rows and hits five clear keys.
     * The odd byte offset at +24 rounds down to a 16-bit boundary. */
    for (i = 0; i < 0x4000; ++i)
        palette[i] = (uint16_t)(0x5000 + i);
    for (i = 0; i < 64; ++i)
        texels[i] = (uint8_t)(0x20 + i);
    texels[0] = texels[14] = texels[31] = texels[32] = texels[59] = 0xFF;
    R166(0xE58) = (uint32_t)(uintptr_t)texels;
    R166(0xE0C) = 0x7000;
    R166(0xDFC) = 0x38000;
    R166(0xE00) = 2;
    R166(0xE44) = 10;
    R166(0xE4C) = 40;
    R166(0xF6C) = 0xABBAF7DEu;
    R166(0xF18) = 2;
    tile[2][2] = 0xFF;
    tile[2][4] = 0x0F;
    t[2] = t[3] = ~0u;
    t[4] = t[6] = 0xA0004181u;
    t[5] = t[7] = 0x88020003u;
    t[9] = 5;
    t[13] = 0x300;
    t[14] = (uint32_t)(uintptr_t)palette;
    right[0] = 0x8000;
    below[1] = 0x40000;
    right[13] = 0x2FD;
    below[13] = 0x30F;
    result = ow_sw_draw_lit(0, &g);
    expect_u("raster lit last tile", result, regular[1]);
    expect_u("raster lit count retained", R166(0xF18), 2);
    expect_u("raster blank retires mask", tile[2][2], 0xF0);
    for (i = 0; i < 6; ++i) {
        unsigned k = drawn[i];
        ref[2 + 10 * (k / 8) + k % 8] = (uint16_t)(0x5020 + k);
    }
    expect_i("raster coverage and pitch", memcmp(image, ref, sizeof ref), 0);
    expect_u("raster lit low", t[2], 0xDFFFFE7Fu);
    expect_u("raster lit high", t[3], 0x7FFDFFFDu);
    expect_u("raster lit reset", t[4] & t[5], ~0u);
    expect_i("raster queue masks kept", t[6] == 0xA0004181u &&
             t[7] == 0x88020003u, 1);
    expect_i("raster raw UV", R166(0xF44) == 0x8000 && R166(0xF28) == 0 &&
             R166(0xF40) == 0 && R166(0xF2C) == 0x40000, 1);
    expect_i("raster stepped UV", R166(0xDE0) == 0x1000 && R166(0xDD4) == 0 &&
             R166(0xDDC) == 0 && R166(0xDD8) == 0x8000, 1);
    expect_i("raster signed light", R166(0xDF0) == ~0u && R166(0xDF4) == 1, 1);

    /* A regular bit in the upper half changes the lower-half exit.
     * Exclude pixels outside +8 or +28, then halve masked colors. */
    R166(0xF50) = 1;
    R166(0xF18) = 0;
    memset(image, 0xCD, sizeof image);
    memset(ref, 0xCD, sizeof ref);
    t[2] = 7; t[3] = 0x88;
    t[4] = 0x27; t[5] = 0x88;
    t[6] = 0; t[7] = 8;
    t[10] = 0x2B; t[11] = 0x80;
    result = ow_sw_draw_overlap(1, &g);
    expect_u("raster overlap result", result, overlap[0]);
    ref[3] = 0x2800;
    ref[49] = 0x2823;
    expect_i("raster half colors", memcmp(image, ref, sizeof ref), 0);
    expect_i("raster pending coverage", t[2] == 7 && t[3] == 0x88, 1);
    expect_i("raster pending masks", t[4] == 0x26 && t[5] == 0x88, 1);
    expect_i("raster overlap retained", t[10] == 9 && t[11] == 0, 1);

    t[2] = t[4] = t[10] = 3;
    t[3] = t[5] = t[11] = 0x80;
    t[7] = 0;
    (void)ow_sw_draw_overlap(0, &g);
    expect_i("raster retire coverage", t[2] == 1 && !t[3], 1);
    expect_u("raster retire masks", t[4] & t[5], ~0u);
    expect_i("raster retire overlap", t[10] == 1 && !t[11], 1);

    /* 4FDCA4 needs no frame, palette or settings. The high return
     * excludes old overlap and includes an unvisited input mask bit. */
    regular[0] = overlap[0];
    R166(0xF18) = 1;
    R166(0xDF0) = 123;
    R166(0xDF4) = 456;
    g.settings = NULL;
    g.target = NULL;
    t[14] = 0;
    t[4] = t[6] = 5;
    t[5] = 0x80000003u;
    t[7] = 3;
    t[10] = 0x80; t[11] = 0x10;
    result = ow_sw_draw_mask(0, &g);
    expect_u("raster mask result", result, 0x80000002u);
    expect_u("raster mask low", t[10], 0x84);
    expect_u("raster mask high", t[11], 0x80000012u);
    expect_u("raster mask reset", t[4] & t[5], ~0u);
    expect_i("raster mask coverage", t[2] == 1 && !t[3], 1);
    expect_i("raster mask light untouched", R166(0xDF0) == 123 &&
             R166(0xDF4) == 456, 1);

    /* No low half. SAR 1 of +7 advances U to 0x1000 and light to
     * 0x2303. A blank row between the two hits leaves dither entries
     * 4 and 13 active. Distinct pitch terms catch a collapsed stride. */
    memset(dither, 0x77, sizeof dither);
    dither[4] = 2;
    dither[13] = 0x102;
    g.settings = (const uint8_t *)settings;
    g.target = (uint8_t *)(image + 4);
    settings[0x34 / 4] = 1;
    R166(0xE00) = 3;
    R166(0xE44) = 13;
    R166(0xE4C) = 31;
    R166(0xDFC) = 0x7000;
    t[0] = 0xFFD; t[1] = 0x2004; t[13] = 0x2300;
    right[0] = 0x8FFD; right[1] = 0x2004; right[13] = 0x22FF;
    below[0] = 0x1004; below[1] = 0x1FFD; below[13] = 0x2307;
    t[9] = 0xFFFFFFFDu;
    t[12] = 3;
    t[14] = (uint32_t)(uintptr_t)palette;
    for (i = 0; i < 4; ++i) {
        memset(image, 0xCD, sizeof image);
        memset(ref, 0xCD, sizeof ref);
        t[2] = t[4] = t[6] = t[10] = 0;
        t[3] = t[5] = t[11] = 0x40002;
        t[7] = i == 1 ? 0 : 0x40002;
        settings[0x30 / 4] = i != 2;
        R166(0xE24) = i == 3 ? 0x40 : 0;
        g.dither = i < 2 ? (const uint8_t *)dither : NULL;
        if (i == 1)
            (void)ow_sw_draw_overlap(0, &g);
        else
            (void)ow_sw_draw_lit(0, &g);
        ref[34] = expected[i][0];
        ref[59] = expected[i][1];
        expect_i("raster skip and shade", memcmp(image, ref, sizeof ref), 0);
    }
    expect_i("raster delta SAR", R166(0xF40) == 7 &&
             R166(0xF2C) == 0xFFFFFFF9u && R166(0xDDC) == 0 &&
             R166(0xDD8) == ~0u && R166(0xDF0) == ~0u &&
             R166(0xDF4) == 0, 1);
#undef R166
}

/* 0x4F9FC4. Record point pairs before their stack storage is reused. */
static uint32_t sp_words[(0xF70 - 0xDC8) / 4], sp_stamp;
static uint8_t sp_lines[4 * 64];
static int32_t sp_xy[4][4], sp_args[4];
static unsigned sp_preps, sp_scans, sp_rgb_n, sp_seen, sp_cover;
#define SCR(off) sp_words[((off) - 0xDC8) / 4]

static int32_t sp_record(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4FB8B4) {
        if (sp_scans || sp_preps >= 4 ||
            (uintptr_t)a->eax != (uintptr_t)(sp_lines + 64 * sp_preps)) {
            expect_i("prepare order", 0, 1);
            return 0;
        }
        memcpy(sp_xy[sp_preps], (void *)(uintptr_t)a->edx, 8);
        memcpy(sp_xy[sp_preps] + 2, (void *)(uintptr_t)a->ebx, 8);
        ++sp_preps;
        return 0;
    }
    if (va == 0x510790) {
        if (sp_scans >= sp_preps ||
            (uintptr_t)a->eax != (uintptr_t)(sp_lines + 64 * sp_scans))
            expect_i("scan order", 0, 1);
        SCR(0xE60) = sp_cover;
        return 700 + ++sp_scans;
    }
    if (va == 0x4E8000) {
        ++sp_rgb_n;
        expect_i("pack red first", a->eax, 0x123456);
        return 0x7654ABCDu;
    }
    sp_seen = va;
    sp_args[0] = a->eax;
    sp_args[1] = a->edx;
    sp_args[2] = a->ebx;
    sp_args[3] = a->ecx;
    return -167;
}

static int32_t sp_run(uint8_t *p, unsigned kind, unsigned covered,
                      ow_sw_packet_globals *g)
{
    static const ow_render_ops ops = { sp_record };
    unsigned i;
    int32_t result;
    memset(sp_words, 0x55, sizeof sp_words);
    sp_stamp = 0xFFFFFFFFu;
    sp_seen = sp_preps = sp_scans = sp_rgb_n = 0;
    sp_cover = covered;
    p[7] = (uint8_t)kind;
    result = ow_packet_submit_software(p, g, &ops);
    if (sp_stamp || SCR(0xF18) || SCR(0xF50) || sp_preps != sp_scans)
        expect_i("dispatch reset", 0, 1);
    for (i = 0; i < sp_preps; ++i)
        if (memcmp(&sp_xy[i][2], sp_xy[(i + 1) % sp_preps], 8) != 0)
            expect_i("edge closes", 0, 1);
    return result;
}

static void sp_point(uint8_t *p, int x, int y)
{
    wr32(p, 0, (uint16_t)x | ((uint32_t)(uint16_t)y << 16));
}

static void software167_cases(void)
{
    static uint8_t p[160], t[96], m[248];
    ow_sw_packet_globals g = {sp_words, &sp_stamp, sp_lines, t, m, 1, 0};
    static const int32_t xyuv[] = {100,50,-76,-10,3,7,32,96,128,32,1,1};
    memset(p, 0, sizeof p);
    memset(t, 0, sizeof t);
    memset(m, 0, sizeof m);
    wr32(t, 48, 0xF60D);
    wr32(t, 52, 64);
    wr32(t, 56, 8);
    wr32(t, 60, 0x1000);
    expect_i("unknown masked type", sp_run(p, 0xFF, 1, &g), 0xFD);
    expect_i("unknown clears coverage", SCR(0xE60), 0);
    expect_i("unknown leaves bounds", SCR(0xF10), 0x55555555);
    wr32(p, 4, 0x563412);
    sp_point(p+8, -800, -16);
    sp_point(p+12, 3, 4);
    sp_point(p+16, -5, -6);
    sp_point(p+20, 7, 8);
    expect_i("offscreen line return", sp_run(p, 0x42, 0, &g), -167);
    expect_i("line", sp_seen, 0x4FDF0C);
    expect_i("signed line start", sp_args[0], -800);
    expect_i("line end", sp_args[3], 4);
    expect_i("line keeps low mask", SCR(0xF6C), 0xABCD5555u);
    expect_i("line leaves fill", SCR(0xDC8), 0x55555555);
    sp_run(p, 0xC0, 0, &g);
    expect_i("alternate line", sp_seen, 0x4FE084);
    sp_run(p, 0x50, 0, &g);
    expect_i("fixed colour", SCR(0xF6C), 0x00FE5555);
    expect_i("third point", sp_args[3], -6);
    expect_i("fixed skips pack", sp_rgb_n, 0);
    expect_i("empty solid", sp_run(p, 0x20, 0, &g), 0xABCD);
    expect_i("solid no queue", sp_seen, 0);
    expect_i("solid fill", SCR(0xDC8), 0xABCDABCDu);
    expect_i("solid triangle", sp_scans, 3);
    sp_run(p, 0x28, 1, &g);
    expect_i("solid queue", sp_seen, 0x4FBDE4);
    expect_i("solid swap", sp_xy[2][0], 736);
    expect_i("solid fourth", sp_xy[3][1], 320);
    p[6] = 3;
    expect_i("solid list empty", sp_run(p, 0xB2, 0, &g), 3);
    expect_i("list direct colour", SCR(0xDCC), 0x34123412);
    sp_run(p, 0xB0, 1, &g);
    expect_i("list EAX", sp_args[0], 3);
    expect_i("list raw coordinates", sp_xy[0][0], (int32_t)rd32(p, 8));

    memset(p, 0, sizeof p);
    sp_point(p+8, -17, 5); p[12]=250; p[13]=3;
    sp_point(p+16, 2, 9); p[20]=7; p[21]=242;
    sp_point(p+24, 7, -4); p[28]=63; p[29]=35;
    wr32(p, 32, 0xF001);
    expect_i("texture scan result", sp_run(p, 0x24, 0, &g), 703);
    expect_i("negative dU", SCR(0xDE0), -45025);
    expect_i("dV after divide", SCR(0xDD4), 2237504);
    expect_i("triangle dUy", SCR(0xDDC), -34961);
    expect_i("triangle dVy", SCR(0xDD8), 5034688);
    sp_point(p+32, -30, 11); p[36]=155; p[37]=9;
    wr32(p, 40, 1);
    sp_run(p, 0x2E, 1, &g);
    expect_i("2C queue", sp_seen, 0x4FBF38);
    expect_i("2C three edges", sp_scans, 3);
    expect_i("2C last vertex", sp_xy[2][0], -448);
    expect_i("2C dU", SCR(0xDE0), -26599);
    expect_i("2C dVy", SCR(0xDD8), 5086528);
    memcpy(p+32, p+8, 8);
    sp_run(p, 0x2C, 1, &g);
    expect_i("zero determinant", SCR(0xDE0) | SCR(0xDD4) | SCR(0xDDC) | SCR(0xDD8), 0);
    sp_point(p+12, 7, 11);
    wr32(p, 16, 1);
    sp_run(p, 0x74, 1, &g);
    expect_i("74 scale", SCR(0xDD8), 1 << 18);
    expect_i("rectangle corner", sp_xy[2][0], 192);
    expect_i("rectangle base", sp_xy[2][1], 1024);
    wr32(p, 16, 0x0302FCFAu);
    wr32(p, 20, 1);
    sp_run(p, 0x7C, 1, &g);
    expect_i("7C reversed U", SCR(0xDE0), -145115);
    expect_i("7C reversed V", SCR(0xDD8), -5933952);
    wr32(p, 12, 0);
    sp_run(p, 0x7C, 0, &g);
    expect_i("zero spans guarded", SCR(0xDE0) | SCR(0xDD8), 0);

    memset(p, 0, sizeof p);
    p[6] = 3;
    wr32(t, 52, 16);
    wr32(p, 8, 7);
    wr32(p, 0x44, 1);
    memcpy(p+12, xyuv, sizeof xyuv);
    expect_i("affine return", sp_run(p, 0x90, 1, &g), -167);
    expect_i("affine palette", SCR(0xE08), 0x100E);
    expect_i("affine dU", SCR(0xDE0), -26);
    expect_i("affine dV", SCR(0xDD4), -80);
    expect_i("affine dUy", SCR(0xDDC), 48);
    expect_i("affine dVy", SCR(0xDD8), 336);
    expect_i("affine EAX", sp_args[0], 2688);
    p[4] = 0x40;
    memset(p+0x24, 0, 24);
    sp_run(p, 0x90, 1, &g);
    expect_i("affine unlit", SCR(0xE08), 0x1000);
    expect_i("affine collinear", SCR(0xF2C), 0);
    expect_i("affine skipped", sp_run(p, 0x90, 0, &g), 3);
    expect_i("affine no texture", SCR(0xE08), 0x55555555);

    memset(p, 0, sizeof p);
    p[6] = 3;
    wr32(p, 8, 0xABCDEF);
    wr32(p, 12, 0x00010001);
    wr32(p, 16, 0x40000000);
    wr32(p, 24, 0x3F000000);
    wr32(m, 124, 0x40400000);
    wr32(m, 128, 1234);
    expect_i("perspective skip", sp_run(p, 0xA0, 0, &g), 3);
    sp_run(p, 0xA2, 1, &g);
    expect_i("simple", sp_seen, 0x4FC9EC);
    expect_i("perspective reciprocal", SCR(0xDD0), 0x45000000);
    expect_i("perspective green", SCR(0xF48), 0xCD);
    p[4] = 1;
    g.mode = 1;
    sp_run(p, 0xA0, 1, &g);
    expect_i("forced lit", sp_seen, 0x4FC22C);
    expect_i("perspective v", SCR(0xEDC), 0x45000000);
    g.mode = 0;
    p[4] = 0x40;
    sp_run(p, 0xA0, 1, &g);
    expect_i("mask", sp_seen, 0x4FCF3C);
    expect_i("disabled lighting", SCR(0xDD0), 0);
    p[5] = 0x40;
    sp_run(p, 0xA0, 1, &g);
    expect_i("material lit", sp_seen, 0x4FC22C);
    expect_i("material squared", SCR(0xE8C), 0x41100000);
    expect_i("material word", SCR(0xE94), 1234);
    p[4] = 0x82;
    sp_run(p, 0xA0, 1, &g);
    expect_i("mask priority", sp_seen, 0x4FCF3C);
}
#undef SCR

static int ps_n, ps_draws, ps_prim, ps_count;
static uint32_t ps_which[16], ps_value[16];
static const void *ps_data;
static ow_tl_vertex ps_v[4];

static int32_t ps_set(void *dev, int32_t which, int32_t value)
{
    expect_i("packet state device", (uintptr_t)dev, 0xD164);
    if (ps_n < 16) {
        ps_which[ps_n] = which;
        ps_value[ps_n] = value;
    }
    ++ps_n;
    return -7;
}

static int32_t ps_draw(void *dev, int32_t primitive, int32_t type,
                       const void *data, uint32_t count, uint32_t flags)
{
    expect_i("packet draw device", (uintptr_t)dev, 0xD164);
    expect_i("packet vertex type", type, 3);
    expect_i("packet draw flags", flags, 0);
    ps_prim = primitive;
    ps_count = count;
    ps_data = data;
    if (count <= 4)
        memcpy(ps_v, data, count * sizeof(*ps_v));
    ++ps_draws;
    return -164;
}

static void packet164_cases(void)
{
    uint8_t obj[48], p[160], handles[48], textures[96];
    uint32_t state[0x8C / 4];
    uint8_t *s = (uint8_t *)state;
    ow_d3d_ops ops;
    ow_d3d_packet_globals g;
    int i;
    memset(&ops, 0, sizeof(ops));
    ops.set_render_state = ps_set;
    g.ops = &ops;
    g.draw = ps_draw;
    g.state = s;
    g.handles = handles;
    g.textures = textures;
    memset(p, 0, sizeof(p));
    memset(obj, 0, sizeof(obj));
    memset(s, 0, sizeof(state));
    memset(handles, 0, sizeof(handles));
    memset(textures, 0, sizeof(textures));
    wr32(obj, 0x28, 0xD164);
    wr32(handles, 24, 0xFEED);
    wr32(handles, 28, 1);
    wr32(textures, 48 + 4, 31);
    wr32(textures, 48 + 8, 37);
    wr32(textures, 48 + 0x10, 1);
    ps_n = ps_draws = 0;
    expect_i("TL stride", sizeof(*ps_v), 32);
    expect_i("unknown packet", ow_packet_submit_d3d(obj, p, -987, &g), -987);
    expect_i("unknown no calls", ps_n + ps_draws, 0);

    wr32(p, 4, 0x80330001);
    wr32(p, 8, 0xFFFFA001);
    expect_i("direct draw failure", ow_packet_submit_d3d(obj, p, 0, &g), -164);
    expect_i("direct data", ps_data == p + 20, 1);
    expect_i("direct count", ps_count, 0x33);
    expect_i("direct fan", ps_prim, 6);
    expect_i("direct state calls", ps_n, 7);
    expect_i("fog first", ps_which[0], 0x1C);
    expect_i("handle second", ps_value[1], 0xFEED);
    expect_i("filtered", ps_value[2], 2);
    expect_i("blend on", ps_value[4], 1);
    expect_i("texture id", rd32(s, 0x88), 1);
    (void)ow_packet_submit_d3d(obj, p, 0, &g);
    expect_i("cached draw", ps_draws, 2);
    expect_i("cached states", ps_n, 7);
    wr32(p, 4, 0x82030040);
    wr32(p, 8, 0xAFFE);
    wr32(p, 12, 2);
    ps_n = 0;
    (void)ow_packet_submit_d3d(obj, p, 0, &g);
    expect_i("untextured id still written", rd32(s, 0x88), 0xFFE);
    expect_i("untextured fog off", ps_value[0], 0);
    expect_i("untextured unbind", ps_which[1], 1);
    expect_i("direct blend source", ps_value[2], 1);
    wr32(s, 0x28, 7);
    (void)ow_packet_submit_d3d(obj, p, 0, &g);
    expect_i("nonboolean TL cache", rd32(s, 0x28), 7);

    wr32(p, 4, 0x28FF0201);
    wr32(p, 8, 0x7FFF8000);
    wr32(p, 12, 0x8001FFFF);
    wr32(p, 16, 0x00060005);
    wr32(p, 20, 0x00080007);
    wr32(s, 0x58, 42);
    ps_n = 0;
    expect_i("flat result", ow_packet_submit_d3d(obj, p, 0, &g), -164);
    expect_i("flat fog", ps_which[0], 0x1C);
    expect_i("flat unbind", ps_which[1], 1);
    expect_i("flat blend", ps_which[2], 0x1B);
    expect_i("flat count", ps_count, 4);
    expect_f("flat negative", ps_v[0].x, -32768.0f);
    expect_f("flat diagonal", ps_v[2].x, 7);
    expect_f("flat final", ps_v[3].y, 6);
    expect_u("flat colour", ps_v[1].diffuse, 0xFF0102FF);
    expect_f("flat depth", ps_v[0].z, 0.1f);
    expect_f("flat rhw", ps_v[0].rhw, 10.0f);
    p[7] = 0x22;
    (void)ow_packet_submit_d3d(obj, p, 0, &g);
    expect_i("flat triangle", ps_count, 3);
    expect_u("translucent", ps_v[2].diffuse, 0x800102FF);
    for (i = 0; i < 2; ++i) {
        p[7] = i ? 0xC2 : 0x40;
        wr32(s, 0x78, 1);
        wr32(s, 0x58, 0xFEED);
        ps_n = 0;
        (void)ow_packet_submit_d3d(obj, p, 0, &g);
        expect_i("line", ps_prim, 3);
        expect_i("line count", ps_count, 2);
        expect_i("line blend first", ps_which[0], 0x1B);
        expect_i("line unbind last", ps_which[3], 1);
        expect_f("line y", ps_v[1].y, -32767);
        expect_u("line colour", ps_v[0].diffuse, i ? 0x640102FF : 0xFF0102FF);
    }

    wr32(s, 0x78, 0);
    wr32(handles, 28, 0xFFFFFFFFu);
    for (i = 0; i < 2; ++i) {
        p[7] = i ? 0x2C : 0x24;
        wr32(p, 12, 0xABCD0311);
        wr32(p, 24, 0x00330022);
        wr32(p, 32, 0xF000A001);
        wr32(p, 40, 0xE000A001);
        (void)ow_packet_submit_d3d(obj, p, 0, &g);
        expect_i("textured count", ps_count, 3 + i);
        expect_i("signed slot blend", rd32(s, 0), 0);
        expect_f("textured order", ps_v[2].y, 51);
        expect_u("polygon U", rd32((uint8_t *)ps_v, 24), 0x3F0C6319);
        expect_u("polygon V", rd32((uint8_t *)ps_v, 28), 0x3DA60DD6);
    }
    p[7] = 0x74;
    wr32(p, 12, 0x8001FFFF);
    wr32(p, 16, 0xA001);
    wr32(textures, 48 + 0x2C, 1);
    (void)ow_packet_submit_d3d(obj, p, 0, &g);
    expect_f("wide rectangle X", ps_v[2].x, 32767);
    expect_f("wide rectangle Y", ps_v[2].y, 65536);
    wr32(p, 12, 0x00030011);
    (void)ow_packet_submit_d3d(obj, p, 0, &g);
    expect_u("stored U scale", rd32((uint8_t *)&ps_v[2], 24), 0x3F0C6318);
    expect_u("stored V scale", rd32((uint8_t *)&ps_v[2], 28), 0x3DA60DD7);
    wr32(textures, 48 + 0x2C, 0);
    wr32(p, 12, 0x00030006);
    (void)ow_packet_submit_d3d(obj, p, 0, &g);
    expect_u("filtered U", rd32((uint8_t *)&ps_v[2], 24), 0x3E5050FC);
    expect_u("filtered V", rd32((uint8_t *)&ps_v[2], 28), 0x3DBD3DE6);
    p[7] = 0x7E;
    wr32(p, 16, 0x00000306);
    wr32(p, 20, 0xA001);
    wr32(s, 0x78, 1);
    (void)ow_packet_submit_d3d(obj, p, 0, &g);
    expect_u("sprite stipple", ps_v[3].diffuse, 0x640102FF);
    expect_u("sprite reversed U", rd32((uint8_t *)ps_v, 24), 0x3E5050FC);
    expect_u("sprite reversed V", rd32((uint8_t *)ps_v, 28), 0x3DBD3DE6);
    expect_u("sprite U bias", rd32((uint8_t *)&ps_v[2], 24), 0x3C842108);
    expect_u("sprite V bias", rd32((uint8_t *)&ps_v[2], 28), 0x3C5D67C9);
}

static void d3d_blend163_cases(void)
{
    static const struct {
        const char *name;
        int32_t mode, stipple;
        uint32_t enabled, src, dst;
        int32_t result, calls;
        /* Each expected call packs state in the high byte. */
        int32_t sequence[3];
    } t[] = {
        { "blend enable all", 0, 0, 0, 0, 0, 33, 3,
          { 0x1B01, 0x1305, 0x1406 } },
        { "blend mode one dst", 1, 0, 1, 5, 1, -11, 1, { 0x1406 } },
        { "blend mode two src", 2, 0, 1, 5, 6, -11, 1, { 0x1301 } },
        { "blend mode three disable", 3, 0, 1, 1, 2, 0, 1, { 0x1B00 } },
        { "blend mode four hit", 4, 0, 1, 5, 6, 0, 0, { 0 } },
        { "blend enable reset", 4, 0, 0, 5, 6, 0, 1, { 0x1B01 } },
        { "blend unknown enable", -1, 0, 0, 3, 4, -11, 1, { 0x1B01 } },
        { "blend unknown ECX", 5, 0, 1, 3, 4, 91, 0, { 0 } },
        { "blend nonboolean", 2, 0, 7, 0, 0, 22, 2, { 0x1301, 0x1406 } },
        { "stipple on", 4, -1, 0, 1, 2, 33, 3,
          { 0x1B01, 0x2701, 0x2101 } },
        { "stipple off", 3, 1, 1, 5, 6, 33, 3,
          { 0x1B00, 0x2700, 0x2100 } },
        { "stipple hit ECX", 0, 1, 1, 1, 2, 91, 0, { 0 } },
        { "stipple off ECX", 3, 1, 0, 5, 6, 91, 0, { 0 } }
    };
    ow_d3d_ops ops = d3d_test_ops;
    uint8_t obj[0x2C], expected[0x5C];
    size_t i;
    int32_t j, r;
    ops.set_render_state = blend163_rs;
    memset(obj, 0, sizeof obj);
    wr32(obj, 0x28, 0xB163u);
    for (i = 0; i < sizeof t / sizeof t[0]; ++i) {
        memset(blend163_state, 0xA5, sizeof blend163_state);
        wr32(blend163_state, 0, t[i].enabled);
        wr32(blend163_state, 0x50, t[i].src);
        wr32(blend163_state, 0x54, t[i].dst);
        memcpy(expected, blend163_state, sizeof expected);
        blend163_bad = rs_n = 0;
        rs_rets[0] = -11;
        rs_rets[1] = 22;
        rs_rets[2] = 33;
        r = ow_d3d_set_blend(obj, t[i].mode, 91, blend163_state,
                             t[i].stipple, &ops);
        for (j = 0; j < t[i].calls; ++j) {
            int32_t which = t[i].sequence[j] >> 8;
            int32_t value = t[i].sequence[j] & 255;
            if (which == 0x1B || which == 0x13 || which == 0x14)
                wr32(expected, which == 0x1B ? 0 :
                     (which == 0x13 ? 0x50 : 0x54), (uint32_t)value);
            if (rs_states[j] != which || rs_values[j] != value)
                blend163_bad++;
        }
        expect_i(t[i].name, r, t[i].result);
        expect_i(t[i].name, rs_n, t[i].calls);
        expect_i(t[i].name, blend163_bad, 0);
        expect_i(t[i].name, memcmp(expected, blend163_state,
                                   sizeof expected), 0);
    }
    rs_n = 0;
    memset(rs_rets, 0, sizeof rs_rets);
}

/* Exercise the real fixed-point helpers through the render adapter. */
static int32_t part163_global[9];
static char part163_trace[24];
static int part163_n;

static int32_t part163_regs(uint32_t va, ow_cb_args *a)
{
    const int32_t *x = (const int32_t *)(uintptr_t)a->eax;
    int32_t *y = (int32_t *)(uintptr_t)a->edx;
    int32_t *z = (int32_t *)(uintptr_t)a->ebx;
    int32_t result = 0;
    char c;
    switch (va) {
    case 0x4C6684: c = 'T'; ow_mat3_mul_vec_t(x, y, z); break;
    case 0x4C6610: c = 'V'; ow_mat3_mul_vec(x, y, z); break;
    case 0x4C57DC: c = 'X'; result = ow_transform_transpose(x, y); break;
    case 0x4C5500: c = 'B'; result = ow_transform_basis(x, part163_global); break;
    case 0x4C5AA0:
        c = 'M';
        ow_mat3_mul_global(part163_global, x, y);
        result = a->edx;
        break;
    default: c = '?'; break;
    }
    if (part163_n < 23) {
        part163_trace[part163_n++] = c;
        part163_trace[part163_n] = 0;
    }
    return result;
}

static void render_part163_cases(void)
{
    static const ow_render_ops ops = { part163_regs };
    static const int32_t local[9] = { 0,-4096,0, 4096,0,0, 0,0,4096 };
    static const int32_t first[9] = { 0,4096,0, -4096,0,0, 0,0,4096 };
    static const int32_t second[9] = { 4096,0,0, 0,-4096,0, 0,0,-8192 };
    static const int32_t camera[9] = { 4096,0,0, 0,8192,0, 0,0,12288 };
    static const int32_t view[9] = { 16384,0,0, 0,12288,0, 0,0,8192 };
    static const int32_t basis[9] = { 0,4096,0, -8192,0,0, 0,0,12288 };
    static const int32_t product[9] = { 0,16384,0, -12288,0,0, 0,0,8192 };
    static const int32_t forced1[9] = { 4096,0,0, 0,4096,0, 0,0,4096 };
    static const int32_t forced2[9] = { 0,4096,0, 4096,0,0, 0,0,-8192 };
    static uint8_t p[0x170], parent[0xB4], node[0x18], root[0x60], out[0x30];
    int32_t point[3] = { 3, 2, 8 };
    uint64_t pair;
    uint32_t dest = (uint32_t)(uintptr_t)out;
    memset(p, 0xA5, sizeof p);
    memset(out, 0xCC, sizeof out);
    wr32(p, 0x14, (uint32_t)(uintptr_t)parent);
    wr32(p, 0x160, (uint32_t)(uintptr_t)node);
    wr32(parent, 8, (uint32_t)(uintptr_t)root);
    memcpy(root + 0x3C, view, sizeof view);
    memcpy(parent + 0x24, camera, sizeof camera);
    memcpy(parent + 0x54, first, sizeof first);
    memcpy(parent + 0x84, second, sizeof second);
    memcpy(p + 0xB4, local, sizeof local);
    wr32(parent, 0x18, 0x7FFFFFFFu);
    wr32(parent, 0x1C, 5);
    wr32(parent, 0x20, 3);
    wr32(p, 0xEC, 0x80000004u);
    wr32(p, 0xF0, (uint32_t)-3);
    wr32(p, 0xF4, 5);
    wr32(node, 0x10, 2);
    part163_n = 0;
    node[0] = 2;
    pair = ow_render_part_visible(p, point, &ops);
    expect_i("part type bypass", (int32_t)pair, 1);
    expect_u("part bypass EDX", (uint32_t)(pair >> 32),
             (uint32_t)(uintptr_t)point);
    node[0] = 1;
    node[0x15] = 4;
    expect_i("part flags bypass", (int32_t)ow_render_part_visible(p, point, &ops), 1);
    expect_i("part bypass calls", part163_n, 0);
    node[0x15] = 0;
    pair = ow_render_part_visible(p, point, &ops);
    expect_i("part edge inclusive", (int32_t)pair, 1);
    expect_i("part ignores last Z", (int32_t)(pair >> 32), -16);
    point[2] = -3;
    part163_n = 0;
    pair = ow_render_part_visible(p, point, &ops);
    expect_i("part first Z rejects", (int32_t)pair, 0);
    expect_str("part first only", part163_trace, "T");
    expect_u("part test read only", rd32(p, 0x16A), 0xA5A5A5A5u);

    wr32(parent, 0x84, (uint32_t)-4096);
    part163_n = 0;
    pair = ow_render_part_transform(p, out, 0, &ops);
    expect_str("part second rejects", part163_trace, "TT");
    expect_u("part rejected EAX", (uint32_t)pair, (uint32_t)(uintptr_t)(parent + 0x84));
    expect_i("part rejected EDX", (int32_t)(pair >> 32), -16);
    expect_u("part reject word", rd32(p, 0x16A), 0xA5A50000u);
    expect_u("part reject no vector", rd32(p, 0x18), 0xA5A5A5A5u);
    expect_u("part reject no matrix", rd32(out, 0), 0xCCCCCCCCu);
    wr32(parent, 0x84, 4096);
    part163_n = 0;
    pair = ow_render_part_transform(p, out, 0, &ops);
    expect_str("part transform order", part163_trace, "TTVXBMXBM");
    expect_u("part accept EAX", (uint32_t)pair, dest);
    expect_u("part accept EDX", (uint32_t)(pair >> 32), dest);
    expect_u("part accept word", rd32(p, 0x16A), 0xA5A50001u);
    expect_i("part X", (int32_t)rd32(p, 0x18), -2);
    expect_i("part Y wrapped", (int32_t)rd32(p, 0x1C), 3);
    expect_i("part Z", (int32_t)rd32(p, 0x20), 8);
    expect_i("part camera basis", memcmp(p + 0x24, basis, sizeof basis), 0);
    expect_i("part output basis", memcmp(out, product, sizeof product), 0);
    expect_u("part output tail", rd32(out, 0x24), 0xCCCCCCCCu);
    expect_i("part final binding", memcmp(part163_global, view, sizeof view), 0);
    expect_u("part no force", rd32(p, 0x54) & rd32(p, 0x84), 0xA5A5A5A5u);
    wr32(p, 0xF0, (uint32_t)-2);
    part163_n = 0;
    pair = ow_render_part_transform(p, out, 0, &ops);
    expect_u("part first reject EAX", (uint32_t)pair, (uint32_t)(uintptr_t)(parent + 0x54));
    expect_i("part first reject EDX", (int32_t)(pair >> 32), 8);
    part163_n = 0;
    (void)ow_render_part_transform(p, out, -1, &ops);
    expect_str("part force order", part163_trace, "TVXBMBMBMXBM");
    expect_u("part force word", rd32(p, 0x16A), 0xA5A50001u);
    expect_i("part force X", (int32_t)rd32(p, 0x18), -3);
    expect_i("part force first", memcmp(p + 0x54, forced1, sizeof forced1), 0);
    expect_i("part force second", memcmp(p + 0x84, forced2, sizeof forced2), 0);
    expect_i("part force output", memcmp(out, product, sizeof product), 0);
    expect_i("part force binding", memcmp(part163_global, view, sizeof view), 0);
}

static int compact_stop, compact_grad, compact_seg, compact_fail;

static int32_t compact_dc(void *surface, int32_t arg)
{
    expect_i("DC surface", (int32_t)(uintptr_t)surface, 0xA551);
    expect_i("DC argument", arg, 12);
    return -5;
}

static int32_t compact_regs(uint32_t addr, ow_cb_args *a)
{
    int i;
    int32_t *p = (int32_t *)(uintptr_t)a->eax;
    uint8_t *dst = (uint8_t *)(uintptr_t)a->edx;
    switch (addr) {
    case 0x4E72C8: return 640;
    case 0x4E72D4:
        expect_f("width stored first", rm_stflt(0x28), 639.9f);
        return 480;
    case 0x4D7E70:
    case 0x4D4EA4:
        expect_f("height before dispatch", rm_stflt(0x2C), 479.9f);
        expect_i("context", (uint8_t *)p == rm_a0, 1);
        expect_i("packet", dst == rm_pix, 1);
        if (addr == 0x4D4EA4) {
            expect_i("forward count", a->ebx, 3);
            expect_i("forward texture", (uint8_t *)(uintptr_t)a->ecx == rm_texs, 1);
            expect_i("forward stack", a->stack[0], 99);
        }
        return 37;
    case 0x4C6084:
        for (i = 0; i < 3; ++i)
            lt_wrf(dst, i * 4, (float)p[i]);
        break;
    case 0x4D6F40:
        ++compact_seg;
        /* fall through */
    case 0x4D6E10:
        if (compact_fail)
            return 0;
        tex_wr32(rm_state, 0x11C, 4);
        lt_wrf(rm_state, 0x5C, 19.875f);
        lt_wrf(rm_state, 0x70, 5.0f);
        return 1;
    case 0x4D5BD4:
        expect_i("clip axis", a->ebx, 2);
        expect_i("clip plane", a->ecx, rm_clips ? (rm_clips >= 3) : 10);
        expect_i("clip sign", a->stack[0], rm_clips && !(rm_clips & 1) ? -1 : 1);
        ++rm_clips;
        memcpy(dst, p, 4 + p[0] * 4);
        if (compact_stop == rm_clips)
            tex_wr32(dst, 0, 0);
        break;
    case 0x4D5E70:
        ++compact_grad;
        break;
    case 0x4D638C:
    case 0x4D7950:
        tex_wr32(rm_state, 0xB4, 0x2468);
        /* fall through */
    case 0x4C623C:
    case 0x4E729C:
        return rm_regs(addr, a);
    default: expect_i("unexpected sprite call", addr, 0);
    }
    return 0;
}

static void compact_cases(void)
{
    static const ow_render_ops ops = { compact_regs };
    int32_t mode, i, j;
    float scale;
    uint64_t ret;
    rm_reset();
    tex_wr32(rm_texs, 0x94 + 8, 0x12340014);
    tex_wr32(rm_texs, 0x94 + 12, 0xFFFFFFFE);
    tex_wr32(rm_texs, 0x94 + 16, 0xFFFF0001);
    tex_wr32(rm_texs, 0x94 + 20, 19);
    expect_i("view address", ow_view_words(rm_ctx, rm_texs, 1), (int32_t)(uintptr_t)rm_ctx);
    expect_u("view pair A", tex_rd32(rm_ctx, 0), 0x00130001);
    expect_u("view pair B", tex_rd32(rm_ctx, 4), 0xFFFE0014);

    expect_i("sprite wrapper", ow_sprite_bounds(rm_a0, rm_pix, rm_state, &ops), 37);
    expect_i("mesh wrapper", ow_mesh_bounds(rm_a0, rm_pix, 3, rm_texs, 99,
             rm_state, &ops), 37);
    expect_i("scale mask", ow_render_scale(36, &mode, &scale), 16);
    expect_i("raw shift", mode, 36);
    expect_f("scale fraction", scale, 0.0625f);
    expect_i("option rejected", ow_render_option(-1, &mode), -1);
    expect_i("option unchanged", mode, 36);
    ow_render_option(3, &mode);
    expect_i("option changed", mode, 3);
    expect_i("clip chop", ow_render_clip_integer(-9.875f), -9);
    tex_wr32(rm_ctx, 0x14, 0xA551);
    ret = ow_surface_dc(rm_ctx, 12, 0, compact_dc);
    expect_u("DC EBX", (uint32_t)(ret >> 32), 0xA551);
    expect_i("DC status", (int32_t)ow_surface_dc(NULL, 12, 0xA551, compact_dc), -5);
    for (i = 0; i <= 4; ++i) {
        rm_reset();
        compact_seg = compact_grad = 0;
        rm_d3d_v = i == 3;
        tex_wr32(rm_pix, 0x34, (i << 16) | 0x10000000u);
        tex_wr32(rm_pix, 0x3C, 0x02000003);
        tex_wr32(rm_pix, 0x10, 8);
        tex_wr32(rm_pix, 0x14, 12);
        lt_wrf(rm_state, 0x18, 2.0f);
        lt_wrf(rm_state, 0x1C, 3.0f);
        for (j = 0; j < i; ++j)
            tex_wr32(rm_pix, 12 + j * 12, 23 - j);
        if (i != 2) {
            rm_pix[0] = i == 3 ? 3 : 4;
            tex_wr32(rm_pix, 0x40, 0x00040007);
            tex_wr32(rm_pix, 0x40 + 4 * rm_pix[0], 0x2001);
            tex_wr32(rm_texs, 0x40, 1);
        }
        expect_i("submit result", ow_sprite_submit(rm_a0, rm_pix, 1, &RG, &ops), 0x2468);
        expect_u("submit cursor", tex_rd32(rm_a0, 0x8008), 0x2468);
        expect_i("projected", rm_proj, i < 2 ? 4 : i);
        expect_i("segment", compact_seg, i == 1);
        expect_i("five plane tests", rm_clips, 5);
        expect_i("software", rm_draws, i != 3);
        expect_i("D3D", rm_draw2, i == 3);
        expect_i("gradients", compact_grad, i != 2 && i != 3);
        expect_i("input flags", rm_flags_v, i == 2 ? 0x50 : 0x59);
        expect_i("clip mask", tex_rd32(rm_state, 0xC0), i == 3 ? 31 : 7);
        expect_i("material", tex_rd32(rm_state, 0xB8), i == 2 ? 3 : 2);
        expect_i("depth", tex_rd32(rm_state, 0x94), i < 2 ? 19 : 11);
        if (i == 0) {
            expect_f("point width", rm_stflt(0x34), 8.0f);
            expect_f("point height", rm_stflt(0x74), 18.0f);
        } else if (i == 1) {
            expect_f("segment far", rm_stflt(0x5C), 198.75f);
            expect_f("segment near", rm_stflt(0x70), 0.5f);
        } else if (i == 4)
            expect_f("min depth", rm_stflt(0x70), 10.0f);
    }
    rm_reset();
    tex_wr32(rm_pix, 0x34, 1 << 16);
    tex_wr32(rm_pix, 0x38, (9 << 7) | 0x41);
    tex_wr32(rm_pix, 0x1C, 123);
    compact_stop = 3;
    expect_i("empty clip", ow_sprite_submit(rm_a0, rm_pix, 1, &RG, &ops), 0x1234);
    expect_i("exit at plane", rm_clips, 3);
    expect_i("forced depth", tex_rd32(rm_state, 0x94), 9);
    expect_f("explicit size", rm_stflt(0x34), 123.0f);
    compact_stop = 0;
    compact_fail = 1;
    rm_reset();
    ow_sprite_submit(rm_a0, rm_pix, 0, &RG, &ops);
    expect_i("point rejected", rm_clips, 0);
    compact_fail = 0;
    tex_wr32(rm_pix, 0x38, 0x1FC0);
    ow_sprite_submit(rm_a0, rm_pix, 0, &RG, &ops);
    expect_i("negative override", (int32_t)tex_rd32(rm_state, 0x94), -1);
    expect_i("negative rejected", rm_clips, 0);
}

/* 0x4EEBCC and 0x4EEC98. Observe the callback arguments and the
 * globals at the pitch rebuild, before the primary-surface offset. */
static struct {
    uint8_t display[0x80];
    uint32_t target, pitch, row, pixels;
    uint32_t steps, va, step_arg, step_target, step_pitch, step_cache;
    uint32_t locks, unlocks, unlock_target;
    int32_t status;
    int clean;
    void *selected, *rect, *address;
} surface168;

static int32_t surface168_lock(void *surface, void *rect, uint32_t *desc)
{
    unsigned i;
    ++surface168.locks;
    surface168.selected = surface;
    surface168.rect = rect;
    surface168.clean = desc[0] == 0x6C;
    for (i = 1; i < 27; ++i)
        if (desc[i])
            surface168.clean = 0;
    /* Populate even on failure to catch accidental output writes. */
    desc[3] = 0xCAFE;
    desc[4] = surface168.row;
    desc[9] = surface168.pixels;
    return surface168.status;
}

static int32_t surface168_unlock(void *surface, void *address)
{
    ++surface168.unlocks;
    surface168.selected = surface;
    surface168.address = address;
    surface168.unlock_target = surface168.target;
    return surface168.status;
}

static int32_t surface168_call(uint32_t va, ow_cb_args *a)
{
    ++surface168.steps;
    surface168.va = va;
    surface168.step_arg = (uint32_t)a->eax;
    surface168.step_target = surface168.target;
    surface168.step_pitch = surface168.pitch;
    surface168.step_cache = rd32(surface168.display, 0x60);
    return -999; /* The pitch helper result never becomes the lock result. */
}

static void surface168_cases(void)
{
    static const ow_bucket_surface_ops surface = { surface168_lock, surface168_unlock };
    static const ow_render_ops ops = { surface168_call };
    static const uint32_t adjusted[4] = {
        0x1233BE, 0xFFFFFFB5u, 0x123426, 0x1D
    };
    static uint32_t primary, back, other;
    int32_t rect[4] = { -5, 7, 23, 41 };
    uint8_t *d = surface168.display, before[0x80];
    void *one = (void *)(uintptr_t)1;
    uint32_t pixels, row, *target = &surface168.target, *pitch = &surface168.pitch;
    uint64_t registers;
    int32_t result;
    unsigned i;

    /* Four output combinations. With out_target, the old global is
     * still offset. With out_pitch, the cached pitch stays 11.
     * Otherwise row=-15 is stored before rebuilding the tile steps.
     * For X=-3 and Y=4 these add +38 or -66 modulo 2^32. */
    for (i = 0; i < 4; ++i) {
        void *selected = i == 1 ? one : i == 2 ? &primary : NULL;
        memset(&surface168, 0, sizeof surface168);
        rm_wrptr(d, 0x0C, &primary);
        rm_wrptr(d, 0x14, !i ? one : i == 3 ? &primary : &back);
        wr32(d, 0x60, 11);
        wr32(d, 0x78, 0xFFFFFFFDu);
        wr32(d, 0x7C, 4);
        surface168.row = 0xFFFFFFF1u;
        surface168.pixels = 0x123400;
        *target = 0xFFFFFFF7u;
        *pitch = 456;
        pixels = 111;
        row = 222;
        registers = ow_surface_lock(d, selected, (i & 1) ? &pixels : NULL,
                                    (i & 2) ? &row : NULL, i ? rect : NULL,
                                    target, pitch, &surface, &ops);
        expect_i("surface lock status", (int32_t)(uint32_t)registers, 0);
        expect_u("surface primary ecx", (uint32_t)(registers >> 32), 4);
        expect_i("surface selector and rect", surface168.locks == 1 &&
                 surface168.selected == &primary && surface168.clean &&
                 surface168.rect == (i ? rect : NULL), 1);
        expect_u("surface raw pixels", pixels, (i & 1) ? 0x123400 : 111);
        expect_u("surface raw pitch", row, (i & 2) ? 0xFFFFFFF1u : 222);
        expect_u("surface adjusted target", *target, adjusted[i]);
        expect_u("surface global pitch", *pitch, (i & 2) ? 456 : 0xFFFFFFF1u);
        expect_u("surface cached pitch", rd32(d, 0x60), (i & 2) ? 11 : 0xFFFFFFF1u);
        expect_u("surface rebuild count", surface168.steps, (i & 2) ? 0 : 1);
        if (!(i & 2)) {
            expect_i("surface rebuild args", surface168.va == 0x4F9EB0 &&
                     surface168.step_arg == 0xFFFFFFF1u, 1);
            expect_i("surface rebuild order", surface168.step_pitch == *pitch &&
                     surface168.step_cache == *pitch && surface168.step_target ==
                     ((i & 1) ? 0xFFFFFFF7u : 0x123400), 1);
        }
    }

    /* Matching display pitch bypasses the update even if the global
     * differs. A nonprimary surface suppresses offsets, as does a
     * nonzero dword at display+70 when the selected surface is primary. */
    rm_wrptr(d, 0x14, &back);
    surface168.row = 11;
    surface168.steps = 0;
    for (i = 0; i < 3; ++i) {
        void *selected = i == 0 ? NULL : i == 1 ? &other : one;
        wr32(d, 0x70, i == 2 ? 0x100 : 0);
        *target = 777;
        result = (int32_t)(uint32_t)ow_surface_lock(d, selected, NULL, NULL,
                                                    NULL, target, pitch, &surface, &ops);
        expect_i("surface direct or default", !result && surface168.selected ==
                 (i == 0 ? &back : i == 1 ? &other : &primary), 1);
        expect_u("surface offset bypass", *target, 0x123400);
    }
    expect_i("surface pitch cache hit", !surface168.steps && *pitch == 456, 1);

    /* If the caller reuses one output slot, pitch is written last. */
    pixels = 0;
    registers = ow_surface_lock(d, &other, &pixels, &pixels, rect,
                                target, pitch, &surface, &ops);
    expect_u("surface output ecx", (uint32_t)(registers >> 32),
             (uint32_t)(uintptr_t)&pixels);
    expect_u("surface output order", pixels, 11);

    wr32(d, 0x70, 0);
    memcpy(before, d, sizeof before);
    surface168.row = 4097;
    for (i = 0; i < 2; ++i) {
        surface168.status = i ? 1 : -7;
        *target = 123;
        pixels = 111;
        row = 222;
        result = (int32_t)(uint32_t)ow_surface_lock(d, one, i ? &pixels : NULL,
                                                    i ? &row : NULL, rect, target,
                                                    pitch, &surface, &ops);
        expect_i("surface lock error", result, surface168.status);
        expect_i("surface error outputs", *target == 123 && *pitch == 456 &&
                 pixels == 111 && row == 222 && !surface168.steps, 1);
        expect_i("surface error display", memcmp(d, before, sizeof before), 0);
    }

    /* Unlock always clears the target after forwarding the exact
     * address. Both direct and default selector 1 choose the primary. */
    for (i = 0; i < 4; ++i) {
        void *selected = !i ? one : i == 3 ? &other : NULL;
        void *address = i ? (void *)&pixels : NULL;
        rm_wrptr(d, 0x14, i == 1 ? one : &back);
        *target = 0xABCDEF01u;
        surface168.status = i == 1 ? -123 : i == 2 ? 5 : 0;
        result = ow_surface_unlock(d, selected, address, target, &surface);
        expect_i("surface unlock status", result, surface168.status);
        expect_i("surface unlock selector", surface168.selected ==
                 (i < 2 ? &primary : i == 2 ? &back : &other), 1);
        expect_i("surface unlock address", surface168.address == address, 1);
        expect_i("surface unlock order", surface168.unlocks == i + 1 &&
                 surface168.unlock_target == 0xABCDEF01u && !*target, 1);
    }
}

static void bucket_cases(void)
{
    static uint8_t slots[16 * 0x7C];
    const ow_bucket_surface_ops surface = { bq_lock, bq_unlock };
    const ow_render_ops ops = { bq_call };
    uint8_t *owner = NULL;
    uint64_t pair;
    uint32_t target = 123, pitch = 456;
    int i;
    expect_i("mode parameters", ow_view_parameters(0x1000, 2), 0x1160);
    memset(slots, 1, sizeof slots);
    expect_i("full views", ow_view_slot_free(slots) == NULL, 1);
    wr32(slots, 15 * 0x7C + 4, 0);
    expect_i("last free", ow_view_slot_free(slots) == slots + 15 * 0x7C, 1);

    memset(bq_owner, 0xCE, sizeof bq_owner);
    rm_wrptr(bq_owner, 0, bq_heads);
    for (i = 0; i < 2; ++i) {
        bq_mode = i;
        bq_n = bq_locks = bq_unlocks = 0;
        pair = ow_buckets_begin(bq_owner, 4096, &owner, &ops);
        expect_i("active owner", owner == bq_owner, 1);
        expect_u("bucket eax", (uint32_t)pair,
                 i ? 0 : (uint32_t)(uintptr_t)bq_heads);
        expect_u("bucket edx", (uint32_t)(pair >> 32),
                 i ? (uint32_t)(uintptr_t)bq_heads : 4096);
        expect_i("tail gap", bq_owner[0x4003], 0xCE);
        expect_i("past last tail", bq_owner[0x8004], 0xCE);
        expect_i("last tail untouched", bq_owner[0x8000] == 0xCE, !i);
        expect_i("first or last sentinel", !memcmp(bq_heads + (i ? 0 : 0x3FFC),
                 "\0\0\0\0", 4), 1);

        /* Two items in one bucket, one at the opposite extreme.
         * Reading the link before drawing would lose item one. */
        rm_wrptr(bq_heads, 0, bq_items[0]);
        rm_wrptr(bq_items[0], 0, i ? NULL : bq_heads + 4);
        rm_wrptr(bq_items[1], 0, i ? NULL : bq_heads + 4);
        rm_wrptr(bq_heads, i ? 0x3FFC : 0x3FF8, bq_items[2]);
        rm_wrptr(bq_items[2], 0, bq_heads + (i ? 0x3FF8 : 0x3FFC));
        bq_redirect = 1;
        expect_i("ordered pass", ow_buckets_draw(bq_heads, 0x7654,
                 bq_display, &ops), i ? 0x7654 : 0x135);
        expect_i("all three", bq_n, 3);
        expect_i("bucket order A", bq_seen[i ? 1 : 0] == bq_items[0], 1);
        expect_i("bucket order B", bq_seen[i ? 2 : 1] == bq_items[1], 1);
        expect_i("bucket order C", bq_seen[i ? 0 : 2] == bq_items[2], 1);
        expect_i("one lock", bq_locks, !i);
        expect_i("one unlock", bq_unlocks, !i);
        expect_i("single draw", ow_packet_draw(bq_items[3], bq_display,
                 0x164, &ops), i ? 0x321 : 0x135);
        expect_i("single item", bq_seen[3] == bq_items[3], 1);
        expect_i("single unlock", bq_unlocks, i ? 0 : 2);
    }
    bq_surface = 0x12345;
    wr32(bq_display, 0x14, 1);
    wr32(bq_display, 0x0C, bq_surface);
    wr32(bq_display, 0x78, 2);
    wr32(bq_display, 0x7C, 3);
    bq_result = -7;
    expect_i("failed lock", ow_backbuffer_lock(bq_display, &target, &pitch,
             &surface, &ops), -7);
    expect_i("retained target", target, 123);
    expect_i("retained pitch", pitch, 456);
    bq_result = 0;
    expect_i("lock", ow_backbuffer_lock(bq_display, &target, &pitch,
             &surface, &ops), 0);
    expect_i("changed pitch", bq_pitch, 1920);
    expect_i("stored pitch", pitch, 1920);
    expect_i("client offset", target, 0x440000 + 5764);
    bq_pitch = 0;
    wr32(bq_display, 0x70, 1);
    ow_backbuffer_lock(bq_display, &target, &pitch, &surface, &ops);
    expect_i("same pitch", bq_pitch, 0);
    expect_i("no offset", target, 0x440000);
    expect_i("unlock error", ow_backbuffer_unlock(bq_display, &target, &surface), -3);
    expect_i("unlock clears", target, 0);
}

static void packet156_cases(void)
{
    static float v[3][13], view[20];
    static uint8_t s[0x180], tex[0x60], q[1024], owner[0x4020];
    uint8_t heads[16], ping[16], *p;
    uint32_t flags = 0, i;
    ow_packet_globals g;
    memset(&g, 0, sizeof g);
    g.state = s;
    g.view = view;
    g.pool = (uint8_t *)v;
    g.ping = ping;
    g.flags = &flags;
    g.textures = tex;
    g.bucket_owner = owner;
    rm_wrptr(owner, 0, heads);
    rm_wrptr(owner, 0x4008, heads + 4);
    rm_wrptr(heads, 4, heads + 8);
    memset(q, 0xCD, sizeof q);
    rm_wrptr(s, 0xB4, q);
    wr32(s, 0x84, 1);
    wr32(s, 0x94, 1);
    wr32(s, 0x90, 0x00FF813Au);
    lt_wrf(s, 0x60, 8);
    lt_wrf(s, 0x70, 3);
    lt_wrf(s, 0x5C, 5);
    lt_wrf(s, 0x28, 640);
    lt_wrf(s, 0x2C, 480);
    lt_wri16(s, 0x170, 1);
    for (i = 0; i < 3; ++i) {
        rm_wrptr(ping, 4 + 4 * i, v[i]);
        v[i][2] = 4;
        v[i][12] = 0.25f;
        v[i][3] = 4096;
        v[i][4] = 8192;
    }
    v[0][5] = 96.5f;
    v[0][6] = -31.5f;
    v[1][5] = 655;
    v[1][6] = 512;
    wr32(ping, 0, 2);
    expect_u("rgb555", ow_rgb_to_pixel16(0xFF813Au, 0), 0x7E07);
    expect_u("rgb565", ow_rgb_to_pixel16(0xFF813Au, 1), 0xFC07);
    expect_u("unknown format", ow_rgb_to_pixel16(0xFFFFFFu, 2), 0);
    expect_u("line next", (uint32_t)ow_packet_software(owner, &g),
             (uint32_t)(uintptr_t)(q + 16));
    expect_u("line RGB", rd32(q, 4), 0x403A81FFu);
    expect_u("line signed", rd32(q, 8), 0xFFEFFFF3u);
    expect_u("line sentinel", rd32(q, 0), (uint32_t)(uintptr_t)(heads + 8));
    expect_u("line tail", rd32(owner, 0x4008), (uint32_t)(uintptr_t)q);
    expect_u("line no polygon cursor", rd32(s, 8), 0);
    wr32(ping, 0, 3);
    p = q + 16;
    ow_packet_software(owner, &g);
    expect_u("solid append", rd32(q, 0), (uint32_t)(uintptr_t)p);
    expect_u("head held", rd32(heads, 4), (uint32_t)(uintptr_t)q);
    expect_u("solid header", rd32(p, 4), 0xB0037E07u);
    expect_u("solid even tie, force odd", rd32(p, 8), 97);
    expect_u("solid negative tie", rd32(p, 12), (uint32_t)-31);
    flags = 0x81;
    p += 32;
    wr32(p, 8, 950);
    ow_packet_software(owner, &g);
    expect_u("affine previous brightness", rd32(p, 8), 768);
    expect_u("affine U", rd32(p, 0x0C), 4096);
    expect_u("affine real x", rd32(p, 0x24), 96);
    expect_u("affine untouched", rd32(p, 0x40), 0xCDCDCDCDu);
    expect_u("affine index", rd32(p, 0x44), 1);
    p += 96;
    wr32(s, 0x6C, 1);
    lt_wrf(s, 0xA8, 257);
    ow_packet_software(owner, &g);
    expect_u("affine lit", rd32(p, 8), 1024);
    flags = 0x11;
    p += 96;
    g.device = 1;
    ow_packet_software(owner, &g);
    expect_u("gradient type", rd32(p, 4), 0xA0030011u);
    expect_u("preserve slope", rd32(p, 0x14), 0xCDCDCDCDu);
    expect_u("gradient starts", rd32(p, 0x78), 97);
    expect_u("device prepend", rd32(p, 0), (uint32_t)(uintptr_t)q);
    expect_u("software cursor", rd32(s, 8), (uint32_t)(uintptr_t)(p + 144));

    p += 144;
    wr32(ping, 0, 2);
    ow_packet_d3d(owner, &g);
    expect_u("line BGR", rd32(p, 4), 0x40FF813Au);
    expect_u("line raw xy", rd32(p, 8), 0xFFE00060u);
    expect_u("line no D3D clamp", (uint32_t)(int32_t)v[1][6], 512);
    p += 16;
    wr32(ping, 0, 3);
    wr32(s, 0x78, 1);
    wr32(s, 0xB8, 0x1254);
    flags = 0;
    v[1][2] = 9;
    v[2][2] = -2;
    expect_u("D3D bucket result", (uint32_t)ow_packet_d3d(owner, &g),
             (uint32_t)(uintptr_t)(heads + 4));
    expect_u("D3D header", rd32(p, 4), 0x82030000u);
    expect_u("D3D keep index", rd32(p, 8), 0xCDCDCDCDu);
    expect_u("D3D material", rd32(p, 12), 0x1254);
    expect_u("D3D first colour", rd32(p, 0x24), 0x80FF813Au);
    expect_u("D3D fog chop", rd32(p, 0x28), 0x7F000000u);
    expect_u("D3D fog far", rd32(p, 0x48), 0);
    expect_u("D3D fog near", rd32(p, 0x68), 0xFF000000u);
    expect_u("D3D keep UV", rd32(p, 0x2C), 0xCDCDCDCDu);
    expect_f("D3D clamp low", v[0][6], 0);
    expect_f("D3D clamp X", v[1][5], 640);
    expect_f("D3D clamp Y", v[1][6], 480);
    tex_wr32(tex, 0x34, 4);
    tex_wr32(tex, 0x38, 8);
    for (i = 0; i < 3; ++i) {
        p += 0x74;
        flags = i == 2 ? 0x43 : 1;
        g.blend = i == 1;
        wr32(tex, 0x40, i != 0);
        wr32(tex, 0x5C, i == 2);
        ow_packet_d3d(owner, &g);
        expect_u("D3D UV x", rd32(p, 0x2C),
                 i == 1 ? 0x3EA00000u : 0x3E800000u);
        expect_u("D3D UV y", rd32(p, 0x30),
                 i == 1 ? 0x3E900000u : 0x3E800000u);
        expect_u("D3D colour", rd32(s, 0x90), i == 2 ? 0x3C000000u :
                 i == 1 ? 0x64FFFFFFu : 0xC0FFFFFFu);
    }
    expect_u("fog disabled", rd32(p, 0x28), 0xFF000000u);
    expect_u("D3D end", rd32(s, 0x10), (uint32_t)(uintptr_t)(p + 0x74));
}

/* 0x4D5E70. Screen deltas for edges 0->1 and 0->2 are (4,0)
 * and (0,8). Thus dx=(p1-p0)/4 and dy=(p2-p0)/8, with values
 * premultiplied by q. Exercise each independent channel mask. */
static void gradient156_cases(void)
{
    static uint8_t s[0xC0], p[0x80], expected[0x80], lights[0xF8];
    static float v[3][13], view[20];
    static const float initial[3][7] = {
        { 12, 10, 1, 20, 24, 16, 24 },
        { 18, 16, 2, 8, 16, 20, 24 },
        { 21, 22, 4, 16, 36, 16, 32 }
    };
    static const float rows[3][7] = {
        { -4, -4, -0.25f, -0.25f, -0.375f, 4, -0.125f },
        { -2, -1.875f, -0.46875f, -0.375f, -0.28125f, -2, -0.09375f },
        { 20, 24, 8, 8, 4, 32, 1 }
    };
    static const unsigned channels[7] = { 1, 1, 4, 4, 4, 2, 7 };
    /* Skewed triangle, non-binary reciprocals. Expected words from
     * following the stack and its single stores at 4D5EB5..4D6379.
     * The V, X, Y and Z dy values distinguish the spills at 4D603C,
     * 4D6241, 4D6266 and 4D6288 from keeping full precision. */
    static const float skew[3][8] = {
        { -15, -4, -5, 20, 4, 74, 10, 0.8f },
        { -19, -11, 0, 14, 25, 57, 80, 0.1f },
        { 15, 27, 24, -23, 3, 38, 41, 0.7f }
    };
    static const uint32_t slopes[14] = {
        0x3F667D6Bu, 0x3CE34DECu, 0xBF1A89A5u, 0xBF3A92B0u,
        0xBF30C26Cu, 0xBF6C58E3u, 0xBBF1B0D1u,
        0x3C253CCAu, 0xBB55BD75u, 0x3D1A5851u, 0xBE020AD6u,
        0xBE0FEA38u, 0xBEE7D367u, 0xBC41302Bu
    };
    ow_packet_globals g;
    uint32_t flags;
    unsigned i, j, mask;
    memset(&g, 0, sizeof g);
    g.state = s;
    g.pool = (uint8_t *)v;
    g.view = view;
    g.lights = lights;
    g.flags = &flags;
    memset(s, 0, sizeof s);
    rm_wrptr(s, 0xB4, p);
    tex_wr32(s, 0x0C, 1);
    lt_wrf(s, 0xA8, 32);
    lt_wrf(s, 0xB0, 96);
    lt_wrf(s, 0xA4, 64);
    lt_wrf(lights, 0x7C + 0x54, 4);
    lt_wrf(lights, 0x7C + 0x58, 2);
    lt_wrf(lights, 0x7C + 0x5C, -3);
    for (i = 0; i < 3; ++i) {
        memcpy(v[i], initial[i], sizeof initial[i]);
        v[i][12] = 1.0f / v[i][2];
    }
    for (mask = 0; mask < 8; ++mask) {
        flags = 0x10u | (mask & 1) | ((mask & 2) << 6) | ((mask & 4) << 12);
        tex_wr32(s, 0x50, 0x12345678u);
        memset(p, 0xCD, sizeof p);
        memset(expected, 0xCD, sizeof expected);
        if (mask) {
            for (i = 0; i < 3; ++i)
                for (j = 0; j < 7; ++j)
                    if (channels[j] & mask)
                        lt_wrf(expected, 0x14 + 0x1C * i + 4 * j,
                               rows[i][j]);
            if (mask & 4)
                lt_wri16(expected, 0x0E, 1);
            lt_wrf(expected, 0x70, 0);
            lt_wrf(expected, 0x74, 8);
        }
        ow_polygon_gradients(&g);
        expect_i("gradient packet fields", memcmp(p, expected, sizeof p), 0);
        expect_u("gradient selected packet", tex_rd32(s, 0x50),
                 mask ? (uint32_t)(uintptr_t)p : 0x12345678u);
    }
    expect_u("gradient cursor held", tex_rd32(s, 0xB4),
             (uint32_t)(uintptr_t)p);
    for (i = 0; i < 3; ++i) {
        memcpy(v[i], skew[i], 7 * sizeof(float));
        v[i][12] = skew[i][7];
    }
    ow_polygon_gradients(&g);
    for (i = 0; i < 14; ++i)
        expect_u("gradient skew slope", tex_rd32(p, 0x14 + i * 4), slopes[i]);

    /* Force projection of the pool. Vertex 0 starts with zero Z. */
    flags = 0x11;
    tex_wr32(s, 0xBC, 1);
    view[16] = 16;
    view[17] = 24;
    view[18] = view[19] = 1;
    memset(v, 0, sizeof v);
    v[1][0] = 8;
    v[1][2] = 2;
    v[2][1] = 32;
    v[2][2] = 4;
    ow_polygon_gradients(&g);
    expect_f("gradient zero z", v[0][2], 1);
    expect_f("gradient projected x1", v[1][5], 20);
    expect_f("gradient projected y2", v[2][6], 32);
    expect_u("gradient projected dqdx", tex_rd32(p, 0x2C), 0xBE000000u);
    expect_u("gradient projected dqdy", tex_rd32(p, 0x48), 0xBDC00000u);
}

static void sprite157_cases(void)
{
    static uint8_t s[0x180];
    static float v[8][13];
    static int16_t poly[8], point[4][4];
    static int32_t table[1024];
    uint8_t *pool = (uint8_t *)v;
    uint32_t flags = 0xAA10, i;
    for (i = 0; i < 4; ++i) {
        rm_wrptr(s, 0x120 + 4 * i, v[i]);
        poly[2+i] = (int16_t)i;
    }
    lt_wrf(s, 0x54, 0.5f);
    lt_wrf(s, 0x34, 1);
    lt_wrf(s, 0x74, 2);
    v[0][0] = 7;
    v[0][2] = 2;
    expect_i("point near", ow_sprite_point(s, &flags), 0);
    expect_f("point early Z", v[0][2], 1);
    expect_f("point early X intact", v[0][0], 7);
    expect_u("point no flags", flags, 0xAA10);
    lt_wrf(s, 0x54, 1);
    v[0][0] = -1.0f / 16777216.0f;
    v[0][1] = 3;
    v[0][2] = 8;
    expect_i("point expansion", ow_sprite_point(s, &flags), 1);
    expect_u("right wide", rd32(pool, 0x34), 0x3F7FFFFFu);
    expect_u("right reload", rd32(pool, 0x68), 0x3F800000u);
    expect_f("point bottom", v[3][1], 5);
    expect_u("point flags", flags, 0xAA20);
    expect_u("point count", rd32(s, 0x11C), 4);

    flags = 0xAA10;
    lt_wrf(s, 0x54, 0.5f);
    v[4][2] = 2;
    v[5][2] = 1;
    expect_i("segment near", ow_sprite_segment(s, pool, &flags), 0);
    expect_u("segment min unscaled", rd32(s, 0x70), 0x3F800000u);
    v[4][2] = 8;
    expect_i("segment on axis", ow_sprite_segment(s, pool, &flags), 0);
    expect_u("segment min scaled", rd32(s, 0x70), 0x3F000000u);
    expect_f("axis keeps A", v[4][2], 8);
    expect_f("axis writes delta", v[6][2], -7);
    lt_wrf(s, 0x54, 1.0f / 1024.0f);
    lt_wrf(s, 0x34, 256);
    lt_wrf(s, 0x18, 2);
    v[4][0] = 4097;
    v[4][2] = 4101;
    v[5][1] = 4099;
    v[5][2] = 8192;
    expect_i("segment skew", ow_sprite_segment(s, pool, &flags), 1);
    expect_u("normal X", rd32(pool, 7 * 52), 0xBE514B95u);
    expect_u("normal Y", rd32(pool, 7 * 52 + 4), 0xBED0F024u);
    expect_u("normal Z", rd32(pool, 7 * 52 + 8), 0x3E511752u);
    expect_u("segment winding B-", rd32(pool, 2 * 52 + 4), 0x408D2702u);
    expect_u("segment winding B+", rd32(pool, 3 * 52 + 4), 0x406611FCu);
    expect_u("segment keeps perspective", flags, 0xAA30);

    rm_wrptr(s, 0x68, poly);
    rm_wrptr(s, 4, point);
    wr32(s, 0x11C, 0);
    expect_i("empty UV list", ow_uv_waves(s, table, 27), 27);
    wr32(s, 0x11C, 1);
    wr32(s, 0x3C, 0x400);
    wr32(s, 0x40, 0xC00);
    table[1023] = 4096;
    v[0][3] = v[0][4] = 2048;
    ow_uv_waves(s, table, 0);
    expect_u("two U stores", rd32(pool, 12), 0xC4B33335u);
    expect_u("two V stores", rd32(pool, 16), 0x45666666u);
    table[1023] = 0;
    v[1][4] = 2048;
    expect_u("select first pair by second V", (uint32_t)ow_uv_pair(s, table),
             (uint32_t)(uintptr_t)v[0]);
    expect_f("second V", v[1][4], -14336);
    expect_u("select last pair", (uint32_t)ow_uv_pair(s, table),
             (uint32_t)(uintptr_t)v[2]);
    expect_f("third U", v[2][3], -16384);
    expect_f("fourth V", v[3][4], -16384);
}

static int fh171_seq, fh171_dc, fh171_len;
static uint8_t fh171_disp[16];

static int32_t fh171_strlen(const char *s)
{
    expect_i("fh171 strlen after getdc", fh171_seq, 1);
    fh171_seq = 2;
    fh171_len = (int)strlen(s);
    return fh171_len;
}

static int32_t fh171_extent(int32_t hdc, const char *s, int32_t len, int32_t *sz)
{
    expect_i("fh171 extent after strlen", fh171_seq, 2);
    expect_i("fh171 extent hdc", hdc, 0x4321);
    expect_i("fh171 extent len", len, fh171_len);
    expect_i("fh171 extent str", strcmp(s, "Resume") == 0, 1);
    fh171_seq = 3;
    sz[0] = 88;
    sz[1] = 17;
    return 1;
}

static int32_t fh171_call(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4EFA68u) {
        expect_i("fh171 getdc first", fh171_seq, 0);
        expect_i("fh171 getdc disp", a->eax, (int32_t)(uintptr_t)fh171_disp);
        expect_i("fh171 getdc ebx", a->ebx, 0);
        *(int32_t *)(uintptr_t)a->edx = 0x4321;
        fh171_seq = 1;
        return 0;
    }
    if (va == 0x4EFA7Cu) {
        expect_i("fh171 reldc last", fh171_seq, 3);
        expect_i("fh171 reldc disp", a->eax, (int32_t)(uintptr_t)fh171_disp);
        expect_i("fh171 reldc hdc", a->edx, 0x4321);
        fh171_dc = a->edx;
        fh171_seq = 4;
        return 0;
    }
    expect_i("fh171 unexpected va", (int32_t)va, 0);
    return 0;
}

static void disp171_cases(void)
{
    static const ow_font_height_ops ops = { fh171_strlen, fh171_extent, fh171_call };
    int32_t cnt = 7;
    expect_i("mode_count 171", ow_display_mode_count(&cnt), 7);
    cnt = 0;
    expect_i("mode_count 171 zero", ow_display_mode_count(&cnt), 0);
    fh171_seq = 0;
    fh171_dc = 0;
    expect_i("fh171 height", ow_font_text_height(fh171_disp, "Resume", &ops), 17);
    expect_i("fh171 full seq", fh171_seq, 4);
    expect_i("fh171 released dc", fh171_dc, 0x4321);
}

/* Batch 172: text_draw (0x4ECE34) and pure view getters (0x4E0610, 0x4E0630,
 * 0x4E06D4, 0x4E1C8C). */
static int td172_getdc_n, td172_reldc_n, td172_font_n, td172_sel_n, td172_out_n;
static int32_t td172_font_arg, td172_reldc_ebx;
static uint32_t td172_slot_val, td172_sel_args[4], td172_bk_cols[4], td172_fg_cols[4];
static int32_t td172_bk_modes[4], td172_out_x[4], td172_out_y[4], td172_out_len[4];
static int td172_font_null;

static int32_t td172_call_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4EFA68u) {
        int32_t *out = (int32_t *)(uintptr_t)(uint32_t)a->edx;
        *out = 0x5555;
        td172_getdc_n++;
        return 0;
    }
    if (va == 0x48D85Cu) {
        td172_font_n++;
        td172_font_arg = a->eax;
        return td172_font_null ? 0 : (int32_t)(uintptr_t)&td172_slot_val;
    }
    if (va == 0x4EFA7Cu) {
        td172_reldc_n++;
        td172_reldc_ebx = a->ebx;
        return 0;
    }
    return 0;
}

static int32_t td172_strlen(const char *s)
{
    return (int32_t)strlen(s);
}

static uint32_t td172_select(int32_t hdc, uint32_t obj)
{
    (void)hdc;
    if (td172_sel_n < 4)
        td172_sel_args[td172_sel_n] = obj;
    td172_sel_n++;
    return 0x99990000u + (uint32_t)td172_sel_n;
}

static uint32_t td172_set_bk(int32_t hdc, uint32_t col)
{
    (void)hdc;
    if (td172_out_n < 4)
        td172_bk_cols[td172_out_n] = col;
    return 0;
}

static uint32_t td172_set_fg(int32_t hdc, uint32_t col)
{
    (void)hdc;
    if (td172_out_n < 4)
        td172_fg_cols[td172_out_n] = col;
    return 0;
}

static int32_t td172_set_mode(int32_t hdc, int32_t mode)
{
    (void)hdc;
    if (td172_out_n < 4)
        td172_bk_modes[td172_out_n] = mode;
    return 0;
}

static int32_t td172_text_out(int32_t hdc, int32_t x, int32_t y,
                              const char *text, int32_t len)
{
    (void)hdc;
    (void)text;
    if (td172_out_n < 4) {
        td172_out_x[td172_out_n] = x;
        td172_out_y[td172_out_n] = y;
        td172_out_len[td172_out_n] = len;
    }
    td172_out_n++;
    return td172_out_n == 1 ? 7 : 13;
}

static const ow_text_draw_ops td172_ops = {
    td172_call_regs, td172_strlen, td172_select, td172_set_bk,
    td172_set_fg, td172_set_mode, td172_text_out
};

static void td172_reset(void)
{
    td172_getdc_n = td172_reldc_n = td172_font_n = td172_sel_n = td172_out_n = 0;
    td172_font_arg = 0;
    td172_reldc_ebx = -1;
    td172_font_null = 0;
    memset(td172_sel_args, 0, sizeof td172_sel_args);
    memset(td172_bk_cols, 0, sizeof td172_bk_cols);
    memset(td172_fg_cols, 0, sizeof td172_fg_cols);
    memset(td172_bk_modes, 0, sizeof td172_bk_modes);
}

static void disp172_cases(void)
{
    uint8_t disp[16];
    uint8_t style[0x50];
    uint8_t views[3 * 0x94];
    int32_t slots[4];
    int32_t w = 0, h = 0, cx = 0, cy = 0;
    uint32_t v;

    memset(disp, 0, sizeof disp);
    memset(style, 0, sizeof style);
    style[0x00] = 10; style[0x04] = 20; style[0x08] = 30;
    style[0x0C] = 1;  style[0x10] = 2;  style[0x14] = 3;
    style[0x18] = 40; style[0x1C] = 50; style[0x20] = 60;
    v = 2u; memcpy(style + 0x24, &v, 4);
    v = 1u; memcpy(style + 0x38, &v, 4);
    v = 3u; memcpy(style + 0x3C, &v, 4);
    v = 0xABCDu; memcpy(style + 0x40, &v, 4);

    /* Case 1: font_id == -1 with shadow enabled */
    td172_reset();
    expect_i("td172 shadow ret",
             ow_text_draw(disp, style, "Hello", 100, 200, -1, &td172_ops), 13);
    expect_i("td172 getdc", td172_getdc_n, 1);
    expect_i("td172 reldc", td172_reldc_n, 1);
    expect_i("td172 reldc ebx 0", td172_reldc_ebx, 0);
    expect_i("td172 font_id -1 no lookup", td172_font_n, 0);
    expect_i("td172 sel count", td172_sel_n, 2);
    expect_i("td172 sel inline font", (int32_t)td172_sel_args[0], 0xABCD);
    expect_i("td172 sel restore", (int32_t)td172_sel_args[1], (int32_t)0x99990001u);
    expect_i("td172 out count", td172_out_n, 2);
    expect_i("td172 shadow x", td172_out_x[0], 103);
    expect_i("td172 shadow y", td172_out_y[0], 203);
    expect_i("td172 shadow fg", (int32_t)td172_fg_cols[0], 40 | (50 << 8) | (60 << 16));
    expect_i("td172 shadow bk", (int32_t)td172_bk_cols[0], 1 | (2 << 8) | (3 << 16));
    expect_i("td172 main x", td172_out_x[1], 100);
    expect_i("td172 main y", td172_out_y[1], 200);
    expect_i("td172 main len", td172_out_len[1], 5);
    expect_i("td172 main fg", (int32_t)td172_fg_cols[1], 10 | (20 << 8) | (30 << 16));
    expect_i("td172 main bkmode", td172_bk_modes[1], 2);

    /* Case 2: shadow off, font_id = 0x1FE (sign-extends low byte -> -2) */
    v = 0u; memcpy(style + 0x38, &v, 4);
    td172_reset();
    td172_slot_val = 0xCAFEu;
    expect_i("td172 noshadow ret",
             ow_text_draw(disp, style, "Hi", 10, 20, 0x1FE, &td172_ops), 7);
    expect_i("td172 font lookup count", td172_font_n, 1);
    expect_i("td172 font lookup sext", td172_font_arg, -2);
    expect_i("td172 sel lookup font", (int32_t)td172_sel_args[0], 0xCAFE);
    expect_i("td172 noshadow out count", td172_out_n, 1);

    /* Case 3: NULL font slot skips SelectObject */
    td172_reset();
    td172_font_null = 1;
    expect_i("td172 null slot ret",
             ow_text_draw(disp, style, "Z", 5, 6, 2, &td172_ops), 7);
    expect_i("td172 null slot sel 0", td172_sel_n, 0);
    expect_i("td172 null slot out 1", td172_out_n, 1);

    /* Pure view getters: 0x4E0610, 0x4E0630, 0x4E06D4, 0x4E1C8C */
    memset(views, 0, sizeof views);
    slots[0] = 2;
    slots[1] = 1;
    slots[2] = 0;
    {
        int32_t sx2 = 512, sy2 = 384, w2 = 640, h2 = 480;
        int32_t vw2 = 640, vh2 = 480, ox2 = 10, oy2 = 20;
        int32_t sx1 = 320, sy1 = 240, vw1 = -7, vh1 = -9, ox1 = 100, oy1 = 200;
        memcpy(views + 2 * 0x94 + 0x00, &sx2, 4);
        memcpy(views + 2 * 0x94 + 0x04, &sy2, 4);
        memcpy(views + 2 * 0x94 + 0x08, &w2, 4);
        memcpy(views + 2 * 0x94 + 0x0C, &h2, 4);
        memcpy(views + 2 * 0x94 + 0x10, &vw2, 4);
        memcpy(views + 2 * 0x94 + 0x14, &vh2, 4);
        memcpy(views + 2 * 0x94 + 0x18, &ox2, 4);
        memcpy(views + 2 * 0x94 + 0x1C, &oy2, 4);

        memcpy(views + 1 * 0x94 + 0x00, &sx1, 4);
        memcpy(views + 1 * 0x94 + 0x04, &sy1, 4);
        memcpy(views + 1 * 0x94 + 0x10, &vw1, 4);
        memcpy(views + 1 * 0x94 + 0x14, &vh1, 4);
        memcpy(views + 1 * 0x94 + 0x18, &ox1, 4);
        memcpy(views + 1 * 0x94 + 0x1C, &oy1, 4);
    }
    expect_i("view172 scale_x[0]", ow_view_scale_x(0, slots, views), 512);
    expect_i("view172 scale_y[0]", ow_view_scale_y(0, slots, views), 384);
    expect_i("view172 scale_x[1]", ow_view_scale_x(1, slots, views), 320);
    expect_i("view172 scale_y[1]", ow_view_scale_y(1, slots, views), 240);
    ow_view_dimensions(&w, &h, slots, views);
    expect_i("view172 dim w", w, 640);
    expect_i("view172 dim h", h, 480);
    ow_view_center(0, &cx, &cy, slots, views);
    expect_i("view172 center0 x", cx, 330);
    expect_i("view172 center0 y", cy, 260);
    ow_view_center(1, &cx, &cy, slots, views);
    expect_i("view172 center1 neg odd x", cx, 97);
    expect_i("view172 center1 neg odd y", cy, 196);
}

/* Batch 173: view_scale_set_4c576c, view_center_set_4c56b0,
 * view_frustum_init_4e0d04, view_zoom_4e11b0, view_setup_4e1498,
 * view_transform_4e1750. */
static int32_t v173_d3d;
static int v173_n;
static uint32_t v173_vas[48];
static ow_cb_args v173_args[48];
static uint8_t v173_node[0x120];
static uint8_t v173_alloc_buf[2][0x120];
static int v173_alloc_i;
static int32_t v173_s6_va;
static int32_t v173_s6_idx;
static int32_t v173_s6_vals[6];
static ow_view_frustum_globals v173_fg_active;
static int v173_run_frustum_in_s6;

static void v173_reset(void)
{
    v173_n = 0;
    v173_alloc_i = 0;
    v173_s6_va = 0;
    v173_s6_idx = -1;
    v173_run_frustum_in_s6 = 0;
    memset(v173_vas, 0, sizeof v173_vas);
    memset(v173_args, 0, sizeof v173_args);
    memset(v173_node, 0, sizeof v173_node);
    memset(v173_alloc_buf, 0, sizeof v173_alloc_buf);
}

static int32_t v173_call_regs(uint32_t va, ow_cb_args *a)
{
    if (v173_n < 48) {
        v173_vas[v173_n] = va;
        v173_args[v173_n] = *a;
    }
    v173_n++;
    if (va == 0x4E729Cu)
        return v173_d3d;
    if (va == 0x4F9B24u)
        return 77;
    if (va == 0x4CC988u)
        return (int32_t)(uintptr_t)v173_alloc_buf[v173_alloc_i++ & 1];
    if (va == 0x4CC834u)
        return (int32_t)(uintptr_t)v173_node;
    if (va == 0x4C6684u) {
        const int32_t *v = (const int32_t *)(uintptr_t)a->edx;
        int32_t *out = (int32_t *)(uintptr_t)a->ebx;
        out[0] = v[0] + 10;
        out[1] = v[1] + 20;
        out[2] = v[2] + 30;
        return 0;
    }
    if (va == 0x4C66F8u) {
        const int32_t *v = (const int32_t *)(uintptr_t)a->edx;
        int32_t *out = (int32_t *)(uintptr_t)a->ebx;
        out[0] = v[0] * 2;
        out[1] = v[1] * 2;
        out[2] = v[2] * 2;
        return 0;
    }
    if (va == 0x4C5AA0u) {
        int32_t *out = (int32_t *)(uintptr_t)a->edx;
        int k;
        for (k = 0; k < 9; k++)
            out[k] = 100 + k;
        return 0;
    }
    return 0;
}

static int32_t v173_call_s6(uint32_t va, int32_t idx, const int32_t vals[6])
{
    v173_s6_va = (int32_t)va;
    v173_s6_idx = idx;
    memcpy(v173_s6_vals, vals, sizeof v173_s6_vals);
    if (v173_run_frustum_in_s6 && va == 0x4E0D04u)
        return ow_view_frustum_init_4e0d04(idx, vals, &v173_fg_active);
    return 0;
}

static const ow_render_ops v173_rops = { v173_call_regs };
static const ow_view_setup_4e1498_ops v173_sops = { v173_call_regs, v173_call_s6 };

static int32_t v173_f2i(float f)
{
    int32_t u;
    memcpy(&u, &f, 4);
    return u;
}

static int32_t v173_rd32(const uint8_t *p, size_t off)
{
    int32_t v;
    memcpy(&v, p + off, 4);
    return v;
}

static void v173_wr32(uint8_t *p, size_t off, int32_t v)
{
    memcpy(p + off, &v, 4);
}

static void disp173_cases(void)
{
    /* 1. view_scale_set_4c576c (0x4C576C) & view_center_set_4c56b0 (0x4C56B0) */
    {
        int32_t ix = 0, iy = 0;
        float fx = 0.0f, fy = 0.0f;
        ow_view_proj_set_globals g;
        g.ix = &ix; g.iy = &iy; g.fx = &fx; g.fy = &fy;

        v173_d3d = 0;
        v173_reset();
        ow_view_scale_set_4c576c(319, 240, &g, &v173_rops);
        expect_i("v173 scale sw ix", ix, 319);
        expect_i("v173 scale sw iy", iy, 240);
        expect_i("v173 scale sw fx", fx == 10207.5f, 1);
        expect_i("v173 scale sw fy", fy == 7679.5f, 1);

        v173_d3d = 1;
        ow_view_scale_set_4c576c(319, 240, &g, &v173_rops);
        expect_i("v173 scale d3d fx", fx == 319.0f, 1);
        expect_i("v173 scale d3d fy", fy == 240.0f, 1);

        v173_d3d = 0;
        ow_view_center_set_4c56b0(320, 240, &g, &v173_rops);
        expect_i("v173 center sw ix", ix, 336);
        expect_i("v173 center sw iy", iy, 256);
        expect_i("v173 center sw fx", fx == 10752.0f, 1);
        expect_i("v173 center sw fy", fy == 8192.0f, 1);

        v173_d3d = 1;
        ow_view_center_set_4c56b0(320, 240, &g, &v173_rops);
        expect_i("v173 center d3d ix", ix, 320);
        expect_i("v173 center d3d iy", iy, 240);
        expect_i("v173 center d3d fx", fx == 320.0f, 1);
        expect_i("v173 center d3d fy", fy == 240.0f, 1);
    }

    /* 2. view_frustum_init_4e0d04 (0x4E0D04) golden 640x480 FOV-70 vector */
    {
        int32_t W = 640, H = 480;
        uint8_t views[2 * 0x94];
        float trig_f[6];
        int32_t trig_q12[4];
        ow_view_frustum_globals fg;
        int32_t args6[6];
        int32_t ret;

        memset(views, 0, sizeof views);
        memset(trig_f, 0, sizeof trig_f);
        memset(trig_q12, 0, sizeof trig_q12);
        fg.disp_w = &W; fg.disp_h = &H; fg.views = views;
        fg.trig_f = trig_f; fg.trig_q12 = trig_q12;
        args6[0] = v173_f2i(0.0f);
        args6[1] = v173_f2i(0.0f);
        args6[2] = v173_f2i(1.0f);
        args6[3] = v173_f2i(1.0f);
        args6[4] = 70;
        args6[5] = 0;

        ret = ow_view_frustum_init_4e0d04(0, args6, &fg);
        expect_i("v173 frust ret c_v", ret, 3633);
        expect_i("v173 frust d84", v173_rd32(views, 0x18), 640);
        expect_i("v173 frust d88", v173_rd32(views, 0x1C), 480);
        expect_i("v173 frust d8c", v173_rd32(views, 0x20), 0);
        expect_i("v173 frust d90", v173_rd32(views, 0x24), 0);
        expect_i("v173 frust d74", v173_rd32(views, 0x08), 319);
        expect_i("v173 frust d78", v173_rd32(views, 0x0C), 240);
        expect_i("v173 frust d70", v173_rd32(views, 0x04), 55);
        expect_i("v173 frust da4", v173_rd32(views, 0x38), 5849);
        expect_i("v173 frust da8", v173_rd32(views, 0x3C), 4095);
        expect_i("v173 frust dac", v173_rd32(views, 0x40), 7868);
        expect_i("v173 frust c_h", trig_q12[0], 3355);
        expect_i("v173 frust s_h", trig_q12[1], 2349);
        expect_i("v173 frust c_v", trig_q12[2], 3633);
        expect_i("v173 frust s_v", trig_q12[3], 1891);
        expect_i("v173 frust A00", v173_rd32(views, 0x44), -3355);
        expect_i("v173 frust A01", v173_rd32(views, 0x48), 2349);
        expect_i("v173 frust A10", v173_rd32(views, 0x50), 3355);
        expect_i("v173 frust A21", v173_rd32(views, 0x60), 4095);
        expect_i("v173 frust B01", v173_rd32(views, 0x6C), 1891);
        expect_i("v173 frust B02", v173_rd32(views, 0x70), -3633);
        expect_i("v173 frust B12", v173_rd32(views, 0x7C), 3633);
        expect_i("v173 frust B21", v173_rd32(views, 0x84), -4095);

        /* Non-zero pad & sub-rect on slot 1 */
        v173_wr32(views + 0x94, 0x8C, -40);
        v173_wr32(views + 0x94, 0x90, -30);
        args6[0] = v173_f2i(0.25f);
        args6[1] = v173_f2i(0.25f);
        args6[2] = v173_f2i(0.5f);
        args6[3] = v173_f2i(0.5f);
        args6[4] = 90;
        (void)ow_view_frustum_init_4e0d04(1, args6, &fg);
        expect_i("v173 sub d84", v173_rd32(views + 0x94, 0x18), 240);
        expect_i("v173 sub d88", v173_rd32(views + 0x94, 0x1C), 180);
        expect_i("v173 sub d8c", v173_rd32(views + 0x94, 0x20), 200);
        expect_i("v173 sub d90", v173_rd32(views + 0x94, 0x24), 150);
        expect_i("v173 sub d74", v173_rd32(views + 0x94, 0x08), 159);
        expect_i("v173 sub d78", v173_rd32(views + 0x94, 0x0C), 90);
    }

    /* 3. view_zoom_4e11b0 (0x4E11B0) golden delta=-45 + clamps */
    {
        int32_t W = 640, H = 480;
        uint8_t views[2 * 0x94];
        ow_view_zoom_globals zg;
        int32_t ret;

        memset(views, 0, sizeof views);
        v173_wr32(views, 0x28, v173_f2i(0.0f));
        v173_wr32(views, 0x2C, v173_f2i(0.0f));
        v173_wr32(views, 0x30, v173_f2i(1.0f));
        v173_wr32(views, 0x34, v173_f2i(1.0f));
        zg.disp_w = &W; zg.disp_h = &H; zg.views = views;

        v173_reset();
        ret = ow_view_zoom_4e11b0(0, -45, &zg, &v173_rops);
        expect_i("v173 zoom ret", ret, 77);
        expect_i("v173 zoom px", v173_rd32(views, 0x8C), -40);
        expect_i("v173 zoom py", v173_rd32(views, 0x90), -30);
        expect_i("v173 zoom d84", v173_rd32(views, 0x18), 560);
        expect_i("v173 zoom d88", v173_rd32(views, 0x1C), 420);
        expect_i("v173 zoom d8c", v173_rd32(views, 0x20), 40);
        expect_i("v173 zoom d90", v173_rd32(views, 0x24), 30);
        expect_i("v173 zoom d74", v173_rd32(views, 0x08), 280);
        expect_i("v173 zoom d78", v173_rd32(views, 0x0C), 210);
        expect_u("v173 zoom sw va", v173_vas[0], 0x4F9B24u);
        expect_i("v173 zoom sw right", v173_args[0].stack[0], 599);
        expect_i("v173 zoom sw top", v173_args[0].stack[1], 30);
        expect_i("v173 zoom sw bot", v173_args[0].stack[2], 449);

        /* Positive delta clamps px to 0; extreme negative clamps 2*px+W>=100 */
        (void)ow_view_zoom_4e11b0(0, 25, &zg, &v173_rops);
        expect_i("v173 zoom pos px", v173_rd32(views, 0x8C), 0);
        expect_i("v173 zoom pos d84", v173_rd32(views, 0x18), 640);
        (void)ow_view_zoom_4e11b0(0, -500, &zg, &v173_rops);
        expect_i("v173 zoom min px", v173_rd32(views, 0x8C), -264);
        expect_i("v173 zoom min d84", v173_rd32(views, 0x18), 112);
    }

    /* 4. view_setup_4e1498 (0x4E1498) guard, alloc, transposed matrices */
    {
        int32_t max_i = 0, W = 640, H = 480;
        uint8_t views[2 * 0x94];
        float trig_f[6];
        int32_t trig_q12[4];
        int32_t slots[2] = { -1, -1 };
        uint8_t *root = NULL;
        uint8_t *cams[2] = { NULL, NULL };
        ow_view_setup_4e1498_globals sg;
        int32_t args6[6];
        int32_t ret;

        memset(views, 0, sizeof views);
        v173_wr32(views, 0x8C, -40);
        v173_wr32(views, 0x90, -30);
        sg.max_index = &max_i; sg.disp_w = &W; sg.disp_h = &H;
        sg.views = views; sg.slots = slots;
        sg.root_part = &root; sg.cam_parts = cams;
        v173_fg_active.disp_w = &W; v173_fg_active.disp_h = &H;
        v173_fg_active.views = views; v173_fg_active.trig_f = trig_f;
        v173_fg_active.trig_q12 = trig_q12;
        args6[0] = v173_f2i(0.0f); args6[1] = v173_f2i(0.0f);
        args6[2] = v173_f2i(1.0f); args6[3] = v173_f2i(1.0f);
        args6[4] = 70; args6[5] = 0;

        /* Guard index >= 2 */
        v173_reset();
        expect_i("v173 setup guard", ow_view_setup_4e1498(2, args6, &sg, &v173_sops), 2);
        expect_i("v173 setup guard nocalls", v173_n, 0);

        /* Index 0: allocates root + cam[0], zeroes old pad before 4E0D04, passes old_px to 4E11B0 */
        v173_reset();
        v173_run_frustum_in_s6 = 1;
        ret = ow_view_setup_4e1498(0, args6, &sg, &v173_sops);
        expect_i("v173 setup s6 va", v173_s6_va, 0x4E0D04);
        expect_i("v173 setup ret cam0", ret, (int32_t)(uintptr_t)cams[0]);
        expect_i("v173 setup slot0", slots[0], 0);
        expect_i("v173 setup link root", v173_rd32(cams[0], 0x14), (int32_t)(uintptr_t)root);
        expect_i("v173 setup zoom old_px", v173_args[1].edx, -40);
        /* Verify transposed matrix A in cam+0x54..0x74 & B in cam+0x84..0xA4 */
        expect_i("v173 setup A_T[0,0]", v173_rd32(cams[0], 0x54), -3355);
        expect_i("v173 setup A_T[1,0]", v173_rd32(cams[0], 0x60), 2349);
        expect_i("v173 setup A_T[0,1]", v173_rd32(cams[0], 0x58), 3355);
        expect_i("v173 setup A_T[1,2]", v173_rd32(cams[0], 0x68), 4095);
        expect_i("v173 setup B_T[1,0]", v173_rd32(cams[0], 0x90), 1891);
        expect_i("v173 setup B_T[2,0]", v173_rd32(cams[0], 0x9C), -3633);
        expect_i("v173 setup B_T[2,1]", v173_rd32(cams[0], 0xA0), 3633);
        expect_i("v173 setup B_T[1,2]", v173_rd32(cams[0], 0x98), -4095);
        expect_i("v173 setup zero 78", v173_rd32(cams[0], 0x78), 0);
        expect_i("v173 setup zero b0", v173_rd32(cams[0], 0xB0), 0);

        /* Second call on index 0 reuses existing root & cam[0] (no 4CC988 calls) */
        v173_reset();
        v173_run_frustum_in_s6 = 1;
        (void)ow_view_setup_4e1498(0, args6, &sg, &v173_sops);
        expect_i("v173 setup reuse calls", v173_n, 2); /* only 4F9B24 + 4E11B0 */
    }

    /* 5. view_transform_4e1750 (0x4E1750) guard + slot vs index distinction */
    {
        uint8_t parent[0x120], cam[0x120];
        uint8_t *cams[2];
        int32_t slots[2] = { 0, 0 }; /* index 1 maps to slot 0! */
        uint8_t views[2 * 0x94];
        int32_t scale_mat[12];
        int32_t saved_pos[6], saved_mat[24];
        ow_view_transform_globals tg;

        cams[0] = NULL;
        cams[1] = cam;

        memset(parent, 0, sizeof parent);
        memset(cam, 0, sizeof cam);
        memset(views, 0, sizeof views);
        memset(scale_mat, 0, sizeof scale_mat);
        memset(saved_pos, 0, sizeof saved_pos);
        memset(saved_mat, 0, sizeof saved_mat);

        v173_wr32(cam, 0x14, (int32_t)(uintptr_t)parent);
        v173_wr32(cam, 0xEC, 100); v173_wr32(cam, 0xF0, 200); v173_wr32(cam, 0xF4, 300);
        v173_wr32(parent, 0xEC, 5); v173_wr32(parent, 0xF0, 6); v173_wr32(parent, 0xF4, 7);
        /* slot 0 has da4/da8/dac */
        v173_wr32(views, 0x38, 5849);
        v173_wr32(views, 0x3C, 4095);
        v173_wr32(views, 0x40, 7868);
        /* index 1 has distinct scale_x/scale_y/vw/vh/vx/vy */
        v173_wr32(views + 0x94, 0x08, 319);
        v173_wr32(views + 0x94, 0x0C, 240);
        v173_wr32(views + 0x94, 0x18, 600);
        v173_wr32(views + 0x94, 0x1C, 400);
        v173_wr32(views + 0x94, 0x20, 20);
        v173_wr32(views + 0x94, 0x24, 40);

        tg.cam_parts = cams; tg.slots = slots; tg.views = views;
        tg.scale_mat = scale_mat; tg.saved_pos = saved_pos; tg.saved_mat = saved_mat;

        v173_reset();
        ow_view_transform_4e1750(2, &tg, &v173_rops);
        expect_i("v173 xform guard", v173_n, 0);

        v173_reset();
        ow_view_transform_4e1750(1, &tg, &v173_rops);
        expect_i("v173 xform scale0", scale_mat[0], 5849);
        expect_i("v173 xform scale5 neg", scale_mat[5], -7868);
        expect_i("v173 xform scale7", scale_mat[7], 4095);
        /* rot_cam = (-100+10, -200+20, -300+30) = (-90,-180,-270); - parent(5,6,7) = (-95,-186,-277) */
        expect_i("v173 xform pos0", saved_pos[3], -95);
        expect_i("v173 xform pos1", saved_pos[4], -186);
        expect_i("v173 xform pos2", saved_pos[5], -277);
        expect_i("v173 xform saved_mat0", saved_mat[12], 100);
        expect_i("v173 xform saved_mat9 clone", saved_mat[21], -190);
        /* Last two calls: 4C576C(319, 240) and 4C56B0(320, 240) from views[1] */
        expect_u("v173 xform tail scale va", v173_vas[v173_n - 2], 0x4C576Cu);
        expect_i("v173 xform tail scale x", v173_args[v173_n - 2].eax, 319);
        expect_i("v173 xform tail scale y", v173_args[v173_n - 2].edx, 240);
        expect_u("v173 xform tail center va", v173_vas[v173_n - 1], 0x4C56B0u);
        expect_i("v173 xform tail center x", v173_args[v173_n - 1].eax, 320);
        expect_i("v173 xform tail center y", v173_args[v173_n - 1].edx, 240);
    }
}

/* ---- Batch 174 unit tests: poly_backface_cull & sky_geometry_draw ---- */
static int s174_n;
static uint32_t s174_vas[64];
static ow_cb_args s174_args[64];
static int32_t s174_d3d;
static int32_t s174_clip_abort_at;
static int32_t s174_clip_seen;
static int32_t s174_set_rgb_flag;
static int32_t s174_proj_mode; /* 0 = CCW, 1 = CW */
static uint8_t s174_node[0x60];
static uint8_t s174_vpool[0x400];
static uint8_t s174_poly_in[0x60];
static uint8_t s174_poly_out[0x60];
static uint8_t *s174_poly_in_ptr;
static uint8_t *s174_poly_out_ptr;
static uint32_t s174_flags;

static void s174_wr32(uint8_t *p, size_t off, uint32_t v)
{
    memcpy(p + off, &v, 4);
}

static void s174_wr16(uint8_t *p, size_t off, uint16_t v)
{
    memcpy(p + off, &v, 2);
}

static void s174_wrf(uint8_t *p, size_t off, float v)
{
    memcpy(p + off, &v, 4);
}

static uint32_t s174_rd32(const uint8_t *p, size_t off)
{
    uint32_t v;
    memcpy(&v, p + off, 4);
    return v;
}

static float s174_rdf(const uint8_t *p, size_t off)
{
    float v;
    memcpy(&v, p + off, 4);
    return v;
}

static void s174_reset(void)
{
    s174_n = 0;
    s174_d3d = 0;
    s174_clip_abort_at = -1;
    s174_clip_seen = 0;
    s174_set_rgb_flag = 0;
    s174_proj_mode = 0;
    memset(s174_vas, 0, sizeof s174_vas);
    memset(s174_args, 0, sizeof s174_args);
    memset(s174_node, 0, sizeof s174_node);
    memset(s174_vpool, 0, sizeof s174_vpool);
    memset(s174_poly_in, 0, sizeof s174_poly_in);
    memset(s174_poly_out, 0, sizeof s174_poly_out);
    s174_poly_in_ptr = s174_poly_in;
    s174_poly_out_ptr = s174_poly_out;
    s174_flags = 0;
}

static int32_t s174_call_regs(uint32_t va, ow_cb_args *a)
{
    if (s174_n < 64) {
        s174_vas[s174_n] = va;
        s174_args[s174_n] = *a;
    }
    s174_n++;
    if (va == 0x4CC834u)
        return (int32_t)(uintptr_t)s174_node;
    if (va == 0x4E729Cu)
        return s174_d3d;
    if (va == 0x4C6610u) {
        const int32_t *in_v = (const int32_t *)(uintptr_t)a->edx;
        int32_t *out_v = (int32_t *)(uintptr_t)a->ebx;
        out_v[0] = in_v[0];
        out_v[1] = in_v[1];
        out_v[2] = in_v[2];
        return 0;
    }
    if (va == 0x4C5FF8u) {
        const int16_t *sp = (const int16_t *)(uintptr_t)a->eax;
        uint8_t *vout = (uint8_t *)(uintptr_t)a->edx;
        s174_wrf(vout, 0u, (float)sp[0]);
        s174_wrf(vout, 4u, (float)sp[1]);
        s174_wrf(vout, 8u, (float)sp[2]);
        if (s174_set_rgb_flag)
            s174_flags |= 0x1000u;
        return 0;
    }
    if (va == 0x4D5BD4u) {
        const uint8_t *src = (const uint8_t *)(uintptr_t)a->eax;
        uint8_t *dst = (uint8_t *)(uintptr_t)a->edx;
        if (s174_clip_abort_at == s174_clip_seen) {
            s174_wr32(dst, 0u, 2u);
        } else {
            memcpy(dst, src, 0x40u);
        }
        s174_clip_seen++;
        return 0;
    }
    if (va == 0x4C623Cu) {
        uint8_t *v = (uint8_t *)(uintptr_t)a->eax;
        float x = s174_rdf(v, 0u);
        float y = s174_rdf(v, 4u);
        if (s174_proj_mode == 1) {
            float tmp = x;
            x = y;
            y = tmp;
        }
        s174_wrf(v, 0x14u, x);
        s174_wrf(v, 0x18u, y);
        return 0;
    }
    if (va == 0x4D85C0u)
        return ow_poly_backface_cull((const uint8_t *const *)&s174_poly_out_ptr);
    return 0;
}

static const ow_render_ops s174_ops = { s174_call_regs };

static void disp174_cases(void)
{
    /* 1. poly_backface_cull (0x4D85C0) */
    {
        uint8_t v0[0x34], v1[0x34], v2[0x34];
        uint8_t poly[0x20];
        const uint8_t *slot = poly;

        memset(v0, 0, sizeof v0);
        memset(v1, 0, sizeof v1);
        memset(v2, 0, sizeof v2);
        memset(poly, 0, sizeof poly);
        s174_wr32(poly, 0u, 3u);
        s174_wr32(poly, 4u, (uint32_t)(uintptr_t)v0);
        s174_wr32(poly, 8u, (uint32_t)(uintptr_t)v1);
        s174_wr32(poly, 12u, (uint32_t)(uintptr_t)v2);

        /* CCW: (0,0),(10,0),(0,10) -> area = +100 -> 1 */
        s174_wrf(v0, 0x14u, 0.0f);  s174_wrf(v0, 0x18u, 0.0f);
        s174_wrf(v1, 0x14u, 10.0f); s174_wrf(v1, 0x18u, 0.0f);
        s174_wrf(v2, 0x14u, 0.0f);  s174_wrf(v2, 0x18u, 10.0f);
        expect_i("pbc174 ccw", ow_poly_backface_cull(&slot), 1);

        /* CW: swap v1/v2 -> area = -100 -> 0 */
        s174_wr32(poly, 8u, (uint32_t)(uintptr_t)v2);
        s174_wr32(poly, 12u, (uint32_t)(uintptr_t)v1);
        expect_i("pbc174 cw", ow_poly_backface_cull(&slot), 0);

        /* Collinear: (0,0),(5,5),(10,10) -> area = 0 -> 0 */
        s174_wrf(v1, 0x14u, 5.0f);  s174_wrf(v1, 0x18u, 5.0f);
        s174_wrf(v2, 0x14u, 10.0f); s174_wrf(v2, 0x18u, 10.0f);
        expect_i("pbc174 collinear", ow_poly_backface_cull(&slot), 0);
    }

    /* 2. sky_geometry_draw (0x4E427C) */
    {
        static uint8_t ctx[0x8010];
        static uint8_t slots[0xAC0];
        static uint8_t tex_flags[0x6000];
        uint8_t mesh[0x24], verts[3 * 8], poly[0x40];
        uint8_t *vpool_next = NULL;
        float max_z = 0.0f, far_z = 0.0f, min_z = 0.0f;
        float far_const = 1000.0f, z_clip_far = 5000.0f;
        int32_t d8c = 0, d98 = 9, da4 = 9, db4 = 0;
        uint32_t db0 = 0, dd4 = 0;
        int32_t dd8 = 0, ddc = 9, de0 = 0;
        uint16_t tex_out = 0;
        ow_sky_geometry_globals sg;
        int i, saw_grad, saw_sw, saw_d3d;

        memset(ctx, 0, sizeof ctx);
        memset(slots, 0, sizeof slots);
        memset(tex_flags, 0, sizeof tex_flags);
        memset(mesh, 0, sizeof mesh);
        memset(verts, 0, sizeof verts);
        memset(poly, 0, sizeof poly);

        sg.slots = slots;
        sg.vpool = s174_vpool;
        sg.vpool_next = &vpool_next;
        sg.poly_in = s174_poly_in;
        sg.poly_out = s174_poly_out;
        sg.poly_in_ptr = &s174_poly_in_ptr;
        sg.poly_out_ptr = &s174_poly_out_ptr;
        sg.flags = &s174_flags;
        sg.max_z = &max_z;
        sg.far_z = &far_z;
        sg.d8c = &d8c;
        sg.min_z = &min_z;
        sg.d98 = &d98;
        sg.da4 = &da4;
        sg.db0 = &db0;
        sg.db4 = &db4;
        sg.dd4 = &dd4;
        sg.dd8 = &dd8;
        sg.ddc = &ddc;
        sg.de0 = &de0;
        sg.tex_out = &tex_out;
        sg.tex_flags = tex_flags;
        sg.far_const = &far_const;
        sg.z_clip_far = &z_clip_far;

        /* All inactive slots: 0 callbacks */
        s174_reset();
        s174_wr32(ctx, 0x8008u, 0xCAFEBABEu);
        ow_sky_geometry_draw(ctx, &sg, &s174_ops);
        expect_i("sky174 inactive calls", s174_n, 0);

        /* Golden textured 3-vert poly on SW path, scale_shift=1 (inv_scale=0.5) */
        s174_reset();
        s174_wr32(slots, 0u, 1u);       /* active */
        s174_wr32(slots, 4u, 1u);       /* count = 1 */
        s174_wr32(slots, 0x70u, 10u);   /* delta[0] = (10, 0, 20) */
        s174_wr32(slots, 0x78u, 20u);
        s174_wr32(slots, 0x170u, (uint32_t)(uintptr_t)mesh);
        s174_wr32(slots, 0x174u, 0u);
        s174_wr32(slots, 0x180u, 1u);   /* scale_shift = 1 -> inv_scale = 0.5 */

        /* 3 verts: (0,0,80), (20,0,80), (0,20,100); after +delta0 (10,0,20) and *0.5:
         * (5,0,50), (15,0,50), (5,10,60) -> CCW, min_z=50, max_z=60 */
        s174_wr16(verts, 0u, 0u);  s174_wr16(verts, 2u, 0u);  s174_wr16(verts, 4u, 80u);
        s174_wr16(verts, 8u, 20u); s174_wr16(verts, 10u, 0u); s174_wr16(verts, 12u, 80u);
        s174_wr16(verts, 16u, 0u); s174_wr16(verts, 18u, 20u); s174_wr16(verts, 20u, 100u);

        s174_wr32(mesh, 4u, (uint32_t)(uintptr_t)verts);
        s174_wr32(mesh, 0x0Cu, (uint32_t)(uintptr_t)poly);
        s174_wr32(mesh, 0x10u, 1u);

        /* poly: textured (poly[0]=1), step=12 dwords, nverts=3 ((p10<<13)>>29=3),
         * col_count=1 ((p10<<1)>>29=1 -> uv_ptr at poly+0x1C), chunk=0 */
        poly[0] = 1u;
        poly[2] = 12u;
        s174_wr16(poly, 4u, 0u);
        s174_wr16(poly, 6u, 1u);
        s174_wr16(poly, 8u, 2u);
        s174_wr32(poly, 0x10u, 0x10030000u);
        s174_wr16(poly, 0x14u, 0u);
        s174_wr32(poly, 0x18u, 0x000080FFu); /* col0: R=0, G=0x80, B=0xFF */
        /* UVs at poly+0x1C: v0=(1,2), v1=(3,4), v2=(5,6), tex=0x205 -> 5 */
        s174_wr16(poly, 0x1Cu, 1u); s174_wr16(poly, 0x1Eu, 2u);
        s174_wr16(poly, 0x20u, 3u); s174_wr16(poly, 0x22u, 4u);
        s174_wr16(poly, 0x24u, 5u); s174_wr16(poly, 0x26u, 6u);
        s174_wr16(poly, 0x28u, 0x0205u);
        s174_wr32(tex_flags, 5u * 0x30u, 1u);

        s174_set_rgb_flag = 1; /* exercise RGB unpack branch */
        s174_wr32(ctx, 0x8008u, 0x12345678u);
        ow_sky_geometry_draw(ctx, &sg, &s174_ops);

        expect_i("sky174 sw min_z", (int32_t)min_z, 50);
        expect_i("sky174 sw max_z", (int32_t)max_z, 60);
        expect_i("sky174 sw far_z", (int32_t)far_z, 1000);
        expect_i("sky174 sw db4", db4, 60);
        expect_i("sky174 sw tex_out", tex_out, 5);
        expect_u("sky174 sw flags tex+8", s174_flags & 0x59u, 0x59u);
        expect_i("sky174 sw uv0 u", (int32_t)s174_rdf(s174_vpool, 0x0Cu), 6144);
        expect_i("sky174 sw uv0 v", (int32_t)s174_rdf(s174_vpool, 0x10u), 10240);
        expect_i("sky174 sw rgb r0", (int32_t)s174_rdf(s174_vpool, 0x1Cu), -32766);
        expect_i("sky174 sw rgb g0", (int32_t)s174_rdf(s174_vpool, 0x20u), 2);
        expect_i("sky174 sw rgb b0", (int32_t)s174_rdf(s174_vpool, 0x24u), 32514);
        expect_i("sky174 sw clips", s174_clip_seen, 5);
        expect_u("sky174 sw ctx restore", s174_rd32(ctx, 0x8008u), 0x12345678u);
        expect_i("sky174 sw vpool_next", (int32_t)(vpool_next - s174_vpool), 3 * 0x34);
        saw_grad = saw_sw = saw_d3d = 0;
        for (i = 0; i < s174_n; i++) {
            if (s174_vas[i] == 0x4D5E70u) saw_grad = 1;
            if (s174_vas[i] == 0x4D638Cu) saw_sw = 1;
            if (s174_vas[i] == 0x4D7950u) saw_d3d = 1;
        }
        expect_i("sky174 sw grad", saw_grad, 1);
        expect_i("sky174 sw submit", saw_sw, 1);
        expect_i("sky174 sw no d3d", saw_d3d, 0);

        /* D3D path + mesh depth override + d8c!=0 */
        s174_reset();
        s174_d3d = 1;
        d8c = 1;
        s174_wr32(mesh, 0x18u, (77u << 19)); /* (m18<<1)>>20 = 77, word[0x1A] & 0x7FF8 != 0 */
        ow_sky_geometry_draw(ctx, &sg, &s174_ops);
        expect_i("sky174 d3d d98", d98, 0);
        expect_i("sky174 d3d dd8", dd8, 3);
        expect_i("sky174 d3d de0", de0, 0x1F);
        expect_i("sky174 d3d da4 override", da4, 1);
        expect_i("sky174 d3d db4 override", db4, 77);
        expect_u("sky174 d3d flags d8c1", s174_flags, 0x19u);
        saw_sw = saw_d3d = 0;
        for (i = 0; i < s174_n; i++) {
            if (s174_vas[i] == 0x4D638Cu) saw_sw = 1;
            if (s174_vas[i] == 0x4D7950u) saw_d3d = 1;
        }
        expect_i("sky174 d3d submit", saw_d3d, 1);
        expect_i("sky174 d3d no sw", saw_sw, 0);

        /* Backface cull skip (CW) */
        s174_reset();
        s174_proj_mode = 1;
        ow_sky_geometry_draw(ctx, &sg, &s174_ops);
        saw_sw = 0;
        for (i = 0; i < s174_n; i++)
            if (s174_vas[i] == 0x4D638Cu) saw_sw = 1;
        expect_i("sky174 cw culled", saw_sw, 0);

        /* Clip plane < 3 early abort on plane 2 */
        s174_reset();
        s174_clip_abort_at = 2;
        ow_sky_geometry_draw(ctx, &sg, &s174_ops);
        expect_i("sky174 clip abort count", s174_clip_seen, 3);
    }
}

int main(void)
{
    /* mode set: clamp to [1, 0xFFE] */
    expect_i("dq mode mid", dq(1, 0, 0, 0x800), 0x800);
    expect_i("dq mode hi edge", dq(1, 0, 0, 0xFFE), 0xFFE);
    expect_i("dq mode hi", dq(1, 0, 0, 0xFFF), 0xFFE);
    expect_i("dq mode huge", dq(1, 0, 0, 0x100000), 0xFFE);
    expect_i("dq mode zero", dq(1, 0, 0, 0), 1);
    expect_i("dq mode neg", dq(1, 0, 0, -50), 1);
    expect_i("dq mode one", dq(1, 0, 0, 1), 1);

    /* mode clear, flag 0x20 suppresses the small bias */
    expect_i("dq small bias", dq(0, 100, 0, 50), 150);
    expect_i("dq small flag20", dq(0, 100, 0x20, 50), 50);
    expect_i("dq small bias floor", dq(0, -1000, 0, 50), 1);
    expect_i("dq zero passthrough", dq(0, 100, 0, 0), 0);
    expect_i("dq neg passthrough", dq(0, 100, 0, -7), -7);
    expect_i("dq bias cap", dq(0, 5000, 0, 50), 0xFFE);

    /* compressed ranges */
    expect_i("dq r1 low", dq(0, 0, 0, 0x400), 0x400);
    expect_i("dq r1 mid", dq(0, 0, 0, 0x804), 0x400 + 0x101);
    expect_i("dq r1 high", dq(0, 0, 0, 0xFFF), 0x400 + 0x2FF);
    expect_i("dq r2 low", dq(0, 0, 0, 0x1000), 0x700);
    expect_i("dq r2 mid", dq(0, 0, 0, 0x1800), 0x700 + 0x100);
    expect_i("dq r3 low", dq(0, 0, 0, 0x4000), 0xD00);
    expect_i("dq r3 mid", dq(0, 0, 0, 0x6000), 0xD00 + 0x100);
    expect_i("dq r3 cap", dq(0, 0, 0, 0x40000), 0xFFE);

    /* colour_lerp: t = (a-b)/(c-b) */
    expect_u("lerp at b", ow_colour_lerp(0.0f, 0.0f, 10.0f,
                                         0x102030u, 0xFFEEDDu),
             0x102030u);
    expect_u("lerp at c", ow_colour_lerp(10.0f, 0.0f, 10.0f,
                                         0x102030u, 0xFFEEDDu),
             0xFFEEDDu);
    /* t=0.5: R 0->100 = 50, G 0->101 = 50.5 -> 50 (ties to
     * even), B 0->103 = 51.5 -> 52 */
    expect_u("lerp ties even",
             ow_colour_lerp(5.0f, 0.0f, 10.0f, 0x000000u,
                            0x646567u),
             0x323234u);
    /* t=0.25 with offset b: R 200->0 = 150, G 100->200 = 125,
     * B 50->50 = 50 */
    expect_u("lerp quarter",
             ow_colour_lerp(12.5f, 10.0f, 20.0f, 0xC86432u,
                            0x00C832u),
             0x967D32u);
    /* extrapolation t=2: R 10->20 gives 30, channels & 0xFF */
    expect_u("lerp extrapolate",
             ow_colour_lerp(20.0f, 0.0f, 10.0f, 0x0A0000u,
                            0x140000u),
             0x1E0000u);

    /* textures_clear: d3d gate then table wipe */
    {
        TG.table = tex_table;
        tex_d3d = 0;
        tex_frees = 0;
        memset(tex_table, 0x5A, sizeof tex_table);
        ow_textures_clear(&TG, &tex_ops);
        expect_i("tex frees when sw", tex_frees, 1);
        expect_i("tex table zero", tex_table[0] == 0
                                     && tex_table[0x5FFF] == 0, 1);
        expect_i("tex tail zero",
                 (int32_t)tex_rd32(tex_table, 0x6000), 0);
        expect_i("tex tail2 zero",
                 (int32_t)tex_rd32(tex_table, 0x600C), 0);
        tex_d3d = 1;
        tex_frees = 0;
        memset(tex_table, 0x5A, sizeof tex_table);
        ow_textures_clear(&TG, &tex_ops);
        expect_i("tex no free when d3d", tex_frees, 0);
        expect_i("tex table zero d3d", tex_table[0x123] == 0, 1);
    }

    /* texture_bind: slot gate, key scan, helper call regs */
    {
        static uint8_t slots[0x6000];
        static uint8_t loaded[0x3000];
        static uint8_t srcs[0x3000];
        ow_tex_bind_globals bg;
        bg.slots = slots;
        bg.loaded = loaded;
        bg.srcs = srcs;
        memset(slots, 0, sizeof slots);
        memset(loaded, 0, sizeof loaded);
        memset(srcs, 0, sizeof srcs);
        tex_upload_calls = 0;
        expect_i("bind empty slot",
                 ow_texture_bind(2, &bg, &tex_ops), 0);
        expect_i("bind empty nocall", tex_upload_calls, 0);
        tex_wr32(slots, 2 * 48, 1);
        expect_i("bind no key", ow_texture_bind(2, &bg, &tex_ops), 0);
        expect_i("bind nokey nocall", tex_upload_calls, 0);
        tex_wr32(loaded, 3 * 0x18, 2);
        tex_wr32(loaded, 5 * 0x18, 2);
        expect_i("bind ret", ow_texture_bind(2, &bg, &tex_ops), 4242);
        expect_i("bind calls", tex_upload_calls, 1);
        expect_i("bind eax", tex_up_eax,
                 (int32_t)(uintptr_t)(srcs + 2 * 0x18));
        expect_i("bind edx", tex_up_edx, 2);
        expect_i("bind ebx first hit", tex_up_ebx,
                 (int32_t)(uintptr_t)(loaded + 3 * 0x18 + 0xC));
        expect_i("bind ecx", tex_up_ecx,
                 (int32_t)(uintptr_t)(loaded + 3 * 0x18 + 0x10));
    }

    /* renderer setters/getters + nuke pair */
    {
        float clip = 0.0f;
        int32_t lod = 0;
        static uint8_t nuke[0x80];
        static const int32_t pos[3] = {11, 22, 33};
        static const double scale = 0.5;
        uint8_t flag = 0xAB;
        int i;
        ow_render_set_clip_range(&clip, 12345);
        expect_i("clip range", clip == 12345.0f, 1);
        ow_render_set_clip_range(&clip, -7);
        expect_i("clip neg", clip == -7.0f, 1);
        ow_render_set_lod_divisor(&lod, 99);
        expect_i("lod divisor", lod, 99);
        ren_calls = 0;
        for (i = 0; i < (int)sizeof nuke; i++)
            nuke[i] = 0;
        ow_nuke_set_position(nuke, pos);
        expect_i("nuke pos x", (int32_t)tex_rd32(nuke, 0x14), 11);
        expect_i("nuke pos z", (int32_t)tex_rd32(nuke, 0x1C), 33);
        ow_nuke_set_level(nuke, 101, &scale);
        expect_i("nuke level half", (int32_t)tex_rd32(nuke, 0x48), 50);
        {
            float f;
            uint32_t bits = tex_rd32(nuke, 0x70);
            memcpy(&f, &bits, 4);
            expect_i("nuke level float", f == 25.0f, 1);
        }
        ow_nuke_set_level(nuke, -101, &scale);
        /* sar rounds toward minus infinity: -101 >> 1 = -51 */
        expect_i("nuke level neg", (int32_t)tex_rd32(nuke, 0x48), -51);
        ren_mode = 0;
        expect_i("d3d off", ow_d3d_is_enabled(&ren_ops), 0);
        ren_mode = 7;
        expect_i("d3d on", ow_d3d_is_enabled(&ren_ops), 1);
        expect_i("display 565", ow_display_is_565(&flag), 0xAB);
    }

    /* mode query / tracked allocs / palette / pixel16 */
    {
        int32_t mode = 42;
        static uint8_t blk_a[0x2100];
        static uint8_t blk_b[0x2100];
        static uint8_t *list[4];
        int32_t count = 3;
        ow_tracked_globals tg;
        int32_t f2ac = 201, f41c = 202, f420 = 203, f424 = 204,
                f428 = 205;
        ow_palette_globals pg;
        uint8_t flag565 = 0;
        expect_i("mode query", ow_render_mode_query(&mode), 42);
        tg.list = list;
        tg.count = &count;
        list[0] = blk_a + 0x2000;
        list[1] = NULL;
        list[2] = blk_b + 0x2000;
        list[3] = NULL;
        ren_frees = 0;
        ow_free_tracked_allocs(&tg, &ren_ops);
        expect_i("tracked frees", ren_frees, 2);
        expect_i("tracked free a", ren_free_ptrs[0],
                 (int32_t)(uintptr_t)blk_a);
        expect_i("tracked free b", ren_free_ptrs[1],
                 (int32_t)(uintptr_t)blk_b);
        expect_i("tracked null a", list[0] == NULL, 1);
        expect_i("tracked null b", list[2] == NULL, 1);
        expect_i("tracked count zero", count, 0);

        pg.field_2ac = &f2ac;
        pg.field_41c = &f41c;
        pg.field_420 = &f420;
        pg.field_424 = &f424;
        pg.field_428 = &f428;
        expect_i("palette ret",
                 ow_convert_palette_alloc(
                     (const void *)(uintptr_t)0x9000, &pg,
                     &ren_ops), 777);
        expect_i("palette eax", ren_conv_eax, (int32_t)0x9000);
        expect_i("palette edx", ren_conv_edx, 0x20);
        expect_i("palette ebx", ren_conv_ebx, 0x100);
        expect_i("palette ecx", ren_conv_ecx, 201);
        /* 0x4FEE44 pushes the value loaded at 0x4FEE33 last. */
        expect_i("palette s0 (52D428)", ren_conv_s0, 205);
        expect_i("palette s1 (52D41C)", ren_conv_s1, 202);
        expect_i("palette s2", ren_conv_s2, 203);
        expect_i("palette s3", ren_conv_s3, 204);

        /* 555: R=31,G=0,B=16 -> F8 00 80 */
        expect_u("pixel 555",
                 ow_pixel16_to_rgb((31u << 10) | 16u, &flag565),
                 0xF80080u);
        flag565 = 1;
        /* 565: R=31,G=63,B=0 -> F8 FC 00 */
        expect_u("pixel 565",
                 ow_pixel16_to_rgb((31u << 11) | (63u << 5),
                                   &flag565),
                 0xF8FC00u);
    }

    {
        static uint32_t desc[32];
        static uint32_t ctx[1 + 30 * 3];
        memset(desc, 0, sizeof desc);
        memset(ctx, 0, sizeof ctx);
        desc[0x54 / 4] = 16;
        desc[0xC / 4] = 640;
        desc[8 / 4] = 480;
        expect_i("ddenum keep",
                 ow_dd_enum_modes_callback((const uint8_t *)desc,
                                           ctx), 1);
        expect_i("ddenum count", (int32_t)ctx[0], 1);
        expect_i("ddenum w", (int32_t)ctx[1], 640);
        expect_i("ddenum h", (int32_t)ctx[2], 480);
        expect_i("ddenum bpp", (int32_t)ctx[3], 16);
        desc[0x54 / 4] = 24;
        (void)ow_dd_enum_modes_callback((const uint8_t *)desc, ctx);
        expect_i("ddenum bpp skip", (int32_t)ctx[0], 1);
        desc[0x54 / 4] = 16;
        desc[0xC / 4] = 641;
        (void)ow_dd_enum_modes_callback((const uint8_t *)desc, ctx);
        expect_i("ddenum wide skip", (int32_t)ctx[0], 1);
        desc[0xC / 4] = 640;
        ctx[0] = 30;
        (void)ow_dd_enum_modes_callback((const uint8_t *)desc, ctx);
        expect_i("ddenum full skip", (int32_t)ctx[0], 30);
    }

    movie_display_cases();
    transform_cases();
    clipplane_cases();
    sw_tiles_cases();
    effects_cases();
    collect_cases();
    node_cases();
    fill_cases();
    present_cases();
    scene_cases();
    d3d109_cases();
    d3d110_cases();
    setmode111_cases();
    flip112_cases();
    vp113_cases();
    query118_cases();
    ddinit127_cases();
    present128_cases();
    upload131_cases();
    light132_cases();
    fit_compare_cases();
    fit135_cases();
    mesh136_cases();
    corner156_cases();
    gradient156_cases();
    render_part163_cases();
    d3d_blend163_cases();
    edge164_cases();
    scan164_cases();
    solid165_cases();
    texqueue165_cases();
    lines165_cases();
    persp165_cases();
    texel166_cases();
    raster166_cases();
    software167_cases();
    packet164_cases();
    compact_cases();
    surface168_cases();
    bucket_cases();
    packet156_cases();
    sprite157_cases();
    hier137_cases();
    disp171_cases();
    disp172_cases();
    disp173_cases();
    disp174_cases();

    printf(failures ? "%d failure(s)\n" : "all cases passed\n",
           failures);
    return failures;
}

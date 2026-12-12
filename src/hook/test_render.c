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
    *(int32_t *)out_slot = 0x5111;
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
static int32_t fake_create_device(void *d3d, const void *guid,
                                  void *surf, void *out_slot)
{
    (void)d3d;
    cdev_guid = guid;
    cdev_surf = surf;
    *(int32_t *)out_slot = 0xD111;
    return 0;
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
    up_setck, up_gethandle, up_load14, up_regs10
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
    /* windowed happy path */
    memset(obj, 0, sizeof obj);
    wr32(obj, 8, (uint32_t)(uintptr_t)obj + 0x9000);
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
    if (va == 0x50150C)
        return 0xCAFE;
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
    ddi_g.hwnd_arg = 0x6430;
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

static int fit_cmp_fake(const uint8_t *a, const uint8_t *b)
{
    int32_t fa = (int32_t)tex_rd32(a, 8);
    int32_t fb = (int32_t)tex_rd32(b, 8);
    float pa, pb;
    int32_t d;
    if (fa == 0 && fb == 0)
        return 0;
    if (fa == 0)
        return 1;
    if (fb == 0)
        return -1;
    memcpy(&pa, a + 0xC, 4);
    {
        float t;
        memcpy(&t, a + 0x10, 4);
        pa = (float)((double)pa * (double)t);
        memcpy(&pb, b + 0xC, 4);
        memcpy(&t, b + 0x10, 4);
        pb = (float)((double)pb * (double)t);
    }
    d = (int32_t)((double)pa - (double)pb);
    if (d != 0)
        return d;
    return fb - fa;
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
        fit_qsorts++;
        for (i = 1; i < 0x200; i++) {
            uint8_t tmp[0x18];
            memcpy(tmp, base + (size_t)i * 0x18, 0x18);
            j = i - 1;
            while (j >= 0
                   && fit_cmp_fake(base + (size_t)j * 0x18,
                                   tmp) > 0) {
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
    FG.fit_cmp = (const void *)(uintptr_t)0xC0C0;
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
    if (va == 0x4D7950u)
        rm_draw2++;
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
    fit135_cases();
    mesh136_cases();
    hier137_cases();

    printf(failures ? "%d failure(s)\n" : "all cases passed\n",
           failures);
    return failures;
}

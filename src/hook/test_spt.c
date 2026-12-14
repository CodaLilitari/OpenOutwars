/* Parity checks for spt_keyword_id (0x4936A0) over a synthetic copy of
 * the game's keyword table layout (87 x 81-byte entries: id byte, then
 * name). Entry names/ids below are the real table's, read from the exe
 * at 0x52A040. Exit code is the number of failed checks. */
#include "owhook.h"
#include <stdio.h>
#include <string.h>

static int failures;

static int32_t sb_vas[8];
static int sb_calls;
static int sb_indirect_calls;
static int32_t sb_indirect_a0, sb_indirect_a1;
static int sb_n_new, sb_n_attach, sb_n_b1e4, sb_n_item;
static int32_t sb_new_ret, sb_new_size;
static int pic_triples;
static int32_t pic_last_va, pic_last_edx, pic_last_ebx, pic_last_ecx,
    pic_last_s0;
static int32_t sb_attach_eax, sb_attach_edx;
static int32_t sb_item_edx, sb_item_ecx;
static int sb_n_f466c;
static ow_cb_args sb_f466c;
static int sb_n_text;
static int32_t sb_text_eax;
static char sb_text_str[64];
static uint8_t sb_fake_scroll[0x300];

static int32_t sb_regs(uint32_t va, ow_cb_args *a)
{
    if (sb_calls < 8)
        sb_vas[sb_calls] = (int32_t)va;
    sb_calls++;
    if (va == 0x4D91ACu) {
        sb_n_new++;
        sb_new_size = a->eax;
        return sb_new_ret;
    }
    if (va == 0x48ADC8u || va == 0x48ADD0u) {
        sb_n_attach++;
        sb_attach_eax = a->eax;
        sb_attach_edx = a->edx;
        return 0;
    }
    if (va == 0x48B1E4u) {
        sb_n_b1e4++;
        return 0;
    }
    if (va == 0x4F466Cu) {
        sb_n_f466c++;
        sb_f466c = *a;
        return 0;
    }
    if (va == 0x44BC40u) {
        sb_n_item++;
        sb_item_edx = a->edx;
        sb_item_ecx = a->ecx;
        return 0;
    }
    return 0;
}
static int32_t sb_indirect(ow_cb_args *a)
{
    sb_indirect_calls++;
    sb_indirect_a0 = a->stack[0];
    sb_indirect_a1 = a->stack[1];
    return 0;
}
static const ow_spt_ctor_ops sb_ops = { sb_regs, sb_indirect };

static uint32_t get32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}

static void psf_w32(uint8_t *p, size_t at, uint32_t v)
{
    memcpy(p + at, &v, 4);
}

static uint16_t psf_rdump(const uint8_t *p, size_t at)
{
    uint16_t v;
    memcpy(&v, p + at, 2);
    return v;
}

static void expect_i(const char *name, int32_t got, int32_t want)
{
    if (got != want) {
        printf("FAIL %-30s got %d want %d\n", name, (int)got, (int)want);
        failures++;
    } else {
        printf("ok   %-30s\n", name);
    }
}

/* fake stream + ctype table replicating the game's classes (read
 * from 0x5273FC: ctrl 0x01, \t\n\v\f\r 0x03, space 0x0A, punct 0x0C,
 * digits 0x38, A-F 0x58, G-Z 0x48, a-f 0x98, g-z 0x88, >=0x80 0) */
typedef struct {
    const uint8_t *data;
    size_t pos, len;
    int32_t pushback; /* -1 = none */
} fake_stream;

static int32_t fake_getc(void *s)
{
    fake_stream *f = (fake_stream *)s;
    if (f->pushback >= 0) {
        int32_t c = f->pushback;
        f->pushback = -1;
        return c;
    }
    if (f->pos >= f->len)
        return -1;
    return f->data[f->pos++];
}

static void fake_ungetc(void *s, int32_t ch)
{
    ((fake_stream *)s)->pushback = ch & 0xFF;
}

static const ow_spt_stream_ops fake_ops = {fake_getc, fake_ungetc};

static int lt_begins, lt_ends;
static int32_t lt_font = 1;
static int32_t lt_begin(uint8_t *ctl, int32_t fields[5])
{
    (void)ctl;
    lt_begins++;
    fields[1] = 10; /* height base */
    fields[4] = lt_font;
    return lt_font;
}
static int32_t lt_seg(uint8_t *ctl, int32_t fields[5],
                      const char *seg, int32_t len)
{
    (void)ctl;
    (void)fields;
    (void)seg;
    return len * 7;
}
static void lt_end(uint8_t *ctl, int32_t fields[5])
{
    (void)ctl;
    (void)fields;
    lt_ends++;
}
static char tb_assign_dst[64];
static int tb_assign_calls, tb_measure_calls;
static void fake_tb_assign(void *dst, const void *src)
{
    (void)dst;
    tb_assign_calls++;
    strcpy(tb_assign_dst, (const char *)src);
}
static int32_t fake_tb_measure(void *text_obj)
{
    (void)text_obj;
    tb_measure_calls++;
    return 4321;
}
static const ow_textbox_text_ops tb_text_ops = {
    fake_tb_assign, fake_tb_measure
};

static int32_t fake_font_obj[1] = { 999 };
static int font_calls, font_sel_index, font_rel_n;
static int32_t font_rel_a[4], font_rel_b[4];
static int32_t font_metrics_dc, font_face_dc, font_end_dc;
static int setup_calls;
static uint32_t setup_va;
static int32_t fake_font_begin(void)
{
    font_calls++;
    return 111;
}
static void *fake_font_select(int32_t index)
{
    font_calls++;
    font_sel_index = index;
    return fake_font_obj;
}
static int32_t fake_font_release(int32_t a, int32_t b)
{
    font_calls++;
    if (font_rel_n < 4) {
        font_rel_a[font_rel_n] = a;
        font_rel_b[font_rel_n] = b;
    }
    font_rel_n++;
    return 555;
}
static int32_t fake_height = 7;
static int32_t fake_font_height(int32_t dc)
{
    font_metrics_dc = dc;
    font_calls++;
    return fake_height;
}
static void fake_font_fill(int32_t field2, int32_t size,
                           uint8_t *buf)
{
    font_face_dc = field2;
    (void)size;
    (void)buf;
    font_calls++;
}
static void fake_font_end(int32_t field2)
{
    font_end_dc = field2;
    font_calls++;
}
static int32_t fake_font_call_regs(uint32_t va, ow_cb_args *a)
{
    (void)a;
    setup_calls++;
    setup_va = va;
    return 0;
}
static const ow_font_ops fake_font_ops = {
    fake_font_begin, fake_font_select, fake_font_release,
    fake_font_height, fake_font_fill, fake_font_end,
    fake_font_call_regs
};

static const ow_label_text_ops lt_ops = { lt_begin, lt_seg,
                                          lt_end };

static uint8_t pic_obj[0x100];
static int32_t pic_new_ret;
static int pic_vcalls;
static char pic_vpath[128];
static int pic_seg_count;
static int pic_refreshes;
static int pic_anim_calls, pic_anim_hash_calls;
static int32_t pic_anim_edx;
static int pic_transparent_calls;
static int32_t pic_transparent_edx;
static char pic_segs[6][32];

static int32_t pic_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x44AB94u) {
        if (pic_seg_count < 6)
            strcpy(pic_segs[pic_seg_count],
                   (const char *)(uintptr_t)a->edx);
        pic_seg_count++;
        return 0;
    }
    if (va == 0x420708u) {
        pic_transparent_calls++;
        pic_transparent_edx = a->edx;
        return 0;
    }
    if (va == 0x492A6Cu) {
        pic_anim_calls++;
        pic_anim_edx = a->edx;
        return 0;
    }
    if (va == 0x492B38u) {
        pic_anim_hash_calls++;
        pic_anim_edx = a->edx;
        return 0;
    }
    if (va == 0x44A880u) {
        pic_refreshes++;
        return 0;
    }
    if ((va >= 0x4A4710u && va <= 0x4A48A0u)
        || (va >= 0x48AD00u && va <= 0x48B1FFu)
        || (va >= 0x44A880u && va <= 0x44B9FFu)
        || (va >= 0x44E090u && va <= 0x44E3FFu)) {
        pic_last_va = (int32_t)va;
        pic_last_edx = a->edx;
        pic_last_ebx = a->ebx;
        pic_last_ecx = a->ecx;
        pic_last_s0 = a->stack[0];
        pic_triples++;
        return 0;
    }
    if (va == 0x491818u) {
        sb_n_text++;
        sb_text_eax = a->eax;
        strcpy(sb_text_str, (const char *)(uintptr_t)a->edx);
        return 0;
    }
    if (va == 0x4D91ACu)
        return pic_new_ret;
    (void)a;
    return 0;
}
static int32_t pic_vfunc(void *obj, const char *path, int32_t from_memory)
{
    expect_i("pic object", obj != NULL, 1);
    expect_i("pic file input", from_memory, 0);
    pic_vcalls++;
    strcpy(pic_vpath, path);
    return 0;
}
static const ow_spt_pic_ops pic_ops = { pic_regs, pic_vfunc };

/* parse_file fakes: bump-arena operator_new over pic_regs,
 * recorded fopen/fclose, stdcall string-pair indirect */
static uint8_t pf_arena[0x20000];
static size_t pf_arena_at;
static fake_stream *pf_stream;
static int pf_fopen_mode; /* 0 open, 1 fail first, 2 fail all */
static int pf_opens, pf_closes, pf_releases;
static int32_t pf_probe_ret;
static char pf_last_path[128];

static int32_t pf_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4D91ACu) {
        size_t at = pf_arena_at;
        size_t size = (size_t)a->eax;
        pf_arena_at += (size + 15) & ~(size_t)15;
        memset(pf_arena + at, 0, size);
        return (int32_t)(uintptr_t)(pf_arena + at);
    }
    return pic_regs(va, a);
}
static const ow_spt_pic_ops pf_pic_ops = { pf_regs, pic_vfunc };
static const ow_spt_ctor_ops pf_ctor_ops = { pf_regs, sb_indirect };

static void *pf_fopen(const char *path, const char *mode)
{
    (void)mode;
    pf_opens++;
    strcpy(pf_last_path, path);
    if (pf_fopen_mode == 2)
        return NULL;
    if (pf_fopen_mode == 1 && pf_opens == 1)
        return NULL;
    return pf_stream;
}
static void pf_fclose(void *stream)
{
    (void)stream;
    pf_closes++;
}
static int32_t pf_time_now(void)
{
    return 4242;
}
static int32_t pf_stack2(uint32_t slot_va, void *dst,
                         const void *src)
{
    if (slot_va == 0x014106DCu) {
        strcpy((char *)dst, (const char *)src);
        return 0;
    }
    return pf_probe_ret;
}
static void pf_bg_release(uint8_t *bg)
{
    (void)bg;
    pf_releases++;
}
static const ow_spt_file_ops pf_file_ops = {
    pf_fopen, pf_fclose, pf_time_now, pf_stack2, pf_bg_release
};

/* shell_screen_load setup-call recorder */
static int sl_n;
static uint32_t sl_va[20];
static int32_t sl_edx[20], sl_ebx[20], sl_ecx[20], sl_s0[20];
static int32_t sl_stack6[6];
static int sl_n6;
static void sl_note(uint32_t va, ow_cb_args *a)
{
    int i = sl_n++;
    if (i < 20) {
        sl_va[i] = va;
        sl_edx[i] = a->edx;
        sl_ebx[i] = a->ebx;
        sl_ecx[i] = a->ecx;
        sl_s0[i] = a->stack[0];
    }
}
static int32_t sl_regs4(uint32_t va, ow_cb_args *a)
{
    sl_note(va, a);
    return 0;
}
static int32_t sl_regs4_s1(uint32_t va, ow_cb_args *a)
{
    sl_note(va, a);
    return 0;
}
static int32_t sl_call6(uint32_t va, int32_t eax_val,
                        const int32_t vals[6])
{
    int i;
    (void)va;
    (void)eax_val;
    sl_n6++;
    for (i = 0; i < 6; i++)
        sl_stack6[i] = vals[i];
    return 0;
}
static const ow_screen_load_ops sl_ops = {
    sl_regs4, sl_regs4_s1, sl_call6
};
static uint8_t fake_ctype[256];

static void build_ctype(void)
{
    int b;
    for (b = 0; b < 256; b++) {
        int cls;
        if (b >= 0x80) cls = 0;
        else if (b == 9 || b == 10 || b == 11 || b == 12 || b == 13) cls = 0x03;
        else if (b < 32 || b == 127) cls = 0x01;
        else if (b == 32) cls = 0x0A;
        else if (b >= '0' && b <= '9') cls = 0x38;
        else if (b >= 'A' && b <= 'F') cls = 0x58;
        else if (b >= 'G' && b <= 'Z') cls = 0x48;
        else if (b >= 'a' && b <= 'f') cls = 0x98;
        else if (b >= 'g' && b <= 'z') cls = 0x88;
        else cls = 0x0C;
        fake_ctype[(b + 1) & 0xFF] = (uint8_t)cls;
    }
}

static void expect_tok(const char *name, const char *input,
                       const char *const *want, int want_count)
{
    fake_stream f;
    char buf[256];
    int i;
    f.data = (const uint8_t *)input;
    f.len = strlen(input);
    f.pos = 0;
    f.pushback = -1;
    for (i = 0; i < want_count; i++) {
        int32_t r = ow_spt_read_token(fake_ctype, &fake_ops, &f, buf);
        if (r != 1 || strcmp(buf, want[i]) != 0) {
            printf("FAIL %-24s tok %d got (%d,\"%s\") want \"%s\"\n",
                   name, i, (int)r, buf, want[i]);
            failures++;
            return;
        }
    }
    {
        int32_t r = ow_spt_read_token(fake_ctype, &fake_ops, &f, buf);
        if (r != 0) {
            printf("FAIL %-24s eof got (%d,\"%s\") want 0\n", name, (int)r, buf);
            failures++;
            return;
        }
    }
    printf("ok   %-24s\n", name);
}

static uint8_t kw_table[87 * 81];

static void set_kw(int index, int id, const char *name)
{
    uint8_t *e = kw_table + index * 81;
    e[0] = (uint8_t)id;
    memset(e + 1, 0, 80);
    strcpy((char *)e + 1, name);
}

/* With a file argument: tokenize it and print one token per line
 * (for cross-checking against tools/spt_tool.py over real scripts). */
static int tokenize_file(const char *path)
{
    static uint8_t data[1 << 20];
    FILE *fp = fopen(path, "rb");
    size_t n;
    fake_stream f;
    char buf[1024];
    if (fp == NULL)
        return 2;
    n = fread(data, 1, sizeof data, fp);
    fclose(fp);
    build_ctype();
    f.data = data;
    f.len = n;
    f.pos = 0;
    f.pushback = -1;
    for (;;) {
        int32_t r = ow_spt_read_token(fake_ctype, &fake_ops, &f, buf);
        if (r == 0)
            break;
        puts(buf);
    }
    return 0;
}

static const char *lbf_data;
static int lbf_freed;
static int32_t fake_lbf_measure(int32_t field, const char *seg,
                                int32_t wrap_flag, int32_t *wh)
{
    (void)field;
    (void)seg;
    wh[0] = wrap_flag;
    return wrap_flag;
}
static int32_t fake_lbf_size(const char *path)
{
    (void)path;
    return lbf_data != NULL ? (int32_t)strlen(lbf_data) : 0;
}
static void *fake_lbf_alloc(int32_t size)
{
    static char buf[256];
    (void)size;
    return buf;
}
static int32_t fake_lbf_read(void *buf, const char *path)
{
    size_t n = strlen(lbf_data);
    (void)path;
    memcpy(buf, lbf_data, n);
    return (int32_t)n;
}
static void fake_lbf_free(void *p)
{
    (void)p;
    lbf_freed++;
}
static const char *fake_str_next(const char *p)
{
    return p + 1;
}
static const char *fake_str_prev(const char *start,
                                 const char *cur)
{
    (void)start;
    return cur - 1;
}
static const ow_lbfile_ops lbf_ops = {
    fake_lbf_measure, fake_lbf_size, fake_lbf_alloc,
    fake_lbf_read, fake_lbf_free, fake_str_next,
    fake_str_prev
};

static int sl_load_calls, sl_fmt_calls;
static int sl_load_len;
static const char *sl_canned;
static const void *sl_seen_args;
static uint32_t sl_seen_first;
static int32_t fake_load_string(void *handle, int32_t id, char *buf,
                                int32_t buf_len)
{
    (void)handle;
    (void)id;
    sl_load_calls++;
    sl_load_len = buf_len;
    if (sl_canned == NULL)
        return 0;
    strcpy(buf, sl_canned);
    return (int32_t)strlen(sl_canned);
}
static int32_t fake_format_message(const char *format, char *buf,
                                   int32_t buf_len,
                                   const void *args)
{
    const uint32_t *va_list;
    const char *ins;
    size_t n = 0;
    size_t i;
    (void)buf_len;
    sl_fmt_calls++;
    sl_seen_args = args;
    va_list = *(const uint32_t *const *)args;
    sl_seen_first = va_list[0];
    ins = (const char *)(uintptr_t)va_list[0];
    for (i = 0; format[i] != '\0'; i++) {
        if (format[i] == '%' && format[i + 1] == '1') {
            size_t k;
            for (k = 0; ins[k] != '\0'; k++)
                buf[n++] = ins[k];
            i++;
            if (format[i + 1] == '!') {
                i += 2;
                while (format[i] != '\0' && format[i] != '!')
                    i++;
            }
        } else {
            buf[n++] = format[i];
        }
    }
    buf[n] = '\0';
    return (int32_t)n;
}
static const ow_string_load_ops sl85_ops = {
    fake_load_string, fake_format_message
};

static void strload_cases(void)
{
    char out[64];
    uint32_t fake_arg = (uint32_t)(uintptr_t)"World";
    sl_canned = "Hello %1!s!";
    sl_load_calls = 0;
    sl_fmt_calls = 0;
    memset(out, 0xEE, sizeof out);
    expect_i("strload null handle",
             ow_string_load(NULL, 7, out, (int32_t)sizeof out,
                            &fake_arg, &sl85_ops), 0);
    expect_i("strload null no load", sl_load_calls, 0);
    expect_i("strload full",
             ow_string_load((void *)(uintptr_t)0x1234, 7, out,
                            (int32_t)sizeof out, &fake_arg,
                            &sl85_ops), 11);
    expect_i("strload formatted", strcmp(out, "Hello World"), 0);
    expect_i("strload load len 400", sl_load_len, 0x400);
    expect_i("strload args first is insert",
             (int32_t)sl_seen_first, (int32_t)fake_arg);
    sl_canned = NULL;
    memset(out, 0xEE, sizeof out);
    expect_i("strload load fails",
             ow_string_load((void *)(uintptr_t)0x1234, 7, out,
                            (int32_t)sizeof out, &fake_arg,
                            &sl85_ops), 0);
    expect_i("strload buf untouched on fail",
             (uint8_t)out[0], 0xEE);
    /* args variant: the arguments pointer passes straight
     * through to FormatMessage (no synthesized slot) */
    sl_canned = "TitleOnly";
    sl_load_calls = 0;
    sl_fmt_calls = 0;
    {
        const void *my_args = &fake_arg;
        expect_i("strload args ret",
                 ow_string_load_args((void *)(uintptr_t)0x1234, 9,
                                     out, (int32_t)sizeof out,
                                     my_args, &sl85_ops),
                 (int32_t)strlen("TitleOnly"));
        expect_i("strload args formatted",
                 strcmp(out, "TitleOnly"), 0);
        expect_i("strload args ptr identity",
                 (int32_t)(sl_seen_args == my_args), 1);
        expect_i("strload args fmt calls", sl_fmt_calls, 1);
    }
    expect_i("strload args null handle",
             ow_string_load_args(NULL, 9, out,
                                 (int32_t)sizeof out, &fake_arg,
                                 &sl85_ops), 0);
}

static int ui_seq[16];
static int ui_n;
static int32_t fake_ui_create(int32_t eax_val)
{
    (void)eax_val;
    if (ui_n < 16)
        ui_seq[ui_n] = 1;
    ui_n++;
    return 0xD16;
}
static int32_t fake_ui_run(int32_t eax_val)
{
    (void)eax_val;
    if (ui_n < 16)
        ui_seq[ui_n] = 2;
    ui_n++;
    return 0;
}
static int32_t fake_ui_hwnd(void)
{
    if (ui_n < 16)
        ui_seq[ui_n] = 3;
    ui_n++;
    return 0x1001;
}
static int32_t fake_ui_stock(int32_t what)
{
    (void)what;
    if (ui_n < 16)
        ui_seq[ui_n] = 4;
    ui_n++;
    return 0xB001;
}
static int32_t fake_ui_class(int32_t hwnd, int32_t index,
                             int32_t value)
{
    (void)hwnd;
    (void)index;
    (void)value;
    if (ui_n < 16)
        ui_seq[ui_n] = 5;
    ui_n++;
    return 0xBEEF;
}
static const ow_ui_msg_ops ui_ops = {
    fake_ui_create, fake_ui_run, fake_ui_hwnd, fake_ui_stock,
    fake_ui_class
};

static void ui102_cases(void)
{
    static const uint32_t table[6] = {
        0x30, 100, 101, 0x35, 200, 201
    };
    ow_ui_msg_globals g;
    int32_t handle = 0x1234;
    uint32_t fake_arg = (uint32_t)(uintptr_t)"Hero";
    int32_t r;
    g.table = table;
    g.handle_slot = &handle;
    ui_n = 0;
    sl_canned = "Title!";
    sl_load_calls = 0;
    r = ow_ui_message_box_res(1, &fake_arg, &g, &ui_ops,
                              &sl85_ops);
    expect_i("ui ret is old brush", r, 0xBEEF);
    expect_i("ui seq create", ui_seq[0], 1);
    expect_i("ui seq run", ui_seq[1], 2);
    expect_i("ui seq hwnd", ui_seq[2], 3);
    expect_i("ui seq stock", ui_seq[3], 4);
    expect_i("ui seq class set", ui_seq[4], 5);
    expect_i("ui seq run2", ui_seq[5], 2);
    expect_i("ui seq class restore", ui_seq[6], 5);
    expect_i("ui loads done", sl_load_calls, 2);
}

static void lbf101_cases(void)
{
    static uint8_t rec[0x14300];
    static uint8_t child[0x300];
    static const ow_sound_ops sops = { pic_regs };
    int i;
    for (i = 0; i < (int)sizeof rec; i++)
        rec[i] = 0;
    psf_w32(rec, 0xDC, 0xFFFFFFFFu);
    for (i = 0; i < 150; i++)
        psf_w32(rec, 0x30C + i * 0x220, 0xFFFFFFFFu);
    psf_w32(rec, 0x10, 9); /* width limit 4 */
    memset(child, 0, sizeof child);
    psf_w32(rec, 0x142A8, (uint32_t)(uintptr_t)child);
    rec[0x104] = 3;
    lbf_data = "aaa bbb\ncc";
    tb_assign_calls = 0;
    lbf_freed = 0;
    expect_i("lbf ret",
             ow_listbox_load_file(rec, "f.txt", &fake_font_ops,
                                  &lbf_ops, &tb_text_ops,
                                  &sops), 1);
    expect_i("lbf items", (int32_t)get32(rec, 0xE0), 3);
    expect_i("lbf assigns", tb_assign_calls, 3);
    expect_i("lbf last text", strcmp(tb_assign_dst, "cc"), 0);
    expect_i("lbf freed", lbf_freed, 1);
    /* missing file: early return before font teardown reads */
    lbf_data = NULL;
    expect_i("lbf missing ret",
             ow_listbox_load_file(rec, "nope", &fake_font_ops,
                                  &lbf_ops, &tb_text_ops,
                                  &sops), 0);
}

static void listbox170_cases(void);
static void menu140_cases(void);
static void ctrl171_cases(void);
static void sbsetup171_cases(void);

int main(int argc, char **argv)
{
    int i;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 1)
        return tokenize_file(argv[1]);
    /* fillers so no stray empty name matches the empty token */
    for (i = 0; i < 87; i++)
        set_kw(i, 0xEE, "FILLER");
    set_kw(0, 0, "DB");
    set_kw(1, 1, "TEXTURE_FILE");
    set_kw(5, 5, "LABEL");
    set_kw(18, 18, "OBJECT3D");
    set_kw(19, 18, "SELECT3D"); /* the table really repeats id 18 */
    set_kw(20, 20, "CONTAINER");
    set_kw(86, 86, "END");

    expect_i("first entry", ow_spt_keyword_id(kw_table, "DB"), 0);
    expect_i("second entry", ow_spt_keyword_id(kw_table, "TEXTURE_FILE"), 1);
    expect_i("mid entry", ow_spt_keyword_id(kw_table, "LABEL"), 5);
    expect_i("duplicate id", ow_spt_keyword_id(kw_table, "SELECT3D"), 18);
    expect_i("last entry", ow_spt_keyword_id(kw_table, "END"), 86);
    expect_i("case differs", ow_spt_keyword_id(kw_table, "label"), 0xFF);
    expect_i("prefix only", ow_spt_keyword_id(kw_table, "LABE"), 0xFF);
    expect_i("superstring", ow_spt_keyword_id(kw_table, "LABELS"), 0xFF);
    expect_i("empty token", ow_spt_keyword_id(kw_table, ""), 0xFF);
    expect_i("unknown", ow_spt_keyword_id(kw_table, "SPLORGE"), 0xFF);

    build_ctype();
    {
        static const char *const t1[] = {"LABEL", "foo"};
        static const char *const t2[] = {"END"};
        static const char *const t3[] = {"a b;c", "", "7"};
        static const char *const t4[] = {"#12", "-42", "+7"};
        static const char *const t5[] = {"3", "", "14"};
        static const char *const t6[] = {"A.B_C"};
        static const char *const t7[] = {"_x"};
        static const char *const t8[] = {"END"};
        static const char *const t9[] = {"a", "", "b"};
        static const char *const t10[] = {"x"};
        expect_tok("words", "LABEL foo", t1, 2);
        expect_tok("comment", ";c\nEND", t2, 1);
        expect_tok("quoted+comma", "\"a b;c\" , 7", t3, 3);
        expect_tok("numbers", "#12 -42 +7", t4, 3);
        expect_tok("float splits", "3.14", t5, 3);
        expect_tok("dotted word", "A.B_C", t6, 1);
        expect_tok("underscore start", "_x", t7, 1);
        expect_tok("no trailing ws", "END", t8, 1);
        expect_tok("comma between", "a,b", t9, 3);
        expect_tok("crlf ws", "\r\n x", t10, 1);
        expect_tok("empty", "", NULL, 0);
    }

    /* atoi: sign, whitespace, early stop, 32-bit wrap */
    expect_i("atoi plain", ow_atoi(fake_ctype, "42"), 42);
    expect_i("atoi zero", ow_atoi(fake_ctype, "0"), 0);
    expect_i("atoi ws neg", ow_atoi(fake_ctype, " \t-42"), -42);
    expect_i("atoi plus lead zeros", ow_atoi(fake_ctype, "+0009"), 9);
    expect_i("atoi stop at x", ow_atoi(fake_ctype, "12x34"), 12);
    expect_i("atoi no digits", ow_atoi(fake_ctype, "abc"), 0);
    expect_i("atoi empty", ow_atoi(fake_ctype, ""), 0);
    expect_i("atoi sign only", ow_atoi(fake_ctype, "-"), 0);
    expect_i("atoi double sign", ow_atoi(fake_ctype, "--5"), 0);
    expect_i("atoi int max", ow_atoi(fake_ctype, "2147483647"), 2147483647);
    expect_i("atoi wrap past max", ow_atoi(fake_ctype, "2147483648"),
             -2147483647 - 1);
    expect_i("atoi neg int min", ow_atoi(fake_ctype, "-2147483648"),
             -2147483647 - 1);
    expect_i("atoi wrap 9999999999", ow_atoi(fake_ctype, "9999999999"),
             1410065407);
    expect_i("atoi neg wrap", ow_atoi(fake_ctype, "-9999999999"), -1410065407);
    expect_i("atoi vtab ws", ow_atoi(fake_ctype, "\v\f 5"), 5);

    /* control_ctor / label_ctor over sentinel-filled records */
    /* (get32 reads a dword at an offset) */
    {
        static uint8_t rec[0x1120];
        int i;
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0x5A;
        expect_i("ctor ret", ow_control_ctor(rec, 0x11223344u) == rec, 1);
        expect_i("ctor head", (int32_t)get32(rec, 0), -1);
        expect_i("ctor byte4", rec[4], 0);
        expect_i("ctor 18", (int32_t)get32(rec, 0x18), 0xFFFF);
        expect_i("ctor 1c", (int32_t)get32(rec, 0x1C), 0x1414);
        expect_i("ctor c4", (int32_t)get32(rec, 0xC4), 1);
        expect_i("ctor a8", (int32_t)get32(rec, 0xA8), -1);
        expect_i("ctor vt", (int32_t)get32(rec, 0xD8), (int32_t)0x11223344u);
        expect_i("ctor copy 8c", (int32_t)get32(rec, 0x8C), 0);
        expect_i("ctor copy 94", (int32_t)get32(rec, 0x94), 0);
        expect_i("ctor copy 08", (int32_t)get32(rec, 8), 0);
        expect_i("ctor untouched 20", rec[0x20], 0x5A);
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0x5A;
        expect_i("label ret",
                 ow_label_ctor(rec, 0x11111111u, 0x22222222u) == rec, 1);
        expect_i("label vt", (int32_t)get32(rec, 0xD8), (int32_t)0x22222222u);
        expect_i("label byte dc", rec[0xDC], 0);
        expect_i("label 10dc", (int32_t)get32(rec, 0x10DC), 0xFFFFFF);
        expect_i("label 10e0", (int32_t)get32(rec, 0x10E0), 0xCE);
        expect_i("label 10e8", (int32_t)get32(rec, 0x10E8), 0x3F3F3F);
        expect_i("label 10ec", (int32_t)get32(rec, 0x10EC), 0xFF00);
        expect_i("label 10f4 zero", (int32_t)get32(rec, 0x10F4), 0);
        expect_i("label 1110 zero", (int32_t)get32(rec, 0x1110), 0);
        expect_i("label 1114", (int32_t)get32(rec, 0x1114), 0);
        expect_i("label control ran", (int32_t)get32(rec, 0x18), 0xFFFF);
        expect_i("label untouched", rec[0x200], 0x5A);
    }

    /* derived ctors: scrollbar/h/v/animation/textbox */
    {
        static uint8_t rec[0x400];
        int i;
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0x5A;
        sb_calls = 0;
        expect_i("sb ret",
                 ow_scrollbar_ctor(rec, 0x1111u, 0x2222u, &sb_ops)
                     == rec, 1);
        expect_i("sb vt", (int32_t)get32(rec, 0xD8), 0x2222);
        expect_i("sb 244", (int32_t)get32(rec, 0x244), 0x18);
        expect_i("sb 248", (int32_t)get32(rec, 0x248), 0x68);
        expect_i("sb e4 sum", (int32_t)get32(rec, 0xE4), 0x18);
        expect_i("sb e8 sum", (int32_t)get32(rec, 0xE8), 0x68);
        expect_i("sb colour 180", (int32_t)get32(rec, 0x180),
                 (int32_t)0x808080u);
        expect_i("sb colour 184", (int32_t)get32(rec, 0x184),
                 (int32_t)0xFFFFFFu);
        expect_i("sb colour 178", (int32_t)get32(rec, 0x178),
                 (int32_t)0xFF0000u);
        expect_i("sb colour 17c", (int32_t)get32(rec, 0x17C),
                 (int32_t)0x3F0000u);
        expect_i("sb 190", (int32_t)get32(rec, 0x190), 0x8000);
        expect_i("sb fc rewritten 0", (int32_t)get32(rec, 0xFC), 0);
        expect_i("sb zero8 a", (int32_t)get32(rec, 0x1A4), 0);
        expect_i("sb zero8 d", (int32_t)get32(rec, 0x220), 0);
        /* layouts are direct cores since batch 56: check
         * their geometry over the ctor's own fields
         * ([23C]=0,[240]=0,[244]=0x18,[248]=0x68,
         * [170]=2,[104]=[108]=0x14,[140]=[144]=0x14) */
        expect_i("sb layout a 110", (int32_t)get32(rec, 0x110), 2);
        expect_i("sb layout a 118", (int32_t)get32(rec, 0x118), 0x16);
        expect_i("sb layout a 124", (int32_t)get32(rec, 0x124), 0x52);
        expect_i("sb layout a 12c", (int32_t)get32(rec, 0x12C), 0x66);
        expect_i("sb layout b 130", (int32_t)get32(rec, 0x130), 2);
        expect_i("sb layout b 138", (int32_t)get32(rec, 0x138), 0x16);
        /* [150] is never written by the ctor: sentinel + 0x14 */
        expect_i("sb layout b 13c", (int32_t)get32(rec, 0x13C),
                 (int32_t)0x5A5A5A6Eu);

        ow_hscrollbar_ctor(rec, 0x1111u, 0x2222u, 0x3333u, &sb_ops);
        expect_i("hsb vt", (int32_t)get32(rec, 0xD8), 0x3333);
        expect_i("hsb orient", (int32_t)get32(rec, 0x24C), 0);
        ow_vscrollbar_ctor(rec, 0x1111u, 0x2222u, 0x4444u, &sb_ops);
        expect_i("vsb vt", (int32_t)get32(rec, 0xD8), 0x4444);
        expect_i("vsb orient", (int32_t)get32(rec, 0x24C), 1);

        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0x5A;
        ow_animation_ctor(rec, 0x1111u, 0x5555u);
        expect_i("anim vt", (int32_t)get32(rec, 0xD8), 0x5555);
        expect_i("anim run first", (int32_t)get32(rec, 0x2F0), 0);
        expect_i("anim run last", (int32_t)get32(rec, 0x3EC), 0);
        expect_i("anim before run", rec[0x2EF], 0x5A);
        expect_i("anim a4", (int32_t)get32(rec, 0xA4), 1);
        expect_i("anim 2e4", (int32_t)get32(rec, 0x2E4), -1);
        expect_i("anim 2dc", (int32_t)get32(rec, 0x2DC), 0);

        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0x5A;
        sb_indirect_calls = 0;
        ow_textbox_ctor(rec, 0x1111u, 0x6666u,
                        (const void *)(uintptr_t)0xABC0, &sb_ops);
        expect_i("tb vt", (int32_t)get32(rec, 0xD8), 0x6666);
        expect_i("tb 324", (int32_t)get32(rec, 0x324), 0x1F1F1F);
        expect_i("tb 334", (int32_t)get32(rec, 0x334), 0xFFFFFF);
        expect_i("tb ec", (int32_t)get32(rec, 0xEC), 2);
        expect_i("tb 348", (int32_t)get32(rec, 0x348), 1);
        expect_i("tb 374 zero", (int32_t)get32(rec, 0x374), 0);
        expect_i("tb zero8", (int32_t)get32(rec, 0x354), 0);
        expect_i("tb indirect calls", sb_indirect_calls, 1);
        expect_i("tb indirect dst", sb_indirect_a0,
                 (int32_t)(uintptr_t)(rec + 0xFC));
        expect_i("tb indirect src", sb_indirect_a1, (int32_t)0xABC0);
    }

    /* listbox / listview over big sentinel records */
    {
        static uint8_t big[0x15000];
        static uint8_t lvrec[0xC5000];
        int i;
        sb_new_ret = (int32_t)(uintptr_t)sb_fake_scroll;
        sb_n_new = sb_n_attach = sb_n_b1e4 = sb_n_item = 0;
        sb_indirect_calls = 0;
        sb_calls = 0;
        for (i = 0; i < (int)sizeof big; i++)
            big[i] = 0x5A;
        memset(sb_fake_scroll, 0, sizeof sb_fake_scroll);
        expect_i("lb ret",
                 ow_listbox_ctor(big, 0x1111u, 0x2222u, 0x3333u,
                                 (const void *)(uintptr_t)0xDEF0,
                                 &sb_ops) == big, 1);
        expect_i("lb vt", (int32_t)get32(big, 0xD8), 0x3333);
        expect_i("lb new size", sb_new_size, 0x280);
        expect_i("lb scroll stored", (int32_t)get32(big, 0x142A8),
                 (int32_t)(uintptr_t)sb_fake_scroll);
        expect_i("lb scroll built", (int32_t)get32(sb_fake_scroll, 0xD8),
                 0x2222);
        expect_i("lb owner 224",
                 (int32_t)get32(sb_fake_scroll, 0x224),
                 (int32_t)(uintptr_t)big);
        expect_i("lb attach direct", sb_n_attach, 0);
        expect_i("lb 15c zero", (int32_t)get32(sb_fake_scroll, 0x15C), 0);
        expect_i("lb colour", (int32_t)get32(big, 0x14234), 0xFFFFFF);
        expect_i("lb item0 idx", (int32_t)get32(big, 0x220 + 0x104), 0);
        expect_i("lb item149 idx",
                 (int32_t)get32(big, 0x220 + 149 * 0x220 + 0x104), 149);
        expect_i("lb item ec", (int32_t)get32(big, 0x220 + 0xEC), -1);
        expect_i("lb arr zero", (int32_t)get32(big, 0x13FC8 + 149 * 4), 0);
        expect_i("lb indirect calls", sb_indirect_calls, 150);
        expect_i("lb indirect last", sb_indirect_a0,
                 (int32_t)(uintptr_t)(big + 0x108 + 149 * 0x220));
        expect_i("lb indirect tbl", sb_indirect_a1, (int32_t)0xDEF0);
        expect_i("lb tail cc", (int32_t)get32(big, 0xCC), 1);
        expect_i("lb tail dc", (int32_t)get32(big, 0xDC), -1);

        for (i = 0; i < (int)sizeof lvrec; i++)
            lvrec[i] = 0x5A;
        sb_n_attach = sb_n_b1e4 = sb_n_item = 0;
        expect_i("lv ret",
                 ow_listview_ctor(lvrec, 0x1111u, 0x2222u, 0x4444u,
                                  (const void *)(uintptr_t)0xDEF4,
                                  &sb_ops) == lvrec, 1);
        expect_i("lv vt", (int32_t)get32(lvrec, 0xD8), 0x4444);
        expect_i("lv scroll stored",
                 (int32_t)get32(lvrec, 0xC4464),
                 (int32_t)(uintptr_t)sb_fake_scroll);
        expect_i("lv attach direct", sb_n_attach, 0);
        expect_i("lv item direct", sb_n_item, 0);
        expect_i("lv item149 stamp",
                 (int32_t)get32(lvrec, 149 * 5352 + 0x1688), 149);
        expect_i("lv indirect calls", sb_indirect_calls - 150, 1500);
        expect_i("lv pair zero a", (int32_t)get32(lvrec, 0x12C), 0);
        expect_i("lv pair zero b", (int32_t)get32(lvrec, 0x150), 0);
        expect_i("lv item zero arr",
                 (int32_t)get32(lvrec, 0xC4194 + 149 * 4), 0);
        expect_i("lv colour", (int32_t)get32(lvrec, 0xC4400), 0xFFFFFF);
        expect_i("lv tail 15c", (int32_t)get32(lvrec, 0x15C), 1);
        sb_new_ret = 0;
        ow_listview_ctor(lvrec, 0x1111u, 0x2222u, 0x4444u,
                         (const void *)(uintptr_t)0xDEF4, &sb_ops);
        expect_i("lv null scroll stored",
                 (int32_t)get32(lvrec, 0xC4464), 0);
        sb_new_ret = (int32_t)(uintptr_t)sb_fake_scroll;
    }

    /* container ctor/finish/add */
    {
        static uint8_t rec[0x180];
        int i;
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0x5A;
        expect_i("cont ret",
                 ow_container_ctor(rec, 0x1111u, 0x7777u) == rec, 1);
        expect_i("cont vt", (int32_t)get32(rec, 0xD8), 0x7777);
        expect_i("cont count", (int32_t)get32(rec, 0xDC), 0);
        expect_i("cont run first", (int32_t)get32(rec, 0xE8), 0);
        expect_i("cont run last", (int32_t)get32(rec, 0x10C), 0);
        expect_i("cont sub zero", (int32_t)get32(rec, 0x13C), 0);
        expect_i("cont 130", (int32_t)get32(rec, 0x130), 0xFF);
        expect_i("cont 134", (int32_t)get32(rec, 0x134), 0xFFFF00);
        expect_i("cont 138", (int32_t)get32(rec, 0x138), 0x202020);
        /* finish over heads/sizes at +8/+0xC/+0x10/+0x14 */
        memcpy(rec + 8, "\x64\x00\x00\x00", 4);
        memcpy(rec + 0xC, "\xC8\x00\x00\x00", 4);
        memcpy(rec + 0x10, "\x1E\x00\x00\x00", 4);
        memcpy(rec + 0x14, "\x2D\x00\x00\x00", 4);
        ow_container_finish(rec);
        expect_i("cont fin 110", (int32_t)get32(rec, 0x110), 100);
        expect_i("cont fin 114", (int32_t)get32(rec, 0x114), 200);
        expect_i("cont fin 118", (int32_t)get32(rec, 0x118), 130);
        expect_i("cont fin 11c", (int32_t)get32(rec, 0x11C), 245);
        expect_i("cont add1 ret", ow_container_add(rec, 1111), 1);
        expect_i("cont add1 slot", (int32_t)get32(rec, 0xE8), 1111);
        expect_i("cont add2 ret", ow_container_add(rec, 2222), 2);
        expect_i("cont add2 slot", (int32_t)get32(rec, 0xEC), 2222);
        expect_i("cont count2", (int32_t)get32(rec, 0xDC), 2);
    }

    /* scrollbar thumb/finish/set_rect, textbox_finish */
    {
        static uint8_t rec[0x400];
        int i;
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        psf_w32(rec, 0xEC, 100);
        psf_w32(rec, 0xF0, 356);
        psf_w32(rec, 0x148, 10);
        psf_w32(rec, 0x14C, 138);
        psf_w32(rec, 0xFC, 64);
        ow_scrollbar_thumb(rec);
        expect_i("thumb step", (int32_t)get32(rec, 0xF4), 128);
        expect_i("thumb f8", (int32_t)get32(rec, 0xF8), 2);
        expect_i("thumb 150", (int32_t)get32(rec, 0x150), 42);
        expect_i("thumb 154", (int32_t)get32(rec, 0x154), 0);
        ow_scrollbar_set_27c(rec, 1234);
        expect_i("set27c", (int32_t)get32(rec, 0x27C), 1234);

        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        psf_w32(rec, 8, 5);
        psf_w32(rec, 0xC, 6);
        psf_w32(rec, 0x10, 7);
        psf_w32(rec, 0x14, 8);
        psf_w32(rec, 0x24C, 1);
        psf_w32(rec, 0x170, 2);
        psf_w32(rec, 0x104, 0x14);
        psf_w32(rec, 0x108, 0x14);
        psf_w32(rec, 0x140, 0x14);
        psf_w32(rec, 0x144, 0x14);
        psf_w32(rec, 0xEC, 100);
        psf_w32(rec, 0xF0, 356);
        psf_w32(rec, 0xFC, 64);
        psf_w32(rec, 0x208, 77);
        sb_n_f466c = 0;
        ow_scrollbar_finish(rec, &sb_ops);
        expect_i("fin 23c", (int32_t)get32(rec, 0x23C), 5);
        expect_i("fin 248", (int32_t)get32(rec, 0x248), 8);
        expect_i("fin e4", (int32_t)get32(rec, 0xE4), 12);
        expect_i("fin e8", (int32_t)get32(rec, 0xE8), 14);
        expect_i("fin 22c", (int32_t)get32(rec, 0x22C), 1);
        expect_i("fin 268", (int32_t)get32(rec, 0x268), 9);
        expect_i("fin 466c calls", sb_n_f466c, 1);
        expect_i("fin 466c eax", sb_f466c.eax, 77);
        expect_i("fin 466c red", sb_f466c.edx, 0xFF);
        expect_i("fin 466c green", sb_f466c.ebx, 0xFF);
        expect_i("fin 466c blue", sb_f466c.ecx, 0xFF);
        /* layouts ran: [110] = 5+2, [148] = [11C] = (6+2)+0x14 */
        expect_i("fin 110", (int32_t)get32(rec, 0x110), 7);
        expect_i("fin 148", (int32_t)get32(rec, 0x148), 0x1C);

        ow_scrollbar_set_rect(rec, 10, 20, 30, 40, &sb_ops);
        expect_i("rect 23c", (int32_t)get32(rec, 0x23C), 10);
        expect_i("rect 248", (int32_t)get32(rec, 0x248), 40);
        expect_i("rect e4", (int32_t)get32(rec, 0xE4), 40);
        expect_i("rect e8", (int32_t)get32(rec, 0xE8), 60);
        expect_i("rect no 268 write", (int32_t)get32(rec, 0x268), 9);
    }
    {
        static uint8_t rec[0x400];
        int i;
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        psf_w32(rec, 8, 100);
        psf_w32(rec, 0xC, 200);
        psf_w32(rec, 0x10, 50);
        psf_w32(rec, 0x14, 60);
        psf_w32(rec, 0x320, 0xAAAA);
        psf_w32(rec, 0x330, 0xBBBB);
        psf_w32(rec, 0x324, 0x5A5A);
        ow_textbox_finish(rec);
        expect_i("tbf 30c", (int32_t)get32(rec, 0x30C), 104);
        expect_i("tbf 314", (int32_t)get32(rec, 0x314), 42);
        expect_i("tbf 318", (int32_t)get32(rec, 0x318), 56);
        expect_i("tbf latch", (int32_t)get32(rec, 0x31C), 1);
        expect_i("tbf 304", (int32_t)get32(rec, 0x304), 150);
        expect_i("tbf 308", (int32_t)get32(rec, 0x308), 260);
        expect_i("tbf dead copy", (int32_t)get32(rec, 0x324), 0x5A5A);
        psf_w32(rec, 8, 900);
        ow_textbox_finish(rec);
        expect_i("tbf latched 30c", (int32_t)get32(rec, 0x30C), 104);
        expect_i("tbf 2fc follows", (int32_t)get32(rec, 0x2FC), 900);
    }

    /* dirty/sync pairs */
    {
        static uint8_t rec[0x300];
        int i;
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        rec[4] = 0x11;
        psf_w32(rec, 0xBC, 21);
        psf_w32(rec, 0xC4, 22);
        psf_w32(rec, 0xC8, 23);
        psf_w32(rec, 0xFC, 31);
        psf_w32(rec, 0x250, 32);
        psf_w32(rec, 0x254, 33);
        psf_w32(rec, 0x258, 34);
        expect_i("dirty fresh", ow_control_dirty(rec), 1);
        expect_i("sbdirty fresh", ow_scrollbar_dirty(rec), 1);
        ow_scrollbar_sync(rec);
        expect_i("sync clean ctl", ow_control_dirty(rec), 0);
        expect_i("sync clean sb", ow_scrollbar_dirty(rec), 0);
        expect_i("sync a8", (int32_t)get32(rec, 0xA8), 0x11);
        expect_i("sync ac", (int32_t)get32(rec, 0xAC), 21);
        expect_i("sync 100", (int32_t)get32(rec, 0x100), 31);
        expect_i("sync 264", (int32_t)get32(rec, 0x264), 34);
        psf_w32(rec, 0xBC, 99);
        expect_i("dirty bc", ow_control_dirty(rec), 1);
        ow_control_sync(rec);
        expect_i("dirty reclean", ow_control_dirty(rec), 0);
        psf_w32(rec, 0x250, 77);
        expect_i("sbdirty only", ow_scrollbar_dirty(rec), 1);
        expect_i("sbdirty ctl clean", ow_control_dirty(rec), 0);
        psf_w32(rec, 0xB8, 5);
        ow_control_sync(rec);
        expect_i("sync b8 clear", (int32_t)get32(rec, 0xB8), 0);
    }

    /* spt_parse_common_attrs over a fake token stream */
    {
        static uint8_t rec[0x200];
        fake_stream fs;
        int i;
        #define CA_RUN(kw, input) ( \
            fs.data = (const uint8_t *)(input), fs.pos = 0, \
            fs.len = strlen(input), fs.pushback = -1, \
            ow_spt_parse_common_attrs(rec, (kw), fake_ctype, \
                                      &fake_ops, &fs))
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        expect_i("ca location", CA_RUN(0x15, "10 20"), 1);
        expect_i("ca loc x", (int32_t)get32(rec, 8), 10);
        expect_i("ca loc y", (int32_t)get32(rec, 0xC), 20);
        expect_i("ca dimensions", CA_RUN(0x16, "30 40"), 1);
        expect_i("ca dim w", (int32_t)get32(rec, 0x10), 30);
        expect_i("ca right", CA_RUN(0x41, "7"), 1);
        expect_i("ca right v", (int32_t)get32(rec, 0x94), 7);
        expect_i("ca next neg", CA_RUN(0x45, "-3"), 1);
        expect_i("ca next v", (int32_t)get32(rec, 0x8C), -3);
        psf_w32(rec, 0xC4, 999);
        expect_i("ca invisible", CA_RUN(0x4A, "99"), 1);
        expect_i("ca invisible v", (int32_t)get32(rec, 0xC4), 0);
        expect_i("ca invisible unread", (int32_t)fs.pos, 0);
        expect_i("ca disabled", CA_RUN(0x4B, ""), 1);
        expect_i("ca disabled byte", rec[4], 1);
        expect_i("ca disabled dw", (int32_t)get32(rec, 0xC8), 1);
        expect_i("ca unknown", CA_RUN(0x17, "1"), 0);
        expect_i("ca unknown hi", CA_RUN(0x47, "1"), 0);

        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        expect_i("ca hotspot", CA_RUN(0x3F, "1 2, 3 4"), 1);
        expect_i("ca hs p0x", (int32_t)get32(rec, 0x38), 1);
        expect_i("ca hs p0y", (int32_t)get32(rec, 0x3C), 2);
        expect_i("ca hs p1x", (int32_t)get32(rec, 0x40), 3);
        expect_i("ca hs p1y", (int32_t)get32(rec, 0x44), 4);
        expect_i("ca hs count", (int32_t)get32(rec, 0x30), 2);
        expect_i("ca hs flag88", (int32_t)get32(rec, 0x88), 1);

        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        psf_w32(rec, 0x38, 77);
        expect_i("ca focus area", CA_RUN(0x26, "5 6, 7 8 99"), 1);
        expect_i("ca fa p0x", (int32_t)get32(rec, 0x58), 5);
        expect_i("ca fa p1y", (int32_t)get32(rec, 0x64), 8);
        expect_i("ca fa keeps hotspot", (int32_t)get32(rec, 0x38), 77);
        expect_i("ca fa count34", (int32_t)get32(rec, 0x34), 2);
        expect_i("ca fa no88", (int32_t)get32(rec, 0x88), 0);
        expect_i("ca fa final", (int32_t)get32(rec, 0x94), 99);

        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        expect_i("ca focus rect", CA_RUN(0x25, "10 20 30 40"), 1);
        expect_i("ca fr p0", (int32_t)get32(rec, 0x58), 10);
        expect_i("ca fr p1y", (int32_t)get32(rec, 0x64), 60);
        expect_i("ca fr p2x", (int32_t)get32(rec, 0x68), 40);
        expect_i("ca fr p3y", (int32_t)get32(rec, 0x74), 20);
        expect_i("ca fr count", (int32_t)get32(rec, 0x34), 4);
        expect_i("ca fr d0", (int32_t)get32(rec, 0xD0), 1);
        expect_i("ca explicit focus then hotspot",
                 CA_RUN(0x40, "30 272 123 52"), 1);
        expect_i("ca hr y", (int32_t)get32(rec, 0x3C), 272);
        expect_i("ca hr bottom", (int32_t)get32(rec, 0x44), 324);
        expect_i("ca hr keeps focus", (int32_t)get32(rec, 0x58), 10);
        expect_i("ca hr keeps focus y", (int32_t)get32(rec, 0x6C), 60);

        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        expect_i("ca hotspotrect", CA_RUN(0x40, "10 20 30 40"), 1);
        expect_i("ca hr count30", (int32_t)get32(rec, 0x30), 4);
        expect_i("ca hr count34", (int32_t)get32(rec, 0x34), 4);
        expect_i("ca hr flag88", (int32_t)get32(rec, 0x88), 1);
        expect_i("ca hr p0x", (int32_t)get32(rec, 0x38), 10);
        expect_i("ca hr p1y", (int32_t)get32(rec, 0x44), 60);
        expect_i("ca hr p2x", (int32_t)get32(rec, 0x48), 40);
        expect_i("ca hr p3y", (int32_t)get32(rec, 0x54), 20);
        expect_i("ca hr default focus",
                 memcmp(rec + 0x38, rec + 0x58, 32), 0);
        /* A fifth point must not spill into the adjacent polygon. */
        expect_i("ca extra hotspot pair",
                 CA_RUN(0x3F, "1 2, 3 4, 5 6, 7 8, 9 10"), 1);
        expect_i("ca hs bounded", (int32_t)get32(rec, 0x30), 4);
        expect_i("ca hs keeps focus", (int32_t)get32(rec, 0x58), 10);
        expect_i("ca extra focus pair",
                 CA_RUN(0x26, "1 2, 3 4, 5 6, 7 8, 9 10 42"), 1);
        expect_i("ca fa bounded", (int32_t)get32(rec, 0x34), 4);
        expect_i("ca fa trailing int", (int32_t)get32(rec, 0x94), 42);
        #undef CA_RUN
    }

    /* spt_load_picture + spt_parse_pictures */
    {
        static uint8_t picset[0x20];
        static const uint32_t pictab[4] = {1000, 1001, 1002, 1003};
        uint32_t slot = 0xDEAD;
        char namebuf[64];
        fake_stream fs;
        int i;
        pic_new_ret = (int32_t)(uintptr_t)pic_obj;
        pic_vcalls = 0;
        memset(pic_obj, 0, sizeof pic_obj);
        /* .pcx: alloc 0xB8, ctor, stamp, store, vcall */
        expect_i("pic pcx ret",
                 ow_spt_load_picture(".", "a.pcx", &slot, 0xAA,
                                     0xBB, &pic_ops), 1);
        expect_i("pic pcx slot", slot,
                 (uint32_t)(uintptr_t)pic_obj);
        expect_i("pic pcx vt", (int32_t)get32(pic_obj, 0x34), 0xAA);
        expect_i("pic vcalls", pic_vcalls, 1);
        expect_i("pic vpath", strcmp(pic_vpath, ".\\a.pcx"), 0);
        /* unknown ext: return 1, no store */
        slot = 0xDEAD;
        expect_i("pic gif ret",
                 ow_spt_load_picture(".", "a.gif", &slot, 0xAA,
                                     0xBB, &pic_ops), 1);
        expect_i("pic gif slot kept", slot, (uint32_t)0xDEAD);
        /* empty name: return 0 */
        expect_i("pic empty ret",
                 ow_spt_load_picture(".", "", &slot, 0xAA, 0xBB,
                                     &pic_ops), 0);

        for (i = 0; i < (int)sizeof picset; i++)
            picset[i] = 0;
        fs.data = (const uint8_t *)"#2, b.tim";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        ow_spt_parse_pictures(picset, namebuf, pictab, ".\0x",
                              fake_ctype, &fake_ops, &fs,
                              &pic_ops, 0xAA, 0xBB);
        expect_i("pics hash val", (int32_t)get32(picset, 0), 1002);
        expect_i("pics hash flag", (int32_t)get32(picset, 0x10), 0);
        expect_i("pics tim slot", (int32_t)get32(picset, 4),
                 (int32_t)(uintptr_t)pic_obj);
        expect_i("pics tim flag", (int32_t)get32(picset, 0x14), 1);
        expect_i("pics tim vt", (int32_t)get32(pic_obj, 0x34), 0xBB);
        expect_i("pics tim vcall", pic_vcalls, 2);
        expect_i("pics tim vpath", strcmp(pic_vpath, "x\\b.tim"), 0);
        expect_i("pics slot2 empty", (int32_t)get32(picset, 8), 0);
    }

    /* button / toggle attr parsers */
    {
        static uint8_t rec[0x1200];
        static const uint32_t pictab[4] = {1000, 1001, 1002, 1003};
        fake_stream fs;
        int i;
        #define BA_RUN(kw, input) ( \
            fs.data = (const uint8_t *)(input), fs.pos = 0, \
            fs.len = strlen(input), fs.pushback = -1, \
            ow_spt_parse_button_attrs(rec, (kw), pictab, \
                                      ".", fake_ctype, \
                                      &fake_ops, &fs, &pic_ops, \
                                      0xAA, 0xBB))
        #define TA_RUN(kw, input) ( \
            fs.data = (const uint8_t *)(input), fs.pos = 0, \
            fs.len = strlen(input), fs.pushback = -1, \
            ow_spt_parse_toggle_attrs(rec, (kw), pictab, \
                                      ".", ".", fake_ctype, \
                                      &fake_ops, &fs, &pic_ops, \
                                      0xAA, 0xBB))
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        memset(pic_obj, 0, sizeof pic_obj);
        pic_new_ret = (int32_t)(uintptr_t)pic_obj;
        expect_i("btn selected noread", BA_RUN(0x1F, "99"), 1);
        expect_i("btn selected unread", (int32_t)fs.pos, 0);
        expect_i("btn focus hash", BA_RUN(0x20, "#1 5 6"), 1);
        expect_i("btn focus val", (int32_t)get32(rec, 0x111C), 1001);
        expect_i("btn focus flag", (int32_t)get32(rec, 0x1120), 0);
        expect_i("btn focus i0", (int32_t)get32(rec, 0x1124), 5);
        expect_i("btn focus i1", (int32_t)get32(rec, 0x1128), 6);
        expect_i("btn focus load", BA_RUN(0x20, "x.pcx 7 8"), 1);
        expect_i("btn focus pic", (int32_t)get32(rec, 0x111C),
                 (int32_t)(uintptr_t)pic_obj);
        expect_i("btn focus lflag", (int32_t)get32(rec, 0x1120), 1);
        expect_i("btn unknown", BA_RUN(0x21, "1"), 0);

        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        expect_i("tog selected", TA_RUN(0x1F, "#3"), 1);
        expect_i("tog sel pic", (int32_t)get32(rec, 0x1138), 1003);
        expect_i("tog sel flag", (int32_t)get32(rec, 0x1148), 0);
        expect_i("tog group", TA_RUN(0x18, "42"), 1);
        expect_i("tog group v", (int32_t)get32(rec, 0x111C), 42);
        expect_i("tog focus", TA_RUN(0x20, "#0 1 2"), 1);
        expect_i("tog focus pic", (int32_t)get32(rec, 0x1128), 1000);
        expect_i("tog focus i1", (int32_t)get32(rec, 0x1134), 2);
        expect_i("tog unknown", TA_RUN(0x19, "1"), 0);
        #undef BA_RUN
        #undef TA_RUN
    }

    /* slider attrs */
    {
        static uint8_t rec[0x300];
        static const uint32_t pictab[4] = {1000, 1001, 1002, 1003};
        fake_stream fs;
        int i;
        #define SA_RUN(kw, input) ( \
            fs.data = (const uint8_t *)(input), fs.pos = 0, \
            fs.len = strlen(input), fs.pushback = -1, \
            ow_spt_parse_slider_attrs(rec, (kw), pictab, \
                                      ".", fake_ctype, \
                                      &fake_ops, &fs, &pic_ops, \
                                      0xAA, 0xBB))
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        psf_w32(rec, 0xF4, 50);
        expect_i("sa minmax", SA_RUN(0x38, "10 40"), 1);
        expect_i("sa min", (int32_t)get32(rec, 0xEC), 10);
        expect_i("sa clamp hi", (int32_t)get32(rec, 0xF4), 40);
        expect_i("sa minmax2", SA_RUN(0x38, "60 90"), 1);
        expect_i("sa clamp lo", (int32_t)get32(rec, 0xF4), 60);
        expect_i("sa slidemin", SA_RUN(0x3A, "3 4"), 1);
        expect_i("sa slidemin v", (int32_t)get32(rec, 0xE0), 4);
        expect_i("sa slidemax", SA_RUN(0x3B, "5 6"), 1);
        expect_i("sa slidemax v", (int32_t)get32(rec, 0xE8), 6);
        expect_i("sa orient h", SA_RUN(0x2A, "horizontal"), 1);
        expect_i("sa orient hv", (int32_t)get32(rec, 0xF8), 1);
        expect_i("sa orient capcase", SA_RUN(0x2A, "VERTICAL"), 0);
        expect_i("sa orient v", SA_RUN(0x2A, "vertical"), 1);
        expect_i("sa orient vv", (int32_t)get32(rec, 0xF8), 0);
        expect_i("sa picture", SA_RUN(0x1E, "#1"), 1);
        expect_i("sa picture slot", (int32_t)get32(rec, 0xFC), 1001);
        expect_i("sa unknown", SA_RUN(0x39, "1"), 0);
        #undef SA_RUN
    }

    /* button body loop over the fake keyword table */
    {
        static uint8_t rec[0x1200];
        static const uint32_t pictab2[4] = {1000, 1001, 1002, 1003};
        static char namebuf[256];
        fake_stream fs;
        int i;
        set_kw(30, 21, "LOCATION");
        set_kw(31, 31, "SELECTED");
        set_kw(32, 32, "FOCUS_PICTURE");
        set_kw(33, 28, "TEXT");
        set_kw(34, 30, "PICTURE");
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        fs.data = (const uint8_t *)"7 LOCATION 10 20 SELECTED "
                                    "FOCUS_PICTURE #1 5 6 END";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        sb_n_text = 0;
        expect_i("body ret",
                 ow_spt_parse_button_body(rec, namebuf, pictab2,
                                          ".", ".", fake_ctype,
                                          kw_table, &fake_ops,
                                          &fs, &pic_ops,
                                          0xAA, 0xBB), 1);
        expect_i("body head", (int32_t)get32(rec, 0), 7);
        expect_i("body loc x", (int32_t)get32(rec, 8), 10);
        expect_i("body loc y", (int32_t)get32(rec, 0xC), 20);
        expect_i("body focus pic", (int32_t)get32(rec, 0x111C), 1001);
        expect_i("body focus i1", (int32_t)get32(rec, 0x1128), 6);

        expect_i("body kw TEXT id", ow_spt_keyword_id(kw_table, "TEXT"), 28);
        fs.data = (const uint8_t *)"1 TEXT hello END";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        expect_i("body text ret",
                 ow_spt_parse_button_body(rec, namebuf, pictab2,
                                          ".", ".", fake_ctype,
                                          kw_table, &fake_ops,
                                          &fs, &pic_ops,
                                          0xAA, 0xBB), 1);
        expect_i("body text calls", sb_n_text, 1);
        expect_i("body text str", strcmp(sb_text_str, "hello"), 0);
        expect_i("body text rec", sb_text_eax,
                 (int32_t)(uintptr_t)rec);

        fs.data = (const uint8_t *)"1 SPLORGE";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        expect_i("body unknown ret",
                 ow_spt_parse_button_body(rec, namebuf, pictab2,
                                          ".", ".", fake_ctype,
                                          kw_table, &fake_ops,
                                          &fs, &pic_ops,
                                          0xAA, 0xBB), 0);

        fs.data = (const uint8_t *)"3";
        fs.pos = 0;
        fs.len = 1;
        fs.pushback = -1;
        expect_i("body eof ret",
                 ow_spt_parse_button_body(rec, namebuf, pictab2,
                                          ".", ".", fake_ctype,
                                          kw_table, &fake_ops,
                                          &fs, &pic_ops,
                                          0xAA, 0xBB), 1);
        expect_i("body eof head", (int32_t)get32(rec, 0), 3);
    }

    /* textbox attrs + body */
    {
        static uint8_t rec[0x400];
        static char namebuf[256];
        static const uint32_t pictab[4] = {1000, 1001, 1002, 1003};
        fake_stream fs;
        int i;
        #define TB_RUN(kw, input) ( \
            fs.data = (const uint8_t *)(input), fs.pos = 0, \
            fs.len = strlen(input), fs.pushback = -1, \
            ow_spt_parse_textbox_attrs(rec, (kw), pictab, \
                                       ".", fake_ctype, \
                                       &fake_ops, &fs, &pic_ops, \
                                       0xAA, 0xBB))
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        pic_triples = 0;
        expect_i("tb bgfocus", TB_RUN(0x2D, "1 2 3"), 1);
        expect_i("tb bgfocus packed",
                 (int32_t)get32(rec, 0x328), 0x030201);
        expect_i("tb bgfocus flag", rec[0x344], 4);
        expect_i("tb bgpic", TB_RUN(0x19, "10 20 30 40"), 1);
        expect_i("tb bgpic latch", (int32_t)get32(rec, 0x31C), 1);
        expect_i("tb bgpic v0", (int32_t)get32(rec, 0x30C), 10);
        expect_i("tb bgpic v3", (int32_t)get32(rec, 0x318), 40);
        expect_i("tb focus", TB_RUN(0x20, "#2 8 9"), 1);
        expect_i("tb focus pic", (int32_t)get32(rec, 0x374), 1002);
        expect_i("tb focus flag", (int32_t)get32(rec, 0x378), 0);
        expect_i("tb focus i", (int32_t)get32(rec, 0x380), 9);
        expect_i("tb kw37", TB_RUN(0x37, ""), 1);
        expect_i("tb kw37 field", (int32_t)get32(rec, 0x34C), 1);
        expect_i("tb unknown", TB_RUN(0x33, "1"), 0);
        /* direct helper cases (batch 92) */
        ow_textbox_set_473c(rec, 3);
        expect_i("tb 473c gated", (int32_t)get32(rec, 0x348), 0);
        ow_textbox_set_473c(rec, 2);
        expect_i("tb 473c stored", (int32_t)get32(rec, 0x348), 2);
        ow_textbox_set_4758(rec, 9);
        expect_i("tb 4758 field", (int32_t)get32(rec, 0x350), 9);
        ow_textbox_colour_cursor(rec, 0x1FF, 2, 3);
        expect_i("tb cursor packed",
                 (int32_t)get32(rec, 0x340), 0x0302FF);
        expect_i("tb cursor flag", rec[0x345], 2);
        tb_assign_calls = 0;
        tb_measure_calls = 0;
        psf_w32(rec, 0xE4, 77);
        ow_textbox_set_text_48c8(rec, "hello", &tb_text_ops);
        expect_i("tb text assign", tb_assign_calls, 1);
        expect_i("tb text src", strcmp(tb_assign_dst, "hello"), 0);
        expect_i("tb text e4 zero", (int32_t)get32(rec, 0xE4), 0);
        expect_i("tb text e8 measure",
                 (int32_t)get32(rec, 0xE8), 4321);
        ow_textbox_get_text_48f8(rec, namebuf, &tb_text_ops);
        expect_i("tb text get assign", tb_assign_calls, 2);
    {
        static uint8_t rec[0x14300];
        static const ow_sound_ops sops = { pic_regs };
        int i;
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        psf_w32(rec, 0xDC, 0xFFFFFFFFu);
        /* slot 0 busy (flag word 2), slot 1 free (-1) */
        psf_w32(rec, 0x30C, 2);
        psf_w32(rec, 0x30C + 0x220, 0xFFFFFFFFu);
        tb_assign_calls = 0;
        expect_i("additem idx",
                 ow_listbox_add_item(rec, "hello", &tb_text_ops,
                                     &sops), 0);
        expect_i("additem count", (int32_t)get32(rec, 0xE0), 1);
        expect_i("additem link", (int32_t)get32(rec, 0x13FC8),
                 (int32_t)(uintptr_t)(rec + 0x108 + 0x220));
        expect_i("additem cur", (int32_t)get32(rec, 0xDC), 0);
        expect_i("additem assign", tb_assign_calls, 1);
        expect_i("additem self tail marked",
                 (int32_t)get32(rec, 0x108 + 0x220 + 0x204), 3);
        /* second add: previous tail gets 3 */
        psf_w32(rec, 0x30C + 2 * 0x220, 0xFFFFFFFFu);
        expect_i("additem idx2",
                 ow_listbox_add_item(rec, "world", &tb_text_ops,
                                     &sops), 1);
        expect_i("additem head cleared prev",
                 (int32_t)get32(rec, 0x108 + 0x220 + 0x204), 0);
        expect_i("additem self tail 2",
                 (int32_t)get32(rec, 0x108 + 2 * 0x220 + 0x204),
                 3);
        /* full table: every flag word 2 -> -1, no assign */
        for (i = 0; i < 150; i++)
            psf_w32(rec, 0x30C + i * 0x220, 2);
        tb_assign_calls = 0;
        expect_i("additem full",
                 ow_listbox_add_item(rec, "x", &tb_text_ops,
                                     &sops), -1);
        expect_i("additem full no assign", tb_assign_calls, 0);
    }

        #undef TB_RUN

        set_kw(40, 47, "TEXT_COLOR");
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        fs.data = (const uint8_t *)"9 TEXT_COLOR 10 11 12 END";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        pic_triples = 0;
        expect_i("tbbody ret",
                 ow_spt_parse_textbox_body(rec, namebuf, pictab,
                                           ".", fake_ctype,
                                           kw_table, &fake_ops,
                                           &fs, &pic_ops,
                                           0xAA, 0xBB), 1);
        expect_i("tbbody head", (int32_t)get32(rec, 0), 9);
        expect_i("tbbody text colour",
                 (int32_t)get32(rec, 0x330), 0x0C0B0A);
        expect_i("tbbody text flag", rec[0x344], 0x10);
        expect_i("tbbody finish latch", (int32_t)get32(rec, 0x31C), 1);
        expect_i("tbbody finish 30c", (int32_t)get32(rec, 0x30C), 4);
    }

    /* scrollbar attrs + body */
    {
        static uint8_t rec[0x400];
        static char namebuf[256];
        static const uint32_t pictab[4] = {1000, 1001, 1002, 1003};
        static const ow_spt_ctor_ops ctor_ops = { pic_regs, sb_indirect };
        fake_stream fs;
        int i;
        #define SB_RUN(kw, input) ( \
            fs.data = (const uint8_t *)(input), fs.pos = 0, \
            fs.len = strlen(input), fs.pushback = -1, \
            ow_spt_parse_scrollbar_attrs(rec, (kw), pictab, \
                                         ".", ".", fake_ctype, \
                                         &fake_ops, &fs, &pic_ops, \
                                         0xAA, 0xBB))
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        memset(pic_obj, 0, sizeof pic_obj);
        pic_new_ret = (int32_t)(uintptr_t)pic_obj;
        pic_triples = 0;
        expect_i("sb triple 2b", SB_RUN(0x2B, "1 2 3"), 1);
        expect_i("sb triple field",
                 (int32_t)get32(rec, 0x180), 0x030201);
        expect_i("sb single 3e", SB_RUN(0x3E, "77"), 1);
        /* 77 fails the 0/1/2 gate: +0x238 stays 0 */
        expect_i("sb gated012 field", (int32_t)get32(rec, 0x238),
                 0);
        expect_i("sb pair 38", SB_RUN(0x38, "5 6"), 1);
        expect_i("sb pair lo", (int32_t)get32(rec, 0xEC), 5);
        expect_i("sb pair hi", (int32_t)get32(rec, 0xF0), 6);
        expect_i("sb gap", SB_RUN(0x24, "1"), 0);
        expect_i("sb low", SB_RUN(0x0A, "1"), 0);
        expect_i("sb picture", SB_RUN(0x1E, "#0"), 1);
        expect_i("sb picture slot", (int32_t)get32(rec, 0x1A4), 1000);

        set_kw(41, 0x38, "MIN_MAX");
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        psf_w32(rec, 0xEC, 100);
        psf_w32(rec, 0xF0, 356);
        psf_w32(rec, 0x148, 10);
        psf_w32(rec, 0x14C, 138);
        psf_w32(rec, 0xFC, 64);
        psf_w32(rec, 0x8, 5);
        psf_w32(rec, 0xC, 6);
        psf_w32(rec, 0x10, 7);
        psf_w32(rec, 0x14, 8);
        psf_w32(rec, 0x170, 2);
        psf_w32(rec, 0x104, 0x14);
        psf_w32(rec, 0x108, 0x14);
        psf_w32(rec, 0x24C, 1);
        fs.data = (const uint8_t *)"3 MIN_MAX 10 40 END";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        pic_triples = 0;
        expect_i("sbbody ret",
                 ow_spt_parse_scrollbar_body(rec, namebuf, pictab,
                                             ".", ".", fake_ctype,
                                             kw_table, &fake_ops,
                                             &fs, &pic_ops,
                                             0xAA, 0xBB,
                                             &ctor_ops), 1);
        expect_i("sbbody head", (int32_t)get32(rec, 0), 3);
        /* MIN_MAX in scrollbar-land is the 48AD2C pair
         * helper: plain stores of the two ints */
        expect_i("sbbody minmax lo", (int32_t)get32(rec, 0xEC), 10);
        expect_i("sbbody minmax hi", (int32_t)get32(rec, 0xF0), 40);
        /* finish ran on END: heads re-seeded into 23C.. */
        expect_i("sbbody fin 23c", (int32_t)get32(rec, 0x23C), 5);
        expect_i("sbbody fin 22c", (int32_t)get32(rec, 0x22C), 1);
        #undef SB_RUN
    }

    /* listbox attrs: jump-table cases */
    {
        static uint8_t rec[0x400];
        static const uint32_t pictab[4] = {1000, 1001, 1002, 1003};
        fake_stream fs;
        int i;
        #define LB_RUN(kw, input) ( \
            fs.data = (const uint8_t *)(input), fs.pos = 0, \
            fs.len = strlen(input), fs.pushback = -1, \
            ow_spt_parse_listbox_attrs(rec, (kw), pictab, \
                                       ".", fake_ctype, \
                                       &fake_ops, &fs, &pic_ops, \
                                       0xAA, 0xBB))
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        memset(pic_obj, 0, sizeof pic_obj);
        pic_new_ret = (int32_t)(uintptr_t)pic_obj;
        pic_triples = 0;
        expect_i("lbx colour", LB_RUN(0x2F, "1 2 3"), 1);
        expect_i("lbx colour field",
                 (int32_t)get32(rec, 0x14234), 0x030201);
        expect_i("lbx quad", LB_RUN(0x19, "10 20 30 40"), 1);
        expect_i("lbx quad latch",
                 (int32_t)get32(rec, 0x14274), 1);
        expect_i("lbx quad v0", (int32_t)get32(rec, 0x14264), 10);
        expect_i("lbx quad v3", (int32_t)get32(rec, 0x14270), 40);
        expect_i("lbx pic", LB_RUN(0x1E, "#1"), 1);
        expect_i("lbx pic slot", (int32_t)get32(rec, 0x1A4), 1001);
        expect_i("lbx focus", LB_RUN(0x20, "#0 8 9"), 1);
        expect_i("lbx focus pic", (int32_t)get32(rec, 0x26C), 1000);
        expect_i("lbx focus i", (int32_t)get32(rec, 0x278), 9);
        expect_i("lbx gap", LB_RUN(0x24, "1"), 0);
        expect_i("lbx low", LB_RUN(0x0A, "1"), 0);
        pic_seg_count = 0;
        expect_i("lbx string", LB_RUN(0x1C, "\"one~two~three\""), 1);
        expect_i("lbx segs", pic_seg_count, 3);
        expect_i("lbx seg0", strcmp(pic_segs[0], "one"), 0);
        expect_i("lbx seg1", strcmp(pic_segs[1], "two"), 0);
        expect_i("lbx seg2", strcmp(pic_segs[2], "three"), 0);
        #undef LB_RUN
    }

    /* listbox body with nested SCROLLBAR section */
    {
        static uint8_t rec[0x14300];
        static uint8_t scroll[0x300];
        static char namebuf[256];
        static const uint32_t pictab[4] = {1000, 1001, 1002, 1003};
        static const ow_spt_ctor_ops ctor_ops = { pic_regs,
                                                  sb_indirect };
        fake_stream fs;
        int i;
        set_kw(42, 13, "SCROLLBAR");
        set_kw(43, 56, "MIN_MAX");
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        for (i = 0; i < (int)sizeof scroll; i++)
            scroll[i] = 0;
        psf_w32(rec, 0x142A8, (uint32_t)(uintptr_t)scroll);
        psf_w32(scroll, 0xEC, 100);
        psf_w32(scroll, 0xF0, 356);
        psf_w32(scroll, 0x148, 10);
        psf_w32(scroll, 0x14C, 138);
        psf_w32(scroll, 0xFC, 64);
        psf_w32(scroll, 8, 5);
        psf_w32(scroll, 0xC, 6);
        psf_w32(scroll, 0x10, 7);
        psf_w32(scroll, 0x14, 8);
        psf_w32(scroll, 0x170, 2);
        psf_w32(scroll, 0x104, 0x14);
        psf_w32(scroll, 0x108, 0x14);
        psf_w32(scroll, 0x140, 0x14);
        psf_w32(scroll, 0x144, 0x14);
        psf_w32(scroll, 0x24C, 1);
        pic_refreshes = 0;
        pic_triples = 0;
        fs.data = (const uint8_t *)"4 SCROLLBAR 9 MIN_MAX 10 40 "
                                    "END LOCATION 1 2 END";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        expect_i("lbbody ret",
                 ow_spt_parse_listbox_body(rec, namebuf, pictab,
                                           ".", fake_ctype,
                                           kw_table, &fake_ops,
                                           &fs, &pic_ops,
                                           0xAA, 0xBB,
                                           &ctor_ops), 1);
        expect_i("lbbody head", (int32_t)get32(rec, 0), 4);
        expect_i("lbbody sb head", (int32_t)get32(scroll, 0), 9);
        expect_i("lbbody fin 22c", (int32_t)get32(scroll, 0x22C), 1);
        expect_i("lbbody refresh", pic_refreshes, 1);
        expect_i("lbbody outer loc", (int32_t)get32(rec, 8), 1);
    }

    /* listview attrs + body */
    {
        static uint8_t rec[0xC5000];
        static uint8_t scroll[0x300];
        static char namebuf[256];
        static const uint32_t pictab[4] = {1000, 1001, 1002, 1003};
        static const ow_spt_ctor_ops ctor_ops = { pic_regs,
                                                  sb_indirect };
        fake_stream fs;
        int i;
        #define LV_RUN(kw, input) ( \
            fs.data = (const uint8_t *)(input), fs.pos = 0, \
            fs.len = strlen(input), fs.pushback = -1, \
            ow_spt_parse_listview_attrs(rec, (kw), pictab, \
                                        ".", fake_ctype, \
                                        &fake_ops, &fs, &pic_ops, \
                                        0xAA, 0xBB))
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        memset(scroll, 0, sizeof scroll);
        memset(pic_obj, 0, sizeof pic_obj);
        pic_new_ret = (int32_t)(uintptr_t)pic_obj;
        pic_triples = 0;
        expect_i("lv colour", LV_RUN(0x2F, "1 2 3"), 1);
        expect_i("lv colour field",
                 (int32_t)get32(rec, 0xC4400), 0x030201);
        expect_i("lv quad", LV_RUN(0x19, "10 20 30 40"), 1);
        expect_i("lv quad latch",
                 (int32_t)get32(rec, 0xC4440), 1);
        expect_i("lv quad v0", (int32_t)get32(rec, 0xC4430), 10);
        expect_i("lv quad v3", (int32_t)get32(rec, 0xC443C), 40);
        expect_i("lv discard", LV_RUN(0x27, "5 6 7"), 1);
        expect_i("lv picture", LV_RUN(0x1E, "#2"), 1);
        expect_i("lv picture slot", (int32_t)get32(rec, 0xC4444), 1002);
        expect_i("lv gap", LV_RUN(0x33, "1"), 0);

        psf_w32(rec, 0xC4464, (uint32_t)(uintptr_t)scroll);
        psf_w32(scroll, 0xEC, 100);
        psf_w32(scroll, 0xF0, 356);
        psf_w32(scroll, 0x148, 10);
        psf_w32(scroll, 0x14C, 138);
        psf_w32(scroll, 0xFC, 64);
        psf_w32(scroll, 8, 5);
        psf_w32(scroll, 0xC, 6);
        psf_w32(scroll, 0x10, 7);
        psf_w32(scroll, 0x14, 8);
        psf_w32(scroll, 0x170, 2);
        psf_w32(scroll, 0x104, 0x14);
        psf_w32(scroll, 0x108, 0x14);
        psf_w32(scroll, 0x140, 0x14);
        psf_w32(scroll, 0x144, 0x14);
        psf_w32(scroll, 0x24C, 1);
        fs.data = (const uint8_t *)"6 SCROLLBAR 9 MIN_MAX 10 40 "
                                    "END LOCATION 1 2 END";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        pic_triples = 0;
        expect_i("lvbody ret",
                 ow_spt_parse_listview_body(rec, namebuf, pictab,
                                            ".", fake_ctype,
                                            kw_table, &fake_ops,
                                            &fs, &pic_ops,
                                            0xAA, 0xBB,
                                            &ctor_ops), 1);
        expect_i("lvbody head", (int32_t)get32(rec, 0), 6);
        expect_i("lvbody finish va", pic_last_va,
                 (int32_t)0x44E090u);
        expect_i("lvbody sb fin", (int32_t)get32(scroll, 0x22C), 1);
        expect_i("lvbody loc", (int32_t)get32(rec, 8), 1);
        #undef LV_RUN
    }

    /* container attrs */
    {
        static uint8_t rec[0x300];
        static const uint32_t pictab[4] = {1000, 1001, 1002, 1003};
        fake_stream fs;
        int i;
        #define CT_RUN(kw, input) ( \
            fs.data = (const uint8_t *)(input), fs.pos = 0, \
            fs.len = strlen(input), fs.pushback = -1, \
            ow_spt_parse_container_attrs(rec, (kw), pictab, \
                                         ".", fake_ctype, \
                                         &fake_ops, &fs, &pic_ops, \
                                         0xAA, 0xBB))
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        memset(pic_obj, 0, sizeof pic_obj);
        pic_new_ret = (int32_t)(uintptr_t)pic_obj;
        pic_transparent_calls = 0;
        expect_i("ct colour", CT_RUN(0x30, "300 17 34"), 1);
        /* (44) | (17<<8) | (34<<16) */
        expect_i("ct colour pack", (int32_t)get32(rec, 0x130),
                 44 | (17 << 8) | (34 << 16));
        expect_i("ct picture", CT_RUN(0x1E, "#3"), 1);
        expect_i("ct picture slot", (int32_t)get32(rec, 0x13C), 1003);
        expect_i("ct transparent", CT_RUN(0x37, ""), 1);
        expect_i("ct transparent calls", pic_transparent_calls, 1);
        expect_i("ct transparent edx", pic_transparent_edx, 1);
        expect_i("ct gap", CT_RUN(0x24, "1"), 0);
        #undef CT_RUN
    }

    /* container body factory */
    {
        static uint8_t rec[0x400];
        static uint8_t child[0x1200];
        static char namebuf[256];
        static const uint32_t pictab[4] = {1000, 1001, 1002, 1003};
        static const ow_spt_ctor_ops ctor_ops = { pic_regs,
                                                  sb_indirect };
        ow_spt_vtables vt;
        fake_stream fs;
        int i;
        set_kw(44, 6, "BUTTON");
        memset(&vt, 0, sizeof vt);
        vt.control = 0xC0;
        vt.label = 0x1A;
        vt.button = 0xB0;
        vt.toggle = 0x70;
        vt.scrollbar = 0x5B;
        vt.listbox = 0x1B;
        vt.listview = 0x1D;
        vt.textbox = 0x7B;
        vt.pcx = 0xAA;
        vt.tim = 0xBB;
        vt.button_dir = ".";
        vt.textbox_dir = ".";
        vt.textbox_empty = "";
        vt.listbox_fn_table = (const void *)(uintptr_t)0xDEF0;
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        memset(child, 0, sizeof child);
        pic_new_ret = (int32_t)(uintptr_t)child;
        psf_w32(rec, 8, 11);
        psf_w32(rec, 0xC, 22);
        psf_w32(rec, 0x10, 33);
        psf_w32(rec, 0x14, 44);
        fs.data = (const uint8_t *)"1 LABEL 7 LOCATION 3 4 END "
                                    "BUTTON 8 END END";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        expect_i("cfactory ret",
                 ow_spt_parse_container_body(rec, namebuf, pictab,
                                             ".", fake_ctype,
                                             kw_table, &fake_ops,
                                             &fs, &pic_ops, &vt,
                                             &ctor_ops), 1);
        expect_i("cfactory head", (int32_t)get32(rec, 0), 1);
        expect_i("cfactory count", (int32_t)get32(rec, 0xDC), 2);
        expect_i("cfactory child0", (int32_t)get32(rec, 0xE8),
                 (int32_t)(uintptr_t)child);
        expect_i("cfactory live child after second alloc",
                 (int32_t)get32(rec, 0xEC),
                 (int32_t)(uintptr_t)child);
        /* second alloc overwrote the shared fake buffer: the
         * surviving record is the BUTTON one */
        expect_i("cfactory btn head", (int32_t)get32(child, 0), 8);
        expect_i("cfactory btn vt", (int32_t)get32(child, 0xD8), 0xB0);
        expect_i("cfactory btn cc", (int32_t)get32(child, 0xCC), 1);
        expect_i("cfactory finish 110", (int32_t)get32(rec, 0x110), 11);
        expect_i("cfactory finish 118", (int32_t)get32(rec, 0x118), 44);
        pic_new_ret = (int32_t)(uintptr_t)pic_obj;
    }

    /* animation/object3d/object19 parsers */
    {
        static uint8_t rec[0x400];
        static char namebuf[256];
        fake_stream fs;
        int i;
        #define O3_RUN(kw, input) ( \
            fs.data = (const uint8_t *)(input), fs.pos = 0, \
            fs.len = strlen(input), fs.pushback = -1, \
            ow_spt_parse_object3d_attrs(rec, (kw), fake_ctype, \
                                        &fake_ops, &fs))
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        expect_i("o3 loc", O3_RUN(0x15, "1 2 3"), 1);
        expect_i("o3 loc x", (int32_t)get32(rec, 0xDC), 32);
        expect_i("o3 loc z", (int32_t)get32(rec, 0xE4), 96);
        expect_i("o3 heading", O3_RUN(0x17, "90 180 270"), 1);
        expect_i("o3 h x", (int16_t)psf_rdump(rec, 0xE8), 1024);
        expect_i("o3 h y", (int16_t)psf_rdump(rec, 0xEA), 2048);
        expect_i("o3 h z", (int16_t)psf_rdump(rec, 0xEC), 3072);
        expect_i("o3 draworder", O3_RUN(0x24, "5"), 1);
        expect_i("o3 order v", (int32_t)get32(rec, 0xF0), 5);
        expect_i("o3 unknown", O3_RUN(0x18, "1"), 0);
        #undef O3_RUN

        pic_anim_calls = pic_anim_hash_calls = 0;
        fs.data = (const uint8_t *)"3 walk.bvh 42 LOCATION 1 2 END";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        expect_i("anim ret",
                 ow_spt_parse_animation_body(rec, namebuf,
                                             fake_ctype, kw_table,
                                             &fake_ops, &fs,
                                             &pic_ops), 1);
        expect_i("anim head", (int32_t)get32(rec, 0), 3);
        expect_i("anim name", strcmp((const char *)(rec + 0xDC),
                                     "walk.bvh"), 0);
        expect_i("anim frames", (int32_t)get32(rec, 0x2DC), 42);
        expect_i("anim loads", pic_anim_calls, 1);
        expect_i("anim loc after", (int32_t)get32(rec, 8), 1);

        fs.data = (const uint8_t *)"4 #2 9 END";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        expect_i("anim hash ret",
                 ow_spt_parse_animation_body(rec, namebuf,
                                             fake_ctype, kw_table,
                                             &fake_ops, &fs,
                                             &pic_ops), 1);
        expect_i("anim hash calls", pic_anim_hash_calls, 1);
        expect_i("anim hash edx", pic_anim_edx, 2);
        expect_i("anim hash frames", (int32_t)get32(rec, 0x2DC), 9);

        /* object19 body: head int, u16, then object3d attrs */
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        set_kw(45, 0x24, "DRAWORDER");
        fs.data = (const uint8_t *)"7 99 DRAWORDER 5 END";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        expect_i("o19 ret",
                 ow_spt_parse_object19_body(rec, namebuf,
                                            fake_ctype, kw_table,
                                            &fake_ops, &fs), 1);
        expect_i("o19 head", (int32_t)get32(rec, 0), 7);
        expect_i("o19 u16", (int16_t)psf_rdump(rec, 0xF4), 99);
        expect_i("o19 order", (int32_t)get32(rec, 0xF0), 5);
    }

    /* transrot / moveto attrs */
    {
        static uint8_t rec[0x100];
        fake_stream fs;
        int i;
        #define TR_RUN(kw, input) ( \
            fs.data = (const uint8_t *)(input), fs.pos = 0, \
            fs.len = strlen(input), fs.pushback = -1, \
            ow_spt_parse_transrot_attrs(rec, (kw), fake_ctype, \
                                        &fake_ops, &fs))
        #define MV_RUN(kw, input) ( \
            fs.data = (const uint8_t *)(input), fs.pos = 0, \
            fs.len = strlen(input), fs.pushback = -1, \
            ow_spt_parse_moveto_attrs(rec, (kw), fake_ctype, \
                                      &fake_ops, &fs))
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        expect_i("tr duration", TR_RUN(0x51, "77"), 1);
        expect_i("tr dur a", (int32_t)get32(rec, 0x10), 77);
        expect_i("tr dur b", (int32_t)get32(rec, 0x14), 77);
        expect_i("tr deltas", TR_RUN(0x54, "1 2 3 90 180 270 9"), 1);
        expect_i("tr dx", (int32_t)get32(rec, 0x18), 32);
        expect_i("tr dz", (int32_t)get32(rec, 0x20), 96);
        expect_i("tr a0", (int32_t)get32(rec, 0x24), 1024);
        expect_i("tr a1", (int32_t)get32(rec, 0x28), 2048);
        expect_i("tr a2", (int32_t)get32(rec, 0x2C), 3072);
        expect_i("tr seventh", (int32_t)get32(rec, 0x30), 9);
        expect_i("tr unknown", TR_RUN(0x52, "1"), 0);

        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0x5A;
        expect_i("mv loc", MV_RUN(0x15, "1 2 3 90 180 270 9"), 1);
        expect_i("mv zero10", (int32_t)get32(rec, 0x10), 0);
        expect_i("mv x", (int32_t)get32(rec, 0x2C), 32);
        expect_i("mv z", (int32_t)get32(rec, 0x34), 96);
        expect_i("mv a0", (int32_t)get32(rec, 0x38), 1024);
        expect_i("mv a2", (int32_t)get32(rec, 0x40), 3072);
        expect_i("mv seventh", (int32_t)get32(rec, 0x44), 9);
        expect_i("mv other kw", MV_RUN(0x51, "1"), 0);
        #undef TR_RUN
        #undef MV_RUN
    }

    /* runanimation body + pic table add */
    {
        static uint8_t screen[0x200];
        static uint8_t target[0x400];
        static uint8_t rec[0x100];
        static char namebuf[256];
        static uint32_t pictable[8];
        int32_t piccount = 0;
        ow_pic_table_globals pg;
        fake_stream fs;
        int i;
        set_kw(46, 0x39, "START");
        set_kw(47, 0x52, "LOOP");
        for (i = 0; i < (int)sizeof screen; i++)
            screen[i] = 0;
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        for (i = 0; i < (int)sizeof target; i++)
            target[i] = 0;
        psf_w32(screen, 0x14C, 2);
        psf_w32(screen, 0x150, (uint32_t)(uintptr_t)(rec + 0x80));
        psf_w32(screen, 0x154, (uint32_t)(uintptr_t)target);
        psf_w32(rec + 0x80, 0, 111);
        psf_w32(target, 0, 222);
        fs.data = (const uint8_t *)"5 222 9 LOCATION 3 4 START 77 END";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        expect_i("runanim ret",
                 ow_spt_parse_runanimation_body(screen, rec,
                                                namebuf,
                                                fake_ctype,
                                                kw_table,
                                                &fake_ops, &fs), 1);
        expect_i("runanim head", (int32_t)get32(rec, 0), 5);
        expect_i("runanim target", (int32_t)get32(rec, 4),
                 (int32_t)(uintptr_t)target);
        expect_i("runanim f10", (int32_t)get32(rec, 0x10), 9);
        expect_i("runanim loc", (int32_t)get32(rec, 0x1C), 3);
        expect_i("runanim started", (int32_t)get32(target, 0x2E0), 77);
        fs.data = (const uint8_t *)"1 999 2 END";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        expect_i("runanim notfound",
                 ow_spt_parse_runanimation_body(screen, rec,
                                                namebuf,
                                                fake_ctype,
                                                kw_table,
                                                &fake_ops, &fs), 1);
        expect_i("runanim null tgt", (int32_t)get32(rec, 4), 0);

        pg.table = pictable;
        pg.count = &piccount;
        pg.dir = ".";
        memset(pic_obj, 0, sizeof pic_obj);
        pic_new_ret = (int32_t)(uintptr_t)pic_obj;
        ow_spt_pic_table_add("z.pcx", &pg, &pic_ops, 0xAA, 0xBB);
        expect_i("pictab count", piccount, 1);
        expect_i("pictab slot", pictable[0],
                 (uint32_t)(uintptr_t)pic_obj);
        pic_new_ret = (int32_t)(uintptr_t)pic_obj;
    }

    /* label_set_text */
    {
        static uint8_t rec[0x1200];
        int i;
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        lt_begins = lt_ends = 0;
        lt_font = 1;
        ow_label_set_text(rec, "hello~wide line!", &lt_ops);
        expect_i("lst copied", strcmp((const char *)(rec + 0xDC),
                                     "hello~wide line!"), 0);
        expect_i("lst stamp", (int32_t)get32(rec, 0x1114), 1);
        expect_i("lst width", (int32_t)get32(rec, 0x10), 10 * 7);
        expect_i("lst height", (int32_t)get32(rec, 0x14), 1 * 15 + 10);
        expect_i("lst ends", lt_ends, 1);
        /* never shrinks */
        expect_i("lst keep w", (int32_t)get32(rec, 0x10), 70);
        ow_label_set_text(rec, "hi", &lt_ops);
        expect_i("lst noshrink w", (int32_t)get32(rec, 0x10), 70);
        expect_i("lst noshrink h", (int32_t)get32(rec, 0x14), 25);
        /* NULL text: only the end call happens */
        lt_ends = 0;
        ow_label_set_text(rec, NULL, &lt_ops);
        expect_i("lst null end", lt_ends, 1);
        expect_i("lst null kept", strcmp((const char *)(rec + 0xDC),
                                        "hi"), 0);
    }

    /* spt_parse_file: fopen/search fallback, the
     * top-level dispatch, inline label/button loops,
     * transrot/runanimation records and the BG
     * finalize over fake file ops */
    {
        static uint8_t screen[0x800];
        static uint32_t pf_pictab[8];
        static struct {
            int32_t count;
            const char *dirs[2];
        } pf_search = { 1, { "somedir", NULL } };
        fake_stream fs;
        ow_spt_vtables vt;
        ow_pic_table_globals picg;
        ow_spt_file_globals g;
        int32_t pic_count;
        uint8_t *label_rec;
        uint8_t *button_rec;
        uint8_t *tr_rec;
        uint8_t *ra_rec;
        int i;
        set_kw(60, 2, "IMAGE_FILE");
        set_kw(61, 3, "BACKGROUND");
        set_kw(62, 4, "CONTROLS");
        set_kw(63, 0x0E, "HSCROLLBAR");
        set_kw(64, 0x1C, "STRING");
        set_kw(65, 0x4C, "TRANSROT");
        set_kw(66, 0x51, "DURATION");
        set_kw(67, 0x55, "ENDSCRIPT");
        set_kw(68, 0x4F, "RUNANIMATION");
        set_kw(69, 0x50, "INACTIVE");
        memset(&vt, 0, sizeof vt);
        vt.control = 0xC0;
        vt.label = 0x1A;
        vt.button = 0xB0;
        vt.toggle = 0x70;
        vt.scrollbar = 0x5B;
        vt.listbox = 0x1B;
        vt.listview = 0x1D;
        vt.textbox = 0x7B;
        vt.pcx = 0xAA;
        vt.tim = 0xBB;
        vt.button_dir = ".";
        vt.textbox_dir = ".";
        vt.textbox_empty = "";
        vt.listbox_fn_table = (const void *)(uintptr_t)0xDEF0;
        pic_count = 0;
        picg.table = pf_pictab;
        picg.count = &pic_count;
        picg.dir = ".";
        memset(&g, 0, sizeof g);
        g.search = (const ow_ff_search_dirs *)&pf_search;
        g.mode_first = "r";
        g.mode_search = "r";
        g.db_dir = ".";
        g.bg_dir = ".";
        g.empty_str = "";
        g.load_str_base = ".";
        g.button_load_str = ".";
        g.toggle_focus_dir = ".";
        g.scrollbar_focus_dir = ".";
        g.pic = &picg;
        g.textdisplay_vtable = 0x701;
        g.slider_vtable = 0x702;
        g.movie_vtable = 0x703;
        g.object3d_vtable = 0x704;
        g.object19_vtable = 0x705;
        g.anim_base_vtable = 0x706;
        g.transrot_vtable = 0x707;
        g.moveto_vtable = 0x708;
        g.playmovie_vtable = 0x709;
        g.runanim_vtable = 0x70A;
        g.animation_vtable = 0x70B;
        g.container_vtable = 0x70C;
        g.hscrollbar_vtable = 0x70D;
        g.vscrollbar_vtable = 0x70E;
        for (i = 0; i < (int)sizeof screen; i++)
            screen[i] = 0;
        memset(pf_arena, 0, sizeof pf_arena);
        pf_arena_at = 0;
        pf_stream = &fs;
        pf_fopen_mode = 0;
        pf_opens = 0;
        pf_closes = 0;
        pf_releases = 0;
        pf_probe_ret = 1;
        pic_vcalls = 0;
        fs.data = (const uint8_t *)"DB shelldb IMAGE_FILE foo.pcx "
            "BACKGROUND bg.pcx CONTROLS keyboard, mouse "
            "LABEL 5 STRING \"hi\" LOCATION 1 2 END HSCROLLBAR "
            "BUTTON 9 LOCATION 3 4 END "
            "TRANSROT 3 5 DURATION 40 END "
            "RUNANIMATION 4 5 30 END ENDSCRIPT trailing";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        expect_i("pfile ret",
                 ow_spt_parse_file(screen, "x.spt", fake_ctype,
                                   kw_table, &fake_ops,
                                   &pf_pic_ops, &pf_ctor_ops,
                                   &vt, &lt_ops, &pf_file_ops,
                                   &g), 1);
        expect_i("pfile opens", pf_opens, 1);
        expect_i("pfile closes", pf_closes, 1);
        expect_i("pfile db", strcmp((const char *)screen + 0x48,
                                    "shelldb"), 0);
        expect_i("pfile pic count", pic_count, 1);
        expect_i("pfile controls bits",
                 (int32_t)get32(screen, 0x3B4), 9);
        expect_i("pfile ctl count", (int32_t)get32(screen, 0x14C), 3);
        expect_i("pfile anim count",
                 (int32_t)get32(screen, 0x330), 2);
        label_rec = (uint8_t *)(uintptr_t)get32(screen, 0x150);
        button_rec = (uint8_t *)(uintptr_t)get32(screen, 0x158);
        tr_rec = (uint8_t *)(uintptr_t)get32(screen, 0x334);
        ra_rec = (uint8_t *)(uintptr_t)get32(screen, 0x338);
        expect_i("pfile label id", (int32_t)get32(label_rec, 0), 5);
        expect_i("pfile label text",
                 strcmp((const char *)label_rec + 0xDC, "hi"), 0);
        expect_i("pfile label loc x",
                 (int32_t)get32(label_rec, 8), 1);
        expect_i("pfile label loc y",
                 (int32_t)get32(label_rec, 0xC), 2);
        expect_i("pfile btn id", (int32_t)get32(button_rec, 0), 9);
        expect_i("pfile btn vt", (int32_t)get32(button_rec, 0xD8),
                 0xB0);
        expect_i("pfile btn 111c zero flavour",
                 (int32_t)get32(button_rec, 0x111C), 0);
        expect_i("pfile btn loc x", (int32_t)get32(button_rec, 8),
                 3);
        expect_i("pfile tr id", (int32_t)get32(tr_rec, 0), 3);
        expect_i("pfile tr target",
                 (int32_t)get32(tr_rec, 4),
                 (int32_t)(uintptr_t)label_rec);
        expect_i("pfile tr dur", (int32_t)get32(tr_rec, 0x10), 40);
        expect_i("pfile tr dur2", (int32_t)get32(tr_rec, 0x14), 40);
        expect_i("pfile tr active", (int32_t)get32(tr_rec, 8), 1);
        expect_i("pfile ra id", (int32_t)get32(ra_rec, 0), 4);
        expect_i("pfile ra time", (int32_t)get32(ra_rec, 0x18),
                 4242);
        expect_i("pfile ra target",
                 (int32_t)get32(ra_rec, 4),
                 (int32_t)(uintptr_t)label_rec);
        /* background finalize loaded bg.pcx into bg+0 */
        expect_i("pfile bg loaded flag",
                 (int32_t)get32(screen, 0x3B8 + 4), 1);
        expect_i("pfile bg dirty clear",
                 (int32_t)get32(screen, 0x3B8 + 0xD4), 0);
        expect_i("pfile bg slot set",
                 get32(screen, 0x3B8) != 0, 1);
        expect_i("pfile pic vcalls", pic_vcalls, 2);
        /* search-dir fallback: first open fails */
        for (i = 0; i < (int)sizeof screen; i++)
            screen[i] = 0;
        pf_fopen_mode = 1;
        pf_opens = 0;
        fs.data = (const uint8_t *)"ENDSCRIPT";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        expect_i("pfile fallback ret",
                 ow_spt_parse_file(screen, "x.spt", fake_ctype,
                                   kw_table, &fake_ops,
                                   &pf_pic_ops, &pf_ctor_ops,
                                   &vt, &lt_ops, &pf_file_ops,
                                   &g), 1);
        expect_i("pfile fallback opens", pf_opens, 2);
        expect_i("pfile fallback path",
                 strcmp(pf_last_path, "somedir\\x.spt"), 0);
        /* every open fails: return 0, no fclose */
        pf_fopen_mode = 2;
        pf_closes = 0;
        expect_i("pfile noopen ret",
                 ow_spt_parse_file(screen, "x.spt", fake_ctype,
                                   kw_table, &fake_ops,
                                   &pf_pic_ops, &pf_ctor_ops,
                                   &vt, &lt_ops, &pf_file_ops,
                                   &g), 0);
        expect_i("pfile noopen closes", pf_closes, 0);
    }

    /* shell_screen_load: stamps, setup-call sequence,
     * handler install on parse success only */
    {
        static uint8_t screen[0x800];
        static uint32_t pf_pictab[8];
        static struct {
            int32_t count;
            const char *dirs[2];
        } sl_search = { 0, { NULL, NULL } };
        fake_stream fs;
        ow_spt_vtables vt;
        ow_pic_table_globals picg;
        ow_spt_file_globals g;
        ow_screen_load_globals sg;
        int32_t pic_count;
        uint32_t unknown;
        int i;
        memset(&vt, 0, sizeof vt);
        vt.control = 0xC0;
        vt.label = 0x1A;
        vt.button = 0xB0;
        vt.toggle = 0x70;
        vt.scrollbar = 0x5B;
        vt.listbox = 0x1B;
        vt.listview = 0x1D;
        vt.textbox = 0x7B;
        vt.pcx = 0xAA;
        vt.tim = 0xBB;
        vt.button_dir = ".";
        vt.textbox_dir = ".";
        vt.textbox_empty = "";
        vt.listbox_fn_table = (const void *)(uintptr_t)0xDEF0;
        picg.table = pf_pictab;
        picg.count = &pic_count;
        picg.dir = ".";
        memset(&g, 0, sizeof g);
        g.search = (const ow_ff_search_dirs *)&sl_search;
        g.mode_first = "r";
        g.mode_search = "r";
        g.db_dir = ".";
        g.bg_dir = ".";
        g.empty_str = "";
        g.load_str_base = ".";
        g.button_load_str = ".";
        g.toggle_focus_dir = ".";
        g.scrollbar_focus_dir = ".";
        g.pic = &picg;
        sg.unknown_f8524c = &unknown;
        sg.display_ptr = 0x1111;
        for (i = 0; i < (int)sizeof screen; i++)
            screen[i] = 0xEE;
        pic_count = 7;
        unknown = 9;
        sl_n = 0;
        sl_n6 = 0;
        pf_stream = &fs;
        pf_fopen_mode = 0;
        fs.data = (const uint8_t *)"LABEL 42 END ENDSCRIPT";
        fs.pos = 0;
        fs.len = strlen((const char *)fs.data);
        fs.pushback = -1;
        expect_i("scrload ret",
                 ow_shell_screen_load(
                     screen, "main.spt",
                     (const void *)(uintptr_t)0x1234, fake_ctype,
                     kw_table, &fake_ops, &pf_pic_ops,
                     &pf_ctor_ops, &vt, &lt_ops, &pf_file_ops,
                     &g, &sl_ops, &sg), 1);
        expect_i("scrload disp0", (int32_t)get32(screen, 0),
                 0x1111);
        expect_i("scrload disp4", (int32_t)get32(screen, 4),
                 0x1111);
        expect_i("scrload m30", (int32_t)get32(screen, 0x30),
                 -1000);
        expect_i("scrload w", (int32_t)get32(screen, 0x40), 640);
        expect_i("scrload h", (int32_t)get32(screen, 0x44), 480);
        expect_i("scrload 3c60", (int32_t)get32(screen, 0x20),
                 0x3C);
        expect_i("scrload m24", (int32_t)get32(screen, 0x24), -1);
        expect_i("scrload m490", (int32_t)get32(screen, 0x490),
                 -1);
        expect_i("scrload handler",
                 (int32_t)get32(screen, 0x494), 0x1234);
        expect_i("scrload byte498", screen[0x498], 0);
        expect_i("scrload unknown0", (int32_t)unknown, 0);
        expect_i("scrload pics reset+parse", pic_count, 0);
        expect_i("scrload parsed label",
                 (int32_t)get32(screen, 0x14C), 1);
        /* setup cluster: 4E7B2C 4E08D4 4CC9E0 [stack6]
         * 4E13A0 DD6Cx3 DC6Cx3 DDE4 = 11 recorded + 1x6 */
        expect_i("scrload ncalls", sl_n, 11);
        expect_i("scrload call0", (int32_t)sl_va[0], 0x4E7B2C);
        expect_i("scrload call0 edx", sl_edx[0], 0x7F02);
        expect_i("scrload call1", (int32_t)sl_va[1], 0x4E08D4);
        expect_i("scrload call2", (int32_t)sl_va[2], 0x4CC9E0);
        expect_i("scrload n6", sl_n6, 1);
        expect_i("scrload s6[2]", sl_stack6[2], 0x3F800000);
        expect_i("scrload s6[4]", sl_stack6[4], 0x46);
        expect_i("scrload s6[5]", sl_stack6[5], 0x23);
        expect_i("scrload call3", (int32_t)sl_va[3], 0x4E13A0);
        expect_i("scrload call3 ecx", sl_ecx[3], 0xFF);
        expect_i("scrload dd idx0", sl_edx[4], 0);
        expect_i("scrload dd idx2", sl_edx[6], 2);
        expect_i("scrload dd s0", sl_s0[4], 0xFF);
        expect_i("scrload dc ebx", sl_ebx[7], 0xC8);
        expect_i("scrload dc ecx", sl_ecx[7], 0x1E);
        expect_i("scrload last", (int32_t)sl_va[10], 0x4EDDE4);
        expect_i("scrload last edx", sl_edx[10], 0x20);
        /* parse failure: handler and byte untouched */
        psf_w32(screen, 0x494, 0x7777);
        screen[0x498] = 0xEE;
        pf_fopen_mode = 2;
        expect_i("scrload fail ret",
                 ow_shell_screen_load(
                     screen, "main.spt",
                     (const void *)(uintptr_t)0x1234, fake_ctype,
                     kw_table, &fake_ops, &pf_pic_ops,
                     &pf_ctor_ops, &vt, &lt_ops, &pf_file_ops,
                     &g, &sl_ops, &sg), 0);
        expect_i("scrload fail handler kept",
                 (int32_t)get32(screen, 0x494), 0x7777);
        expect_i("scrload fail byte kept", screen[0x498], 0xEE);
    }

    {
        uint8_t buf[0x28];
        int i;
        for (i = 0; i < (int)sizeof buf; i++)
            buf[i] = 0xFF;
        ow_spt_zero8(buf);
        expect_i("zero8 [0]", buf[0], 0);
        expect_i("zero8 [0x1F]", buf[0x1F], 0);
        expect_i("zero8 beyond kept", buf[0x20], 0xFF);
    {
        static uint8_t srec[0x300];
        memset(srec, 0, sizeof srec);
        psf_w32(srec, 0x23C, 10);
        psf_w32(srec, 0x240, 20);
        psf_w32(srec, 0x244, 30);
        psf_w32(srec, 0x248, 40);
        ow_scrollbar_rects_48b19c(srec);
        expect_i("rects dc", (int32_t)get32(srec, 0xDC), 10);
        expect_i("rects e0", (int32_t)get32(srec, 0xE0), 20);
        expect_i("rects e4", (int32_t)get32(srec, 0xE4), 40);
        expect_i("rects e8", (int32_t)get32(srec, 0xE8), 60);
    }
    }

    /* listbox_refresh + listview_finish (batch 98) */
    {
        static uint8_t rec[0xC5000];
        static uint8_t child[0x300];
        int i;
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        memset(child, 0, sizeof child);
        psf_w32(rec, 8, 100);
        psf_w32(rec, 0xC, 50);
        psf_w32(rec, 0x10, 40);
        psf_w32(rec, 0x14, 30);
        psf_w32(rec, 0x142A8, (uint32_t)(uintptr_t)child);
        rec[0x104] = 3; /* font index via >>0x18 of +0x101 */
        font_calls = 0;
        font_sel_index = -1;
        ow_listbox_refresh(rec, &fake_font_ops);
        expect_i("refresh b8 stamp", (int32_t)get32(rec, 0xB8), 1);
        expect_i("refresh sel index", font_sel_index, 3);
        expect_i("refresh rel calls", font_rel_n, 2);
        expect_i("refresh select DC", font_rel_a[0], 111);
        expect_i("refresh metrics DC", font_metrics_dc, 111);
        expect_i("refresh face DC", font_face_dc, 111);
        expect_i("refresh restore DC", font_rel_a[1], 111);
        expect_i("refresh release DC", font_end_dc, 111);
        expect_i("refresh rel b1", font_rel_b[0], 999);
        expect_i("refresh rel b2 keep", font_rel_b[1], 555);
        expect_i("refresh quad x", (int32_t)get32(rec, 0x14264),
                 102);
        expect_i("refresh metrics w", (int32_t)get32(rec, 0xF4),
                 36);
        expect_i("refresh metrics f8", (int32_t)get32(rec, 0xF8),
                 7);
        expect_i("refresh rows", (int32_t)get32(rec, 0xFC), 3);
        expect_i("refresh rect x2",
                 (int32_t)get32(rec, 0x14228), 140);
        expect_i("refresh setup calls", setup_calls, 1);
        expect_i("refresh setup va", (int32_t)setup_va, 0x44A708);
        /* latched quad is not reseeded; 22C set skips setup */
        psf_w32(child, 0x22C, 1);
        psf_w32(rec, 0x14274, 1); /* quad helper latch */
        psf_w32(rec, 0x14264, 777);
        setup_calls = 0;
        fake_height = 0;
        ow_listbox_refresh(rec, &fake_font_ops);
        fake_height = 7;
        expect_i("no font metrics, no rows", (int32_t)get32(rec, 0xFC), 0);
        expect_i("refresh quad kept",
                 (int32_t)get32(rec, 0x14264), 777);
        expect_i("refresh setup skipped", setup_calls, 0);

        /* listview twin */
        for (i = 0; i < (int)sizeof rec; i++)
            rec[i] = 0;
        memset(child, 0, sizeof child);
        psf_w32(rec, 8, 10);
        psf_w32(rec, 0xC, 20);
        psf_w32(rec, 0x10, 30);
        psf_w32(rec, 0x14, 40);
        psf_w32(rec, 0xC4464, (uint32_t)(uintptr_t)child);
        rec[0x19C] = 2;
        setup_calls = 0;
        ow_listview_finish(rec, &fake_font_ops);
        expect_i("lvfin quad x", (int32_t)get32(rec, 0xC4430),
                 12);
        expect_i("lvfin metrics w", (int32_t)get32(rec, 0x100),
                 26);
        expect_i("lvfin setup va", (int32_t)setup_va, 0x44DF2C);
    }


    strload_cases();
    lbf101_cases();
    ui102_cases();
    listbox170_cases();
    menu140_cases();
    ctrl171_cases();
    sbsetup171_cases();

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

/* batch 140: main_menu_event_handler over fakes */
static uint8_t mn_flag;
static int32_t mn_word, mn_seq[8];
static int mn_n;
static int32_t mn_st0, mn_st1, mn_st2, mn_st3, mn_qret;

static int32_t mn_regs(uint32_t va, ow_cb_args *a)
{
    if (mn_n < 8)
        mn_seq[mn_n++] = (int32_t)va;
    if (va == 0x4CE368u) {
        strcpy((char *)(uintptr_t)a->eax, "HELP");
        mn_st0 = a->stack[0];
        mn_st1 = a->stack[1];
    }
    if (va == 0x4CE8B6u) {
        mn_st0 = a->stack[0];
        mn_st1 = a->stack[1];
        mn_st2 = a->stack[2];
        mn_st3 = a->stack[3];
    }
    return 0;
}
static const ow_menu_ops mn_ops = { mn_regs };

static void listbox170_cases(void)
{
    static uint8_t box[0x142C0], bar[0x300];
    uint8_t *row[6];
    uint64_t result;
    int i;
    memset(box, 0xCC, sizeof box);
    memset(bar, 0, sizeof bar);
    sb_indirect_calls = 0;
    expect_i("reset returns box",
             ow_listbox_reset(box, (const void *)0xABC0, &sb_ops) == box, 1);
    expect_i("reset text calls", sb_indirect_calls, 150);
    expect_i("reset last destination", sb_indirect_a0,
             (int32_t)(uintptr_t)(box + 0x108 + 149 * 0x220));
    expect_i("reset empty string", sb_indirect_a1, 0xABC0);
    expect_i("reset last id", get32(box, 0x13FC4), 149);
    expect_i("reset last pointer", get32(box, 0x13FC8 + 149 * 4), 0);
    expect_i("reset selection", get32(box, 0xDC), -1);
    expect_i("reset count", get32(box, 0xE0), 0);
    psf_w32(bar, 0xF0, 10);
    psf_w32(bar, 0x148, 2);
    psf_w32(bar, 0x14C, 102);
    psf_w32(box, 0x142A8, (uint32_t)(uintptr_t)bar);
    psf_w32(box, 0xFC, 3);
    psf_w32(box, 0xF4, 50);
    psf_w32(box, 0xF8, 12);
    psf_w32(box, 0x14264, 11);
    psf_w32(box, 0x14268, 25);
    for (i = 0; i < 6; ++i) {
        row[i] = box + 0x108 + (5 - i) * 0x220;
        psf_w32(box, 0x13FC8 + 4 * i, (uint32_t)(uintptr_t)row[i]);
        psf_w32(row[i], 0x204, 0);
    }
    expect_i("empty layout", ow_listbox_layout(box), -1);
    expect_i("empty last", get32(box, 0xE8), -1);
    psf_w32(box, 0xE0, 1);
    expect_i("one layout", ow_listbox_layout(box), (int32_t)(uintptr_t)(box + 4));
    expect_i("single selected", get32(box, 0xDC), 0);
    expect_i("single right", get32(row[0], 0x214), 61);
    psf_w32(box, 0xE0, 3);
    ow_listbox_layout(box);
    expect_i("exact fit", get32(box, 0xEC), 0);
    expect_i("last bottom", get32(row[2], 0x218), 61);
    /* Without overflow, scroll_to leaves stale page bounds in place. */
    psf_w32(box, 0xE4, 1);
    psf_w32(box, 0xE8, 1);
    result = ow_listbox_select(box, 0);
    expect_i("above page eax", (int32_t)result, -1);
    expect_i("above page edx", (int32_t)(result >> 32), 0);
    result = ow_listbox_select(box, 2);
    expect_i("below page eax", (int32_t)result, -1);
    expect_i("below page edx", (int32_t)(result >> 32), 1);
    ow_listbox_layout(box);
    psf_w32(box, 0xE0, 6);
    psf_w32(box, 0xDC, 0xFFFFFFFFu);
    psf_w32(row[2], 0x204, 2);
    psf_w32(row[3], 0x204, 3);
    result = ow_listbox_select(box, 5);
    expect_i("down eax", (int32_t)result, 5);
    expect_i("down edx", (int32_t)(result >> 32), 5);
    expect_i("down first", get32(box, 0xE4), 3);
    expect_i("down last", get32(box, 0xE8), 5);
    expect_i("scroll range", get32(bar, 0xF0), 5);
    expect_i("scroll thumb", get32(bar, 0x150), 102);
    expect_i("down top", get32(row[3], 0x210), 26);
    expect_i("clear state 2", get32(row[2], 0x204), 0);
    expect_i("clear state 3", get32(row[3], 0x204), 0);
    expect_i("selected highlight", get32(row[5], 0x204), 3);
    psf_w32(row[5], 0x204, 4);
    expect_i("same page", (int32_t)ow_listbox_select(box, 4), 4);
    expect_i("clear disabled old", get32(row[5], 0x204), 0);
    expect_i("select up", (int32_t)ow_listbox_select(box, 0), 0);
    expect_i("up first", get32(box, 0xE4), 0);
    psf_w32(row[0], 0x204, 4);
    psf_w32(row[5], 0x204, 4);
    result = ow_listbox_select(box, 5);
    expect_i("disabled eax", (int32_t)result, -1);
    expect_i("disabled edx", (int32_t)(result >> 32), 6);
    expect_i("wrapped backwards", get32(box, 0xDC), 4);
    expect_i("wrapped thumb", get32(bar, 0xFC), 4);
    result = ow_listbox_select(box, -2);
    expect_i("invalid eax", (int32_t)result, -1);
    expect_i("invalid edx", (int32_t)(result >> 32), -2);
    expect_i("invalid keeps selection", get32(box, 0xDC), 4);
    ow_listbox_scroll_to(box, 5);
    expect_i("deselect", ow_listbox_deselect(box), 0);
    expect_i("deselect top", get32(box, 0xE4), 0);
    expect_i("deselect uses old index", get32(bar, 0xFC), 4);
    expect_i("none selected", ow_listbox_previous(box), -1);
    psf_w32(box, 0xDC, 2);
    for (i = 0; i < 6; ++i)
        psf_w32(row[i], 0x204, 4);
    expect_i("all disabled", ow_listbox_previous(box), -1);
    expect_i("full cycle clears selection", get32(box, 0xDC), -1);
    expect_i("invalid scroll", ow_listbox_scroll_to(box, 6), 0);
    expect_i("invalid page unchanged", get32(box, 0xE4), 0);
    psf_w32(bar, 0x14C, 2);
    expect_i("zero span", ow_listbox_scroll_to(box, 3), 0);
    expect_i("zero span page", get32(box, 0xE4), 1);
}

static void menu140_cases(void)
{
    ow_menu_globals g;
    g.flag_b0 = &mn_flag;
    g.sound_word = &mn_word;
    g.chm_name = "CHM";
    g.window = (const uint8_t *)&mn_qret;

    mn_flag = 0;
    mn_n = 0;
    ow_main_menu_event_handler(9, &g, &mn_ops);
    expect_i("menu140 cmd9 flag", mn_flag, 0);
    ow_main_menu_event_handler(0xA, &g, &mn_ops);
    expect_i("menu140 cmdA flag", mn_flag, 1);

    mn_flag = 0;
    mn_word = 0;
    mn_n = 0;
    ow_main_menu_event_handler(0xC, &g, &mn_ops);
    expect_i("menu140 cmdC word", mn_word, 0x7A);
    expect_i("menu140 cmdC calls", mn_n, 3);
    expect_i("menu140 cmdC mid", mn_seq[1], 0x4AE6B4);

    mn_n = 0;
    mn_qret = 0x5150;
    mn_st0 = mn_st1 = mn_st2 = mn_st3 = 0;
    ow_main_menu_event_handler(0x11, &g, &mn_ops);
    expect_i("menu140 help calls", mn_n, 2);
    expect_i("menu140 path first", mn_seq[0], 0x4CE368);
    expect_i("menu140 help last", mn_seq[1], 0x4CE8B6);
    expect_i("menu140 help st0", mn_st0, 0x5150);
    expect_i("menu140 help st2", mn_st2, 0xB);
    expect_i("menu140 help st3", mn_st3, 0);
    expect_i("menu140 help buf",
             strcmp((const char *)(uintptr_t)mn_st1, "HELP"),
             0);

    mn_n = 0;
    mn_flag = 0;
    ow_main_menu_event_handler(0x42, &g, &mn_ops);
    expect_i("menu140 other calls", mn_n, 0);
    expect_i("menu140 other flag", mn_flag, 0);
}

/* Batch 171: control_pictures_dtor (0x490A90), textbox_dtor (0x4A31D8),
 * listbox_scrollbar_setup (0x44A708), and listview_scrollbar_setup (0x44DF2C). */
static int d171_n;
static uint32_t d171_kind[16], d171_fn[16], d171_eax[16], d171_edx[16];
static uint32_t *d171_zero_slot;
static uint8_t *d171_swap_slot_pic;
static uint32_t *d171_swap_vt;

static uint64_t d171_regs(uint32_t addr, uint32_t eax, uint32_t edx)
{
    int i = d171_n++;
    d171_kind[i] = 1;
    d171_fn[i] = addr;
    d171_eax[i] = eax;
    d171_edx[i] = edx;
    if (addr == 0x4D91F8u)
        return ((uint64_t)0xAA000001u << 32) | 0xBB000002u;
    if (addr == 0x4D9218u)
        return ((uint64_t)0xCC000003u << 32) | 0xDD000004u;
    return ((uint64_t)0xEE000005u << 32) | 0xFF000006u;
}

static uint64_t d171_ptr(uint32_t target, uint32_t eax, uint32_t edx)
{
    int i = d171_n++;
    d171_kind[i] = 2;
    d171_fn[i] = target;
    d171_eax[i] = eax;
    d171_edx[i] = edx;
    if (target == 0x1008u && d171_zero_slot != NULL)
        *d171_zero_slot = 0;
    if (target == 0x2008u && d171_swap_slot_pic != NULL)
        psf_w32(d171_swap_slot_pic, 0x34, (uint32_t)(uintptr_t)d171_swap_vt);
    return ((uint64_t)(0x77000000u + (uint32_t)i) << 32) | (0x66000000u + (uint32_t)i);
}

static const ow_control_dtor_ops d171_ops = { d171_regs, d171_ptr };

static void ctrl171_cases(void)
{
    static uint8_t rec[0x390], picA[0x40], picB[0x40], picSep[0x40];
    static uint32_t vtA[4] = { 0x1000u, 0, 0x1008u, 0 };
    static uint32_t vtB[4] = { 0x2000u, 0, 0x2008u, 0 };
    static uint32_t vtB2[4] = { 0x2220u, 0, 0x2228u, 0 };
    static uint32_t vtSep[4] = { 0x3000u, 0, 0x3008u, 0 };
    uint8_t pics[0x20];
    uint64_t r;

    /* All empty -> EDX=0, EAX=pics */
    memset(pics, 0, sizeof pics);
    d171_n = 0;
    d171_zero_slot = NULL;
    d171_swap_slot_pic = NULL;
    r = ow_control_pictures_dtor(pics, &d171_ops);
    expect_i("ctrl171 empty eax", (int32_t)(uint32_t)r, (int32_t)(uintptr_t)pics);
    expect_i("ctrl171 empty edx", (int32_t)(uint32_t)(r >> 32), 0);
    expect_i("ctrl171 empty calls", d171_n, 0);

    /* Last slot non-NULL with owner==0 skipped -> EDX = picture pointer */
    psf_w32(pics, 0x0C, (uint32_t)(uintptr_t)picA);
    psf_w32(pics, 0x1C, 0);
    r = ow_control_pictures_dtor(pics, &d171_ops);
    expect_i("ctrl171 skipped edx", (int32_t)(uint32_t)(r >> 32), (int32_t)(uintptr_t)picA);
    expect_i("ctrl171 skipped no calls", d171_n, 0);

    /* Slot 0 reloads vtable after +8; slot 3 zeroed during +8 skips +0 and keeps +8 EDX */
    memset(pics, 0, sizeof pics);
    psf_w32(picA, 0x34, (uint32_t)(uintptr_t)vtA);
    psf_w32(picB, 0x34, (uint32_t)(uintptr_t)vtB);
    psf_w32(pics, 0x00, (uint32_t)(uintptr_t)picB);
    psf_w32(pics, 0x10, 1);
    psf_w32(pics, 0x0C, (uint32_t)(uintptr_t)picA);
    psf_w32(pics, 0x1C, 7);
    d171_n = 0;
    d171_swap_slot_pic = picB;
    d171_swap_vt = vtB2;
    d171_zero_slot = (uint32_t *)(pics + 0x0C);
    r = ow_control_pictures_dtor(pics, &d171_ops);
    expect_i("ctrl171 calls count", d171_n, 3);
    expect_i("ctrl171 slot0 +8 fn", (int32_t)d171_fn[0], 0x2008);
    expect_i("ctrl171 slot0 +8 edx is vt", (int32_t)d171_edx[0], (int32_t)(uintptr_t)vtB);
    expect_i("ctrl171 slot0 reloaded +0 fn", (int32_t)d171_fn[1], 0x2220);
    expect_i("ctrl171 slot0 +0 edx is 2", (int32_t)d171_edx[1], 2);
    expect_i("ctrl171 slot3 +8 fn", (int32_t)d171_fn[2], 0x1008);
    expect_i("ctrl171 slot3 zeroed keeps +8 edx", (int32_t)(uint32_t)(r >> 32), 0x77000002);
    expect_i("ctrl171 eax preserved", (int32_t)(uint32_t)r, (int32_t)(uintptr_t)pics);

    /* Textbox dtor: flags=6 (array priority over scalar delete) */
    memset(rec, 0, sizeof rec);
    psf_w32(rec, 0xD8, 0x12345678u);
    d171_n = 0;
    d171_zero_slot = NULL;
    d171_swap_slot_pic = NULL;
    r = ow_textbox_dtor(rec, 6u, 0x527184u, 0x526D5Cu, &d171_ops);
    expect_i("tb171 array calls", d171_n, 2);
    expect_i("tb171 array fn0", (int32_t)d171_fn[0], 0x4D91F8);
    expect_i("tb171 array fn0 edx", (int32_t)d171_edx[0], 0x526D5C);
    expect_i("tb171 array fn1", (int32_t)d171_fn[1], 0x4D9218);
    expect_i("tb171 array fn1 eax", (int32_t)d171_eax[1], (int32_t)0xBB000002u);
    expect_i("tb171 array fn1 edx", (int32_t)d171_edx[1], (int32_t)0xAA000001u);
    expect_i("tb171 array no vtable stamp", (int32_t)get32(rec, 0xD8), 0x12345678);
    expect_i("tb171 array ret eax", (int32_t)(uint32_t)r, (int32_t)(uintptr_t)rec);
    expect_i("tb171 array ret edx", (int32_t)(uint32_t)(r >> 32), (int32_t)0xCC000003u);

    /* Textbox dtor: flags=0 vs flags=2, separate pic passes owner in EDX */
    memset(rec, 0, sizeof rec);
    psf_w32(picSep, 0x34, (uint32_t)(uintptr_t)vtSep);
    psf_w32(rec, 0x374, (uint32_t)(uintptr_t)picSep);
    psf_w32(rec, 0x378, 0x42u);
    psf_w32(rec, 0x354 + 0x0C, (uint32_t)(uintptr_t)picA);
    d171_n = 0;
    r = ow_textbox_dtor(rec, 0u, 0x527184u, 0x526D5Cu, &d171_ops);
    expect_i("tb171 flags0 vtable", (int32_t)get32(rec, 0xD8), 0x527184);
    expect_i("tb171 flags0 calls", d171_n, 2);
    expect_i("tb171 sep +8 edx is owner", (int32_t)d171_edx[0], 0x42);
    expect_i("tb171 sep +0 fn", (int32_t)d171_fn[1], 0x3000);
    expect_i("tb171 flags0 ret eax", (int32_t)(uint32_t)r, (int32_t)(uintptr_t)rec);
    expect_i("tb171 flags0 ret edx", (int32_t)(uint32_t)(r >> 32), (int32_t)(uintptr_t)picA);

    d171_n = 0;
    r = ow_textbox_dtor(rec, 2u, 0x527184u, 0x526D5Cu, &d171_ops);
    expect_i("tb171 flags2 calls", d171_n, 3);
    expect_i("tb171 flags2 delete va", (int32_t)d171_fn[2], 0x4D9220);
    expect_i("tb171 flags2 delete eax", (int32_t)d171_eax[2], (int32_t)(uintptr_t)rec);
    expect_i("tb171 flags2 delete edx", (int32_t)d171_edx[2], (int32_t)(uintptr_t)picA);
    expect_i("tb171 flags2 ret eax", (int32_t)(uint32_t)r, (int32_t)(uintptr_t)rec);
    expect_i("tb171 flags2 ret edx", (int32_t)(uint32_t)(r >> 32), (int32_t)0xEE000005u);

    /* Textbox dtor: defensive guard skips null +0x374 even when +0x378 != 0,
     * still stamping vtable and dropping owned common pictures. */
    memset(rec, 0, sizeof rec);
    psf_w32(picA, 0x34, (uint32_t)(uintptr_t)vtA);
    psf_w32(rec, 0x374, 0u);
    psf_w32(rec, 0x378, 0x42u);
    psf_w32(rec, 0x354 + 0x0C, (uint32_t)(uintptr_t)picA);
    psf_w32(rec, 0x354 + 0x1C, 1u);
    d171_n = 0;
    d171_zero_slot = NULL;
    d171_swap_slot_pic = NULL;
    r = ow_textbox_dtor(rec, 0u, 0x527184u, 0x526D5Cu, &d171_ops);
    expect_i("tb171 null-pic vtable", (int32_t)get32(rec, 0xD8), 0x527184);
    expect_i("tb171 null-pic calls", d171_n, 2);
    expect_i("tb171 null-pic common +8 fn", (int32_t)d171_fn[0], 0x1008);
    expect_i("tb171 null-pic common +8 eax", (int32_t)d171_eax[0], (int32_t)(uintptr_t)picA);
    expect_i("tb171 null-pic common +0 fn", (int32_t)d171_fn[1], 0x1000);
    expect_i("tb171 null-pic ret eax", (int32_t)(uint32_t)r, (int32_t)(uintptr_t)rec);
    expect_i("tb171 null-pic ret edx", (int32_t)(uint32_t)(r >> 32), 0x77000001);
}

static int sb171_n;
static uint32_t sb171_vas[8];
static ow_cb_args sb171_args[8];

static int32_t sb171_call(uint32_t va, ow_cb_args *a)
{
    int i = sb171_n++;
    if (i < 8) {
        sb171_vas[i] = va;
        sb171_args[i] = *a;
    }
    return 0;
}

static void sbsetup171_cases(void)
{
    static uint8_t lv_rec[0xC4470];
    static uint8_t child[0x280];
    static const ow_spt_ctor_ops ops = { sb171_call, NULL };
    uint8_t *ret;

    /* Listbox (0x44A708) */
    memset(lv_rec, 0, 0x142B0);
    memset(child, 0, sizeof child);
    psf_w32(lv_rec, 0x00, 0x123456u);
    psf_w32(lv_rec, 0x14, 180u);
    psf_w32(lv_rec, 0x14224, 50u);  /* top */
    psf_w32(lv_rec, 0x14228, 300u); /* right */
    psf_w32(lv_rec, 0x142A8, (uint32_t)(uintptr_t)child);
    psf_w32(child, 0x244, 24u);     /* width */
    sb171_n = 0;
    ret = ow_listbox_scrollbar_setup(lv_rec, &ops);
    expect_i("lb_sb ret", ret == child, 1);
    expect_i("lb_sb calls", sb171_n, 3);
    expect_i("lb_sb va0", (int32_t)sb171_vas[0], 0x48AD24);
    expect_i("lb_sb va0 edx", sb171_args[0].edx, 1);
    expect_i("lb_sb va1", (int32_t)sb171_vas[1], 0x490DB0);
    expect_i("lb_sb rect x", sb171_args[1].edx, 276);
    expect_i("lb_sb rect y", sb171_args[1].ebx, 50);
    expect_i("lb_sb rect w", sb171_args[1].ecx, 24);
    expect_i("lb_sb rect h", sb171_args[1].stack[0], 180);
    expect_i("lb_sb va2", (int32_t)sb171_vas[2], 0x48AB40);
    expect_i("lb_sb child+0", (int32_t)get32(child, 0), 0x123456);
    expect_i("lb_sb child+8", (int32_t)get32(child, 8), 276);
    expect_i("lb_sb child+C", (int32_t)get32(child, 0xC), 50);
    expect_i("lb_sb child+10", (int32_t)get32(child, 0x10), 24);
    expect_i("lb_sb child+14", (int32_t)get32(child, 0x14), 180);
    expect_i("lb_sb child+230", (int32_t)get32(child, 0x230), 1);

    /* Listview (0x44DF2C) */
    memset(child, 0, sizeof child);
    psf_w32(lv_rec, 0x00, 0x654321u);
    psf_w32(lv_rec, 0x14, 210u);
    psf_w32(lv_rec, 0xC43F0, 70u);  /* top */
    psf_w32(lv_rec, 0xC43F4, 420u); /* right */
    psf_w32(lv_rec, 0xC4464, (uint32_t)(uintptr_t)child);
    psf_w32(child, 0x244, 18u);
    sb171_n = 0;
    ret = ow_listview_scrollbar_setup(lv_rec, &ops);
    expect_i("lv_sb ret", ret == child, 1);
    expect_i("lv_sb calls", sb171_n, 3);
    expect_i("lv_sb rect x", sb171_args[1].edx, 402);
    expect_i("lv_sb rect y", sb171_args[1].ebx, 70);
    expect_i("lv_sb rect w", sb171_args[1].ecx, 18);
    expect_i("lv_sb rect h", sb171_args[1].stack[0], 210);
    expect_i("lv_sb child+0", (int32_t)get32(child, 0), 0x654321);
    expect_i("lv_sb child+230", (int32_t)get32(child, 0x230), 1);
}

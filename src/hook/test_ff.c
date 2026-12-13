/* Parity checks for the .ff archive cores against expectations derived
 * from the disassembly (stricmp 0x5000FB, bsearch 0x5057E5, ff_init
 * 0x4CD2DC, ff_open_entry 0x4CD5E8, ff_read 0x4CD760, ff_seek 0x4CD7C0,
 * ff_close 0x4CD534). Exit code is the number of failed checks. */
#include "owhook.h"
#include <stdio.h>
#include <string.h>

static int failures;

static void expect_i(const char *name, int32_t got, int32_t want)
{
    if (got != want) {
        printf("FAIL %-38s got %d want %d\n", name, (int)got, (int)want);
        failures++;
    } else {
        printf("ok   %-38s\n", name);
    }
}

static void expect_ptr(const char *name, const void *got, const void *want)
{
    if (got != want) {
        printf("FAIL %-38s got %p want %p\n", name, got, want);
        failures++;
    } else {
        printf("ok   %-38s\n", name);
    }
}

/* bsearch over plain ints, counting comparator calls */
static int cmp_calls;
static int32_t int_cmp(const void *key, const void *elem)
{
    cmp_calls++;
    return *(const int32_t *)key - *(const int32_t *)elem;
}

/* fake close ops recording their call sequence */
static char ops_log[8];
static int ops_len;
static const void *ops_args[8];
static void rec(char c, const void *a)
{
    ops_log[ops_len] = c;
    ops_args[ops_len] = a;
    ops_len++;
    ops_log[ops_len] = '\0';
}
static void op_unmap(const void *v) { rec('u', v); }
static void op_close(uintptr_t h) { rec('c', (const void *)(uintptr_t)h); }
static void op_free(void *p) { rec('f', p); }
static const ow_ff_close_ops test_ops = {op_unmap, op_close, op_free};

/* fake ff_open ops: an in-memory .ff image, mode switches per case */
static uint8_t image[4 + 4 * 44 + 64];
static ow_ff_slot fake_slots[8];
static int res_mode;      /* 0 not found, 1 found, 2 found but NULL view */
static int alloc_fail, mapping_fail, view_fail;
static uint32_t alloc_bytes;
static char attempts[512];

static const uint8_t *fake_resource(const char *path, int32_t *found)
{
    (void)path;
    *found = res_mode != 0;
    return res_mode == 1 ? image : NULL;
}
static uintptr_t fake_create_file(const char *path)
{
    strcat(attempts, path);
    strcat(attempts, "|");
    if (strcmp(path, "direct.ff") == 0 ||
        strcmp(path, "d1\\miss.ff") == 0)
        return 0x1111;
    return (uintptr_t)-1;
}
static uintptr_t fake_create_mapping(uintptr_t file)
{
    (void)file;
    return mapping_fail ? 0 : 0x2222;
}
static const uint8_t *fake_map_view(uintptr_t mapping)
{
    (void)mapping;
    return view_fail ? NULL : image;
}
static ow_ff_slot *fake_alloc(uint32_t bytes)
{
    alloc_bytes = bytes;
    if (alloc_fail)
        return NULL;
    memset(fake_slots, 0, sizeof fake_slots);
    return fake_slots;
}
static void fake_close_archive(ow_ff_archive *a)
{
    ow_ff_close(a, &test_ops);
}
static const ow_ff_open_ops fake_open_ops = {
    fake_resource, fake_create_file, fake_create_mapping,
    fake_map_view, fake_alloc, fake_close_archive
};
static struct {
    int32_t count;
    const char *dirs[3];
} fake_search = {2, {"d0", "d1", NULL}};

static void build_image(void)
{
    uint32_t *w = (uint32_t *)image;
    int i;
    memset(image, 0, sizeof image);
    w[0] = 4; /* entry count incl sentinel */
    for (i = 0; i < 4; i++)
        *(uint32_t *)(image + 4 + i * 44) = 180 + (uint32_t)i * 16;
    /* sentinel offset (data size) = 180 + 3*16 = 228 */
}

static void reset_open_case(ow_ff_archive *a)
{
    ow_ff_init(a);
    res_mode = 0;
    alloc_fail = mapping_fail = view_fail = 0;
    alloc_bytes = 0;
    attempts[0] = '\0';
    ops_len = 0;
    ops_log[0] = '\0';
    build_image();
}

/* a synthetic archive: three entries of 16 bytes each plus sentinel */
static uint8_t view_data[64];
static ow_ff_entry table[4];
static ow_ff_slot slots[3];
static ow_ff_archive arc;

static void set_entry(int i, uint32_t offset, const char *name)
{
    table[i].offset = offset;
    memset(table[i].name, 0, sizeof table[i].name);
    strcpy(table[i].name, name);
}

static void build_archive(void)
{
    int i;
    for (i = 0; i < 64; i++)
        view_data[i] = (uint8_t)(i * 3 + 1);
    set_entry(0, 0, "a.txt");
    set_entry(1, 16, "B.bin");
    set_entry(2, 32, "c.dat");
    set_entry(3, 48, ""); /* sentinel */
    memset(&arc, 0xAB, sizeof arc);
    memset(slots, 0, sizeof slots);
    arc.pin_count = 0;
    arc.file_handle = 0;
    arc.mapping_handle = 0;
    arc.table = table;
    arc.view = view_data;
    arc.count = 4; /* includes sentinel, as in the .ff header */
    arc.slots = slots;
    arc.max_slots = 3;
}

/* batch 172: file_size fake ops */
static int fs172_open_n, fs172_ffclose_n, fs172_osclose_n;
static int32_t fs172_ret_handle;
static uint32_t fs172_ret_size;
static const char *fs172_last_path;
static int32_t fs172_last_ebx, fs172_last_ecx, fs172_last_s0;
static uintptr_t fs172_last_ff_arc, fs172_last_closed_h;

static int32_t fs172_call_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4CE158u) {
        fs172_open_n++;
        fs172_last_path = (const char *)(uintptr_t)(uint32_t)a->eax;
        fs172_last_ebx = a->ebx;
        fs172_last_ecx = a->ecx;
        fs172_last_s0 = a->stack[0];
        if (fs172_ret_handle != -1) {
            uint32_t *out = (uint32_t *)(uintptr_t)(uint32_t)a->edx;
            *out = fs172_ret_size;
        }
        return fs172_ret_handle;
    }
    if (va == 0x4CD6CCu) {
        fs172_ffclose_n++;
        fs172_last_ff_arc = (uintptr_t)(uint32_t)a->eax;
        fs172_last_closed_h = (uintptr_t)(uint32_t)a->edx;
        return 1;
    }
    return 0;
}

static void fs172_close_handle(uintptr_t handle)
{
    fs172_osclose_n++;
    fs172_last_closed_h = handle;
}

static const ow_file_size_ops fs172_ops = {
    fs172_call_regs, fs172_close_handle
};

int main(void)
{
    /* layout: the hook build talks to the game's structs directly */
    expect_i("sizeof entry", (int32_t)sizeof(ow_ff_entry), 44);
    expect_i("sizeof slot", (int32_t)sizeof(ow_ff_slot), 16);
    expect_i("offsetof pin_count",
             (int32_t)((char *)&arc.pin_count - (char *)&arc), 0x12C);
    expect_i("offsetof file_handle",
             (int32_t)((char *)&arc.file_handle - (char *)&arc), 0x130);
    expect_i("offsetof count",
             (int32_t)((char *)&arc.count - (char *)&arc), 0x140);
    expect_i("offsetof data_size",
             (int32_t)((char *)&arc.data_size - (char *)&arc), 0x14C);

    /* stricmp: unsigned folded bytes, a-side minus b-side */
    expect_i("stricmp equal case", ow_ff_stricmp("AbC", "aBc"), 0);
    expect_i("stricmp prefix", ow_ff_stricmp("ab", "abc"), 0 - 'c');
    expect_i("stricmp b after a", ow_ff_stricmp("b", "A"), 'b' - 'a');
    expect_i("stricmp bracket not folded", ow_ff_stricmp("[", "a"), '[' - 'a');
    expect_i("stricmp high byte", ow_ff_stricmp("\xc0", "a"), 0xC0 - 'a');
    expect_i("stricmp empty", ow_ff_stricmp("", ""), 0);
    expect_i("stricmp z vs a", ow_ff_stricmp("Z", "a"), 'z' - 'a');

    /* bsearch: hi is the last candidate, mid by element count */
    {
        static const int32_t vals[5] = {10, 20, 20, 20, 30};
        static const int32_t one[1] = {7};
        int32_t key;
        key = 7;
        cmp_calls = 0;
        expect_ptr("bsearch num 0",
                   ow_ff_bsearch(&key, vals, 0, 4, int_cmp), NULL);
        expect_i("bsearch num 0 no cmps", cmp_calls, 0);
        expect_ptr("bsearch single hit",
                   ow_ff_bsearch(&key, one, 1, 4, int_cmp), &one[0]);
        key = 8;
        expect_ptr("bsearch single miss",
                   ow_ff_bsearch(&key, one, 1, 4, int_cmp), NULL);
        key = 10;
        expect_ptr("bsearch first",
                   ow_ff_bsearch(&key, vals, 5, 4, int_cmp), &vals[0]);
        key = 30;
        expect_ptr("bsearch last",
                   ow_ff_bsearch(&key, vals, 5, 4, int_cmp), &vals[4]);
        key = 20; /* mid index (4 >> 1) = 2 lands a duplicate */
        expect_ptr("bsearch duplicate lands mid",
                   ow_ff_bsearch(&key, vals, 5, 4, int_cmp), &vals[2]);
        key = 15;
        expect_ptr("bsearch miss between",
                   ow_ff_bsearch(&key, vals, 5, 4, int_cmp), NULL);
        key = 99;
        expect_ptr("bsearch miss above",
                   ow_ff_bsearch(&key, vals, 5, 4, int_cmp), NULL);
        key = 1;
        expect_ptr("bsearch miss below",
                   ow_ff_bsearch(&key, vals, 5, 4, int_cmp), NULL);
    }

    /* ff_init: the nine fields zero, path area untouched */
    {
        memset(&arc, 0xAB, sizeof arc);
        ow_ff_init(&arc);
        expect_i("init pin_count", (int32_t)arc.pin_count, 0);
        expect_i("init file_handle", (int32_t)arc.file_handle, 0);
        expect_i("init count", (int32_t)arc.count, 0);
        expect_i("init max_slots", (int32_t)arc.max_slots, 0);
        expect_i("init data_size", (int32_t)arc.data_size, 0);
        expect_ptr("init table", arc.table, NULL);
        expect_ptr("init slots", arc.slots, NULL);
        expect_i("init path untouched", arc.path[0], 0xAB);
    }

    /* ff_open_entry: case-insensitive, first free slot, no de-dup */
    {
        ow_ff_slot *s0, *s1, *s2, *s3;
        build_archive();
        s0 = ow_ff_open_entry(&arc, "b.BIN");
        expect_ptr("open b.BIN slot 0", s0, &slots[0]);
        expect_i("open cursor", (int32_t)(s0 ? s0->cursor : 0), 16);
        expect_i("open size", (int32_t)(s0 ? s0->size : 0), 16);
        expect_ptr("open entry", s0 ? (const void *)s0->entry : NULL, &table[1]);
        s1 = ow_ff_open_entry(&arc, "B.bin"); /* duplicate: another slot */
        expect_ptr("open dup slot 1", s1, &slots[1]);
        s2 = ow_ff_open_entry(&arc, "c.dat");
        expect_ptr("open c.dat slot 2", s2, &slots[2]);
        s3 = ow_ff_open_entry(&arc, "a.txt"); /* slots full */
        expect_ptr("open full NULL", s3, NULL);
        expect_ptr("open missing NULL",
                   ow_ff_open_entry(&arc, "nope.zzz"), NULL);
        expect_ptr("open greater than all NULL",
                   ow_ff_open_entry(&arc, "zzz"), NULL);
        expect_ptr("open empty NULL", ow_ff_open_entry(&arc, ""), NULL);
        expect_ptr("open null name NULL", ow_ff_open_entry(&arc, NULL), NULL);
        /* last real entry's size comes from the sentinel offset */
        expect_i("open c.dat size", (int32_t)(s2 ? s2->size : 0), 16);
    }

    /* ff_read: all-or-nothing, strict end bound via next offset */
    {
        ow_ff_slot *s;
        uint8_t buf[20];
        build_archive();
        s = ow_ff_open_entry(&arc, "a.txt"); /* offsets 0..16 */
        memset(buf, 0, sizeof buf);
        expect_i("read 4", (int32_t)ow_ff_read(&arc, s, buf, 4), 4);
        expect_i("read cursor", (int32_t)s->cursor, 4);
        expect_i("read bytes", buf[3], view_data[3]);
        expect_i("read exact to end", (int32_t)ow_ff_read(&arc, s, buf, 12), 12);
        expect_i("read at end", (int32_t)s->cursor, 16);
        expect_i("read past end by 0", (int32_t)ow_ff_read(&arc, s, buf, 0), 0);
        expect_i("read 0 keeps cursor", (int32_t)s->cursor, 16);
        expect_i("read overrun", (int32_t)ow_ff_read(&arc, s, buf, 1), 0);
        expect_i("overrun keeps cursor", (int32_t)s->cursor, 16);
        expect_i("read negative", (int32_t)ow_ff_read(&arc, s, buf, -3), 0);
        expect_i("read null handle", (int32_t)ow_ff_read(&arc, NULL, buf, 1), 0);
        s->in_use = 2;
        expect_i("read in_use 2", (int32_t)ow_ff_read(&arc, s, buf, 1), 0);
        s->in_use = 0;
        expect_i("read in_use 0", (int32_t)ow_ff_read(&arc, s, buf, 1), 0);
    }

    /* ff_seek: returns entry-relative; whence 2 offset 0 lands on end */
    {
        ow_ff_slot *s;
        build_archive();
        s = ow_ff_open_entry(&arc, "B.bin"); /* offsets 16..32, size 16 */
        expect_i("seek set 15", ow_ff_seek(s, 15, 0), 15);
        expect_i("seek cursor abs", (int32_t)s->cursor, 31);
        expect_i("seek set size fails", ow_ff_seek(s, 16, 0), -1);
        expect_i("seek fail keeps cursor", (int32_t)s->cursor, 31);
        expect_i("seek set neg", ow_ff_seek(s, -1, 0), -1);
        expect_i("seek end 0", ow_ff_seek(s, 0, 2), 16);
        expect_i("seek end cursor", (int32_t)s->cursor, 32);
        expect_i("seek end 16 fails", ow_ff_seek(s, 16, 2), -1);
        expect_i("seek end 15", ow_ff_seek(s, 15, 2), 1);
        expect_i("seek cur +5", ow_ff_seek(s, 5, 1), 6);
        expect_i("seek cur to end fails", ow_ff_seek(s, 10, 1), -1);
        expect_i("seek cur -6 to start", ow_ff_seek(s, -6, 1), 0);
        expect_i("seek cur before start", ow_ff_seek(s, -1, 1), -1);
        expect_i("seek whence 3", ow_ff_seek(s, 0, 3), -1);
        expect_i("seek whence -1", ow_ff_seek(s, 0, -1), -1);
        expect_i("seek null handle", ow_ff_seek(NULL, 0, 0), -1);
        s->in_use = 0;
        expect_i("seek in_use 0", ow_ff_seek(s, 0, 0), -1);
        /* end-landed slot reads nothing more */
        s->in_use = 1;
        ow_ff_seek(s, 0, 2);
        {
            uint8_t b1;
            expect_i("read 1 at end", (int32_t)ow_ff_read(&arc, s, &b1, 1), 0);
        }
    }

    /* ff_close: pin gate, op order, which fields clear */
    {
        build_archive();
        arc.file_handle = 0x1111;
        arc.mapping_handle = 0x2222;
        arc.data_size = 7;
        arc.pin_count = 1;
        ops_len = 0;
        ops_log[0] = '\0';
        ow_ff_close(&arc, &test_ops);
        expect_i("close pinned: no ops", ops_len, 0);
        expect_i("close pinned: count kept", (int32_t)arc.count, 4);
        arc.pin_count = 0;
        ow_ff_close(&arc, &test_ops);
        expect_i("close ops sequence", strcmp(ops_log, "uccf"), 0);
        expect_ptr("close unmap arg", ops_args[0], view_data);
        expect_ptr("close mapping arg", ops_args[1], (const void *)(uintptr_t)0x2222);
        expect_ptr("close file arg", ops_args[2], (const void *)(uintptr_t)0x1111);
        expect_ptr("close free arg", ops_args[3], slots);
        expect_i("close file zeroed", (int32_t)arc.file_handle, 0);
        expect_i("close mapping zeroed", (int32_t)arc.mapping_handle, 0);
        expect_i("close count zeroed", (int32_t)arc.count, 0);
        expect_i("close max_slots zeroed", (int32_t)arc.max_slots, 0);
        expect_ptr("close view zeroed", arc.view, NULL);
        expect_ptr("close table zeroed", arc.table, NULL);
        expect_ptr("close slots zeroed", arc.slots, NULL);
        expect_i("close data_size kept", (int32_t)arc.data_size, 7);
        /* close_wrap returns the archive pointer unchanged */
        build_archive();
        arc.file_handle = 0x1111;
        arc.mapping_handle = 0x2222;
        ops_len = 0;
        ops_log[0] = '\0';
        expect_ptr("close_wrap returns arc",
                   ow_ff_close_wrap(&arc, &test_ops), &arc);
        expect_i("close_wrap closed", (int32_t)arc.file_handle, 0);
    }
    /* ff_close_entry / ff_tell */
    {
        ow_ff_slot *s;
        uint8_t buf[4];
        build_archive();
        s = ow_ff_open_entry(&arc, "B.bin");
        ow_ff_read(&arc, s, buf, 4);
        expect_i("tell after read 4", ow_ff_tell(s), 4);
        expect_i("close_entry ok", ow_ff_close_entry(s), 1);
        expect_i("close_entry frees slot", s->in_use, 0);
        expect_i("close_entry again", ow_ff_close_entry(s), 0);
        expect_i("tell closed", ow_ff_tell(s), -1);
        expect_i("close_entry null", ow_ff_close_entry(NULL), 0);
        expect_i("tell null", ow_ff_tell(NULL), -1);
        s->in_use = 2;
        expect_i("close_entry in_use 2", ow_ff_close_entry(s), 0);
        expect_i("close_entry leaves 2", s->in_use, 2);
        /* a freed slot is the next one handed out */
        build_archive();
        s = ow_ff_open_entry(&arc, "a.txt");
        ow_ff_open_entry(&arc, "B.bin");
        ow_ff_close_entry(s);
        expect_ptr("reopen reuses slot 0",
                   ow_ff_open_entry(&arc, "c.dat"), &slots[0]);
    }

    /* ff_get_ptr / ff_release_ptr: pin counting and the loose bound
     * (offset+size vs the next entry's absolute offset, cursor ignored) */
    {
        ow_ff_slot *s;
        build_archive();
        s = ow_ff_open_entry(&arc, "B.bin"); /* offsets 16..32 */
        expect_ptr("get_ptr base", ow_ff_get_ptr(&arc, s, 0, 16),
                   view_data + 16);
        expect_i("get_ptr pins", (int32_t)arc.pin_count, 1);
        expect_ptr("get_ptr offset", ow_ff_get_ptr(&arc, s, 2, 4),
                   view_data + 18);
        expect_i("get_ptr pins 2", (int32_t)arc.pin_count, 2);
        expect_i("release ok", ow_ff_release_ptr(&arc, s, 2, 4), 1);
        expect_i("release unpins", (int32_t)arc.pin_count, 1);
        expect_ptr("get_ptr neg size", ow_ff_get_ptr(&arc, s, 0, -1), NULL);
        expect_i("neg size no pin", (int32_t)arc.pin_count, 1);
        expect_ptr("get_ptr bound 33>32", ow_ff_get_ptr(&arc, s, 0, 33), NULL);
        expect_i("release bound fail", ow_ff_release_ptr(&arc, s, 0, 33), 0);
        expect_i("release neg size", ow_ff_release_ptr(&arc, s, 0, -2), 0);
        /* loose bound pinned: cursor at rel 15, 16 bytes would run past
         * the entry, but 0+16 <= 32 (absolute next) still passes */
        ow_ff_seek(s, 15, 0);
        expect_ptr("get_ptr loose bound", ow_ff_get_ptr(&arc, s, 0, 16),
                   view_data + 31);
        expect_i("loose get pins", (int32_t)arc.pin_count, 2);
        ow_ff_release_ptr(&arc, s, 0, 16);
        ow_ff_release_ptr(&arc, s, 0, 16);
        expect_i("pins drained", (int32_t)arc.pin_count, 0);
        expect_ptr("get_ptr null handle", ow_ff_get_ptr(&arc, NULL, 0, 1),
                   NULL);
        ow_ff_close_entry(s);
        expect_ptr("get_ptr closed", ow_ff_get_ptr(&arc, s, 0, 1), NULL);
        expect_i("release closed", ow_ff_release_ptr(&arc, s, 0, 1), 0);
    }

    /* path_join: exact fit passes, one over leaves dst untouched */
    {
        char dst[16];
        strcpy(dst, "SENTINEL!!!");
        /* "ab" + "\" + "cd" = 5 chars; size 6 fits (5 < 6) */
        expect_i("join fits", ow_path_join(dst, 6, "ab", "cd"), 0);
        expect_i("join text", strcmp(dst, "ab\\cd"), 0);
        strcpy(dst, "SENTINEL!!!");
        expect_i("join overflow", ow_path_join(dst, 5, "ab", "cd"), 1);
        expect_i("join overflow untouched", strcmp(dst, "SENTINEL!!!"), 0);
        expect_i("join empty dir", ow_path_join(dst, 16, "", "x"), 0);
        expect_i("join empty dir text", strcmp(dst, "\\x"), 0);
    }

    /* ff_open branches over fake ops */
    {
        ow_ff_archive a;
        reset_open_case(&a);
        expect_i("open direct", ow_ff_open(&a, "direct.ff", 3,
                 &fake_open_ops, (const ow_ff_search_dirs *)&fake_search), 1);
        expect_i("open direct count", (int32_t)a.count, 4);
        expect_ptr("open direct table", a.table,
                   (const ow_ff_entry *)(image + 4));
        expect_i("open direct data_size", (int32_t)a.data_size, 228);
        expect_i("open alloc bytes", (int32_t)alloc_bytes, 48);
        expect_i("open max_slots", (int32_t)a.max_slots, 3);
        expect_i("open path copied", strcmp((const char *)a.path, "direct.ff"), 0);
        expect_i("open attempts", strcmp(attempts, "direct.ff|"), 0);

        reset_open_case(&a);
        alloc_fail = 1;
        expect_i("open alloc fail", ow_ff_open(&a, "direct.ff", 3,
                 &fake_open_ops, (const ow_ff_search_dirs *)&fake_search), 0);
        expect_i("alloc fail no attempts", (int32_t)strlen(attempts), 0);
        expect_i("alloc fail max_slots 0", (int32_t)a.max_slots, 0);

        reset_open_case(&a);
        res_mode = 1;
        expect_i("open resource", ow_ff_open(&a, "res.ff", 2,
                 &fake_open_ops, (const ow_ff_search_dirs *)&fake_search), 1);
        expect_i("resource no file attempts", (int32_t)strlen(attempts), 0);
        expect_i("resource file handle 0", (int32_t)a.file_handle, 0);
        expect_i("resource count", (int32_t)a.count, 4);

        reset_open_case(&a);
        res_mode = 2; /* resource exists but locks to NULL: no fallback */
        expect_i("open resource null", ow_ff_open(&a, "res.ff", 2,
                 &fake_open_ops, (const ow_ff_search_dirs *)&fake_search), 0);
        expect_i("resource null no attempts", (int32_t)strlen(attempts), 0);
        expect_i("resource null freed slots", strcmp(ops_log, "f"), 0);

        reset_open_case(&a);
        expect_i("open via search", ow_ff_open(&a, "miss.ff", 1,
                 &fake_open_ops, (const ow_ff_search_dirs *)&fake_search), 1);
        expect_i("search attempts",
                 strcmp(attempts, "miss.ff|d0\\miss.ff|d1\\miss.ff|"), 0);

        reset_open_case(&a);
        expect_i("open all miss", ow_ff_open(&a, "nope.ff", 1,
                 &fake_open_ops, (const ow_ff_search_dirs *)&fake_search), 0);
        expect_i("all miss attempts",
                 strcmp(attempts, "nope.ff|d0\\nope.ff|d1\\nope.ff|"), 0);
        expect_i("all miss handle 0", (int32_t)a.file_handle, 0);
        expect_i("all miss count 0", (int32_t)a.count, 0);

        reset_open_case(&a);
        mapping_fail = 1;
        expect_i("open mapping fail", ow_ff_open(&a, "direct.ff", 1,
                 &fake_open_ops, (const ow_ff_search_dirs *)&fake_search), 0);
        expect_i("mapping fail close seq", strcmp(ops_log, "cf"), 0);

        reset_open_case(&a);
        view_fail = 1;
        expect_i("open view fail", ow_ff_open(&a, "direct.ff", 1,
                 &fake_open_ops, (const ow_ff_search_dirs *)&fake_search), 0);
        expect_i("view fail close seq", strcmp(ops_log, "ccf"), 0);

        /* reopening a live archive closes it first, pin notwithstanding */
        reset_open_case(&a);
        ow_ff_open(&a, "direct.ff", 2, &fake_open_ops,
                   (const ow_ff_search_dirs *)&fake_search);
        a.pin_count = 3;
        ops_len = 0;
        ops_log[0] = '\0';
        expect_i("reopen", ow_ff_open(&a, "direct.ff", 2, &fake_open_ops,
                 (const ow_ff_search_dirs *)&fake_search), 1);
        expect_i("reopen unmapped first", ops_log[0], 'u');
        expect_i("reopen pin cleared", (int32_t)a.pin_count, 0);
    }

    /* shell archive wrappers over fake globals */
    {
        ow_ff_archive shell, other;
        ow_ff_archive *current = NULL;
        uint32_t flag = 0;

        reset_open_case(&shell);
        ow_ff_init(&other);
        ow_ff_set_current(&current, &flag, &other);
        expect_ptr("set_current ptr", current, &other);
        expect_i("set_current flag", (int32_t)flag, 1);

        flag = 0;
        expect_i("open_shell ok",
                 ow_ff_open_shell_archive(&shell, &current, &flag,
                     "direct.ff", 2, &fake_open_ops,
                     (const ow_ff_search_dirs *)&fake_search), 1);
        expect_ptr("open_shell current", current, &shell);
        expect_i("open_shell flag", (int32_t)flag, 1);
        expect_i("open_shell count", (int32_t)shell.count, 4);

        /* current is set even when the open fails (transcribed) */
        reset_open_case(&shell);
        current = NULL;
        flag = 0;
        expect_i("open_shell miss",
                 ow_ff_open_shell_archive(&shell, &current, &flag,
                     "nope.ff", 2, &fake_open_ops,
                     (const ow_ff_search_dirs *)&fake_search), 0);
        expect_ptr("open_shell miss current", current, &shell);
        expect_i("open_shell miss flag", (int32_t)flag, 1);

        reset_open_case(&shell);
        ow_ff_open_shell_archive(&shell, &current, &flag, "direct.ff", 2,
                                 &fake_open_ops,
                                 (const ow_ff_search_dirs *)&fake_search);
        flag = 0;
        ow_ff_close_shell_archive(&shell, &current, &flag, &test_ops);
        expect_ptr("close_shell current null", current, NULL);
        expect_i("close_shell flag still 1", (int32_t)flag, 1);
        expect_i("close_shell count 0", (int32_t)shell.count, 0);
    }

    {
        /* view present but mapping absent: no unmap (disasm checks
         * mapping first) */
        build_archive();
        arc.mapping_handle = 0;
        ops_len = 0;
        ops_log[0] = '\0';
        ow_ff_close(&arc, &test_ops);
        expect_i("close no mapping: free only", strcmp(ops_log, "f"), 0);
    }

    /* batch 107: file_set_buffer */
    {
        ow_file_buffer_globals g;
        int32_t bslot = 0, sslot = 0;
        g.buffer_slot = &bslot;
        g.size_slot = &sslot;
        expect_i("set_buffer ret",
                 ow_file_set_buffer(0x123400, 4096, &g), 0x123400);
        expect_i("set_buffer buf", bslot, 0x123400);
        expect_i("set_buffer size", sslot, 4096);
    }

    /* batch 172: file_size (0x4CE674) */
    {
        int dummy_arc = 0;
        void *cur = &dummy_arc;
        int32_t flag = 1;

        fs172_open_n = fs172_ffclose_n = fs172_osclose_n = 0;
        fs172_ret_handle = -1;
        fs172_ret_size = 999u;
        expect_i("file_size miss ret",
                 (int32_t)ow_file_size("missing.dat", &cur, &flag, &fs172_ops),
                 0);
        expect_i("file_size miss open", fs172_open_n, 1);
        expect_i("file_size miss no ffclose", fs172_ffclose_n, 0);
        expect_i("file_size miss no osclose", fs172_osclose_n, 0);
        expect_i("file_size open path", strcmp(fs172_last_path, "missing.dat"), 0);
        expect_i("file_size open ebx", fs172_last_ebx, 0);
        expect_i("file_size open ecx", fs172_last_ecx, 1);
        expect_i("file_size open s0", fs172_last_s0, 0);

        fs172_open_n = fs172_ffclose_n = fs172_osclose_n = 0;
        fs172_ret_handle = 7;
        fs172_ret_size = 12345u;
        expect_i("file_size ff ret",
                 (int32_t)ow_file_size("packed.dat", &cur, &flag, &fs172_ops),
                 12345);
        expect_i("file_size ff closed", fs172_ffclose_n, 1);
        expect_i("file_size ff no osclose", fs172_osclose_n, 0);
        expect_ptr("file_size ff arc", (void *)fs172_last_ff_arc, &dummy_arc);
        expect_i("file_size ff handle", (int32_t)fs172_last_closed_h, 7);

        flag = 0;
        fs172_ffclose_n = fs172_osclose_n = 0;
        fs172_ret_handle = 0x55;
        fs172_ret_size = 6789u;
        expect_i("file_size os flag0 ret",
                 (int32_t)ow_file_size("loose.dat", &cur, &flag, &fs172_ops),
                 6789);
        expect_i("file_size os flag0 no ffclose", fs172_ffclose_n, 0);
        expect_i("file_size os flag0 osclose", fs172_osclose_n, 1);
        expect_i("file_size os flag0 handle", (int32_t)fs172_last_closed_h, 0x55);

        cur = NULL;
        flag = 1;
        fs172_ffclose_n = fs172_osclose_n = 0;
        fs172_ret_handle = 0x77;
        fs172_ret_size = 42u;
        expect_i("file_size os nullcur ret",
                 (int32_t)ow_file_size("loose2.dat", &cur, &flag, &fs172_ops),
                 42);
        expect_i("file_size os nullcur no ffclose", fs172_ffclose_n, 0);
        expect_i("file_size os nullcur osclose", fs172_osclose_n, 1);
        expect_i("file_size os nullcur handle", (int32_t)fs172_last_closed_h, 0x77);
    }

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

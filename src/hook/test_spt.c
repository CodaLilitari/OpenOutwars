/* Parity checks for spt_keyword_id (0x4936A0) over a synthetic copy of
 * the game's keyword table layout (87 x 81-byte entries: id byte, then
 * name). Entry names/ids below are the real table's, read from the exe
 * at 0x52A040. Exit code is the number of failed checks. */
#include "owhook.h"
#include <stdio.h>
#include <string.h>

static int failures;

static uint32_t get32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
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

int main(int argc, char **argv)
{
    int i;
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

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

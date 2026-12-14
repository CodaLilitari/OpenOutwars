/* Parity checks for the Watcom CRT clones (strcmp 0x4CEF20, strrchr
 * 0x4CEEFB, strncpy 0x5000D6, strnicmp 0x500AE9) against their exact
 * documented results. Exit code is the number of failed checks. */
#include "owhook.h"
#include <stdio.h>
#include <string.h>

static int failures;

static void expect_i(const char *name, int32_t got, int32_t want)
{
    if (got != want) {
        printf("FAIL %-30s got %d want %d\n", name, (int)got, (int)want);
        failures++;
    } else {
        printf("ok   %-30s\n", name);
    }
}

static void expect_p(const char *name, const void *got, const void *want)
{
    if (got != want) {
        printf("FAIL %-30s got %p want %p\n", name, got, want);
        failures++;
    } else {
        printf("ok   %-30s\n", name);
    }
}

int main(void)
{
    /* strcmp: exactly -1/0/1 by first differing unsigned byte */
    expect_i("strcmp equal", ow_strcmp("abc", "abc"), 0);
    expect_i("strcmp same ptr", ow_strcmp("abc", "abc"), 0);
    expect_i("strcmp less", ow_strcmp("abc", "abd"), -1);
    expect_i("strcmp greater", ow_strcmp("abd", "abc"), 1);
    expect_i("strcmp prefix less", ow_strcmp("ab", "abc"), -1);
    expect_i("strcmp prefix greater", ow_strcmp("abc", "ab"), 1);
    expect_i("strcmp empty both", ow_strcmp("", ""), 0);
    expect_i("strcmp empty less", ow_strcmp("", "a"), -1);
    expect_i("strcmp high byte", ow_strcmp("\xff", "a"), 1);
    expect_i("strcmp case", ow_strcmp("Z", "a"), -1); /* 'Z'(90) < 'a'(97) */
    expect_i("strcmp long equal",
             ow_strcmp("0123456789abcdef0123456789",
                       "0123456789abcdef0123456789"), 0);
    expect_i("strcmp long late diff",
             ow_strcmp("0123456789abcdef0123456789",
                       "0123456789abcdef0123456788"), 1);

    /* strrchr: last match, terminator included */
    {
        static const char *s = "a.b.c";
        expect_p("strrchr last dot", ow_strrchr(s, '.'), s + 3);
        expect_p("strrchr first char", ow_strrchr(s, 'a'), s);
        expect_p("strrchr miss", ow_strrchr(s, 'x'), NULL);
        expect_p("strrchr nul", ow_strrchr(s, 0), s + 5);
        expect_p("strrchr byte mask", ow_strrchr(s, '.' + 0x100), s + 3);
    }

    /* strncpy: copy + zero pad, returns dst */
    {
        char dst[8];
        memset(dst, 'X', sizeof dst);
        expect_p("strncpy ret", ow_strncpy(dst, "ab", 5), dst);
        expect_i("strncpy pad", memcmp(dst, "ab\0\0\0XXX", 8), 0);
        memset(dst, 'X', sizeof dst);
        ow_strncpy(dst, "abcdefgh", 3);
        expect_i("strncpy trunc no nul", memcmp(dst, "abcXXXXX", 8), 0);
        memset(dst, 'X', sizeof dst);
        ow_strncpy(dst, "abcdefgh", 0);
        expect_i("strncpy n0 untouched", memcmp(dst, "XXXXXXXX", 8), 0);
        memset(dst, 'X', sizeof dst);
        ow_strncpy(dst, "abcd", 4);
        expect_i("strncpy exact 4", memcmp(dst, "abcdXXXX", 8), 0);
        memset(dst, 'X', sizeof dst);
        ow_strncpy(dst, "", 3);
        expect_i("strncpy empty pad", memcmp(dst, "\0\0\0XXXXX", 8), 0);
    }

    {
        /* Watcom LCG from seed 1 (hand-computed sequence) */
        uint32_t seed = 1;
        expect_i("rand 1", ow_rand(&seed), 16838);
        expect_i("rand 2", ow_rand(&seed), 5758);
        expect_i("rand 3", ow_rand(&seed), 10113);
        expect_i("rand 4", ow_rand(&seed), 17515);
        expect_i("rand 5", ow_rand(&seed), 31051);
        expect_i("rand seed state", (int32_t)seed, (int32_t)0xF94BDF32u);
        ow_srand(&seed, 1);
        expect_i("rand reseed", ow_rand(&seed), 16838);
        expect_i("rand null", ow_rand(NULL), 0);
        ow_srand(NULL, 7); /* no-op, must not crash */
        expect_i("rand range", ow_rand(&seed) >= 0
                                 && ow_rand(&seed) <= 0x7FFF, 1);
    }

    /* batch 122: strnicmp folds A-Z only and returns the
     * folded byte difference */
    expect_i("strnicmp equal fold", ow_strnicmp("AbC", "aBc", 3), 0);
    expect_i("strnicmp n0", ow_strnicmp("abc", "xyz", 0), 0);
    expect_i("strnicmp cutoff", ow_strnicmp("abc", "abd", 2), 0);
    expect_i("strnicmp diff", ow_strnicmp("abc", "abd", 3), 'c' - 'd');
    expect_i("strnicmp diff fold", ow_strnicmp("aZ", "az", 2), 0);
    expect_i("strnicmp bracket no fold",
             ow_strnicmp("[", "{", 1), '[' - '{');
    expect_i("strnicmp high byte no fold",
             ow_strnicmp("\xc1", "\xe1", 1), 0xC1 - 0xE1);
    expect_i("strnicmp nul equal", ow_strnicmp("ab", "ab", 9), 0);
    expect_i("strnicmp a ended", ow_strnicmp("ab", "abc", 9), -'c');
    expect_i("strnicmp b ended", ow_strnicmp("abc", "ab", 9), 'c');
    expect_i("strnicmp neg n to nul", ow_strnicmp("aB", "Ab", -1), 0);
    expect_i("strnicmp neg n diff", ow_strnicmp("abx", "aby", -5),
             'x' - 'y');

    /* batch 120: rand_seed_ptr */
    {
        static uint8_t tbase[0x20];
        expect_i("seed ptr off",
                 (int32_t)((uintptr_t)ow_rand_seed_ptr(tbase) -
                           (uintptr_t)tbase), 0x0C);
        ow_srand(ow_rand_seed_ptr(tbase), 1);
        expect_i("seed ptr roundtrip",
                 ow_rand(ow_rand_seed_ptr(tbase)), 16838);
    }

    /* batch 176: crt_strstr (0x513A7C) */
    {
        static const char *h = "CD Audio Mixer CD";
        expect_p("strstr empty needle", ow_crt_strstr(h, ""), h);
        expect_p("strstr 1char hit", ow_crt_strstr(h, "A"), h + 3);
        expect_p("strstr 1char miss", ow_crt_strstr(h, "Z"), NULL);
        expect_p("strstr start hit", ow_crt_strstr(h, "CD"), h);
        expect_p("strstr mid hit", ow_crt_strstr(h, "Audio"), h + 3);
        expect_p("strstr tail hit", ow_crt_strstr(h, "Mixer CD"), h + 9);
        expect_p("strstr miss", ow_crt_strstr(h, "DVD"), NULL);
        expect_p("strstr needle longer", ow_crt_strstr("CD", "CDA"), NULL);
    }

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

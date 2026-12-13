/* Watcom C library clones the game links statically, transcribed from
 * the GOG exe where their exact result values differ from a textbook
 * implementation's latitude:
 *
 * - ow_strcmp (0x4CEF20) returns exactly -1, 0 or 1 (sbb/or al,1 after
 *   the first differing unsigned byte; its word-at-a-time scan finds
 *   the same byte a byte loop does), with a same-pointer shortcut.
 * - ow_strrchr (0x4CEEFB) also matches the terminating NUL.
 * - ow_strncpy (0x5000D6) copies then zero-pads to n, returns dst;
 *   n is an unsigned count (test/dec).
 * - ow_strnicmp (0x500AE9) folds A-Z only and returns the folded
 *   byte difference; see owhook.h. */
#include "owhook.h"
#include <string.h>

int32_t ow_strcmp(const char *a, const char *b)
{
    size_t i = 0;
    if (a == b)
        return 0;
    for (;;) {
        uint8_t ca = (uint8_t)a[i];
        uint8_t cb = (uint8_t)b[i];
        if (ca != cb)
            return ca < cb ? -1 : 1;
        if (ca == 0)
            return 0;
        i++;
    }
}

const char *ow_strrchr(const char *s, int32_t ch)
{
    const char *last = NULL;
    uint8_t want = (uint8_t)ch;
    for (;;) {
        uint8_t c = (uint8_t)*s;
        if (c == want)
            last = s;
        if (c == 0)
            return last;
        s++;
    }
}

char *ow_strncpy(char *dst, const char *src, uint32_t n)
{
    char *out = dst;
    while (n != 0) {
        char c = *src;
        if (c == '\0')
            break;
        src++;
        n--;
        *out++ = c;
    }
    while (n != 0) {
        n--;
        *out++ = '\0';
    }
    return dst;
}

static uint8_t strnicmp_fold(uint8_t c)
{
    if (c >= 0x41 && c <= 0x5A)
        return (uint8_t)(c + 0x20);
    return c;
}

int32_t ow_strnicmp(const char *a, const char *b, int32_t n)
{
    for (;;) {
        uint8_t ca, cb;
        if (n == 0)
            return 0;
        ca = strnicmp_fold((uint8_t)*a);
        cb = strnicmp_fold((uint8_t)*b);
        if (ca != cb)
            return (int32_t)ca - (int32_t)cb;
        if (cb == 0)
            return 0;
        a++;
        b++;
        n--;
    }
}

/* rand (0x4C65D9) / srand (0x4C65FD): the Watcom LCG over
 * the per-thread seed dword the caller resolves (the game
 * through 0x4C65CF); NULL seed yields 0 / no-op. */
int32_t ow_rand(uint32_t *seed)
{
    if (seed == NULL)
        return 0;
    *seed = *seed * 0x41C64E6Du + 0x3039u;
    return (int32_t)((*seed >> 16) & 0x7FFFu);
}

void ow_srand(uint32_t *seed, uint32_t value)
{
    if (seed != NULL)
        *seed = value;
}

/* rand_seed_ptr (0x4C65CF): thread base + 0x0C. */
uint32_t *ow_rand_seed_ptr(void *thread_base)
{
    return (uint32_t *)((uint8_t *)thread_base + 0x0C);
}

/* crt_strstr (0x513A7C): standard substring search matching Watcom's
 * strstr (empty needle returns haystack, single-byte fast path, else scan). */
const char *ow_crt_strstr(const char *haystack, const char *needle)
{
    size_t nlen;
    if (needle[0] == '\0')
        return haystack;
    if (needle[1] == '\0') {
        char ch = needle[0];
        const char *p = haystack;
        for (;;) {
            if (*p == ch)
                return p;
            if (*p == '\0')
                return NULL;
            p++;
        }
    }
    nlen = strlen(needle);
    {
        size_t hlen = strlen(haystack);
        const char *p = haystack;
        const char *end = haystack + hlen;
        while ((size_t)(end - p) >= nlen) {
            const char *m = (const char *)memchr(p, (unsigned char)needle[0],
                                                 (size_t)(end - p));
            if (m == NULL || (size_t)(end - m) < nlen)
                return NULL;
            if (memcmp(m, needle, nlen) == 0)
                return m;
            p = m + 1;
        }
    }
    return NULL;
}

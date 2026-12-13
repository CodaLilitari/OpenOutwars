#ifndef OW_PHASE3_TEST_H
#define OW_PHASE3_TEST_H

#include <inttypes.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int ow_test_failures = 0;
static int ow_test_checks   = 0;

#define OW_ASSERT(cond) do { \
    ow_test_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: assertion failed: %s\n", __FILE__, __LINE__, #cond); \
        ow_test_failures++; \
        return; \
    } \
} while (0)

#define OW_ASSERT_EQ_INT(got, want) do { \
    int64_t _g = (int64_t)(got); \
    int64_t _w = (int64_t)(want); \
    ow_test_checks++; \
    if (_g != _w) { \
        fprintf(stderr, "FAIL %s:%d: %s == %" PRId64 ", want %" PRId64 "\n", \
                __FILE__, __LINE__, #got, _g, _w); \
        ow_test_failures++; \
        return; \
    } \
} while (0)

#define OW_ASSERT_EQ_U32(got, want) do { \
    uint32_t _g = (uint32_t)(got); \
    uint32_t _w = (uint32_t)(want); \
    ow_test_checks++; \
    if (_g != _w) { \
        fprintf(stderr, "FAIL %s:%d: %s == %" PRIu32 " (0x%" PRIx32 "), want %" PRIu32 " (0x%" PRIx32 ")\n", \
                __FILE__, __LINE__, #got, _g, _g, _w, _w); \
        ow_test_failures++; \
        return; \
    } \
} while (0)

#define OW_ASSERT_EQ_SIZE(got, want) do { \
    uint64_t _g = (uint64_t)(got); \
    uint64_t _w = (uint64_t)(want); \
    ow_test_checks++; \
    if (_g != _w) { \
        fprintf(stderr, "FAIL %s:%d: %s == %" PRIu64 ", want %" PRIu64 "\n", \
                __FILE__, __LINE__, #got, _g, _w); \
        ow_test_failures++; \
        return; \
    } \
} while (0)

#define OW_ASSERT_STREQ(got, want) do { \
    const char *_g = (got); \
    const char *_w = (want); \
    ow_test_checks++; \
    if (_g == NULL || _w == NULL || strcmp(_g, _w) != 0) { \
        fprintf(stderr, "FAIL %s:%d: %s == \"%s\", want \"%s\"\n", \
                __FILE__, __LINE__, #got, _g ? _g : "(null)", _w ? _w : "(null)"); \
        ow_test_failures++; \
        return; \
    } \
} while (0)

#define OW_ASSERT_MEMEQ(got, want, len) do { \
    ow_test_checks++; \
    if (memcmp((got), (want), (len)) != 0) { \
        fprintf(stderr, "FAIL %s:%d: memory mismatch (%" PRIu64 " bytes)\n", \
                __FILE__, __LINE__, (uint64_t)(len)); \
        ow_test_failures++; \
        return; \
    } \
} while (0)

#define OW_RUN_TEST(fn) do { \
    int _before = ow_test_failures; \
    fn(); \
    if (ow_test_failures == _before) { \
        printf("PASS %s\n", #fn); \
    } else { \
        printf("FAIL %s\n", #fn); \
    } \
} while (0)

#define OW_TEST_FINISH(suite_name) do { \
    printf("%s: %d checks, %d failures\n", (suite_name), ow_test_checks, ow_test_failures); \
    return (ow_test_failures == 0) ? 0 : 1; \
} while (0)

#endif /* OW_PHASE3_TEST_H */

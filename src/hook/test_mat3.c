/* Parity checks for the mat3 batch against double-precision references
 * (integer-exact cases checked exactly). Exit code = failed checks. */
#include "owhook.h"
#include <math.h>
#include <stdio.h>

static int failures;

static void expect3(const char *name, const int32_t got[3],
                    double x, double y, double z)
{
    double want[3];
    int i;
    want[0] = x; want[1] = y; want[2] = z;
    for (i = 0; i < 3; i++) {
        double g = got[i] / 4096.0;
        double d = g - want[i];
        if (d < 0)
            d = -d;
        if (d > 0.002) {
            printf("FAIL %-24s [%d] got %d (%.4f) want %.4f\n",
                   name, i, (int)got[i], g, want[i]);
            failures++;
            return;
        }
    }
    printf("ok   %-24s\n", name);
}

static void expect_i(const char *name, int32_t got, int32_t want)
{
    if (got != want) {
        printf("FAIL %-24s got %d want %d\n", name, (int)got, (int)want);
        failures++;
    } else {
        printf("ok   %-24s -> %d\n", name, (int)got);
    }
}

static void visibility_cases(void)
{
    static const int32_t identity[9] = {4096,0,0, 0,4096,0, 0,0,4096};
    static const int32_t invert[9] = {-4096,0,0, 0,-4096,0, 0,0,-4096};
    static const int32_t shear[9] = {4096,4096,0, 0,4096,0, 0,0,4096};
    int32_t origin[3] = {0,0,0};
    int32_t p[3] = {0,0,0};
    int i;
    expect_i("visibility bypass", ow_hierarchy_visible(NULL, 0, NULL, NULL,
             NULL, 1, -1, 999), 1);
    for (i = 0; i < 3; ++i) {
        p[i] = -5;
        expect_i("first edge equal", ow_hierarchy_visible(p, 5, origin,
                 identity, invert, 0, 0, 100), 1);
        p[i] = -6;
        expect_i("first outside", ow_hierarchy_visible(p, 5, origin,
                 identity, NULL, 0, 0, 100), 0);
        p[i] = 5;
        expect_i("second edge equal", ow_hierarchy_visible(p, 5, origin,
                 identity, invert, 0, 0, 0), 1);
        p[i] = 6;
        expect_i("second outside", ow_hierarchy_visible(p, 5, origin,
                 identity, invert, 0, 0, 0), 0);
        p[i] = 0;
    }
    p[2] = 206;
    expect_i("far plane reject", ow_hierarchy_visible(p, 5, origin, identity,
             invert, 33, 0, 100), 0);
    origin[2] = -1;
    expect_i("far plane touches", ow_hierarchy_visible(p, 5, origin, identity,
             invert, 33, 0, 100), 1);
    p[2] = origin[2] = 0;
    p[0] = 4;
    p[1] = -3;
    expect_i("transposed planes", ow_hierarchy_visible(p, 0, origin, shear,
             shear, 0, 0, 10), 1);
    p[0] = (int32_t)0x7FFFFFFFu;
    origin[0] = (int32_t)0x80000001u;
    p[1] = 0;
    expect_i("visible sum wraps", ow_hierarchy_visible(p, 0, origin, identity,
             invert, 0, 0, 0), 1);
    expect_i("range shift wraps", ow_hierarchy_visible(p, 0, origin, identity,
             invert, 1, 0, 0x7FFFFFFF), 0);
}

int main(void)
{
    static const int32_t ident[9] = {4096, 0, 0, 0, 4096, 0, 0, 0, 4096};
    static const int32_t rot[9] = {2896, -2896, 0, 2896, 2896, 0, 0, 0, 4096};
    static const int32_t v[3] = {4096, -8192, 12288};
    static const int16_t vs[3] = {-2048, 1024, 511};
    int32_t out[3];

    visibility_cases();
    ow_mat3_mul_vec(ident, v, out);
    expect3("identity * v", out, 1.0, -2.0, 3.0);
    ow_mat3_mul_vec_t(ident, v, out);
    expect3("identityT * v", out, 1.0, -2.0, 3.0);
    ow_mat3_mul_vec(rot, v, out);
    expect3("rot45z * v", out,
            (2896.0 * 1 + -2896.0 * -2) / 4096.0,
            (2896.0 * 1 + 2896.0 * -2) / 4096.0, 3.0);
    ow_mat3_mul_vec_t(rot, v, out);
    expect3("rot45zT * v", out,
            (2896.0 * 1 + 2896.0 * -2) / 4096.0,
            (-2896.0 * 1 + 2896.0 * -2) / 4096.0, 3.0);
    ow_mat3_mul_vec_i16(ident, vs, out);
    expect3("identity * i16v", out, -2048 / 4096.0, 1024 / 4096.0, 511 / 4096.0);

    {
        static const int32_t a[3] = {12288, 16384, 0}; /* (3,4,0) in 4.12 */
        static const int32_t zero[3] = {0, 0, 0};
        ow_vec3_normalize(a, out);
        expect3("normalize (3,4,0)", out, 0.6, 0.8, 0.0);
        ow_vec3_normalize(zero, out);
        expect3("normalize zero", out, 0.0, 0.0, 0.0);
    }
    {
        int32_t observed[3] = { -27372, 43000, 0 };
        int32_t limit[3] = { 0, 32768, 32768 };
        int32_t mixed[3] = { -3, 6, -1 };
        int32_t axis[3] = { 46340, 0, 0 };
        ow_vec3_normalize(observed, out);
        expect_i("negative squared length X", out[0], 0);
        expect_i("negative squared length Y", out[1], 0);
        ow_vec3_normalize(limit, limit);
        expect_i("INT32_MIN in-place X", limit[0], 0);
        expect_i("INT32_MIN in-place Y", limit[1], 0);
        expect_i("INT32_MIN in-place Z", limit[2], 0);
        ow_vec3_normalize(mixed, mixed);
        expect_i("in-place negative X", mixed[0], -2047);
        expect_i("in-place positive Y", mixed[1], 4095);
        expect_i("in-place negative Z", mixed[2], -682);
        ow_vec3_normalize(axis, out);
        expect_i("last positive square", out[0], 4095);
        axis[0]++;
        ow_vec3_normalize(axis, out);
        expect_i("first signed overflow", out[0], 0);
    }

    {
        static const int32_t p[3] = {0, 0, 0};
        static const int32_t q[3] = {3000, 4000, 0};
        static const int32_t r[3] = {-1000, 2000, -500};
        /* octant approximation: max + mid/2 + min/4 */
        expect_i("distance (3000,4000,0)", ow_vec3_distance(p, q), 4000 + 1500);
        expect_i("distance mixed signs", ow_vec3_distance(p, r), 2000 + 500 + 125);
        expect_i("distance self", ow_vec3_distance(q, q), 0);
    }

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

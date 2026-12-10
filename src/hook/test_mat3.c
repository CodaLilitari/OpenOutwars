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

int main(void)
{
    static const int32_t ident[9] = {4096, 0, 0, 0, 4096, 0, 0, 0, 4096};
    static const int32_t rot[9] = {2896, -2896, 0, 2896, 2896, 0, 0, 0, 4096};
    static const int32_t v[3] = {4096, -8192, 12288};
    static const int16_t vs[3] = {-2048, 1024, 511};
    int32_t out[3];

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

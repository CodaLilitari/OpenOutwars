/* Standalone checks for vec.c against double-precision references.
 * Run test_vec.exe without arguments. test_angles.exe uses sintab.dat.
 * The atan table is not shipped as a file the game loads separately - it
 * lives in the exe's data at 0x52D7A4 - so this test builds the table the
 * same way (atan(i/512) in 4096ths, rounded) and checks the octant logic
 * against libm; the live shadow check covers the real table. */
#include "owhook.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;

static void expect_i(const char *name, int32_t got, int32_t want, int32_t tol)
{
    int32_t d = got - want;
    if (d < 0)
        d = -d;
    if (d > tol) {
        printf("FAIL %-26s got %d want %d\n", name, (int)got, (int)want);
        failures++;
    }
}

static void expect_f(const char *name, float got, double want)
{
    double d = got - want;
    if (d < 0)
        d = -d;
    if (!(d <= 0.002)) { /* reject NaN as well as out-of-range values */
        printf("FAIL %-26s got %.5f want %.5f\n", name, got, want);
        failures++;
    }
}

int main(void)
{
    static int16_t atab[513];
    int i;

    for (i = 0; i <= 512; i++)
        atab[i] = (int16_t)(atan(i / 512.0) * 4096.0 / (2.0 * 3.141592653589793) + 0.5);

    {
        static const int32_t cases[][2] = {
            {0, 0}, {0, 5}, {0, -5}, {5, 0}, {-5, 0},
            {100, 100}, {-100, 100}, {100, -100}, {-100, -100},
            {30, 4000}, {4000, 30}, {-4000, 30}, {30, -4000},
            {12345, 6789}, {-9876, 5432}, {1, 100000}, {100000, 1}
        };
        size_t t;
        for (t = 0; t < sizeof cases / sizeof cases[0]; t++) {
            int32_t y = cases[t][0], x = cases[t][1];
            int32_t got = ow_atan2_fixed(atab, y, x);
            double want = atan2((double)y, (double)x) * 4096.0 / (2.0 * 3.141592653589793);
            if (x == 0 && y == 0)
                want = 0x400; /* the original's (0,0) answer: a quarter turn */
            expect_i("atan2", got, (int32_t)(want >= 0 ? want + 0.5 : want - 0.5), 2);
        }
        printf("ok   atan2 cases done\n");
    }

    {
        static const int32_t g[9] = {4096, 0, 0, 0, 2048, 0, 0, 0, 1024};
        static const int32_t m[9] = {100, 200, 300, 400, 500, 600, 700, 800, 900};
        int32_t out[9];
        ow_mat3_mul_global(g, m, out);
        expect_i("premul[0]", out[0], 100, 0);
        expect_i("premul[4]", out[4], 250, 0);
        expect_i("premul[8]", out[8], 225, 0);
    }

    {
        float view[20];
        static const int32_t in_i[3] = {1, -2, 3};
        static const int32_t large[3] = {16777217, -16777216, 0};
        static const int16_t in_s[3] = {-2048, 1024, 511};
        float out[3];
        int k;
        for (k = 0; k < 20; k++)
            view[k] = 0.0f;
        view[0] = view[4] = view[8] = 1.0f;      /* identity matrix */
        view[9] = 10.0f; view[10] = 20.0f; view[11] = 30.0f; /* offset */
        view[16] = 320.0f; view[17] = 240.0f; view[18] = 100.0f; view[19] = 50.0f;
        ow_vec3_xform_f(view, in_i, out);
        expect_f("xform_f[0]", out[0], 1.0);
        ow_vec3_xform_f_off(view, in_i, out);
        expect_f("xform_f_off[0]", out[0], 1.0 + 10.0);
        expect_f("xform_f_off[2]", out[2], 3.0 + 30.0);
        view[9] = -16777216.0f;
        ow_vec3_xform_f_off(view, large, out);
        expect_f("offset before rounding", out[0], 1.0);
        view[9] = 10.0f;
        view[1] = 1.0f;
        ow_vec3_xform_f(view, large, out);
        expect_f("sum before rounding", out[0], 1.0);
        /* f16 with a NON-symmetric matrix: plain rows, not the
         * transpose. X=-2038, Y=1044, Z=541 after offsets;
         * transpose would give 5925 for [0], plain gives 1673 */
        view[0]=1.0f; view[1]=2.0f; view[2]=3.0f;
        view[3]=4.0f; view[4]=5.0f; view[5]=6.0f;
        view[6]=7.0f; view[7]=8.0f; view[8]=10.0f;
        {
            static const int32_t xyz[3] = {-2048, 1024, 511};
            ow_vec3_xform_f(view, xyz, out);
            expect_f("xform_f row 0", out[0], 1533.0);
            expect_f("xform_f row 1", out[1], -6.0);
            expect_f("xform_f row 2", out[2], -1034.0);
            ow_vec3_xform_f_off(view, xyz, out);
            expect_f("xform_f_off row 0", out[0], 1673.0);
            expect_f("xform_f_off row 1", out[1], 314.0);
            expect_f("xform_f_off row 2", out[2], -504.0);
        }
        ow_vec3_xform_f16(view, in_s, out);
        expect_f("xform_f16[0]", out[0], 1673.0);
        expect_f("xform_f16[1]", out[1], 314.0);
        expect_f("xform_f16[2]", out[2], -504.0);
        {
            float v[13];
            int k2;
            for (k2 = 0; k2 < 13; k2++)
                v[k2] = 0.0f;
            v[0] = 50.0f; v[1] = -25.0f; v[2] = 200.0f;
            ow_vec3_project(view + 16, v);
            expect_f("project inv", v[12], 1.0 / 200.0);
            expect_f("project sx", v[5], 320.0 + 50.0 * 100.0 / 200.0);
            expect_f("project sy", v[6], 240.0 + -25.0 * 50.0 / 200.0);
            v[2] = 0.0f;
            ow_vec3_project(view + 16, v);
            expect_f("project z0->1", v[2], 1.0);
        }
    }

    {
        int32_t a[3] = {3000, -3000, 2047};
        int16_t b[3] = {2047, -2048, 0};
        int32_t one = 5000;
        int16_t one16 = -5000;
        ow_angles_wrap_i32(a);
        expect_i("wrap3_i32[0]", a[0], 3000 - 4095, 0);
        expect_i("wrap3_i32[1]", a[1], -3000 + 4095, 0);
        expect_i("wrap3_i32[2]", a[2], 2047, 0); /* 2047 -> -2048 -> +4095 back to 2047 */
        ow_angles_wrap_i16(b);
        expect_i("wrap3_i16[2]", b[2], 0, 0);
        ow_angle_wrap_i32(&one);
        expect_i("wrap_i32 5000", one, 905, 0);
        ow_angle_wrap_i16(&one16);
        expect_i("wrap_i16 -5000", one16, -905, 0);
    }
    {
        /* The positive loop includes 2047. The negative loop can
         * subsequently add 4095 back, including on the first element. */
        static const int16_t input[] = {2047, 2048, 6142, 32767, -32768};
        static const int16_t want[] = {2047, -2047, 2047, 7, -8};
        size_t i;
        for (i = 0; i < sizeof input / sizeof input[0]; ++i) {
            int16_t scalar = input[i];
            int16_t triple[3] = {0, 12, -34};
            triple[0] = input[i];
            ow_angle_wrap_i16(&scalar);
            ow_angles_wrap_i16(triple);
            expect_i("wrap_i16 boundary", scalar, want[i], 0);
            expect_i("wrap3_i16 first angle", triple[0], want[i], 0);
            expect_i("wrap3_i16 second angle", triple[1], 12, 0);
            expect_i("wrap3_i16 third angle", triple[2], -34, 0);
        }
    }

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

/* Parity checks for ow_sin_cos / ow_angles_to_matrix.
 *   test_angles.exe path/to/sintab.dat
 * The table comes from the player's own install (never committed); the
 * reference is the double-precision matrix, with tolerances for the
 * game's 4.12 fixed point and its table's off-by-one cosine index.
 * Exit code is the number of failed checks. */
#include "owhook.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;

static void expect_i(const char *name, long got, long want)
{
    if (got != want) {
        printf("FAIL %-28s got %ld want %ld\n", name, got, want);
        failures++;
    }
}

static void expect_close(const char *name, double got, double want, double tol)
{
    double d = got - want;
    if (d < 0)
        d = -d;
    if (d > tol) {
        printf("FAIL %-28s got %.4f want %.4f\n", name, got, want);
        failures++;
    }
}

int main(int argc, char **argv)
{
    static int32_t table[1024];
    FILE *f;
    int a;
    const double turn = 2.0 * 3.141592653589793 / 4096.0;

    if (argc != 2) {
        printf("usage: test_angles.exe path/to/sintab.dat\n");
        return 99;
    }
    f = fopen(argv[1], "rb");
    if (f == NULL || fread(table, 4, 1024, f) != 1024) {
        printf("FAIL cannot read 1024-entry table from %s\n", argv[1]);
        return 99;
    }
    fclose(f);

    /* sin/cos across quadrants, including wrap and negatives */
    {
        static const int32_t angles[] = {
            0, 1, 100, 512, 1023, 1024, 1536, 2047, -2048, -1024, -1,
            -100, 4095, 4096, -4096 /* i16 domain is -2048..2047 in the game;
                                     * multiples of a full turn still checked */
        };
        size_t i;
        for (i = 0; i < sizeof angles / sizeof angles[0]; i++) {
            int32_t s, c;
            double rad = angles[i] * turn;
            ow_sin_cos(table, angles[i], &s, &c);
            /* the game's cosine index is one step off the textbook one,
             * so allow one table step of slope on top of quantization */
            expect_close("sin", s / 4096.0, sin(rad), 0.002);
            expect_close("cos", c / 4096.0, cos(rad), 0.004);
        }
        printf("ok   sin_cos quadrants (%d angles)\n", (int)(sizeof angles / sizeof angles[0]));
    }

    /* batch 125: sin_4c51c4 matches ow_sin_cos' sine
     * across the full i32 angle range (except the
     * raw table[-1] full-turn case below) */
    {
        int32_t ang;
        for (ang = -8191; ang <= 8192; ang += 137) {
            int32_t s, c;
            ow_sin_cos(table, ang, &s, &c);
            if (ow_sin_4c51c4(table, ang) != s) {
                printf("FAIL sin_4c51c4 vs sin_cos at %d\n",
                       (int)ang);
                failures++;
                break;
            }
        }
        if (ang > 8192)
            printf("ok   sin_4c51c4 sweep\n");
        /* raw full-turn: -4096 normalizes to 0x1000
         * and reads the dword before the table; guard
         * it with a shifted copy */
        {
            static int32_t shifted[1026];
            int i;
            for (i = 0; i < 1024; i++)
                shifted[i + 1] = table[i];
            shifted[0] = -12345;
            expect_i("sin_4c51c4 fullturn",
                     ow_sin_4c51c4(shifted + 1, -4096), 12345);
        }
        printf("ok   sin_4c51c4 full-turn raw read\n");
    }

    /* whole matrices vs the double-precision Ry Rx Rz rows */
    {
        static const int16_t triples[][3] = {
            {0, 0, 0}, {104, -4, -27}, {-318, -21, 40}, {1024, 0, 0},
            {0, 2048, 0}, {0, 0, -1024}, {-2048, 2047, -2048},
            {333, -777, 1234}, {-1, 1, -1}
        };
        size_t t;
        for (t = 0; t < sizeof triples / sizeof triples[0]; t++) {
            int32_t out[9];
            double sx = sin(triples[t][0] * turn), cx = cos(triples[t][0] * turn);
            double sy = sin(triples[t][1] * turn), cy = cos(triples[t][1] * turn);
            double sz = sin(triples[t][2] * turn), cz = cos(triples[t][2] * turn);
            double want[9];
            int k;
            want[0] = cy * cz + sy * sx * sz;
            want[1] = sy * sx * cz - cy * sz;
            want[2] = sy * cx;
            want[3] = cx * sz;
            want[4] = cx * cz;
            want[5] = -sx;
            want[6] = cy * sx * sz - sy * cz;
            want[7] = cy * sx * cz + sy * sz;
            want[8] = cy * cx;
            ow_angles_to_matrix(table, triples[t], out);
            for (k = 0; k < 9; k++)
                expect_close("matrix", out[k] / 4096.0, want[k], 0.004);
        }
        printf("ok   matrices (%d triples)\n", (int)(sizeof triples / sizeof triples[0]));
    }

    /* approach helpers: step = (20*diff*rate/scale)/100,
     * at-least-one nudge, clamp at target */
    {
        static const struct {
            const char *name;
            int32_t cur, target, rate, scale, want;
        } cases[] = {
            {"approach basic", 0, 1000, 18, 100, 36},
            {"approach neg", 100, 0, 18, 100, 97},
            {"approach nudge up", 0, 3, 1, 10000, 1},
            {"approach nudge down", 10, 7, 1, 10000, 9},
            {"approach clamp over", 0, 10, 1000, 20, 10},
            {"approach clamp under", 10, 0, 1000, 20, 0},
            {"approach at target", 42, 42, 18, 100, 42},
            {"approach exact step", 0, 36, 18, 100, 1},
        };
        size_t i;
        for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            int32_t got = ow_approach_i32(cases[i].cur,
                                          cases[i].target,
                                          cases[i].rate,
                                          cases[i].scale);
            if (got != cases[i].want) {
                printf("FAIL %-28s got %d want %d\n", cases[i].name,
                       (int)got, (int)cases[i].want);
                failures++;
            } else {
                printf("ok   %-28s\n", cases[i].name);
            }
        }
        /* "approach exact step": diff 36 -> (36*18*20/100)/100
         * = (12960/100)/100 = 129/100 = 1 */
        if (ow_approach_diff_i32(1000, 0, 1000, 18, 100) != 36) {
            printf("FAIL approach diff basic\n");
            failures++;
        }
        /* wrapped diff disagrees with cur/target order: the
         * clamp only guards overshoot past the target, so a
         * negative step from cur 0 toward target 1000 stands */
        if (ow_approach_diff_i32(-1000, 0, 1000, 18, 100) != -36) {
            printf("FAIL approach diff away\n");
            failures++;
        }
        if (ow_approach_diff_i32(0, 10, 20, 18, 100) != 9) {
            printf("FAIL approach diff zero nudge\n");
            failures++;
        }
    }

    {
        int16_t dt = -5;
        int32_t scale = 0x12345678;
        int32_t fps = 60;
        expect_i("frame dt neg", ow_frame_dt_ms(&dt), -5);
        dt = 0x7FFF;
        expect_i("frame dt max", ow_frame_dt_ms(&dt), 0x7FFF);
        expect_i("frame scale", ow_frame_scale_get(&scale),
                 0x12345678);
        expect_i("fps get", ow_fps_get_4cc524(&fps), 60);
        fps = -7;
        expect_i("fps get neg", ow_fps_get_4cc524(&fps), -7);
    }

    /* batch 175: cos_4c5230 matches ow_sin_cos' cosine across all quadrants
     * and preserves the raw table[0x400] full-turn read for -4096. */
    {
        static const int32_t qangles[] = {
            0, 0x3FF, 0x400, 0x7FF, 0x800, 0xBFF, 0xC00, 0xFFF,
            -1, -0x400, -0x800, -0xC00, 0x1000, 0x1234, -0x1234
        };
        size_t i;
        int32_t ang;
        for (i = 0; i < sizeof qangles / sizeof qangles[0]; i++) {
            int32_t s, c;
            ow_sin_cos(table, qangles[i], &s, &c);
            expect_i("cos_4c5230 quad", ow_cos_4c5230(table, qangles[i]), c);
        }
        for (ang = -8191; ang <= 8192; ang += 137) {
            int32_t s, c;
            ow_sin_cos(table, ang, &s, &c);
            if (ow_cos_4c5230(table, ang) != c) {
                printf("FAIL cos_4c5230 vs sin_cos at %d\n", (int)ang);
                failures++;
                break;
            }
        }
        if (ang > 8192)
            printf("ok   cos_4c5230 sweep\n");
        {
            static int32_t extended[1025];
            int k;
            for (k = 0; k < 1024; k++)
                extended[k] = table[k];
            extended[1024] = 0x13572468;
            expect_i("cos_4c5230 -4096 raw",
                     ow_cos_4c5230(extended, -4096), 0x13572468);
        }
        printf("ok   cos_4c5230 full-turn raw read\n");
    }

    /* batch 177: frame_dt_sec (0x4CC52C) & frame_dt_scaled_sec (0x4CC534) */
    {
        static const float vals[] = { 0.0f, 0.033333335f, 0.5f, -1.25f, 123.75f };
        size_t i;
        for (i = 0; i < sizeof vals / sizeof vals[0]; i++) {
            float g1 = ow_frame_dt_sec(&vals[i]);
            float g2 = ow_frame_dt_scaled_sec(&vals[i]);
            expect_close("frame_dt_sec", (double)g1, (double)vals[i], 0.0);
            expect_close("frame_dt_scaled_sec", (double)g2, (double)vals[i], 0.0);
        }
        printf("ok   frame_dt_sec / frame_dt_scaled_sec\n");
    }

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

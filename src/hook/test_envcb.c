/* Parity checks for the environment walk callback (0x420B00):
 * representative arms from every family over a recording call op.
 * Exit code is the number of failed checks. */
#include "owhook.h"
#include <stdio.h>
#include <string.h>

static int failures;

static void expect_str(const char *name, const char *got, const char *want)
{
    if (strcmp(got, want) != 0) {
        printf("FAIL %-24s\n  got  %s\n  want %s\n", name, got, want);
        failures++;
    } else {
        printf("ok   %-24s\n", name);
    }
}

static void expect_i(const char *name, int32_t got, int32_t want)
{
    if (got != want) {
        printf("FAIL %-24s got %d want %d\n", name, (int)got, (int)want);
        failures++;
    } else {
        printf("ok   %-24s\n", name);
    }
}

static char logbuf[4096];
static int gate_result;
static int32_t sound_result;
static char part_mem[0x200];
static uint32_t loaded_flag;
static uint32_t mission_glob = 0xABCD;

static int32_t fake_call(uint32_t va, ow_cb_args *a)
{
    char tmp[160];
    sprintf(tmp, "%x:%d,%d,%d,%d,%d,%d;", (unsigned)va, (int)a->eax,
            (int)a->edx, (int)a->ebx, (int)a->ecx, (int)a->stack[0],
            (int)a->stack[1]);
    strcat(logbuf, tmp);
    if (va == 0x490388)
        return gate_result;
    if (va == 0x4B6A28)
        return sound_result;
    if (va == 0x4CC988 || va == 0x4CC834)
        return (int32_t)(uintptr_t)part_mem;
    if (va == 0x431DA0)
        return 5;
    if (va == 0x431DD8)
        return (int32_t)(uintptr_t)(part_mem + 0x80);
    if (va == 0x46E4C0)
        return (int32_t)(uintptr_t)(part_mem + 0x100);
    if (va == 0x455578)
        return 1;
    return 0;
}

static ow_envcb_ops ops = {fake_call, &loaded_flag, &mission_glob};
static uint8_t node[64];
static const int32_t pos[3] = {10, 20, 30};

static void run(int32_t id)
{
    logbuf[0] = '\0';
    ow_env_callback(id, node, pos, &ops);
}

int main(void)
{
    char want[4096];
    int32_t na = (int32_t)(uintptr_t)node;
    int32_t pp = (int32_t)(uintptr_t)pos;
    int32_t pm = (int32_t)(uintptr_t)part_mem;
    (void)pp;

    memset(node, 0, sizeof node);
    gate_result = 1;
    run(0x64);
    sprintf(want, "490388:%d,0,0,0,0,0;", (int)na);
    expect_str("gate blocks", logbuf, want);
    gate_result = 0;

    /* id 1: env-part arm, only when the loaded flag is clear */
    loaded_flag = 0;
    run(1);
    sprintf(want, "490388:%d,0,0,0,0,0;4cc834:0,0,0,0,0,0;"
                  "4cc9d0:%d,%d,1,0,0,0;", (int)na, (int)pm, (int)na);
    expect_str("id1 env part", logbuf, want);
    expect_i("id1 flag set", (int32_t)loaded_flag, 1);
    run(1);
    sprintf(want, "490388:%d,0,0,0,0,0;", (int)na);
    expect_str("id1 again blocked", logbuf, want);

    /* id 3: part chain with fields */
    memset(part_mem, 0xEE, sizeof part_mem);
    run(3);
    sprintf(want, "490388:%d,0,0,0,0,0;4cc988:0,0,0,0,0,0;"
                  "4cc83c:%d,0,0,0,0,0;4cc9d0:%d,%d,0,0,0,0;",
            (int)na, (int)pm, (int)pm, (int)na);
    expect_str("id3 chain", logbuf, want);
    {
        uint32_t v0, v1;
        memcpy(&v0, part_mem, 4);
        memcpy(&v1, part_mem + 0x10, 4);
        expect_i("id3 part[0]", (int32_t)v0, 0xFFE);
        expect_i("id3 part[10]", (int32_t)v1, 0);
    }

    /* id 6: no-link chain + two tails */
    run(6);
    sprintf(want, "490388:%d,0,0,0,0,0;4cc988:0,0,0,0,0,0;"
                  "4cc9d0:%d,%d,0,0,0,0;4e1ad8:%d,0,0,0,0,0;"
                  "4e3260:%d,%d,0,0,0,0;",
            (int)na, (int)pm, (int)na, (int)pm, (int)pm, (int)na);
    expect_str("id6 chain", logbuf, want);

    /* simple trampolines */
    run(0x8CD);
    sprintf(want, "490388:%d,0,0,0,0,0;437d1c:20,%d,0,0,0,0;",
            (int)na, (int)na);
    expect_str("id8CD 437d1c 20", logbuf, want);
    node[0] = 1;
    run(0x64);
    sprintf(want, "490388:%d,0,0,0,0,0;442b00:%d,%d,0,0,0,0;"
                  "414c20:%d,%d,0,0,0,0;",
            (int)na, (int)na, (int)na, (int)na, (int)na);
    expect_str("id64 mesh-c", logbuf, want);
    node[0] = 0;
    run(0x64);
    sprintf(want, "490388:%d,0,0,0,0,0;414c20:%d,%d,0,0,0,0;",
            (int)na, (int)na, (int)na);
    expect_str("id64 mesh-c only", logbuf, want);

    /* part+type arm */
    memset(part_mem, 0, sizeof part_mem);
    run(0xBBB);
    sprintf(want, "490388:%d,0,0,0,0,0;431da0:22,%d,4,-1,0,0;"
                  "431dd8:22,0,0,0,0,0;",
            (int)na, (int)na);
    expect_str("idBBB da0", logbuf, want);
    expect_i("idBBB byte set", part_mem[0x80 + 0xE], 3);

    /* sound spawn */
    sound_result = 0x1AB; /* movsx from low byte 0xAB -> -85 */
    run(0xFA6);
    sprintf(want, "490388:%d,0,0,0,0,0;4b6a28:43981,139,0,%d,0,0;"
                  "42671c:%d,%d,720,60,10,-85;",
            (int)na, (int)pp, (int)na, (int)pp);
    /* mission_glob is 0xABCD = 43981; sound arg stack uses movsx al */
    expect_str("idFA6 spawn71c", logbuf, want);

    /* plain spawn */
    run(0x1019);
    sprintf(want, "490388:%d,0,0,0,0,0;42693c:%d,%d,160,6,1,0;",
            (int)na, (int)na, (int)pp);
    expect_str("id1019 spawn93c", logbuf, want);

    /* FA0 is its own spawn; FA1 is the word-conditional arm */
    run(0xFA0);
    sprintf(want, "490388:%d,0,0,0,0,0;42693c:%d,%d,320,10,0,0;",
            (int)na, (int)na, (int)pp);
    expect_str("idFA0 spawn93c", logbuf, want);
    node[4] = 0;
    node[5] = 0;
    run(0xFA1);
    sprintf(want, "490388:%d,0,0,0,0,0;42693c:%d,%d,640,20,0,0;",
            (int)na, (int)na, (int)pp);
    expect_str("idFA1 word0 93c", logbuf, want);
    node[4] = 5;
    sound_result = 2;
    run(0xFA1);
    sprintf(want, "490388:%d,0,0,0,0,0;4b6a28:43981,84,0,%d,0,0;"
                  "42671c:%d,%d,640,20,0,2;",
            (int)na, (int)pp, (int)na, (int)pp);
    expect_str("idFA1 word5 71c", logbuf, want);
    node[4] = 0;

    /* Only the middle id enters at the call, leaving EAX intact. */
    {
        int id;
        for (id = 0x1770; id <= 0x1784; id += 10) {
            run(id);
            sprintf(want, "490388:%d,0,0,0,0,0;4726d8:%d,%d,0,0,0,0;",
                    (int)na, id, (int)na);
            expect_str("HUD node id and pointer", logbuf, want);
        }
    }

    /* no-op ranges */
    run(0);
    sprintf(want, "490388:%d,0,0,0,0,0;", (int)na);
    expect_str("id0 noop", logbuf, want);
    run(0x9000);
    expect_str("id9000 noop", logbuf, want);

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

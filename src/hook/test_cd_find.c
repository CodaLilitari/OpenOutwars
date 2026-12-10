/* Parity test for ow_cd_find_drive_by_label against the trial semantics,
 * with fake drive tables. Build with build.ps1 -Test and run the exe;
 * exit code is the number of failed cases. */
#include "owhook.h"
#include <stdio.h>
#include <string.h>

struct fake_drive {
    uint32_t type;      /* GetDriveTypeA value; 5 == CD-ROM */
    const char *label;  /* NULL makes the volume query fail */
};
static struct fake_drive drives[26];
static int volume_queries;

static uint32_t fake_type(int32_t letter)
{
    return drives[letter - 'A'].type;
}

static int32_t fake_label(int32_t letter, char *buf, uint32_t buf_len)
{
    const char *label = drives[letter - 'A'].label;
    volume_queries++;
    if (label == NULL || buf_len == 0)
        return 0;
    strncpy(buf, label, buf_len - 1);
    buf[buf_len - 1] = '\0';
    return 1;
}

static int32_t fake_equal(const char *a, const char *b)
{
    /* NORM_IGNORECASE, ASCII subset the test needs */
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'a' && ca <= 'z') ca = (char)(ca - 'a' + 'A');
        if (cb >= 'a' && cb <= 'z') cb = (char)(cb - 'a' + 'A');
        if (ca != cb)
            return 0;
        a++; b++;
    }
    return *a == *b;
}

static int failures;

static void expect(const char *name, const char *wanted, int32_t want)
{
    int32_t cache = 0x11223344;
    int32_t got = ow_cd_find_drive_by_label(wanted, fake_type, fake_label,
                                            fake_equal, &cache);
    if (got != want || cache != want) {
        printf("FAIL %-34s want %d got %d cache %d\n", name, (int)want, (int)got, (int)cache);
        failures++;
    } else {
        printf("ok   %-34s -> %d\n", name, (int)got);
    }
}

static void clear(void)
{
    int i;
    for (i = 0; i < 26; i++) {
        drives[i].type = 2; /* removable, not CD */
        drives[i].label = NULL;
    }
    volume_queries = 0;
}

/* batch 83: detect/get/require over scripted finders */
static int32_t find_calls;
static char find_last[40][32];
static const char *find_script_label[8];
static int32_t find_script_ret[8];
static int find_script_pos;
static int32_t queued_find(const char *wanted)
{
    int32_t r = find_script_ret[find_script_pos];
    strncpy(find_last[find_calls < 40 ? find_calls : 39], wanted, 31);
    find_calls++;
    if (find_script_pos < 7)
        find_script_pos++;
    return r;
}
static int32_t drive_find(const char *wanted)
{
    return ow_cd_find_drive_by_label(wanted, fake_type, fake_label,
                                     fake_equal, NULL);
}
static int msg_n;
static int32_t msg_id[16], msg_arg[16], msg_ret_queue[16];
static int msg_pos;
static int32_t fake_msg(int32_t id, int32_t arg)
{
    int32_t r = msg_ret_queue[msg_pos < 15 ? msg_pos : 15];
    if (msg_n < 16) {
        msg_id[msg_n] = id;
        msg_arg[msg_n] = arg;
    }
    msg_n++;
    if (msg_pos < 15)
        msg_pos++;
    return r;
}
static int exit_calls;
static void fake_exit(void)
{
    exit_calls++;
}
static const ow_cd_require_ops cd_ops = { fake_msg, fake_exit };

static void expect_i(const char *name, long got, long want)
{
    if (got != want) {
        printf("FAIL %-34s got %ld want %ld\n", name, got, want);
        failures++;
    } else {
        printf("ok   %-34s -> %ld\n", name, got);
    }
}

static void cd83_cases(void)
{
    clear();
    drives['D' - 'A'].type = 5;
    drives['D' - 'A'].label = "OUTWARS_CD2";
    drives['E' - 'A'].type = 5;
    drives['E' - 'A'].label = "OUTWARS_CD1";
    expect_i("detect both",
             ow_cd_detect_discs("OUTWARS_CD1", "OUTWARS_CD2",
                                drive_find), 3);
    clear();
    drives['D' - 'A'].type = 5;
    drives['D' - 'A'].label = "OUTWARS_CD2";
    expect_i("detect cd2 only",
             ow_cd_detect_discs("OUTWARS_CD1", "OUTWARS_CD2",
                                drive_find), 2);
    expect_i("getdrv 0 -> cd2 fallback",
             ow_cd_get_drive(0, "OUTWARS_CD1", "OUTWARS_CD2",
                             "OUTWARS_CD%i", drive_find), 'D');
    drives['E' - 'A'].type = 5;
    drives['E' - 'A'].label = "OUTWARS_CD1";
    expect_i("getdrv 0 -> cd1 first",
             ow_cd_get_drive(0, "OUTWARS_CD1", "OUTWARS_CD2",
                             "OUTWARS_CD%i", drive_find), 'E');
    expect_i("getdrv 2 formatted",
             ow_cd_get_drive(2, "OUTWARS_CD1", "OUTWARS_CD2",
                             "OUTWARS_CD%i", drive_find), 'D');
    clear();
    expect_i("getdrv none",
             ow_cd_get_drive(1, "OUTWARS_CD1", "OUTWARS_CD2",
                             "OUTWARS_CD%i", drive_find), -1);

    /* require: immediate hit */
    drives['D' - 'A'].type = 5;
    drives['D' - 'A'].label = "OUTWARS_CD1";
    msg_n = 0;
    msg_pos = 0;
    exit_calls = 0;
    expect_i("require immediate",
             ow_cd_require_disc(0, 0, "OUTWARS_CD%i", drive_find,
                                &cd_ops), 'D');
    expect_i("require immediate msgs", msg_n, 0);

    /* require: two plain prompts, then the disc appears */
    {
        static const int32_t seq[8] = { -1, -1, -1, -1, 'G',
                                        'G', 'G', 'G' };
        int i;
        for (i = 0; i < 8; i++)
            find_script_ret[i] = seq[i];
    }
    /* disc 0 searches CD1 then CD2 per round: misses are
     * -1,-1 (round 1), -1,-1 (round 2), then 'G' on CD1 */
    find_calls = 0;
    find_script_pos = 0;
    msg_n = 0;
    msg_pos = 0;
    exit_calls = 0;
    expect_i("require second round find",
             ow_cd_require_disc(0, 0, "OUTWARS_CD%i", queued_find,
                                &cd_ops), 'G');
    expect_i("require plain msgs", msg_n, 2);
    expect_i("require plain id", msg_id[0], 0x19);
    expect_i("require no exit", exit_calls, 0);

    /* require: cancel at the third miss prompt */
    {
        static const int32_t seq[8] = { -1, -1, -1, -1, -1,
                                        -1, -1, -1 };
        int i;
        for (i = 0; i < 8; i++) {
            find_script_ret[i] = seq[i];
            msg_ret_queue[i] = 0;
        }
        msg_ret_queue[2] = 2; /* third prompt cancels */
    }
    find_calls = 0;
    find_script_pos = 0;
    msg_n = 0;
    msg_pos = 0;
    exit_calls = 0;
    expect_i("require cancelled",
             ow_cd_require_disc(2, 0, "OUTWARS_CD%i", queued_find,
                                &cd_ops), -1);
    expect_i("require cancel msgs", msg_n, 3);
    expect_i("require final id noflag", msg_id[2], 0x17);
    expect_i("require final arg disc", msg_arg[2], 2);
    expect_i("require cancel no exit (flag 0)", exit_calls, 0);
    expect_i("require fmt label seen",
             strcmp(find_last[0], "OUTWARS_CD2"), 0);

    /* require: flag set + cancel -> fatal exit runs */
    find_calls = 0;
    find_script_pos = 0;
    msg_n = 0;
    msg_pos = 0;
    exit_calls = 0;
    expect_i("require flag cancel ret",
             ow_cd_require_disc(0, 1, "OUTWARS_CD%i", queued_find,
                                &cd_ops), -1);
    expect_i("require final id flag", msg_id[2], 0x1B);
    expect_i("require exit ran", exit_calls, 1);
}

/* batch 104: drive_is_cdrom + cd_next_cdrom_drive */
static void cd104_cases(void)
{
    clear();
    drives['D' - 'A'].type = 5;
    drives['F' - 'A'].type = 5;
    expect_i("is_cdrom D", ow_drive_is_cdrom('D', fake_type), 1);
    expect_i("is_cdrom C", ow_drive_is_cdrom('C', fake_type), 0);
    expect_i("next from A",
             ow_cd_next_cdrom_drive('A', fake_type), 'D');
    expect_i("next from D",
             ow_cd_next_cdrom_drive('D', fake_type), 'D');
    expect_i("next from E",
             ow_cd_next_cdrom_drive('E', fake_type), 'F');
    expect_i("next from G none",
             ow_cd_next_cdrom_drive('G', fake_type), -1);
    expect_i("next clamp low",
             ow_cd_next_cdrom_drive('@', fake_type), 'D');
    expect_i("next clamp neg",
             ow_cd_next_cdrom_drive(-5, fake_type), 'D');
    expect_i("next past Z",
             ow_cd_next_cdrom_drive('[', fake_type), -1);
    expect_i("next at Z none",
             ow_cd_next_cdrom_drive('Z', fake_type), -1);
    clear();
    expect_i("next none anywhere",
             ow_cd_next_cdrom_drive('A', fake_type), -1);
}

/* batch 107: insert_disc_4d9980 (disarmed only here;
 * the armed path longjmps and cannot return) */
static int disc_ncalls;
static uint32_t disc_va;
static int32_t disc_eax, disc_edx;
static int32_t fake_disc_regs(uint32_t va, ow_cb_args *a)
{
    disc_ncalls++;
    disc_va = va;
    disc_eax = a->eax;
    disc_edx = a->edx;
    return 0; /* stands in for the longjmp's no-return */
}
static const ow_sound_ops disc_ops = { fake_disc_regs };

static void cd107_cases(void)
{
    ow_insert_disc_globals g;
    int32_t armed = 0;
    g.armed = &armed;
    g.jmp_buf = (const void *)(uintptr_t)0x12B20B8;
    disc_ncalls = 0;
    expect_i("disc disarmed ret",
             ow_insert_disc_4d9980(0x777, &g, &disc_ops), 0x777);
    expect_i("disc disarmed ncalls", disc_ncalls, 0);
    armed = 1;
    ow_insert_disc_4d9980(0x777, &g, &disc_ops);
    expect_i("disc armed va", (int32_t)disc_va, (int32_t)0x50BCC3);
    expect_i("disc armed buf", disc_eax, 0x12B20B8);
    expect_i("disc armed val", disc_edx, 2);
}

int main(void)
{
    clear();
    expect("no CD drives at all", "OUTWARS_CD1", -1);

    clear();
    drives['D' - 'A'].type = 5;
    drives['D' - 'A'].label = "OUTWARS_CD1";
    expect("CD1 on D:", "OUTWARS_CD1", 'D');

    clear();
    drives['E' - 'A'].type = 5;
    drives['E' - 'A'].label = "outwars_cd2"; /* case-insensitive match */
    drives['F' - 'A'].type = 5;
    drives['F' - 'A'].label = "OUTWARS_CD2";
    expect("first match wins, any case", "OUTWARS_CD2", 'E');

    clear();
    drives['C' - 'A'].type = 3; /* fixed disk with the right label: skipped */
    drives['C' - 'A'].label = "OUTWARS_CD1";
    drives['G' - 'A'].type = 5;
    drives['G' - 'A'].label = "OUTWARS_CD1";
    expect("non-CD drive skipped", "OUTWARS_CD1", 'G');
    if (volume_queries != 1) {
        printf("FAIL volume queried %d times, want 1 (CD drives only)\n", volume_queries);
        failures++;
    }

    clear();
    drives['H' - 'A'].type = 5;
    drives['H' - 'A'].label = NULL; /* GetVolumeInformationA fails */
    drives['I' - 'A'].type = 5;
    drives['I' - 'A'].label = "OUTWARS_CD1";
    expect("unreadable volume skipped", "OUTWARS_CD1", 'I');

    clear();
    drives['Z' - 'A'].type = 5;
    drives['Z' - 'A'].label = "OUTWARS_CD1";
    expect("last drive letter found", "OUTWARS_CD1", 'Z');

    clear();
    drives['D' - 'A'].type = 5;
    drives['D' - 'A'].label = "SOMETHING_ELSE";
    expect("wrong label anywhere", "OUTWARS_CD1", -1);

    cd83_cases();
    cd104_cases();
    cd107_cases();

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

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

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

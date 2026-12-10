/* cd_find_drive_by_label, reimplemented from the trial body at
 * trial:0x4CDBAC (the GOG exe's copy at 0x4CE89C is gutted to always
 * report drive A:). Trial semantics, instruction by instruction:
 *
 *   for letter in 'A'..'Z':
 *     if GetDriveTypeA("<letter>:\\") != 5 (DRIVE_CDROM): continue
 *     if !GetVolumeInformationA("<letter>:", buf, 300, NULL...): continue
 *     if CompareStringA(0x800, NORM_IGNORECASE, buf, -1, wanted, -1) == 2: found
 *   result := found letter, or -1 when the walk passes 'Z'
 *   g_cdDriveLetter := result; return result
 *
 * The trial tests GetDriveTypeA's result through a sete/cmp-1 pair, which
 * is just == 5. The volume call gets "<letter>:" without a backslash and a
 * 300-byte label buffer, as in the original. Parity evidence and the one
 * deliberate divergence (an opt-in GOG-stub mode in the proxy, not here)
 * are in docs/replacements.md. */
#include "owhook.h"

#include <string.h>

int32_t ow_cd_find_drive_by_label(const char *wanted,
                                  ow_drive_type_fn drive_type,
                                  ow_volume_label_fn volume_label,
                                  ow_label_equal_fn label_equal,
                                  int32_t *cache)
{
    char buf[300];
    int32_t letter;

    for (letter = 'A'; letter <= 'Z'; letter++) {
        if (drive_type(letter) != 5u)
            continue;
        if (!volume_label(letter, buf, (uint32_t)sizeof buf))
            continue;
        if (label_equal(buf, wanted))
            break;
    }
    if (letter > 'Z')
        letter = -1;
    if (cache != NULL)
        *cache = letter;
    return letter;
}

/* The disc helpers over cd_find_drive_by_label.
 * cd_format_label stands in for the game's sprintf
 * through [0x14106FC] into a 32-byte frame buffer:
 * one optional %i, bounded here. */
static void cd_format_label(char *buf, size_t buf_len,
                            const char *fmt, int32_t disc)
{
    size_t n = 0;
    size_t i;
    for (i = 0; fmt[i] != '\0' && n + 1 < buf_len; i++) {
        if (fmt[i] == '%' && fmt[i + 1] == 'i') {
            char num[16];
            size_t k = 0;
            uint32_t mag;
            if (disc < 0) {
                if (n + 1 < buf_len)
                    buf[n++] = '-';
                mag = (uint32_t)(-(disc + 1)) + 1u;
            } else {
                mag = (uint32_t)disc;
            }
            do {
                num[k++] = (char)('0' + mag % 10u);
                mag /= 10u;
            } while (mag != 0);
            while (k > 0 && n + 1 < buf_len)
                buf[n++] = num[--k];
            i++;
        } else {
            buf[n++] = fmt[i];
        }
    }
    buf[n] = '\0';
}

int32_t ow_cd_detect_discs(const char *label1,
                           const char *label2,
                           ow_cd_find_fn find)
{
    int32_t bits = 0;
    if (find(label1) >= 'A')
        bits |= 1;
    if (find(label2) >= 'A')
        bits |= 2;
    return bits;
}

int32_t ow_cd_get_drive(int32_t disc, const char *label1,
                        const char *label2,
                        const char *label_fmt,
                        ow_cd_find_fn find)
{
    char buf[32];
    int32_t r;
    if (disc == 0) {
        r = find(label1);
        if (r != -1)
            return r;
        return find(label2);
    }
    cd_format_label(buf, sizeof buf, label_fmt, disc);
    return find(buf);
}

static int32_t cd_search(int32_t disc, const char *label_fmt,
                         ow_cd_find_fn find)
{
    char buf[32];
    int32_t r;
    if (disc != 0) {
        cd_format_label(buf, sizeof buf, label_fmt, disc);
        return find(buf);
    }
    cd_format_label(buf, sizeof buf, label_fmt, 1);
    r = find(buf);
    if (r != -1)
        return r;
    cd_format_label(buf, sizeof buf, label_fmt, 2);
    return find(buf);
}

int32_t ow_cd_require_disc(int32_t disc, int32_t flag,
                           const char *label_fmt,
                           ow_cd_find_fn find,
                           const ow_cd_require_ops *ops)
{
    int32_t cancelled = 0;
    int32_t tries = 0;
    int32_t letter;
    for (;;) {
        letter = cd_search(disc, label_fmt, find);
        if (letter != -1 || cancelled != 0)
            break;
        tries++;
        if (tries < 3) {
            if (disc == 0)
                (void)ops->message_res(0x19, 0);
            else
                (void)ops->message_res(0x16, disc);
        } else {
            int32_t id;
            int32_t arg;
            if (disc == 0) {
                id = flag != 0 ? 0x1B : 0x1A;
                arg = cancelled;
            } else {
                id = flag != 0 ? 0x18 : 0x17;
                arg = disc;
            }
            if (ops->message_res(id, arg) == 2)
                cancelled = 1;
        }
    }
    if (flag != 0 && letter == -1)
        ops->exit_fn();
    return letter;
}

/* drive_is_cdrom (0x4CE804): 1 exactly when the
 * drive type is 5 (DRIVE_CDROM), via the game's
 * sete + and-0xFF on the comparison. */
int32_t ow_drive_is_cdrom(int32_t letter,
                          ow_drive_type_fn drive_type)
{
    return drive_type(letter) == 5u ? 1 : 0;
}

/* cd_next_cdrom_drive (0x4CE83C): signed compares
 * throughout, as dumped. The game inlines the
 * drive_is_cdrom body; the core calls it. */
int32_t ow_cd_next_cdrom_drive(int32_t first,
                               ow_drive_type_fn drive_type)
{
    int32_t letter = first;
    if (letter > 'Z')
        return -1;
    if (letter < 'A')
        letter = 'A';
    for (;;) {
        if (letter > 'Z')
            return -1;
        if (ow_drive_is_cdrom(letter, drive_type) == 1)
            return letter;
        letter++;
    }
}

/* insert_disc_4d9980 (0x4D9980): disarmed, the
 * game's path is its entry push balanced by the
 * pop at 0x4D9520, EAX untouched; armed, the
 * Watcom longjmp at 0x50BCC3 (never returns). */
int32_t ow_insert_disc_4d9980(int32_t eax_in,
                              const ow_insert_disc_globals *g,
                              const ow_sound_ops *ops)
{
    ow_cb_args a;
    if (*g->armed == 0)
        return eax_in;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)g->jmp_buf;
    a.edx = 2;
    return ops->call_regs(0x50BCC3, &a);
}

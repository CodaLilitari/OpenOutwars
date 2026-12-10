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

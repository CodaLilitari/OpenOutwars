#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "ow_test.h"
#include "vfs/ow_vfs.h"

#include <stdlib.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#define ow_mkdir(p) _mkdir(p)
#define ow_rmdir(p) _rmdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define ow_mkdir(p) mkdir((p), 0700)
#define ow_rmdir(p) rmdir(p)
#endif

static void wr_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static int write_file_bytes(const char *path, const void *data, size_t len)
{
    FILE *fp = fopen(path, "wb");
    if (fp == NULL) {
        return 0;
    }
    if (len > 0u && fwrite(data, 1u, len, fp) != len) {
        fclose(fp);
        return 0;
    }
    fclose(fp);
    return 1;
}

static void test_path_normalization(void)
{
    char buf[128];

    OW_ASSERT_EQ_INT(ow_vfs_normalize_path("GRY\\OC.GRY", buf, sizeof(buf)), OW_VFS_OK);
    OW_ASSERT_STREQ(buf, "gry/oc.gry");

    OW_ASSERT_EQ_INT(ow_vfs_normalize_path("GRY\\q.gry", buf, sizeof(buf)), OW_VFS_OK);
    OW_ASSERT_STREQ(buf, "gry/q.gry");

    OW_ASSERT_EQ_INT(ow_vfs_normalize_path(".\\MISN\\\\.\\Rag01.MIS", buf, sizeof(buf)), OW_VFS_OK);
    OW_ASSERT_STREQ(buf, "misn/rag01.mis");

    OW_ASSERT_EQ_INT(ow_vfs_normalize_path("VOICES//JET\\jetmik.WAV", buf, sizeof(buf)), OW_VFS_OK);
    OW_ASSERT_STREQ(buf, "voices/jet/jetmik.wav");

    /* Traversal & absolute paths must be rejected. */
    OW_ASSERT_EQ_INT(ow_vfs_normalize_path("../outwars.exe", buf, sizeof(buf)), OW_VFS_ERR_TRAVERSAL);
    OW_ASSERT_EQ_INT(ow_vfs_normalize_path("..\\outwars.exe", buf, sizeof(buf)), OW_VFS_ERR_TRAVERSAL);
    OW_ASSERT_EQ_INT(ow_vfs_normalize_path("misn/../../outwars.exe", buf, sizeof(buf)), OW_VFS_ERR_TRAVERSAL);
    OW_ASSERT_EQ_INT(ow_vfs_normalize_path("misn/..", buf, sizeof(buf)), OW_VFS_ERR_TRAVERSAL);
    OW_ASSERT_EQ_INT(ow_vfs_normalize_path("/etc/passwd", buf, sizeof(buf)), OW_VFS_ERR_TRAVERSAL);
    OW_ASSERT_EQ_INT(ow_vfs_normalize_path("\\Windows\\win.ini", buf, sizeof(buf)), OW_VFS_ERR_TRAVERSAL);
    OW_ASSERT_EQ_INT(ow_vfs_normalize_path("C:\\outwars.exe", buf, sizeof(buf)), OW_VFS_ERR_TRAVERSAL);
    OW_ASSERT_EQ_INT(ow_vfs_normalize_path("misn\\foo:stream", buf, sizeof(buf)), OW_VFS_ERR_TRAVERSAL);

    /* Invalid / empty / control chars / truncation. */
    OW_ASSERT_EQ_INT(ow_vfs_normalize_path("", buf, sizeof(buf)), OW_VFS_ERR_INVALID);
    OW_ASSERT_EQ_INT(ow_vfs_normalize_path(".", buf, sizeof(buf)), OW_VFS_ERR_INVALID);
    OW_ASSERT_EQ_INT(ow_vfs_normalize_path("./.", buf, sizeof(buf)), OW_VFS_ERR_INVALID);
    OW_ASSERT_EQ_INT(ow_vfs_normalize_path("misn/\x01.mis", buf, sizeof(buf)), OW_VFS_ERR_INVALID);
    OW_ASSERT_EQ_INT(ow_vfs_normalize_path("misn/rag01.mis", buf, 8u), OW_VFS_ERR_TRUNCATED);
}

static void test_synthetic_mount_and_overlay(void)
{
    char root[256];
    char base_dir[320];
    char base_misn[352];
    char base_gry[352];
    char overlay_dir[320];
    char overlay_misn[352];
    char p1[384];
    char p2[384];
    char p3[384];
    char p_new[384];
    char resolved[512];
    int is_overlay = -1;
    ow_vfs *vfs = NULL;
    ow_vfs *vfs_ro = NULL;
    uint8_t *data = NULL;
    size_t size = 0;

#if defined(_WIN32)
    snprintf(root, sizeof(root), "ow_vfs_test_%lu", (unsigned long)GetCurrentProcessId());
#else
    snprintf(root, sizeof(root), "/tmp/ow_vfs_test_%ld", (long)getpid());
#endif
    snprintf(base_dir, sizeof(base_dir), "%s/base", root);
    snprintf(base_misn, sizeof(base_misn), "%s/Misn", base_dir);
    snprintf(base_gry, sizeof(base_gry), "%s/Gry", base_dir);
    snprintf(overlay_dir, sizeof(overlay_dir), "%s/overlay", root);
    snprintf(overlay_misn, sizeof(overlay_misn), "%s/misn", overlay_dir);

    (void)ow_mkdir(root);
    OW_ASSERT_EQ_INT(ow_mkdir(base_dir), 0);
    OW_ASSERT_EQ_INT(ow_mkdir(base_misn), 0);
    OW_ASSERT_EQ_INT(ow_mkdir(base_gry), 0);
    OW_ASSERT_EQ_INT(ow_mkdir(overlay_dir), 0);
    OW_ASSERT_EQ_INT(ow_mkdir(overlay_misn), 0);

    snprintf(p1, sizeof(p1), "%s/Rag01.MIS", base_misn);
    snprintf(p2, sizeof(p2), "%s/Q.gry", base_gry);
    snprintf(p3, sizeof(p3), "%s/rag01.mis", overlay_misn);
    snprintf(p_new, sizeof(p_new), "%s/Custom01.mis", overlay_misn);

    OW_ASSERT(write_file_bytes(p1, "BASE_RAG01", 10u));
    OW_ASSERT(write_file_bytes(p2, "BASE_QGRY", 9u));
    OW_ASSERT(write_file_bytes(p3, "OVERLAY_RAG01", 13u));

    /* Read-only mount (no overlay). */
    OW_ASSERT_EQ_INT(ow_vfs_mount(&vfs_ro, base_dir, NULL), OW_VFS_OK);
    OW_ASSERT_EQ_SIZE(ow_vfs_base_file_count(vfs_ro), 2u);
    OW_ASSERT_EQ_SIZE(ow_vfs_overlay_file_count(vfs_ro), 0u);
    OW_ASSERT_EQ_INT(ow_vfs_resolve(vfs_ro, "MISN\\rag01.mis", resolved, sizeof(resolved), &is_overlay), 1);
    OW_ASSERT_EQ_INT(is_overlay, 0);
    OW_ASSERT_EQ_INT(ow_vfs_resolve_write(vfs_ro, "misn\\new.mis", resolved, sizeof(resolved)),
                     OW_VFS_ERR_NO_OVERLAY);
    ow_vfs_unmount(vfs_ro);

    /* Base + writable overlay mount. */
    OW_ASSERT_EQ_INT(ow_vfs_mount(&vfs, base_dir, overlay_dir), OW_VFS_OK);
    OW_ASSERT_EQ_SIZE(ow_vfs_base_file_count(vfs), 2u);
    OW_ASSERT_EQ_SIZE(ow_vfs_overlay_file_count(vfs), 1u);

    /* Overlay takes precedence over base for Rag01.MIS. */
    OW_ASSERT_EQ_INT(ow_vfs_resolve(vfs, "MISN\\RAG01.MIS", resolved, sizeof(resolved), &is_overlay), 1);
    OW_ASSERT_EQ_INT(is_overlay, 1);
    OW_ASSERT_EQ_INT(ow_vfs_read_all(vfs, "misn\\RaG01.mIs", &data, &size), OW_VFS_OK);
    OW_ASSERT_EQ_SIZE(size, 13u);
    OW_ASSERT_MEMEQ(data, "OVERLAY_RAG01", 13u);
    ow_vfs_free(data);

    /* Unoverlaid file falls back to base. */
    OW_ASSERT_EQ_INT(ow_vfs_resolve(vfs, "GRY\\q.gry", resolved, sizeof(resolved), &is_overlay), 1);
    OW_ASSERT_EQ_INT(is_overlay, 0);
    OW_ASSERT_EQ_INT(ow_vfs_read_all(vfs, "gry/Q.GRY", &data, &size), OW_VFS_OK);
    OW_ASSERT_EQ_SIZE(size, 9u);
    OW_ASSERT_MEMEQ(data, "BASE_QGRY", 9u);
    ow_vfs_free(data);

    /* Missing file & traversal attempts. */
    OW_ASSERT_EQ_INT(ow_vfs_resolve(vfs, "misn\\missing.mis", resolved, sizeof(resolved), NULL), 0);
    OW_ASSERT_EQ_INT(ow_vfs_resolve(vfs, "..\\base\\Gry\\Q.gry", resolved, sizeof(resolved), NULL),
                     OW_VFS_ERR_TRAVERSAL);
    OW_ASSERT_EQ_INT(ow_vfs_resolve_write(vfs, "..\\base\\hack.mis", resolved, sizeof(resolved)),
                     OW_VFS_ERR_TRAVERSAL);

    /* Resolve write target inside overlay, write file, refresh overlay, read back. */
    OW_ASSERT_EQ_INT(ow_vfs_resolve_write(vfs, "misn\\Custom01.mis", resolved, sizeof(resolved)),
                     OW_VFS_OK);
    OW_ASSERT(strstr(resolved, "overlay") != NULL);
    OW_ASSERT(write_file_bytes(resolved, "NEW_CUSTOM", 10u));
    OW_ASSERT_EQ_INT(ow_vfs_refresh_overlay(vfs), OW_VFS_OK);
    OW_ASSERT_EQ_SIZE(ow_vfs_overlay_file_count(vfs), 2u);
    OW_ASSERT_EQ_INT(ow_vfs_resolve(vfs, "MISN\\custom01.MIS", resolved, sizeof(resolved), &is_overlay), 1);
    OW_ASSERT_EQ_INT(is_overlay, 1);

    ow_vfs_unmount(vfs);

    /* Cleanup temp files and dirs. */
    remove(p_new);
    remove(p3);
    remove(p2);
    remove(p1);
    ow_rmdir(overlay_misn);
    ow_rmdir(overlay_dir);
    ow_rmdir(base_gry);
    ow_rmdir(base_misn);
    ow_rmdir(base_dir);
    ow_rmdir(root);
}

static void test_synthetic_ff_archive(void)
{
    /* Build a valid 3-entry (+1 sentinel = 4 table slots) .ff archive in memory. */
    uint8_t buf[512];
    const uint32_t table_count = 4u;
    const uint32_t data_start = 4u + table_count * 44u; /* 180 */
    const char *p0 = "ALPHA_PAYLOAD";
    const char *p1 = "BETA";
    const char *p2 = "GAMMA_12345";
    uint32_t off0 = data_start;
    uint32_t off1 = off0 + 13u;
    uint32_t off2 = off1 + 4u;
    uint32_t off3 = off2 + 11u;
    ow_ff_vfs_archive *arc = NULL;
    ow_ff_vfs_entry_info info;
    const uint8_t *slice = NULL;
    uint32_t slice_sz = 0;
    uint8_t *copied = NULL;
    size_t copied_sz = 0;
    uint8_t bad[64];

    memset(buf, 0, sizeof(buf));
    wr_le32(buf, table_count);
    wr_le32(buf + 4u + 0u * 44u, off0);
    strcpy((char *)(buf + 4u + 0u * 44u + 4u), "Alpha.TXT");
    wr_le32(buf + 4u + 1u * 44u, off1);
    strcpy((char *)(buf + 4u + 1u * 44u + 4u), "beta.bin");
    wr_le32(buf + 4u + 2u * 44u, off2);
    strcpy((char *)(buf + 4u + 2u * 44u + 4u), "GammaFile.dpc");
    wr_le32(buf + 4u + 3u * 44u, off3); /* sentinel */

    memcpy(buf + off0, p0, 13u);
    memcpy(buf + off1, p1, 4u);
    memcpy(buf + off2, p2, 11u);

    OW_ASSERT_EQ_INT(ow_ff_vfs_open_memory(buf, off3, &arc), OW_VFS_OK);
    OW_ASSERT_EQ_U32(ow_ff_vfs_count(arc), 3u);

    OW_ASSERT_EQ_INT(ow_ff_vfs_find(arc, "alpha.txt", &info), 1);
    OW_ASSERT_EQ_U32(info.offset, off0);
    OW_ASSERT_EQ_U32(info.size, 13u);
    OW_ASSERT_EQ_U32(info.index, 0u);

    OW_ASSERT_EQ_INT(ow_ff_vfs_find(arc, "GAMMAFILE.DPC", &info), 1);
    OW_ASSERT_EQ_U32(info.offset, off2);
    OW_ASSERT_EQ_U32(info.size, 11u);

    OW_ASSERT_EQ_INT(ow_ff_vfs_get_slice(arc, "BETA.BIN", &slice, &slice_sz), 1);
    OW_ASSERT_EQ_U32(slice_sz, 4u);
    OW_ASSERT_MEMEQ(slice, "BETA", 4u);

    OW_ASSERT_EQ_INT(ow_ff_vfs_read_entry(arc, "ALPHA.TXT", &copied, &copied_sz), OW_VFS_OK);
    OW_ASSERT_EQ_SIZE(copied_sz, 13u);
    OW_ASSERT_MEMEQ(copied, "ALPHA_PAYLOAD", 13u);
    ow_vfs_free(copied);

    OW_ASSERT_EQ_INT(ow_ff_vfs_find(arc, "missing.txt", &info), 0);
    OW_ASSERT_EQ_INT(ow_ff_vfs_find(arc, "", &info), 0);
    ow_ff_vfs_close(arc);

    /* Malformed archive checks. */
    memset(bad, 0, sizeof(bad));
    OW_ASSERT_EQ_INT(ow_ff_vfs_open_memory(bad, 2u, &arc), OW_VFS_ERR_BAD_FORMAT);
    OW_ASSERT_EQ_INT(ow_ff_vfs_open_memory(bad, sizeof(bad), &arc), OW_VFS_ERR_BAD_FORMAT);
    wr_le32(bad, 99u); /* count exceeds buffer size */
    OW_ASSERT_EQ_INT(ow_ff_vfs_open_memory(bad, sizeof(bad), &arc), OW_VFS_ERR_BAD_FORMAT);

    /* Non-monotonic offsets rejected. */
    wr_le32(buf + 4u + 1u * 44u, off0 - 1u);
    OW_ASSERT_EQ_INT(ow_ff_vfs_open_memory(buf, off3, &arc), OW_VFS_ERR_BAD_FORMAT);
}

typedef struct gog_invert_ctx {
    const ow_vfs *vfs;
    size_t        checked;
    size_t        failed;
    size_t        misn_mis_count;
    size_t        netmisn_mis_count;
} gog_invert_ctx;

static int has_suffix_ci(const char *s, const char *suffix)
{
    size_t slen = strlen(s);
    size_t xlen = strlen(suffix);
    size_t i;
    if (slen < xlen) {
        return 0;
    }
    for (i = 0; i < xlen; i++) {
        char a = s[slen - xlen + i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 0x20);
        if (b >= 'A' && b <= 'Z') b = (char)(b + 0x20);
        if (a != b) {
            return 0;
        }
    }
    return 1;
}

static int invert_and_resolve_cb(const ow_vfs_entry_view *entry, void *vctx)
{
    gog_invert_ctx *ctx = (gog_invert_ctx *)vctx;
    char inverted[1024];
    char resolved[2048];
    int is_overlay = -1;
    size_t i;
    size_t len = strlen(entry->rel_orig);

    if (len + 1u > sizeof(inverted)) {
        ctx->failed++;
        return 1;
    }
    for (i = 0; i < len; i++) {
        char c = entry->rel_orig[i];
        if (c == '/') {
            inverted[i] = '\\';
        } else if (c >= 'a' && c <= 'z') {
            inverted[i] = (char)(c - 0x20);
        } else if (c >= 'A' && c <= 'Z') {
            inverted[i] = (char)(c + 0x20);
        } else {
            inverted[i] = c;
        }
    }
    inverted[len] = '\0';

    if (ow_vfs_resolve(ctx->vfs, inverted, resolved, sizeof(resolved), &is_overlay) != 1 ||
        is_overlay != 0 ||
        strcmp(resolved, entry->os_path) != 0) {
        fprintf(stderr, "GOG inverted-case resolve failed: '%s' -> '%s' (want '%s')\n",
                inverted, resolved, entry->os_path);
        ctx->failed++;
        return 1;
    }
    if (strncmp(entry->key_lower, "misn/", 5u) == 0 && has_suffix_ci(entry->key_lower, ".mis")) {
        ctx->misn_mis_count++;
    } else if (strncmp(entry->key_lower, "netmisn/", 8u) == 0 && has_suffix_ci(entry->key_lower, ".mis")) {
        ctx->netmisn_mis_count++;
    }
    ctx->checked++;
    return 0;
}

static void test_real_gog_install_readonly(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    ow_vfs *vfs = NULL;
    size_t base_count = 0u;
    gog_invert_ctx ictx;
    char resolved[2048];
    int is_overlay = -1;
    ow_ff_vfs_archive *units = NULL;
    ow_ff_vfs_archive *motion = NULL;
    ow_ff_vfs_archive *main_ff = NULL;
    ow_ff_vfs_entry_info info;
    const uint8_t *slice = NULL;
    uint32_t slice_sz = 0;
    /* Core assets the engine needs across retail CD, GOG, and innoextract installs. */
    const char *required_files[] = {
        "OUTWARS.MML",
        "OUTWARS.CMP",
        "SINTAB.DAT",
        "UNITS.FF",
        "MOTION.FF",
        "GRY\\OC.GRY",
        "GRY\\q.gry",
        "MISN\\RAG01.MIS",
        "MISN\\MIK01.MIS",
        "NETMISN\\MIKHAL1M.MIS",
        "structs/mik01.dpc",
        "STRUCTS\\MIK01.TPC",
        "STRUCTS\\mik01.gpc",
        "STRUCTS\\mik01.rpc",
        "SHELLDB\\MAIN.SPT",
        "SHELLDB\\MAIN.FF",
        "VOICES\\JET\\jetmik.wav"
    };
    size_t i;

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("SKIP test_real_gog_install_readonly (OW_TEST_GAME_DIR not set)\n");
        return;
    }

    OW_ASSERT_EQ_INT(ow_vfs_mount(&vfs, game_dir, NULL), OW_VFS_OK);
    base_count = ow_vfs_base_file_count(vfs);
    OW_ASSERT(base_count > 0u);
    OW_ASSERT_EQ_SIZE(ow_vfs_overlay_file_count(vfs), 0u);

    /* Verify EVERY file in the install resolves under inverted case + '\\' separators
     * without assuming a fixed total file count across GOG/innoextract/CD layouts. */
    memset(&ictx, 0, sizeof(ictx));
    ictx.vfs = vfs;
    OW_ASSERT_EQ_INT(ow_vfs_foreach_base(vfs, invert_and_resolve_cb, &ictx), OW_VFS_OK);
    OW_ASSERT_EQ_SIZE(ictx.failed, 0u);
    OW_ASSERT_EQ_SIZE(ictx.checked, base_count);
    OW_ASSERT(ictx.misn_mis_count >= 26u);
    OW_ASSERT(ictx.netmisn_mis_count >= 11u);

    /* Explicit mixed-case and separator checks for required engine files. */
    for (i = 0; i < sizeof(required_files) / sizeof(required_files[0]); i++) {
        OW_ASSERT_EQ_INT(ow_vfs_resolve(vfs, required_files[i], resolved, sizeof(resolved), &is_overlay), 1);
        OW_ASSERT_EQ_INT(is_overlay, 0);
    }

    /* Traversal checks against live game root. */
    OW_ASSERT_EQ_INT(ow_vfs_resolve(vfs, "..\\outwars.exe", resolved, sizeof(resolved), NULL),
                     OW_VFS_ERR_TRAVERSAL);
    OW_ASSERT_EQ_INT(ow_vfs_resolve(vfs, "misn\\..\\..\\outwars.exe", resolved, sizeof(resolved), NULL),
                     OW_VFS_ERR_TRAVERSAL);
    OW_ASSERT_EQ_INT(ow_vfs_resolve_write(vfs, "misn\\nope.mis", resolved, sizeof(resolved)),
                     OW_VFS_ERR_NO_OVERLAY);

    /* Verify units.ff via VFS (120 entries, exact offsets/sizes matching tools/ff_tool.py). */
    OW_ASSERT_EQ_INT(ow_ff_vfs_open(vfs, "UNITS.FF", &units), OW_VFS_OK);
    OW_ASSERT_EQ_U32(ow_ff_vfs_count(units), 120u);

    OW_ASSERT_EQ_INT(ow_ff_vfs_find(units, "ASSAULT_FA.DPC", &info), 1);
    OW_ASSERT_EQ_U32(info.offset, 5328u);
    OW_ASSERT_EQ_U32(info.size, 35816u);

    OW_ASSERT_EQ_INT(ow_ff_vfs_find(units, "assault_fa.tpc", &info), 1);
    OW_ASSERT_EQ_U32(info.offset, 41144u);
    OW_ASSERT_EQ_U32(info.size, 175884u);
    OW_ASSERT_EQ_INT(ow_ff_vfs_get_slice(units, "ASSAULT_FA.TPC", &slice, &slice_sz), 1);
    OW_ASSERT_EQ_U32(slice_sz, 175884u);
    OW_ASSERT_MEMEQ(slice, "TCPM", 4u);

    OW_ASSERT_EQ_INT(ow_ff_vfs_find(units, "WALKINGSMALLBERZERKER.TPC", &info), 1);
    OW_ASSERT_EQ_U32(info.offset, 9443204u);
    OW_ASSERT_EQ_U32(info.size, 25688u);

    OW_ASSERT_EQ_INT(ow_ff_vfs_find(units, "BigTank.Dpc", &info), 1);
    OW_ASSERT_EQ_U32(info.offset, 1296272u);
    OW_ASSERT_EQ_U32(info.size, 8812u);

    OW_ASSERT_EQ_INT(ow_ff_vfs_find(units, "no_such_unit.dpc", &info), 0);
    ow_ff_vfs_close(units);

    /* Verify motion.ff via VFS. */
    OW_ASSERT_EQ_INT(ow_ff_vfs_open(vfs, "MOTION.FF", &motion), OW_VFS_OK);
    OW_ASSERT(ow_ff_vfs_count(motion) > 0u);
    ow_ff_vfs_close(motion);

    /* Verify shelldb/main.ff via VFS (19 entries, exact offsets/sizes). */
    OW_ASSERT_EQ_INT(ow_ff_vfs_open(vfs, "SHELLDB\\MAIN.FF", &main_ff), OW_VFS_OK);
    OW_ASSERT_EQ_U32(ow_ff_vfs_count(main_ff), 19u);

    OW_ASSERT_EQ_INT(ow_ff_vfs_find(main_ff, "BURN00.PCX", &info), 1);
    OW_ASSERT_EQ_U32(info.offset, 884u);
    OW_ASSERT_EQ_U32(info.size, 9797u);
    OW_ASSERT_EQ_INT(ow_ff_vfs_get_slice(main_ff, "burn00.pcx", &slice, &slice_sz), 1);
    OW_ASSERT_EQ_U32(slice[0], 0x0Au); /* PCX manufacturer byte */

    OW_ASSERT_EQ_INT(ow_ff_vfs_find(main_ff, "BUTTON_D.PCX", &info), 1);
    OW_ASSERT_EQ_U32(info.offset, 129086u);
    OW_ASSERT_EQ_U32(info.size, 1410u);

    OW_ASSERT_EQ_INT(ow_ff_vfs_find(main_ff, "main2.pcx", &info), 1);
    OW_ASSERT_EQ_U32(info.offset, 145828u);
    OW_ASSERT_EQ_U32(info.size, 582823u);
    OW_ASSERT_EQ_INT(ow_ff_vfs_get_slice(main_ff, "MAIN2.PCX", &slice, &slice_sz), 1);
    OW_ASSERT_EQ_U32(slice[0], 0x0Au);

    ow_ff_vfs_close(main_ff);
    ow_vfs_unmount(vfs);
}

int main(void)
{
    OW_RUN_TEST(test_path_normalization);
    OW_RUN_TEST(test_synthetic_mount_and_overlay);
    OW_RUN_TEST(test_synthetic_ff_archive);
    OW_RUN_TEST(test_real_gog_install_readonly);
    OW_TEST_FINISH("test_vfs");
}

#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "standalone/ow_game.h"
#include "standalone/ow_replay.h"
#include "standalone/ow_sim.h"
#include "vfs/ow_asset_setup.h"
#include "vfs/ow_iso9660.h"
#include "vfs/ow_vfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

static int g_failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        g_failures++; \
    } \
} while (0)

static void set_env_var(const char *k, const char *v)
{
#if defined(_WIN32)
    _putenv_s(k, v ? v : "");
#else
    if (v == NULL) {
        unsetenv(k);
    } else {
        setenv(k, v, 1);
    }
#endif
}

static void make_dir(const char *p)
{
#if defined(_WIN32)
    (void)_mkdir(p);
#else
    (void)mkdir(p, 0755);
#endif
}

static void join_p(char *dst, size_t cap, const char *dir, const char *rel)
{
    size_t ld = strlen(dir);
    size_t lr = strlen(rel);
    if (ld + 1u + lr + 1u > cap) {
        if (cap > 0u) dst[0] = '\0';
        return;
    }
    memcpy(dst, dir, ld);
    dst[ld] = '/';
    memcpy(dst + ld + 1u, rel, lr + 1u);
}

static int write_bytes_file(const char *path, const uint8_t *data, size_t len)
{
    FILE *fp = fopen(path, "wb");
    if (fp == NULL) return -1;
    if (len > 0u && fwrite(data, 1u, len, fp) != len) {
        fclose(fp);
        return -1;
    }
    fclose(fp);
    return 0;
}

static int read_bytes_file(const char *path, uint8_t **out_data, size_t *out_len)
{
    FILE *fp = fopen(path, "rb");
    long sz;
    uint8_t *buf;
    if (fp == NULL) return -1;
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return -1; }
    sz = ftell(fp);
    if (sz < 0) { fclose(fp); return -1; }
    if (fseek(fp, 0, SEEK_SET) != 0) { fclose(fp); return -1; }
    buf = (uint8_t *)malloc((size_t)sz + 1u);
    if (buf == NULL) { fclose(fp); return -1; }
    if (sz > 0 && fread(buf, 1u, (size_t)sz, fp) != (size_t)sz) {
        free(buf);
        fclose(fp);
        return -1;
    }
    buf[(size_t)sz] = 0u;
    fclose(fp);
    *out_data = buf;
    *out_len = (size_t)sz;
    return 0;
}

/* ---------------------------------------------------------------------------
 * Minimal Synthetic ISO 9660 / Joliet / Raw 2352B .BIN Image Builder
 * --------------------------------------------------------------------------- */

static void wr_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
}

static void wr_be16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)((v >> 8u) & 0xFFu);
    p[1] = (uint8_t)(v & 0xFFu);
}

static void wr_both16(uint8_t *p, uint16_t v)
{
    wr_le16(p, v);
    wr_be16(p + 2u, v);
}

static void wr_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
    p[2] = (uint8_t)((v >> 16u) & 0xFFu);
    p[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

static void wr_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)((v >> 24u) & 0xFFu);
    p[1] = (uint8_t)((v >> 16u) & 0xFFu);
    p[2] = (uint8_t)((v >> 8u) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static void wr_both32(uint8_t *p, uint32_t v)
{
    wr_le32(p, v);
    wr_be32(p + 4u, v);
}

typedef struct syn_iso_file {
    const char    *dir_name; /* NULL = root, else single top-level directory */
    const char    *file_name;
    const uint8_t *data;
    size_t         size;
} syn_iso_file;

static size_t append_dir_rec(uint8_t *sec, size_t pos, uint32_t lba, uint32_t size,
                             int is_dir, const char *name, int joliet)
{
    uint8_t id_buf[128];
    size_t id_len = 0u;
    size_t rec_len;
    size_t i;

    if (name == NULL) {
        id_buf[0] = 0x00u;
        id_len = 1u;
    } else if (strcmp(name, "..") == 0) {
        id_buf[0] = 0x01u;
        id_len = 1u;
    } else if (joliet) {
        size_t n = strlen(name);
        for (i = 0u; i < n && id_len + 2u <= sizeof(id_buf); i++) {
            id_buf[id_len++] = 0x00u;
            id_buf[id_len++] = (uint8_t)name[i];
        }
    } else {
        id_len = strlen(name);
        if (id_len > sizeof(id_buf)) id_len = sizeof(id_buf);
        memcpy(id_buf, name, id_len);
    }

    rec_len = 33u + id_len;
    if ((rec_len & 1u) != 0u) rec_len++;
    if (pos + rec_len > 2048u) return pos;

    memset(sec + pos, 0, rec_len);
    sec[pos + 0u] = (uint8_t)rec_len;
    wr_both32(sec + pos + 2u, lba);
    wr_both32(sec + pos + 10u, size);
    sec[pos + 25u] = is_dir ? 0x02u : 0x00u;
    wr_both16(sec + pos + 28u, 1u);
    sec[pos + 32u] = (uint8_t)id_len;
    memcpy(sec + pos + 33u, id_buf, id_len);
    return pos + rec_len;
}

/* Builds a complete cooked 2048B or raw 2352B (Mode 1 or Mode 2 Form 1) ISO image
 * with optional Joliet UCS-2BE SVD tree. */
static uint8_t *build_synthetic_iso(const syn_iso_file *files, size_t nfiles,
                                    int with_joliet, uint32_t stride, uint32_t data_off,
                                    size_t *out_bytes)
{
    const char *dirs[8];
    uint32_t dir_lbas[8];
    size_t ndirs = 0u;
    uint32_t *file_lbas;
    uint32_t next_lba;
    uint32_t root_pvd_lba;
    uint32_t root_joliet_lba = 0u;
    uint32_t jdir_lbas[8];
    uint8_t *img;
    size_t i, d;

    /* Collect unique top-level subdirectories. */
    for (i = 0u; i < nfiles; i++) {
        if (files[i].dir_name == NULL) continue;
        {
            int found = 0;
            for (d = 0u; d < ndirs; d++) {
                if (strcmp(dirs[d], files[i].dir_name) == 0) { found = 1; break; }
            }
            if (!found && ndirs < 8u) {
                dirs[ndirs++] = files[i].dir_name;
            }
        }
    }

    next_lba = with_joliet ? 19u : 18u; /* LBA 16=PVD, 17=SVD(opt)/Term, 18=Term(opt) */
    root_pvd_lba = next_lba++;
    for (d = 0u; d < ndirs; d++) dir_lbas[d] = next_lba++;
    if (with_joliet) {
        root_joliet_lba = next_lba++;
        for (d = 0u; d < ndirs; d++) jdir_lbas[d] = next_lba++;
    }

    file_lbas = (uint32_t *)calloc(nfiles + 1u, sizeof(uint32_t));
    for (i = 0u; i < nfiles; i++) {
        uint32_t secs = (uint32_t)((files[i].size + 2047u) / 2048u);
        if (secs == 0u) secs = 1u;
        file_lbas[i] = next_lba;
        next_lba += secs;
    }

    *out_bytes = (size_t)next_lba * (size_t)stride;
    img = (uint8_t *)calloc(1u, *out_bytes);
    if (img == NULL) { free(file_lbas); return NULL; }

    /* Fill raw 2352B CD-ROM sync headers if raw mode. */
    if (stride == 2352u) {
        static const uint8_t sync[12] = { 0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0 };
        uint32_t l;
        for (l = 0u; l < next_lba; l++) {
            uint8_t *raw = img + (size_t)l * 2352u;
            memcpy(raw, sync, 12u);
            raw[15] = (data_off == 24u) ? 2u : 1u;
        }
    }

    /* Helper macro to obtain 2048B user data pointer for an LBA. */
#define SEC_PTR(lba) (img + (size_t)(lba) * (size_t)stride + (size_t)data_off)

    /* LBA 16: Primary Volume Descriptor (PVD) */
    {
        uint8_t *pvd = SEC_PTR(16u);
        pvd[0] = 1u;
        memcpy(pvd + 1u, "CD001", 5u);
        pvd[6] = 1u;
        memset(pvd + 40u, ' ', 32u);
        memcpy(pvd + 40u, "OUTWARS_CD1", 11u);
        wr_both32(pvd + 80u, next_lba);
        wr_both16(pvd + 120u, 1u);
        wr_both16(pvd + 124u, 1u);
        wr_both16(pvd + 128u, 2048u);
        append_dir_rec(pvd, 156u, root_pvd_lba, 2048u, 1, NULL, 0);
    }

    /* Optional LBA 17: Joliet SVD (UCS-2 Level 3) */
    if (with_joliet) {
        static const char *jvid = "Outwars Retail";
        uint8_t *svd = SEC_PTR(17u);
        size_t k;
        svd[0] = 2u;
        memcpy(svd + 1u, "CD001", 5u);
        svd[6] = 1u;
        for (k = 0u; k < strlen(jvid); k++) {
            svd[40u + k * 2u]      = 0x00u;
            svd[40u + k * 2u + 1u] = (uint8_t)jvid[k];
        }
        wr_both32(svd + 80u, next_lba);
        svd[88u] = 0x25u; svd[89u] = 0x2Fu; svd[90u] = 0x45u; /* Joliet Level 3 */
        wr_both16(svd + 120u, 1u);
        wr_both16(svd + 124u, 1u);
        wr_both16(svd + 128u, 2048u);
        append_dir_rec(svd, 156u, root_joliet_lba, 2048u, 1, NULL, 0);
    }

    /* Terminator VD */
    {
        uint8_t *term = SEC_PTR(with_joliet ? 18u : 17u);
        term[0] = 255u;
        memcpy(term + 1u, "CD001", 5u);
        term[6] = 1u;
    }

    /* Populate PVD root & subdirs */
    {
        uint8_t *rsec = SEC_PTR(root_pvd_lba);
        size_t pos = 0u;
        pos = append_dir_rec(rsec, pos, root_pvd_lba, 2048u, 1, NULL, 0);
        pos = append_dir_rec(rsec, pos, root_pvd_lba, 2048u, 1, "..", 0);
        for (d = 0u; d < ndirs; d++) {
            pos = append_dir_rec(rsec, pos, dir_lbas[d], 2048u, 1, dirs[d], 0);
        }
        for (i = 0u; i < nfiles; i++) {
            if (files[i].dir_name == NULL) {
                char fn[128];
                snprintf(fn, sizeof(fn), "%s;1", files[i].file_name);
                pos = append_dir_rec(rsec, pos, file_lbas[i], (uint32_t)files[i].size, 0, fn, 0);
            }
        }
        for (d = 0u; d < ndirs; d++) {
            uint8_t *dsec = SEC_PTR(dir_lbas[d]);
            size_t dpos = 0u;
            dpos = append_dir_rec(dsec, dpos, dir_lbas[d], 2048u, 1, NULL, 0);
            dpos = append_dir_rec(dsec, dpos, root_pvd_lba, 2048u, 1, "..", 0);
            for (i = 0u; i < nfiles; i++) {
                if (files[i].dir_name != NULL && strcmp(files[i].dir_name, dirs[d]) == 0) {
                    char fn[128];
                    snprintf(fn, sizeof(fn), "%s;1", files[i].file_name);
                    dpos = append_dir_rec(dsec, dpos, file_lbas[i], (uint32_t)files[i].size, 0, fn, 0);
                }
            }
        }
    }

    /* Populate Joliet UCS-2BE root & subdirs */
    if (with_joliet) {
        uint8_t *rsec = SEC_PTR(root_joliet_lba);
        size_t pos = 0u;
        pos = append_dir_rec(rsec, pos, root_joliet_lba, 2048u, 1, NULL, 1);
        pos = append_dir_rec(rsec, pos, root_joliet_lba, 2048u, 1, "..", 1);
        for (d = 0u; d < ndirs; d++) {
            pos = append_dir_rec(rsec, pos, jdir_lbas[d], 2048u, 1, dirs[d], 1);
        }
        for (i = 0u; i < nfiles; i++) {
            if (files[i].dir_name == NULL) {
                char fn[128];
                snprintf(fn, sizeof(fn), "%s;1", files[i].file_name);
                pos = append_dir_rec(rsec, pos, file_lbas[i], (uint32_t)files[i].size, 0, fn, 1);
            }
        }
        for (d = 0u; d < ndirs; d++) {
            uint8_t *dsec = SEC_PTR(jdir_lbas[d]);
            size_t dpos = 0u;
            dpos = append_dir_rec(dsec, dpos, jdir_lbas[d], 2048u, 1, NULL, 1);
            dpos = append_dir_rec(dsec, dpos, root_joliet_lba, 2048u, 1, "..", 1);
            for (i = 0u; i < nfiles; i++) {
                if (files[i].dir_name != NULL && strcmp(files[i].dir_name, dirs[d]) == 0) {
                    char fn[128];
                    snprintf(fn, sizeof(fn), "%s;1", files[i].file_name);
                    dpos = append_dir_rec(dsec, dpos, file_lbas[i], (uint32_t)files[i].size, 0, fn, 1);
                }
            }
        }
    }

    /* Write file extents across sectors */
    for (i = 0u; i < nfiles; i++) {
        size_t rem = files[i].size;
        size_t off = 0u;
        uint32_t lba = file_lbas[i];
        while (rem > 0u) {
            size_t chunk = (rem < 2048u) ? rem : 2048u;
            memcpy(SEC_PTR(lba), files[i].data + off, chunk);
            off += chunk;
            rem -= chunk;
            lba++;
        }
    }

#undef SEC_PTR
    free(file_lbas);
    return img;
}

/* ---------------------------------------------------------------------------
 * Minimal Synthetic ZIP Archive Builder (STORE, DEFLATE, & Security Payloads)
 * --------------------------------------------------------------------------- */

static uint32_t test_crc32(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;
    int b;
    for (i = 0u; i < len; i++) {
        crc ^= (uint32_t)data[i];
        for (b = 0; b < 8; b++) {
            crc = (crc >> 1u) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
        }
    }
    return ~crc;
}

typedef struct syn_zip_item {
    const char    *name;
    uint16_t       method;
    const uint8_t *comp_data;
    size_t         comp_len;
    uint32_t       uncomp_size;
    uint32_t       crc32;
    uint16_t       ver_made;
    uint32_t       ext_attr;
} syn_zip_item;

static uint8_t *build_synthetic_zip(const syn_zip_item *items, size_t count, size_t *out_len)
{
    size_t cap = 4096u;
    size_t pos = 0u;
    uint8_t *buf;
    uint32_t *local_offs;
    uint32_t cd_start;
    uint32_t cd_size;
    size_t i;

    for (i = 0u; i < count; i++) {
        cap += 128u + strlen(items[i].name) * 2u + items[i].comp_len;
    }
    buf = (uint8_t *)calloc(1u, cap);
    local_offs = (uint32_t *)calloc(count + 1u, sizeof(uint32_t));
    if (buf == NULL || local_offs == NULL) {
        free(buf); free(local_offs); return NULL;
    }

    for (i = 0u; i < count; i++) {
        uint16_t nlen = (uint16_t)strlen(items[i].name);
        local_offs[i] = (uint32_t)pos;
        wr_le32(buf + pos + 0u,  0x04034B50u);
        wr_le16(buf + pos + 4u,  20u);
        wr_le16(buf + pos + 8u,  items[i].method);
        wr_le32(buf + pos + 14u, items[i].crc32);
        wr_le32(buf + pos + 18u, (uint32_t)items[i].comp_len);
        wr_le32(buf + pos + 22u, items[i].uncomp_size);
        wr_le16(buf + pos + 26u, nlen);
        pos += 30u;
        memcpy(buf + pos, items[i].name, nlen);
        pos += nlen;
        if (items[i].comp_len > 0u && items[i].comp_data != NULL) {
            memcpy(buf + pos, items[i].comp_data, items[i].comp_len);
            pos += items[i].comp_len;
        }
    }

    cd_start = (uint32_t)pos;
    for (i = 0u; i < count; i++) {
        uint16_t nlen = (uint16_t)strlen(items[i].name);
        wr_le32(buf + pos + 0u,  0x02014B50u);
        wr_le16(buf + pos + 4u,  items[i].ver_made ? items[i].ver_made : 20u);
        wr_le16(buf + pos + 6u,  20u);
        wr_le16(buf + pos + 10u, items[i].method);
        wr_le32(buf + pos + 16u, items[i].crc32);
        wr_le32(buf + pos + 20u, (uint32_t)items[i].comp_len);
        wr_le32(buf + pos + 24u, items[i].uncomp_size);
        wr_le16(buf + pos + 28u, nlen);
        wr_le32(buf + pos + 38u, items[i].ext_attr);
        wr_le32(buf + pos + 42u, local_offs[i]);
        pos += 46u;
        memcpy(buf + pos, items[i].name, nlen);
        pos += nlen;
    }
    cd_size = (uint32_t)pos - cd_start;

    wr_le32(buf + pos + 0u,  0x06054B50u);
    wr_le16(buf + pos + 8u,  (uint16_t)count);
    wr_le16(buf + pos + 10u, (uint16_t)count);
    wr_le32(buf + pos + 12u, cd_size);
    wr_le32(buf + pos + 16u, cd_start);
    pos += 22u;

    free(local_offs);
    *out_len = pos;
    return buf;
}

/* ---------------------------------------------------------------------------
 * Test 1: ISO 9660 + Joliet + Raw 2352B .BIN & VFS Virtual Mount
 * --------------------------------------------------------------------------- */

static void test_iso9660_and_vfs(const char *tmp_dir)
{
    static const uint8_t mml_data[] = "Mik01\r\nRag01\r\n";
    static const uint8_t mis_data[] = "SYNTH_MIS_PAYLOAD_0123456789";
    static const uint8_t readme_data[] = "Outwars Retail ReadMe";
    syn_iso_file files[4];
    uint8_t *iso_buf;
    size_t iso_len = 0u;
    ow_iso9660 *iso = NULL;
    ow_iso9660_info info;
    uint8_t *rd = NULL;
    size_t rd_sz = 0u;
    ow_vfs *vfs = NULL;
    char iso_path[512];
    int mode;

    files[0].dir_name = NULL;      files[0].file_name = "OUTWARS.MML"; files[0].data = mml_data;    files[0].size = sizeof(mml_data) - 1u;
    files[1].dir_name = NULL;      files[1].file_name = "README.";     files[1].data = readme_data; files[1].size = sizeof(readme_data) - 1u;
    files[2].dir_name = "misn";    files[2].file_name = "Mik01.mis";   files[2].data = mis_data;    files[2].size = sizeof(mis_data) - 1u;
    files[3].dir_name = "structs"; files[3].file_name = "mik01.dpc";   files[3].data = mis_data;    files[3].size = 16u;

    /* Exercise all 4 image variants:
     * 0: 2048B PVD only, 1: 2048B Joliet SVD, 2: 2352B Mode 1 .bin, 3: 2352B Mode 2 Form 1 .bin */
    for (mode = 0; mode < 4; mode++) {
        uint32_t stride   = (mode >= 2) ? 2352u : 2048u;
        uint32_t data_off = (mode == 2) ? 16u : ((mode == 3) ? 24u : 0u);
        int joliet        = (mode >= 1) ? 1 : 0;

        iso_buf = build_synthetic_iso(files, 4u, joliet, stride, data_off, &iso_len);
        CHECK(iso_buf != NULL, "build_synthetic_iso allocated");

        CHECK(ow_iso9660_open_memory(iso_buf, iso_len, 1, &iso) == OW_ISO_OK,
              "ow_iso9660_open_memory succeeded");
        CHECK(ow_iso9660_get_info(iso, &info) == OW_ISO_OK, "ow_iso9660_get_info");
        CHECK(info.sector_stride == stride, "sector_stride matches image geometry");
        CHECK(info.data_offset == data_off, "data_offset matches Mode 1/2/cooked");
        CHECK(info.has_joliet == joliet, "has_joliet matches SVD presence");
        CHECK(info.file_count == 4u, "expected 4 indexed files");
        CHECK(info.dir_count == 2u, "expected 2 indexed directories");

        /* Case-insensitive backslash lookup + ';1' & trailing '.' stripping */
        CHECK(ow_iso9660_read_path(iso, "MISN\\MIK01.MIS", &rd, &rd_sz) == OW_ISO_OK,
              "case-insensitive backslash lookup");
        CHECK(rd_sz == sizeof(mis_data) - 1u && memcmp(rd, mis_data, rd_sz) == 0,
              "Mik01.mis bytes exact match");
        ow_iso9660_free(rd); rd = NULL;

        CHECK(ow_iso9660_read_path(iso, "readme", &rd, &rd_sz) == OW_ISO_OK,
              "trailing dot stripped on README.");
        CHECK(rd_sz == sizeof(readme_data) - 1u && memcmp(rd, readme_data, rd_sz) == 0,
              "README bytes match");
        ow_iso9660_free(rd); rd = NULL;

        ow_iso9660_close(iso);
        iso = NULL;

        /* Verify ow_vfs_mount_iso_memory & ow_vfs_mount_iso (disk) */
        CHECK(ow_vfs_mount_iso_memory(&vfs, iso_buf, iso_len, 1, NULL) == OW_VFS_OK,
              "ow_vfs_mount_iso_memory succeeded");
        CHECK(ow_vfs_is_virtual(vfs) == 1, "ow_vfs_is_virtual == 1");
        CHECK(ow_vfs_exists(vfs, "OUTWARS.MML") == 1, "vfs_exists outwars.mml");
        CHECK(ow_vfs_exists(vfs, "misn\\Mik01.MIS") == 1, "vfs_exists misn/Mik01.mis");
        CHECK(ow_vfs_read_all(vfs, "misn/mik01.mis", &rd, &rd_sz) == OW_VFS_OK,
              "vfs_read_all from ISO memory");
        CHECK(rd_sz == sizeof(mis_data) - 1u && memcmp(rd, mis_data, rd_sz) == 0,
              "vfs_read_all payload match");
        ow_vfs_free(rd); rd = NULL;

        {
            ow_asset_validation val;
            CHECK(ow_asset_validate_vfs(vfs, &val) == OW_ASSET_OK && val.valid == 1,
                  "ow_asset_validate_vfs passes on mounted ISO");
            CHECK(val.mis_count == 1u && val.has_outwars_mml && val.has_structs,
                  "validation fields match synthetic ISO");
        }
        ow_vfs_unmount(vfs);
        vfs = NULL;

        if (mode == 2) {
            /* Also exercise on-disk file open + ow_asset_detect_source on raw 2352B .bin */
            join_p(iso_path, sizeof(iso_path), tmp_dir, "outwars_mode1.bin");
            CHECK(write_bytes_file(iso_path, iso_buf, iso_len) == 0, "write mode1 .bin");
            CHECK(ow_asset_detect_source(iso_path) == OW_ASSET_SRC_ISO,
                  "ow_asset_detect_source recognizes raw 2352B .bin as ISO");
            CHECK(ow_vfs_mount_iso(&vfs, iso_path, NULL) == OW_VFS_OK,
                  "ow_vfs_mount_iso on disk .bin");
            {
                FILE *tf = ow_vfs_open_read(vfs, "outwars.mml");
                char line[64];
                CHECK(tf != NULL, "ow_vfs_open_read tmpfile bridge from ISO");
                if (tf != NULL) {
                    memset(line, 0, sizeof(line));
                    CHECK(fread(line, 1u, 5u, tf) == 5u && memcmp(line, "Mik01", 5u) == 0,
                          "ow_vfs_open_read bytes match");
                    fclose(tf);
                }
            }
            ow_vfs_unmount(vfs);
            vfs = NULL;
        }

        free(iso_buf);
    }

    printf("PASS test_iso9660_and_vfs (cooked 2048B + Joliet + raw 2352B Mode 1 & Mode 2)\n");
}

/* ---------------------------------------------------------------------------
 * Test 2: Real GOG Mik01 Packed Into Temp ISO -> End-to-End ow_sim Victory!
 * --------------------------------------------------------------------------- */

static void test_real_mik01_iso_end_to_end(const char *tmp_dir)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    const char *rel_files[6] = {
        "outwars.mml",
        "misn/Mik01.mis",
        "structs/mik01.dpc",
        "structs/mik01.tpc",
        "structs/mik01.gpc",
        "structs/mik01.rpc"
    };
    const char *dir_names[6]  = { NULL, "misn", "structs", "structs", "structs", "structs" };
    const char *file_names[6] = { "outwars.mml", "Mik01.mis", "mik01.dpc", "mik01.tpc", "mik01.gpc", "mik01.rpc" };
    uint8_t *loaded[6];
    size_t loaded_sz[6];
    syn_iso_file iso_files[6];
    size_t count = 0u;
    size_t i;
    uint8_t *iso_buf = NULL;
    size_t iso_len = 0u;
    char iso_path[512];
    char extract_dir[512];

    memset(loaded, 0, sizeof(loaded));
    memset(loaded_sz, 0, sizeof(loaded_sz));

    if (game_dir == NULL || game_dir[0] == '\0') {
        const char *fallback = "/mnt/c/Users/Andrei/OpenOutwars-work/outwars-gog";
        char probe[512];
        snprintf(probe, sizeof(probe), "%s/misn/Mik01.mis", fallback);
        {
            FILE *fp = fopen(probe, "rb");
            if (fp != NULL) {
                fclose(fp);
                game_dir = fallback;
            }
        }
    }

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("SKIP test_real_mik01_iso_end_to_end (no read-only retail Outwars dir found)\n");
        return;
    }

    for (i = 0u; i < 6u; i++) {
        char full[512];
        snprintf(full, sizeof(full), "%s/%s", game_dir, rel_files[i]);
        if (read_bytes_file(full, &loaded[count], &loaded_sz[count]) == 0) {
            iso_files[count].dir_name  = dir_names[i];
            iso_files[count].file_name = file_names[i];
            iso_files[count].data      = loaded[count];
            iso_files[count].size      = loaded_sz[count];
            count++;
        }
    }
    if (count < 3u) {
        for (i = 0u; i < count; i++) free(loaded[i]);
        printf("SKIP test_real_mik01_iso_end_to_end (incomplete game_dir %s)\n", game_dir);
        return;
    }

    iso_buf = build_synthetic_iso(iso_files, count, 1, 2048u, 0u, &iso_len);
    CHECK(iso_buf != NULL, "real Mik01 Joliet ISO built");
    join_p(iso_path, sizeof(iso_path), tmp_dir, "mik01_retail_test.iso");
    CHECK(write_bytes_file(iso_path, iso_buf, iso_len) == 0, "wrote mik01_retail_test.iso");

    /* Mount directly into ow_game via game_iso (ZERO extraction!) and play Mik01! */
    {
        ow_game_config gcfg;
        ow_game *game = NULL;
        ow_replay_script script;
        ow_replay_result res;
        static const char *mik01_csv =
            "frame,actions_hex,mouse_dx,mouse_dy,dt_ms\n"
            "0,0x01,827,0,33\n"
            "160,0x01,-316,0,33\n"
            "161,0x01,0.0,0.0,33\n"
            "1320,0x01,512,0,33\n"
            "1321,0x01,0.0,0.0,33\n"
            "1800,0x00,0.0,0.0,33\n";

        ow_game_config_defaults(&gcfg);
        gcfg.game_iso      = iso_path;
        gcfg.headless      = 1;
        gcfg.offscreen     = 1;
        gcfg.enable_audio  = 0;
        gcfg.enable_input  = 0;
        gcfg.renderer_name = "none";

        CHECK(ow_game_create(&gcfg, &game) == 0, "ow_game_create with game_iso");
        if (game != NULL) {
            CHECK(ow_vfs_is_virtual(ow_game_vfs(game)) == 1, "game VFS is virtual ISO");
            CHECK(ow_game_load_mission(game, "Mik01", NULL, 42u) == 0,
                  "ow_game_load_mission(Mik01) straight from ISO");
            CHECK(ow_replay_parse_csv(mik01_csv, &script) == 0, "parse Mik01 replay");
            CHECK(ow_replay_run(ow_game_sim(game), &script, 33u, 1, &res) == 0,
                  "run Mik01 replay on ISO-backed sim");
            CHECK(res.mission_result == OW_MISSION_VICTORY && res.victory == 1,
                  "Mik01 loaded from ISO achieved victory (result=4)");
            printf("PASS test_real_mik01_iso_end_to_end: frames=%lu result=%d hash=%s\n",
                   (unsigned long)res.frames_executed, (int)res.mission_result, res.state_hash);
            ow_replay_free(&script);
            ow_game_destroy(game);
        }
    }

    /* Also test ow_asset_import extracting the ISO cleanly to disk */
    {
        ow_asset_import_result imp;
        join_p(extract_dir, sizeof(extract_dir), tmp_dir, "iso_extracted");
        CHECK(ow_asset_import(iso_path, extract_dir, NULL, NULL, &imp) == OW_ASSET_OK,
              "ow_asset_import extracted real Mik01 ISO");
        CHECK(imp.source_kind == OW_ASSET_SRC_ISO && imp.files_imported == (uint32_t)count,
              "ISO import file count matches");
    }

    free(iso_buf);
    for (i = 0u; i < count; i++) free(loaded[i]);
}

/* ---------------------------------------------------------------------------
 * Test 3: Pure-C11 ZIP (STORE + DEFLATE Fixed + DEFLATE Dynamic + Security)
 * --------------------------------------------------------------------------- */

static void test_zip_extract_and_security(const char *tmp_dir)
{
    /* 1. Valid ZIP with nested top-level folder ("Outwars/") containing:
     *    - Stored outwars.mml
     *    - Fixed-Huffman DEFLATE misn/demo.mis ("OUTWARS_DEFLATE_FIXED_TEST")
     *    - Dynamic-Huffman DEFLATE structs/demo.dpc (repeated pattern using LZ77 backrefs!)
     *    - 0-byte stored placeholder
     *
     * Raw RFC 1951 DEFLATE streams verified via zlib.compressobj(wbits=-15):
     *   a) Fixed Huffman for "OUTWARS_DEFLATE_FIXED_TEST":
     *      b"OUTWARS_DEFLATE_FIXED_TEST" ->
     *      0xf3,0x0f,0x0d,0x09,0x77,0x0c,0x0a,0x8e,0x77,0x71,0x75,0xf3,0x71,0x0c,0x71,0x8d,
     *      0x77,0xf3,0x8c,0x70,0x75,0x89,0x0f,0x71,0x0d,0x0e,0x01,0x00  (wait - let's construct
     *      a clean verified RFC 1951 fixed-Huffman stream directly AND a dynamic-Huffman stream!).
     */
    /* Clean RFC 1951 Fixed Huffman stream for "AAAAABBBBB":
     * Let's encode with exact RFC 1951 bit order (LSB-first):
     *   BFINAL=1 (1b: 1)
     *   BTYPE=01 (2b: 01 -> bit0=1, bit1=0)
     *   'A' (0x41=65): fixed 8-bit code = 0x30 + 65 = 0x71 (01110001), reversed MSB->LSB = 10001110
     *   len 4 (sym 258 -> 7-bit code 0000010, rev = 0100000), dist 1 (sym 0 -> 5-bit 00000)
     *   'B' (0x42=66): fixed 8-bit code = 0x72 (01110010), rev = 01001110
     *   len 4 (sym 258 -> rev 0100000), dist 1 (sym 0 -> 00000)
     *   EOB (sym 256 -> 7-bit 0000000)
     *
     * Bitstream (LSB first):
     *   b0..b2:   1, 1, 0                     (3 bits)
     *   b3..b10:  0, 1, 1, 1, 0, 0, 0, 1  wait: reverse of 01110001 is 10001110 -> LSB first = 1,0,0,0,1,1,1,0?
     *   Careful! In RFC 1951, Huffman codes are packed MSB-first into the LSB-first bit stream!
     *   So 0x71 = 01110001 (MSB=0, next=1,1,1,0,0,0, LSB=1) is emitted in order: 0,1,1,1,0,0,0,1!
     *   Let's verify every bit cleanly using a tiny bit-writer helper right here!
     */
    uint8_t def_fixed[64];
    size_t def_fixed_len = 0u;
    uint8_t def_dyn[64];
    size_t def_dyn_len = 0u;
    static const char *fixed_plain = "AAAAABBBBB";
    static const char *dyn_plain   = "ABABABABABABABAB";
    static const char *mml_plain   = "demo\r\n";

    /* Bit-writer for exact RFC 1951 test vectors */
    {
        uint32_t bb = 0u;
        int bc = 0;
        size_t pos = 0u;
#define PUT_BITS(val, n) do { \
    bb |= ((uint32_t)(val) << bc); bc += (n); \
    while (bc >= 8) { def_fixed[pos++] = (uint8_t)(bb & 0xFFu); bb >>= 8u; bc -= 8; } \
} while (0)
#define PUT_HUFF(code, n) do { \
    int _k; uint32_t _rev = 0u; \
    for (_k = 0; _k < (n); _k++) _rev = (_rev << 1u) | (((uint32_t)(code) >> _k) & 1u); \
    PUT_BITS(_rev, (n)); \
} while (0)
        PUT_BITS(1u, 1);         /* BFINAL=1 */
        PUT_BITS(1u, 2);         /* BTYPE=01 (Fixed Huffman) */
        PUT_HUFF(0x30u + 'A', 8);/* literal 'A' */
        PUT_HUFF(2u, 7);         /* sym 258 = length 4 */
        PUT_HUFF(0u, 5);         /* dist code 0 = distance 1 */
        PUT_HUFF(0x30u + 'B', 8);/* literal 'B' */
        PUT_HUFF(2u, 7);         /* sym 258 = length 4 */
        PUT_HUFF(0u, 5);         /* dist code 0 = distance 1 */
        PUT_HUFF(0u, 7);         /* sym 256 = EOB */
        if (bc > 0) def_fixed[pos++] = (uint8_t)(bb & 0xFFu);
        def_fixed_len = pos;
#undef PUT_BITS
#undef PUT_HUFF
    }

    /* Exact RFC 1951 Dynamic Huffman stream for "ABABABABABABABAB" (16 bytes):
     *   HLIT=0 (257 lit/len codes: 0..256), HDIST=0 (1 dist code: 0), HCLEN=15 (19 code-len codes? No, HCLEN=14 -> 18)
     *   Actually we only need code-length symbols {0, 1, 2, 18} -> order indices:
     *   order = [16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15]
     *   Putting length=2 for symbols 18, 0, 1, 2 -> need HCLEN=14 (18 codes: indices 0..17, up to sym 1).
     *   Code-length tree with 4 symbols of length 2:
     *     sym 0  -> code 00 (2b)
     *     sym 1  -> code 01 (2b)
     *     sym 2  -> code 10 (2b)
     *     sym 18 -> code 11 (2b)
     *   Literal/length code lengths (257 symbols: 'A'=65 len=2, 'B'=66 len=2, EOB=256 len=1):
     *     - 65 zeros: sym 18 + (65-11=54 in 7b)
     *     - sym 65 ('A'): len 2 -> code-len sym 2
     *     - sym 66 ('B'): len 2 -> code-len sym 2
     *     - 189 zeros (67..255): 138 zeros (sym 18 + 127) + 51 zeros (sym 18 + 40)
     *     - sym 256 (EOB): len 1 -> code-len sym 1
     *   Distance code lengths (1 symbol: dist 0 = distance 1, wait for "AB" repeat we want dist=2 = sym 1 -> HDIST=1, 2 dist codes: sym 0 len=0, sym 1 len=1!)
     *   Check canonical lit/len codes:
     *     len 1: sym 256 -> code 0 (1b)
     *     len 2: sym 65 ('A') -> code 10 (2b), sym 66 ('B') -> code 11 (2b)
     *   Oh! To also emit length=14 (sym 266 -> len 13..14, extra 1b), let's set HLIT=10 (267 codes: 0..266),
     *   with 'A'(65):2, 'B'(66):2, EOB(256):2, sym 266(len 13..14):2! (4 symbols of length 2 -> complete tree!)
     *     sym 65  ('A') -> 00
     *     sym 66  ('B') -> 01
     *     sym 256 (EOB) -> 10
     *     sym 266 (13+) -> 11, extra bit 1 -> len 14!
     *   Dist tree (HDIST=1 -> 2 codes: dist0=0, dist1=len 1 -> code 0): dist 1 = distance 2!
     *   Payload: 'A'(00), 'B'(01), len14(11 + extra 1), dist2(0), EOB(10) -> "AB" + 14 chars at dist 2 = "ABABABABABABABAB"!
     */
    {
        uint32_t bb = 0u;
        int bc = 0;
        size_t pos = 0u;
        static const uint8_t cl_order_lens[18] = {
            /* order: 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1 */
            0, 0, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 2
        };
        int k;
#define PUT_BITS(val, n) do { \
    bb |= ((uint32_t)(val) << bc); bc += (n); \
    while (bc >= 8) { def_dyn[pos++] = (uint8_t)(bb & 0xFFu); bb >>= 8u; bc -= 8; } \
} while (0)
#define PUT_HUFF(code, n) do { \
    int _k; uint32_t _rev = 0u; \
    for (_k = 0; _k < (n); _k++) _rev = (_rev << 1u) | (((uint32_t)(code) >> _k) & 1u); \
    PUT_BITS(_rev, (n)); \
} while (0)
        PUT_BITS(1u, 1);  /* BFINAL=1 */
        PUT_BITS(2u, 2);  /* BTYPE=10 (Dynamic Huffman) */
        PUT_BITS(10u, 5); /* HLIT=10 -> 267 lit/len codes (0..266) */
        PUT_BITS(1u, 5);  /* HDIST=1 -> 2 dist codes (0..1) */
        PUT_BITS(14u, 4); /* HCLEN=14 -> 18 code-len codes */
        for (k = 0; k < 18; k++) {
            PUT_BITS(cl_order_lens[k], 3);
        }
        /* Code-len Huffman: sym 0->00, sym 1->01, sym 2->10, sym 18->11 */
        PUT_HUFF(3u, 2); PUT_BITS(54u, 7);  /* 65 zeros (0..64) */
        PUT_HUFF(2u, 2);                    /* sym 65 ('A'): len 2 */
        PUT_HUFF(2u, 2);                    /* sym 66 ('B'): len 2 */
        PUT_HUFF(3u, 2); PUT_BITS(127u, 7); /* 138 zeros (67..204) */
        PUT_HUFF(3u, 2); PUT_BITS(40u, 7);  /* 51 zeros (205..255) */
        PUT_HUFF(2u, 2);                    /* sym 256 (EOB): len 2 */
        for (k = 0; k < 9; k++) {           /* 9 zeros (257..265) */
            PUT_HUFF(0u, 2);
        }
        PUT_HUFF(2u, 2);                    /* sym 266 (len 13..14): len 2 */
        /* Distance code lengths (2 codes: dist0=0, dist1=1) */
        PUT_HUFF(0u, 2);
        PUT_HUFF(1u, 2);
        /* Compressed payload: 'A', 'B', match(len=14, dist=2), EOB */
        PUT_HUFF(0u, 2); /* 'A' */
        PUT_HUFF(1u, 2); /* 'B' */
        PUT_HUFF(3u, 2); /* sym 266 (base 13, 1 extra bit) */
        PUT_BITS(1u, 1); /* +1 -> len 14 */
        PUT_HUFF(0u, 1); /* dist sym 1 -> dist 2 */
        PUT_HUFF(2u, 2); /* EOB */
        if (bc > 0) def_dyn[pos++] = (uint8_t)(bb & 0xFFu);
        def_dyn_len = pos;
#undef PUT_BITS
#undef PUT_HUFF
    }

    /* Assemble valid nested-folder ZIP and test both direct extraction and ow_asset_import flattening */
    {
        syn_zip_item items[4];
        uint8_t *zbuf;
        size_t zlen = 0u;
        char zip_path[512];
        char out_dir[512];
        ow_asset_import_result imp;
        uint8_t *rd = NULL;
        size_t rd_sz = 0u;
        char check_path[512];

        memset(items, 0, sizeof(items));
        items[0].name = "Outwars/outwars.mml";
        items[0].method = 0u;
        items[0].comp_data = (const uint8_t *)mml_plain;
        items[0].comp_len = strlen(mml_plain);
        items[0].uncomp_size = (uint32_t)strlen(mml_plain);
        items[0].crc32 = test_crc32((const uint8_t *)mml_plain, strlen(mml_plain));

        items[1].name = "Outwars/misn/demo.mis";
        items[1].method = 8u;
        items[1].comp_data = def_fixed;
        items[1].comp_len = def_fixed_len;
        items[1].uncomp_size = (uint32_t)strlen(fixed_plain);
        items[1].crc32 = test_crc32((const uint8_t *)fixed_plain, strlen(fixed_plain));

        items[2].name = "Outwars/structs/demo.dpc";
        items[2].method = 8u;
        items[2].comp_data = def_dyn;
        items[2].comp_len = def_dyn_len;
        items[2].uncomp_size = (uint32_t)strlen(dyn_plain);
        items[2].crc32 = test_crc32((const uint8_t *)dyn_plain, strlen(dyn_plain));

        items[3].name = "Outwars/empty.txt";
        items[3].method = 0u;
        items[3].comp_data = NULL;
        items[3].comp_len = 0u;
        items[3].uncomp_size = 0u;
        items[3].crc32 = test_crc32(NULL, 0u);

        zbuf = build_synthetic_zip(items, 4u, &zlen);
        CHECK(zbuf != NULL, "build_synthetic_zip valid");
        join_p(zip_path, sizeof(zip_path), tmp_dir, "nested_outwars.zip");
        CHECK(write_bytes_file(zip_path, zbuf, zlen) == 0, "write nested_outwars.zip");
        CHECK(ow_asset_detect_source(zip_path) == OW_ASSET_SRC_ZIP, "detect ZIP source");

        join_p(out_dir, sizeof(out_dir), tmp_dir, "zip_imported");
        CHECK(ow_asset_import(zip_path, out_dir, NULL, NULL, &imp) == OW_ASSET_OK,
              "ow_asset_import extracted + flattened nested Outwars/ ZIP");
        CHECK(imp.files_imported == 4u, "expected 4 extracted files");

        join_p(check_path, sizeof(check_path), out_dir, "misn/demo.mis");
        CHECK(read_bytes_file(check_path, &rd, &rd_sz) == 0 &&
              rd_sz == strlen(fixed_plain) && memcmp(rd, fixed_plain, rd_sz) == 0,
              "DEFLATE fixed-Huffman payload exact match after flatten");
        free(rd); rd = NULL;

        join_p(check_path, sizeof(check_path), out_dir, "structs/demo.dpc");
        CHECK(read_bytes_file(check_path, &rd, &rd_sz) == 0 &&
              rd_sz == strlen(dyn_plain) && memcmp(rd, dyn_plain, rd_sz) == 0,
              "DEFLATE dynamic-Huffman LZ77 payload exact match after flatten");
        free(rd); rd = NULL;

        free(zbuf);
    }

    /* 2. Security & Zip Bomb Rejection Suite */
    {
        static const char *evil_paths[4] = {
            "../escape.txt",
            "sub\\..\\..\\escape.txt",
            "/etc/evil.txt",
            "C:\\Windows\\evil.txt"
        };
        static const uint8_t payload[4] = { 'E', 'V', 'I', 'L' };
        char sec_dir[512];
        size_t i;

        join_p(sec_dir, sizeof(sec_dir), tmp_dir, "zip_sec_test");
        for (i = 0u; i < 4u; i++) {
            syn_zip_item it;
            uint8_t *zbuf;
            size_t zlen = 0u;
            memset(&it, 0, sizeof(it));
            it.name = evil_paths[i];
            it.method = 0u;
            it.comp_data = payload;
            it.comp_len = sizeof(payload);
            it.uncomp_size = sizeof(payload);
            it.crc32 = test_crc32(payload, sizeof(payload));
            zbuf = build_synthetic_zip(&it, 1u, &zlen);
            CHECK(ow_zip_extract_memory(zbuf, zlen, sec_dir, NULL, NULL, NULL, NULL) == OW_ASSET_ERR_SECURITY,
                  "traversal/absolute/drive ZIP entry rejected with OW_ASSET_ERR_SECURITY");
            free(zbuf);
        }

        /* Symlink entry rejection */
        {
            syn_zip_item sym;
            uint8_t *zbuf;
            size_t zlen = 0u;
            memset(&sym, 0, sizeof(sym));
            sym.name = "bad_symlink";
            sym.method = 0u;
            sym.comp_data = payload;
            sym.comp_len = sizeof(payload);
            sym.uncomp_size = sizeof(payload);
            sym.crc32 = test_crc32(payload, sizeof(payload));
            sym.ver_made = (3u << 8u) | 20u;    /* UNIX */
            sym.ext_attr = (0xA1FFu << 16u);    /* S_IFLNK | 0777 */
            zbuf = build_synthetic_zip(&sym, 1u, &zlen);
            CHECK(ow_zip_extract_memory(zbuf, zlen, sec_dir, NULL, NULL, NULL, NULL) == OW_ASSET_ERR_SECURITY,
                  "UNIX symlink ZIP entry rejected with OW_ASSET_ERR_SECURITY");
            free(zbuf);
        }

        /* Zip bomb (> 2 GiB declared total uncompressed size) rejection */
        {
            syn_zip_item bomb[5];
            uint8_t *zbuf;
            size_t zlen = 0u;
            memset(bomb, 0, sizeof(bomb));
            for (i = 0u; i < 5u; i++) {
                bomb[i].name = (i == 0u) ? "b0.bin" : (i == 1u ? "b1.bin" : (i == 2u ? "b2.bin" : (i == 3u ? "b3.bin" : "b4.bin")));
                bomb[i].method = 8u;
                bomb[i].comp_data = def_fixed;
                bomb[i].comp_len = def_fixed_len;
                bomb[i].uncomp_size = 500u * 1024u * 1024u; /* 5 * 500 MiB = 2.5 GiB > 2 GiB cap */
                bomb[i].crc32 = 0u;
            }
            zbuf = build_synthetic_zip(bomb, 5u, &zlen);
            CHECK(ow_zip_extract_memory(zbuf, zlen, sec_dir, NULL, NULL, NULL, NULL) == OW_ASSET_ERR_SECURITY,
                  "> 2 GiB zip bomb rejected with OW_ASSET_ERR_SECURITY");
            free(zbuf);
        }

        /* Corrupted CRC-32 rejection */
        {
            syn_zip_item badcrc;
            uint8_t *zbuf;
            size_t zlen = 0u;
            memset(&badcrc, 0, sizeof(badcrc));
            badcrc.name = "corrupt.txt";
            badcrc.method = 0u;
            badcrc.comp_data = payload;
            badcrc.comp_len = sizeof(payload);
            badcrc.uncomp_size = sizeof(payload);
            badcrc.crc32 = 0xDEADBEEFu;
            zbuf = build_synthetic_zip(&badcrc, 1u, &zlen);
            CHECK(ow_zip_extract_memory(zbuf, zlen, sec_dir, NULL, NULL, NULL, NULL) == OW_ASSET_ERR_BAD_ARCHIVE,
                  "corrupted CRC-32 rejected with OW_ASSET_ERR_BAD_ARCHIVE");
            free(zbuf);
        }
    }

    printf("PASS test_zip_extract_and_security (STORE + Fixed/Dynamic DEFLATE + Traversal/Symlink/Bomb/CRC)\n");
}

/* ---------------------------------------------------------------------------
 * Test 4: Persistent Config, Auto-Detect, GOG Inno Setup Detection & Dialogs
 * --------------------------------------------------------------------------- */

static void dummy_picker_cb(const char *path, void *ctx)
{
    (void)path;
    (void)ctx;
}

static void test_config_autodetect_and_gog_inno(const char *tmp_dir)
{
    char cfg_dir[512];
    char data_dir[512];
    char fake_game[512];
    char fake_misn[512];
    char fake_structs[512];
    char pbuf[512];
    ow_asset_config cfg_in, cfg_out;
    ow_asset_validation val;
    char auto_dir[OW_PHASE3_PATH_CAP];

    join_p(cfg_dir, sizeof(cfg_dir), tmp_dir, "cfg_home");
    join_p(data_dir, sizeof(data_dir), tmp_dir, "data_home");
    join_p(fake_game, sizeof(fake_game), tmp_dir, "mock_install");
    join_p(fake_misn, sizeof(fake_misn), fake_game, "misn");
    join_p(fake_structs, sizeof(fake_structs), fake_game, "structs");
    make_dir(fake_game);
    make_dir(fake_misn);
    make_dir(fake_structs);
    join_p(pbuf, sizeof(pbuf), fake_game, "outwars.mml");
    CHECK(write_bytes_file(pbuf, (const uint8_t *)"Mik01\n", 6u) == 0, "write mock outwars.mml");
    join_p(pbuf, sizeof(pbuf), fake_misn, "Mik01.mis");
    CHECK(write_bytes_file(pbuf, (const uint8_t *)"MIS", 3u) == 0, "write mock Mik01.mis");
    join_p(pbuf, sizeof(pbuf), fake_structs, "mik01.dpc");
    CHECK(write_bytes_file(pbuf, (const uint8_t *)"DPC", 3u) == 0, "write mock mik01.dpc");

    set_env_var("OW_CONFIG_DIR", cfg_dir);
    set_env_var("OW_DATA_DIR", data_dir);
    set_env_var("OW_GAME_DIR", "");

    /* Atomic config save & reload roundtrip */
    ow_asset_config_defaults(&cfg_in);
    snprintf(cfg_in.game_dir, sizeof(cfg_in.game_dir), "%s", fake_game);
    snprintf(cfg_in.callsign, sizeof(cfg_in.callsign), "Vespera");
    snprintf(cfg_in.lobby_url, sizeof(cfg_in.lobby_url), "http://lobby.example:27920");
    snprintf(cfg_in.net_address, sizeof(cfg_in.net_address), "192.168.1.5:27916");
    cfg_in.visual_mode = OW_VMODE_ENHANCED;
    cfg_in.width       = 1280;
    cfg_in.height      = 720;
    cfg_in.audio_muted = 1;

    CHECK(ow_asset_config_save(&cfg_in) == OW_ASSET_OK, "ow_asset_config_save");
    CHECK(ow_asset_config_load(&cfg_out) == OW_ASSET_OK, "ow_asset_config_load");
    CHECK(strcmp(cfg_out.game_dir, fake_game) == 0, "config game_dir roundtrip");
    CHECK(strcmp(cfg_out.callsign, "Vespera") == 0, "config callsign roundtrip");
    CHECK(strcmp(cfg_out.lobby_url, "http://lobby.example:27920") == 0 &&
          strcmp(cfg_out.net_address, "192.168.1.5:27916") == 0, "config network roundtrip");
    {
        char missions[512];
        join_p(pbuf, sizeof(pbuf), cfg_dir, "missions");
        CHECK(ow_asset_default_missions_dir(missions, sizeof(missions)) == OW_ASSET_OK &&
              strcmp(missions, pbuf) == 0, "missions of others are beside the config");
        CHECK(ow_asset_default_missions_dir(missions, strlen(pbuf)) != OW_ASSET_OK && missions[0] == '\0',
              "a folder that does not fit is none");
    }
    CHECK(cfg_out.visual_mode == OW_VMODE_ENHANCED && cfg_out.width == 1280 &&
          cfg_out.height == 720 && cfg_out.audio_muted == 1,
          "config numeric fields roundtrip");

    /* Auto-detect reads saved config.ini and validates layout */
    CHECK(ow_asset_autodetect(auto_dir, sizeof(auto_dir), &val) == OW_ASSET_OK,
          "ow_asset_autodetect found saved config game_dir");
    CHECK(strcmp(auto_dir, fake_game) == 0 && val.valid == 1,
          "autodetect returned exact mock_install path");

    /* Headless/offscreen SDL3 dialog helpers cleanly return OW_ASSET_ERR_UNSUPPORTED */
    CHECK(ow_asset_show_open_folder_dialog(NULL, NULL, dummy_picker_cb, NULL) == OW_ASSET_ERR_UNSUPPORTED,
          "headless open folder dialog clean no-op");
    CHECK(ow_asset_show_open_file_dialog(NULL, NULL, dummy_picker_cb, NULL) == OW_ASSET_ERR_UNSUPPORTED,
          "headless open file dialog clean no-op");

    /* Synthetic GOG Inno Setup .exe detection + missing innoextract error + safe execv mock */
    {
        static const uint8_t synth_inno[] =
            "MZ\x90\x00\x03\x00\x00\x00PADDING_HEADER_Inno Setup Setup Data (5.6.2) (u)\x00END";
        static const uint8_t synth_random_exe[] = "MZ\x90\x00NOT_AN_INSTALLER_PAYLOAD";
        static const uint8_t synth_ishield[] = "MZ\x90\x00PADDING_ISc(InstallShield";
        char inno_exe[512];
        char rand_exe[512];
        char is_exe[512];
        char inno_out[512];
        ow_asset_import_result imp;

        join_p(inno_exe, sizeof(inno_exe), tmp_dir, "setup_outwars_mock.exe");
        join_p(rand_exe, sizeof(rand_exe), tmp_dir, "random.exe");
        join_p(is_exe,   sizeof(is_exe),   tmp_dir, "retail_is.exe");
        join_p(inno_out, sizeof(inno_out), tmp_dir, "inno_unpacked");

        CHECK(write_bytes_file(inno_exe, synth_inno, sizeof(synth_inno)) == 0, "write synth inno");
        CHECK(write_bytes_file(rand_exe, synth_random_exe, sizeof(synth_random_exe)) == 0, "write rand exe");
        CHECK(write_bytes_file(is_exe, synth_ishield, sizeof(synth_ishield)) == 0, "write ishield exe");

        CHECK(ow_asset_detect_source(inno_exe) == OW_ASSET_SRC_INNO_GOG,
              "detect synthetic Inno Setup .exe");
        CHECK(ow_asset_detect_source(rand_exe) == OW_ASSET_SRC_UNKNOWN,
              "random MZ .exe returns OW_ASSET_SRC_UNKNOWN");
        CHECK(ow_asset_detect_source(is_exe) == OW_ASSET_SRC_INNO_GOG,
              "InstallShield .exe detected as installer");
        CHECK(ow_asset_import(is_exe, inno_out, NULL, NULL, &imp) == OW_ASSET_ERR_UNSUPPORTED,
              "InstallShield returns actionable OW_ASSET_ERR_UNSUPPORTED");

        /* Test missing innoextract path cleanly returns OW_ASSET_ERR_EXTRACTOR_MISSING */
        {
            const char *old_path = getenv("PATH");
            char saved_path[2048];
            snprintf(saved_path, sizeof(saved_path), "%s", old_path ? old_path : "");
            set_env_var("OW_INNOEXTRACT_PATH", "");
            set_env_var("PATH", "/nonexistent_ow_test_bin");

            CHECK(ow_asset_import(inno_exe, inno_out, NULL, NULL, &imp) == OW_ASSET_ERR_EXTRACTOR_MISSING,
                  "missing innoextract returns OW_ASSET_ERR_EXTRACTOR_MISSING");
            CHECK(strstr(imp.message, "innoextract") != NULL,
                  "missing innoextract error message is actionable");

            set_env_var("PATH", saved_path);
        }

#if !defined(_WIN32)
        /* Exercise safe POSIX fork/execv invocation + app/ flattening + music preservation */
        {
            char mock_inno[512];
            char check_track[512];
            FILE *fp;
            join_p(mock_inno, sizeof(mock_inno), tmp_dir, "mock_innoextract.sh");
            fp = fopen(mock_inno, "wb");
            CHECK(fp != NULL, "create mock_innoextract.sh");
            if (fp != NULL) {
                fprintf(fp,
                        "#!/bin/sh\n"
                        "OUT=\"\"\n"
                        "while [ $# -gt 0 ]; do\n"
                        "  if [ \"$1\" = \"--output-dir\" ]; then shift; OUT=\"$1\"; fi\n"
                        "  shift\n"
                        "done\n"
                        "mkdir -p \"$OUT/app/misn\" \"$OUT/app/structs\" \"$OUT/music\"\n"
                        "printf 'Mik01\\n' > \"$OUT/app/outwars.mml\"\n"
                        "printf 'MIS' > \"$OUT/app/misn/Mik01.mis\"\n"
                        "printf 'DPC' > \"$OUT/app/structs/mik01.dpc\"\n"
                        "printf 'OGG' > \"$OUT/music/Track02.ogg\"\n"
                        "exit 0\n");
                fclose(fp);
                (void)chmod(mock_inno, 0755);
                set_env_var("OW_INNOEXTRACT_PATH", mock_inno);
                CHECK(ow_asset_import(inno_exe, inno_out, NULL, NULL, &imp) == OW_ASSET_OK,
                      "mock innoextract safe execv + app/ flatten succeeded");
                join_p(check_track, sizeof(check_track), inno_out, "music/Track02.ogg");
                {
                    FILE *tf = fopen(check_track, "rb");
                    CHECK(tf != NULL, "music/Track02.ogg preserved across app/ flatten");
                    if (tf != NULL) fclose(tf);
                }
                set_env_var("OW_INNOEXTRACT_PATH", "");
            }
        }
#endif
    }

    /* Live strictly read-only check on the real 531 MiB GOG installer if present on E: */
    {
        const char *gog_exe = "/mnt/e/OpenOutwars Archives/setup_outwars_1.0_(39823).exe";
        FILE *probe = fopen(gog_exe, "rb");
        if (probe != NULL) {
            fclose(probe);
            CHECK(ow_asset_detect_source(gog_exe) == OW_ASSET_SRC_INNO_GOG,
                  "live read-only detection of real GOG setup_outwars_1.0_(39823).exe");
            printf("PASS live_gog_installer_detect: %s -> OW_ASSET_SRC_INNO_GOG\n", gog_exe);
        } else {
            printf("SKIP live_gog_installer_detect (archive not mounted on this host)\n");
        }
    }

    printf("PASS test_config_autodetect_and_gog_inno\n");
}

/* ---------------------------------------------------------------------------
 * Test 5: Adversarial Security & Verifier Regression Suite
 * --------------------------------------------------------------------------- */

static void test_adversarial_regressions(const char *tmp_dir)
{
    /* 1. ISO 9660 uint32 LBA + ext_attr_len wraparound to sector 0 must be rejected */
    {
        uint8_t img[20u * 2048u];
        uint8_t *pvd = img + 16u * 2048u;
        uint8_t *term = img + 17u * 2048u;
        uint8_t *root = img + 18u * 2048u;
        size_t pos = 0u;
        ow_iso9660 *iso = NULL;

        memset(img, 0, sizeof(img));
        memcpy(img, "SECTOR_ZERO_LEAK", 16u);
        pvd[0] = 1u; memcpy(pvd + 1u, "CD001", 5u); pvd[6] = 1u;
        wr_both32(pvd + 80u, 20u); wr_both16(pvd + 120u, 1u);
        wr_both16(pvd + 124u, 1u); wr_both16(pvd + 128u, 2048u);
        append_dir_rec(pvd, 156u, 18u, 2048u, 1, NULL, 0);
        term[0] = 255u; memcpy(term + 1u, "CD001", 5u); term[6] = 1u;

        pos = append_dir_rec(root, pos, 18u, 2048u, 1, NULL, 0);
        pos = append_dir_rec(root, pos, 18u, 2048u, 1, "..", 0);
        {
            size_t fpos = pos;
            pos = append_dir_rec(root, pos, 0xFFFFFFFFu, 16u, 0, "WRAP.TXT;1", 0);
            root[fpos + 1u] = 1u; /* ext_attr_len=1 -> 0xFFFFFFFF + 1 wraps in 32-bit! */
        }
        CHECK(ow_iso9660_open_memory(img, sizeof(img), 1, &iso) == OW_ISO_ERR_FORMAT,
              "ISO LBA+ext_attr_len 32-bit wraparound rejected with OW_ISO_ERR_FORMAT");
        if (iso != NULL) ow_iso9660_close(iso);
    }

    /* 2. ISO varying-len directory cycle amplification (deduplicate by LBA alone) */
    {
        uint8_t img[20u * 2048u];
        uint8_t *pvd = img + 16u * 2048u;
        uint8_t *term = img + 17u * 2048u;
        uint8_t *root = img + 18u * 2048u;
        size_t pos = 0u;
        ow_iso9660 *iso = NULL;
        ow_iso9660_info info;

        memset(img, 0, sizeof(img));
        pvd[0] = 1u; memcpy(pvd + 1u, "CD001", 5u); pvd[6] = 1u;
        wr_both32(pvd + 80u, 20u); wr_both16(pvd + 120u, 1u);
        wr_both16(pvd + 124u, 1u); wr_both16(pvd + 128u, 2048u);
        append_dir_rec(pvd, 156u, 18u, 2048u, 1, NULL, 0);
        term[0] = 255u; memcpy(term + 1u, "CD001", 5u); term[6] = 1u;

        pos = append_dir_rec(root, pos, 18u, 2048u, 1, NULL, 0);
        pos = append_dir_rec(root, pos, 18u, 2048u, 1, "..", 0);
        pos = append_dir_rec(root, pos, 18u, 2047u, 1, "SUBA", 0);
        pos = append_dir_rec(root, pos, 18u, 2046u, 1, "SUBB", 0);

        CHECK(ow_iso9660_open_memory(img, sizeof(img), 1, &iso) == OW_ISO_OK,
              "ISO varying-len cycle opens safely without amplification");
        if (iso != NULL) {
            CHECK(ow_iso9660_get_info(iso, &info) == OW_ISO_OK && info.dir_count == 2u,
                  "ISO cycle deduplicated by LBA alone (dir_count == 2, not amplified)");
            ow_iso9660_close(iso);
        }
    }

    /* 3. Raw 2352B .bin without valid CD-ROM sync pattern (00 FF*10 00) rejected */
    {
        uint8_t raw[18u * 2352u];
        uint8_t *sec16 = raw + 16u * 2352u + 16u;
        ow_iso9660 *iso = NULL;
        memset(raw, 0, sizeof(raw));
        sec16[0] = 1u; memcpy(sec16 + 1u, "CD001", 5u); sec16[6] = 1u;
        CHECK(ow_iso9660_open_memory(raw, sizeof(raw), 1, &iso) == OW_ISO_ERR_FORMAT,
              "raw 2352B buffer without CD-ROM sync header rejected");
        if (iso != NULL) ow_iso9660_close(iso);
    }

    /* 4. ZIP macOS symlink (ver_made >> 8 == 19) & extreme DEFLATE ratio zip bomb */
    {
        static const uint8_t payload[12] = { 0x03, 0x00, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        char sec_dir[512];
        syn_zip_item it;
        uint8_t *zbuf;
        size_t zlen = 0u;

        join_p(sec_dir, sizeof(sec_dir), tmp_dir, "adv_zip_sec");
        memset(&it, 0, sizeof(it));
        it.name = "mac_symlink";
        it.method = 0u;
        it.comp_data = payload;
        it.comp_len = 4u;
        it.uncomp_size = 4u;
        it.crc32 = test_crc32(payload, 4u);
        it.ver_made = (19u << 8u) | 20u; /* macOS/OSX */
        it.ext_attr = (0xA1FFu << 16u);  /* S_IFLNK */
        zbuf = build_synthetic_zip(&it, 1u, &zlen);
        CHECK(ow_zip_extract_memory(zbuf, zlen, sec_dir, NULL, NULL, NULL, NULL) == OW_ASSET_ERR_SECURITY,
              "macOS (host_os=19) symlink ZIP entry rejected with OW_ASSET_ERR_SECURITY");
        free(zbuf);

        /* Extreme DEFLATE compression-ratio zip bomb (12B -> 10 MiB > 100x cap) */
        memset(&it, 0, sizeof(it));
        it.name = "ratio_bomb.bin";
        it.method = 8u;
        it.comp_data = payload;
        it.comp_len = sizeof(payload);
        it.uncomp_size = 10u * 1024u * 1024u;
        it.crc32 = 0u;
        zbuf = build_synthetic_zip(&it, 1u, &zlen);
        CHECK(ow_zip_extract_memory(zbuf, zlen, sec_dir, NULL, NULL, NULL, NULL) == OW_ASSET_ERR_SECURITY,
              "extreme DEFLATE ratio (>100x) zip bomb rejected with OW_ASSET_ERR_SECURITY");
        free(zbuf);
    }

#if !defined(_WIN32)
    /* 5. POSIX symlink security tests: ZIP O_NOFOLLOW, folder import lstat, config.ini symlink guard */
    {
        char outside[512], zdest[512], zlink[512];
        char fsrc[512], fsrc_misn[512], fsrc_structs[512], flink[512], fdst[512], fleaked[512], fbuf[512];
        char scfg_dir[512], victim[512], tmplink[512], inilink[512];
        uint8_t *rd = NULL;
        size_t rd_sz = 0u;

        /* 5a. Pre-existing symlink in ZIP dest_dir must NOT be followed */
        join_p(outside, sizeof(outside), tmp_dir, "outside_victim.txt");
        join_p(zdest, sizeof(zdest), tmp_dir, "zip_nofollow_dst");
        join_p(zlink, sizeof(zlink), zdest, "target.txt");
        CHECK(write_bytes_file(outside, (const uint8_t *)"ORIGINAL", 8u) == 0, "write outside victim");
        make_dir(zdest);
        (void)unlink(zlink);
        CHECK(symlink(outside, zlink) == 0, "create dest symlink");
        {
            static const uint8_t evil[] = "CLOBBERED";
            syn_zip_item it;
            uint8_t *zbuf;
            size_t zlen = 0u;
            memset(&it, 0, sizeof(it));
            it.name = "target.txt";
            it.method = 0u;
            it.comp_data = evil;
            it.comp_len = sizeof(evil) - 1u;
            it.uncomp_size = (uint32_t)(sizeof(evil) - 1u);
            it.crc32 = test_crc32(evil, sizeof(evil) - 1u);
            zbuf = build_synthetic_zip(&it, 1u, &zlen);
            CHECK(ow_zip_extract_memory(zbuf, zlen, zdest, NULL, NULL, NULL, NULL) == OW_ASSET_ERR_SECURITY,
                  "ZIP extraction rejects pre-existing dest symlink via O_NOFOLLOW");
            free(zbuf);
        }
        CHECK(read_bytes_file(outside, &rd, &rd_sz) == 0 && rd_sz == 8u && memcmp(rd, "ORIGINAL", 8u) == 0,
              "outside victim untouched after ZIP symlink attack");
        free(rd); rd = NULL;

        /* 5b. Folder import skips symlinks instead of copying external files */
        join_p(fsrc, sizeof(fsrc), tmp_dir, "folder_sym_src");
        join_p(fsrc_misn, sizeof(fsrc_misn), fsrc, "misn");
        join_p(fsrc_structs, sizeof(fsrc_structs), fsrc, "structs");
        join_p(fdst, sizeof(fdst), tmp_dir, "folder_sym_dst");
        make_dir(fsrc); make_dir(fsrc_misn); make_dir(fsrc_structs);
        join_p(fbuf, sizeof(fbuf), fsrc, "outwars.mml");
        (void)write_bytes_file(fbuf, (const uint8_t *)"Mik01\n", 6u);
        join_p(fbuf, sizeof(fbuf), fsrc_misn, "Mik01.mis");
        (void)write_bytes_file(fbuf, (const uint8_t *)"MIS", 3u);
        join_p(fbuf, sizeof(fbuf), fsrc_structs, "mik01.dpc");
        (void)write_bytes_file(fbuf, (const uint8_t *)"DPC", 3u);
        join_p(flink, sizeof(flink), fsrc, "leak_link.txt");
        (void)unlink(flink);
        CHECK(symlink(outside, flink) == 0, "create folder source symlink");
        {
            ow_asset_import_result imp;
            CHECK(ow_asset_import(fsrc, fdst, NULL, NULL, &imp) == OW_ASSET_OK,
                  "folder import succeeds while skipping symlinks");
            join_p(fleaked, sizeof(fleaked), fdst, "leak_link.txt");
            {
                FILE *probe = fopen(fleaked, "rb");
                CHECK(probe == NULL, "symlinked outside file NOT copied during folder import");
                if (probe != NULL) fclose(probe);
            }
        }

        /* 5c. config.ini.tmp & config.ini symlink clobber protection */
        join_p(scfg_dir, sizeof(scfg_dir), tmp_dir, "cfg_sym_guard");
        join_p(victim, sizeof(victim), tmp_dir, "cfg_victim.txt");
        join_p(tmplink, sizeof(tmplink), scfg_dir, "config.ini.tmp");
        join_p(inilink, sizeof(inilink), scfg_dir, "config.ini");
        make_dir(scfg_dir);
        CHECK(write_bytes_file(victim, (const uint8_t *)"SAFE_VICTIM", 11u) == 0, "write cfg victim");
        (void)unlink(tmplink);
        (void)unlink(inilink);
        CHECK(symlink(victim, tmplink) == 0, "plant config.ini.tmp symlink");
        set_env_var("OW_CONFIG_DIR", scfg_dir);
        {
            ow_asset_config cfg;
            ow_asset_config_defaults(&cfg);
            CHECK(ow_asset_config_save(&cfg) == OW_ASSET_OK,
                  "config_save uses unique O_EXCL temp file ignoring config.ini.tmp symlink");
            CHECK(read_bytes_file(victim, &rd, &rd_sz) == 0 && rd_sz == 11u &&
                  memcmp(rd, "SAFE_VICTIM", 11u) == 0,
                  "cfg victim untouched despite planted config.ini.tmp symlink");
            free(rd); rd = NULL;

            /* Now replace config.ini itself with a symlink -> must reject with OW_ASSET_ERR_SECURITY */
            (void)unlink(inilink);
            CHECK(symlink(victim, inilink) == 0, "plant config.ini symlink");
            CHECK(ow_asset_config_save(&cfg) == OW_ASSET_ERR_SECURITY,
                  "config_save rejects symlinked config.ini with OW_ASSET_ERR_SECURITY");
            CHECK(read_bytes_file(victim, &rd, &rd_sz) == 0 && rd_sz == 11u &&
                  memcmp(rd, "SAFE_VICTIM", 11u) == 0,
                  "cfg victim still untouched after symlinked config.ini attempt");
            free(rd); rd = NULL;
        }
    }
#endif

    printf("PASS test_adversarial_regressions\n");
}

int main(void)
{
    const char *tmp_base = getenv("OW_TEST_TEMP_DIR");
    char tmp_dir[512];

    if (tmp_base == NULL || tmp_base[0] == '\0') {
        tmp_base = "/tmp/ow_test_iso_assets";
    }
    snprintf(tmp_dir, sizeof(tmp_dir), "%s", tmp_base);
    make_dir(tmp_dir);

    test_iso9660_and_vfs(tmp_dir);
    test_real_mik01_iso_end_to_end(tmp_dir);
    test_zip_extract_and_security(tmp_dir);
    test_config_autodetect_and_gog_inno(tmp_dir);
    test_adversarial_regressions(tmp_dir);

    if (g_failures != 0) {
        fprintf(stderr, "TOTAL FAILURES: %d\n", g_failures);
        return 1;
    }
    printf("ALL ISO 9660, ZIP, CONFIG, AND ASSET TESTS PASSED\n");
    return 0;
}

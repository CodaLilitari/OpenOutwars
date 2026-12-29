#if !defined(_WIN32)
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#define _FILE_OFFSET_BITS 64
#endif

#include "vfs/ow_asset_setup.h"
#include "vfs/ow_iso9660.h"
#include "vfs/ow_vfs.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <direct.h>
#include <io.h>
#include <sys/stat.h>
#include <windows.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#if !defined(__EMSCRIPTEN__)
#include <sys/wait.h>
#endif
#endif

#if defined(OW_HAVE_SDL3) && OW_HAVE_SDL3 && !defined(__EMSCRIPTEN__)
#include <SDL3/SDL.h>
#endif

#define OW_AS_PATH_MAX 2048u

/* ---------------------------------------------------------------------------
 * String & Filesystem Utilities
 * --------------------------------------------------------------------------- */

static void as_copy_str(char *dst, size_t cap, const char *src)
{
    size_t len;
    if (dst == NULL || cap == 0u) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    len = strlen(src);
    if (len >= cap) len = cap - 1u;
    if (len > 0u) memcpy(dst, src, len);
    dst[len] = '\0';
}

static int as_ci_endswith(const char *s, const char *suffix)
{
    size_t slen, suflen, i;
    if (s == NULL || suffix == NULL) return 0;
    slen = strlen(s);
    suflen = strlen(suffix);
    if (suflen > slen) return 0;
    for (i = 0u; i < suflen; i++) {
        if (tolower((unsigned char)s[slen - suflen + i]) !=
            tolower((unsigned char)suffix[i])) {
            return 0;
        }
    }
    return 1;
}

static int as_ci_startswith(const char *s, const char *prefix)
{
    size_t i = 0u;
    if (s == NULL || prefix == NULL) return 0;
    while (prefix[i] != '\0') {
        if (s[i] == '\0') return 0;
        if (tolower((unsigned char)s[i]) != tolower((unsigned char)prefix[i])) return 0;
        i++;
    }
    return 1;
}

static int as_path_is_dir(const char *path)
{
    if (path == NULL || path[0] == '\0') return 0;
#if defined(_WIN32)
    {
        DWORD attr = GetFileAttributesA(path);
        return (attr != INVALID_FILE_ATTRIBUTES &&
                (attr & FILE_ATTRIBUTE_DIRECTORY) != 0u) ? 1 : 0;
    }
#else
    {
        struct stat st;
        if (stat(path, &st) != 0) return 0;
        return S_ISDIR(st.st_mode) ? 1 : 0;
    }
#endif
}

static int as_path_is_file(const char *path)
{
    if (path == NULL || path[0] == '\0') return 0;
#if defined(_WIN32)
    {
        DWORD attr = GetFileAttributesA(path);
        return (attr != INVALID_FILE_ATTRIBUTES &&
                (attr & FILE_ATTRIBUTE_DIRECTORY) == 0u) ? 1 : 0;
    }
#else
    {
        struct stat st;
        if (stat(path, &st) != 0) return 0;
        return S_ISREG(st.st_mode) ? 1 : 0;
    }
#endif
}

static int as_mkdir_one(const char *path)
{
    int rc;
#if defined(_WIN32)
    rc = _mkdir(path);
#else
    rc = mkdir(path, 0755);
#endif
    if (rc == 0 || errno == EEXIST || as_path_is_dir(path)) {
        return 0;
    }
    return -1;
}

static int as_mkdirs(const char *dir_path)
{
    char tmp[OW_AS_PATH_MAX];
    size_t len;
    size_t i;

    if (dir_path == NULL || dir_path[0] == '\0') return -1;
    len = strlen(dir_path);
    if (len >= sizeof(tmp)) return -1;
    memcpy(tmp, dir_path, len + 1u);

    while (len > 1u && (tmp[len - 1u] == '/' || tmp[len - 1u] == '\\')) {
        if (len == 3u && tmp[1] == ':') break;
        tmp[--len] = '\0';
    }
    for (i = 1u; i < len; i++) {
        if (tmp[i] == '/' || tmp[i] == '\\') {
            char saved = tmp[i];
            if (i == 2u && tmp[1] == ':') continue;
            tmp[i] = '\0';
            if (tmp[0] != '\0' && as_mkdir_one(tmp) != 0) {
                return -1;
            }
            tmp[i] = saved;
        }
    }
    return as_mkdir_one(tmp);
}

static int as_join_path(const char *a, const char *b, char *out, size_t cap)
{
    size_t la;
    int has_sep;
    int n;

    if (a == NULL || b == NULL || out == NULL || cap == 0u) return -1;
    la = strlen(a);
    has_sep = (la > 0u && (a[la - 1u] == '/' || a[la - 1u] == '\\'));
#if defined(_WIN32)
    n = snprintf(out, cap, "%s%s%s", a, has_sep ? "" : "\\", b);
#else
    n = snprintf(out, cap, "%s%s%s", a, has_sep ? "" : "/", b);
#endif
    return (n < 0 || (size_t)n >= cap) ? -1 : 0;
}

static int as_path_is_symlink(const char *path)
{
    if (path == NULL || path[0] == '\0') return 0;
#if defined(_WIN32)
    {
        DWORD attr = GetFileAttributesA(path);
        return (attr != INVALID_FILE_ATTRIBUTES &&
                (attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) ? 1 : 0;
    }
#else
    {
        struct stat st;
        if (lstat(path, &st) != 0) return 0;
        return S_ISLNK(st.st_mode) ? 1 : 0;
    }
#endif
}

static FILE *as_open_write_nofollow(const char *path, int *out_security_err)
{
    if (out_security_err != NULL) *out_security_err = 0;
    if (as_path_is_symlink(path)) {
        if (out_security_err != NULL) *out_security_err = 1;
        return NULL;
    }
#if defined(_WIN32)
    return fopen(path, "wb");
#else
    {
        int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0644);
        FILE *fp;
        if (fd < 0) {
            if (errno == ELOOP && out_security_err != NULL) {
                *out_security_err = 1;
            }
            return NULL;
        }
        fp = fdopen(fd, "wb");
        if (fp == NULL) {
            close(fd);
            return NULL;
        }
        return fp;
    }
#endif
}

static int as_copy_file(const char *src, const char *dst, uint64_t *out_bytes)
{
    FILE *in_fp;
    FILE *out_fp;
    uint8_t buf[32768];
    size_t nread;
    uint64_t total = 0u;
    char parent[OW_AS_PATH_MAX];
    char *sep;

    if (as_path_is_symlink(src) || as_path_is_symlink(dst)) {
        return -1;
    }

    as_copy_str(parent, sizeof(parent), dst);
    sep = strrchr(parent, '/');
    {
        char *bsep = strrchr(parent, '\\');
        if (bsep != NULL && (sep == NULL || bsep > sep)) sep = bsep;
    }
    if (sep != NULL && sep != parent) {
        *sep = '\0';
        if (as_mkdirs(parent) != 0) return -1;
    }

    in_fp = fopen(src, "rb");
    if (in_fp == NULL) return -1;
    out_fp = as_open_write_nofollow(dst, NULL);
    if (out_fp == NULL) {
        fclose(in_fp);
        return -1;
    }

    while ((nread = fread(buf, 1u, sizeof(buf), in_fp)) > 0u) {
        if (fwrite(buf, 1u, nread, out_fp) != nread) {
            fclose(in_fp);
            fclose(out_fp);
            return -1;
        }
        total += (uint64_t)nread;
    }
    if (ferror(in_fp)) {
        fclose(in_fp);
        fclose(out_fp);
        return -1;
    }
    fclose(in_fp);
    fclose(out_fp);
    if (out_bytes != NULL) *out_bytes = total;
    return 0;
}

static int as_skip_copy_dirname(const char *name)
{
    return (ow_vfs_stricmp(name, "__redist") == 0 ||
            ow_vfs_stricmp(name, "__support") == 0 ||
            ow_vfs_stricmp(name, "commonappdata") == 0 ||
            ow_vfs_stricmp(name, "tmp") == 0) ? 1 : 0;
}

static int as_copy_dir_recursive(const char *src_dir, const char *dst_dir, int depth,
                                 uint32_t *io_files, uint64_t *io_bytes,
                                 ow_asset_progress_fn progress_cb, void *progress_ctx)
{
    if (depth > 24) return 0;
    if (as_mkdirs(dst_dir) != 0) return -1;

#if defined(_WIN32)
    {
        char pattern[OW_AS_PATH_MAX];
        WIN32_FIND_DATAA ffd;
        HANDLE hfind;

        if (as_join_path(src_dir, "*", pattern, sizeof(pattern)) != 0) return -1;
        hfind = FindFirstFileA(pattern, &ffd);
        if (hfind == INVALID_HANDLE_VALUE) return -1;
        do {
            char c_src[OW_AS_PATH_MAX];
            char c_dst[OW_AS_PATH_MAX];
            const char *name = ffd.cFileName;
            if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
            if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) continue;
            if (as_join_path(src_dir, name, c_src, sizeof(c_src)) != 0 ||
                as_join_path(dst_dir, name, c_dst, sizeof(c_dst)) != 0) {
                continue;
            }
            if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0u) {
                if (depth == 0 && as_skip_copy_dirname(name)) continue;
                if (as_copy_dir_recursive(c_src, c_dst, depth + 1, io_files, io_bytes,
                                          progress_cb, progress_ctx) != 0) {
                    FindClose(hfind);
                    return -1;
                }
            } else {
                uint64_t fbytes = 0u;
                if (as_copy_file(c_src, c_dst, &fbytes) != 0) {
                    FindClose(hfind);
                    return -1;
                }
                if (io_files != NULL) (*io_files)++;
                if (io_bytes != NULL) (*io_bytes) += fbytes;
                if (progress_cb != NULL && io_files != NULL) {
                    progress_cb("copy", *io_files, 0u, progress_ctx);
                }
            }
        } while (FindNextFileA(hfind, &ffd) != 0);
        FindClose(hfind);
    }
#else
    {
        DIR *d = opendir(src_dir);
        struct dirent *ent;
        if (d == NULL) return -1;
        while ((ent = readdir(d)) != NULL) {
            char c_src[OW_AS_PATH_MAX];
            char c_dst[OW_AS_PATH_MAX];
            struct stat st;
            const char *name = ent->d_name;

            if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
            if (as_join_path(src_dir, name, c_src, sizeof(c_src)) != 0 ||
                as_join_path(dst_dir, name, c_dst, sizeof(c_dst)) != 0) {
                continue;
            }
            if (lstat(c_src, &st) != 0 || S_ISLNK(st.st_mode)) continue;
            if (S_ISDIR(st.st_mode)) {
                if (depth == 0 && as_skip_copy_dirname(name)) continue;
                if (as_copy_dir_recursive(c_src, c_dst, depth + 1, io_files, io_bytes,
                                          progress_cb, progress_ctx) != 0) {
                    closedir(d);
                    return -1;
                }
            } else if (S_ISREG(st.st_mode)) {
                uint64_t fbytes = 0u;
                if (as_copy_file(c_src, c_dst, &fbytes) != 0) {
                    closedir(d);
                    return -1;
                }
                if (io_files != NULL) (*io_files)++;
                if (io_bytes != NULL) (*io_bytes) += fbytes;
                if (progress_cb != NULL && io_files != NULL) {
                    progress_cb("copy", *io_files, 0u, progress_ctx);
                }
            }
        }
        closedir(d);
    }
#endif
    return 0;
}

static void as_count_dir_files(const char *dir_path, int depth,
                               uint32_t *io_files, uint64_t *io_bytes)
{
    if (depth > 24) return;
#if defined(_WIN32)
    {
        char pattern[OW_AS_PATH_MAX];
        WIN32_FIND_DATAA ffd;
        HANDLE hfind;
        if (as_join_path(dir_path, "*", pattern, sizeof(pattern)) != 0) return;
        hfind = FindFirstFileA(pattern, &ffd);
        if (hfind == INVALID_HANDLE_VALUE) return;
        do {
            char child[OW_AS_PATH_MAX];
            const char *name = ffd.cFileName;
            if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
            if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) continue;
            if (as_join_path(dir_path, name, child, sizeof(child)) != 0) continue;
            if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0u) {
                as_count_dir_files(child, depth + 1, io_files, io_bytes);
            } else {
                uint64_t sz = ((uint64_t)ffd.nFileSizeHigh << 32u) | (uint64_t)ffd.nFileSizeLow;
                if (io_files != NULL) (*io_files)++;
                if (io_bytes != NULL) (*io_bytes) += sz;
            }
        } while (FindNextFileA(hfind, &ffd) != 0);
        FindClose(hfind);
    }
#else
    {
        DIR *d = opendir(dir_path);
        struct dirent *ent;
        if (d == NULL) return;
        while ((ent = readdir(d)) != NULL) {
            char child[OW_AS_PATH_MAX];
            struct stat st;
            const char *name = ent->d_name;
            if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
            if (as_join_path(dir_path, name, child, sizeof(child)) != 0) continue;
            if (lstat(child, &st) != 0 || S_ISLNK(st.st_mode)) continue;
            if (S_ISDIR(st.st_mode)) {
                as_count_dir_files(child, depth + 1, io_files, io_bytes);
            } else if (S_ISREG(st.st_mode)) {
                if (io_files != NULL) (*io_files)++;
                if (io_bytes != NULL) (*io_bytes) += (uint64_t)st.st_size;
            }
        }
        closedir(d);
    }
#endif
}

static int as_move_tree_up(const char *src_dir, const char *dst_dir, int depth)
{
    if (depth > 24) return 0;
    if (as_mkdirs(dst_dir) != 0) return -1;

#if defined(_WIN32)
    {
        char pattern[OW_AS_PATH_MAX];
        WIN32_FIND_DATAA ffd;
        HANDLE hfind;
        if (as_join_path(src_dir, "*", pattern, sizeof(pattern)) != 0) return -1;
        hfind = FindFirstFileA(pattern, &ffd);
        if (hfind == INVALID_HANDLE_VALUE) return -1;
        do {
            char c_src[OW_AS_PATH_MAX];
            char c_dst[OW_AS_PATH_MAX];
            const char *name = ffd.cFileName;
            if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
            if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) continue;
            if (as_join_path(src_dir, name, c_src, sizeof(c_src)) != 0 ||
                as_join_path(dst_dir, name, c_dst, sizeof(c_dst)) != 0) {
                continue;
            }
            if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0u) {
                if (as_move_tree_up(c_src, c_dst, depth + 1) != 0) {
                    FindClose(hfind);
                    return -1;
                }
                (void)_rmdir(c_src);
            } else {
                if (as_path_is_symlink(c_dst)) {
                    FindClose(hfind);
                    return -1;
                }
                if (!MoveFileExA(c_src, c_dst, MOVEFILE_REPLACE_EXISTING)) {
                    if (as_copy_file(c_src, c_dst, NULL) != 0) {
                        FindClose(hfind);
                        return -1;
                    }
                    (void)remove(c_src);
                }
            }
        } while (FindNextFileA(hfind, &ffd) != 0);
        FindClose(hfind);
    }
#else
    {
        DIR *d = opendir(src_dir);
        struct dirent *ent;
        if (d == NULL) return -1;
        while ((ent = readdir(d)) != NULL) {
            char c_src[OW_AS_PATH_MAX];
            char c_dst[OW_AS_PATH_MAX];
            struct stat st;
            const char *name = ent->d_name;
            if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
            if (as_join_path(src_dir, name, c_src, sizeof(c_src)) != 0 ||
                as_join_path(dst_dir, name, c_dst, sizeof(c_dst)) != 0) {
                continue;
            }
            if (lstat(c_src, &st) != 0 || S_ISLNK(st.st_mode)) continue;
            if (S_ISDIR(st.st_mode)) {
                if (as_move_tree_up(c_src, c_dst, depth + 1) != 0) {
                    closedir(d);
                    return -1;
                }
                (void)rmdir(c_src);
            } else if (S_ISREG(st.st_mode)) {
                if (as_path_is_symlink(c_dst)) {
                    closedir(d);
                    return -1;
                }
                if (rename(c_src, c_dst) != 0) {
                    if (as_copy_file(c_src, c_dst, NULL) != 0) {
                        closedir(d);
                        return -1;
                    }
                    (void)remove(c_src);
                }
            }
        }
        closedir(d);
    }
#endif
    return 0;
}

/* If `root_dir` is not directly valid, look for a nested valid Outwars directory
 * (such as `app/` from GOG Inno Setup or `Outwars/` from a ZIP wrapper) and
 * flatten its contents into `root_dir` while preserving existing `music/` tracks. */
static int as_try_flatten_nested_root(const char *root_dir, ow_asset_validation *out_val)
{
    ow_asset_validation val;
    char candidate[OW_AS_PATH_MAX];
    int found_nested = 0;

    memset(&val, 0, sizeof(val));
    if (ow_asset_validate_dir(root_dir, &val) == OW_ASSET_OK && val.valid) {
        if (out_val != NULL) *out_val = val;
        return 1;
    }

    /* Check `app` first (GOG Inno Setup convention), then any single top-level dir. */
    if (as_join_path(root_dir, "app", candidate, sizeof(candidate)) == 0 &&
        !as_path_is_symlink(candidate) && as_path_is_dir(candidate)) {
        memset(&val, 0, sizeof(val));
        if (ow_asset_validate_dir(candidate, &val) == OW_ASSET_OK && val.valid) {
            found_nested = 1;
        }
    }

    if (!found_nested) {
        char single_sub[OW_AS_PATH_MAX];
        int sub_count = 0;
        single_sub[0] = '\0';
#if defined(_WIN32)
        {
            char pattern[OW_AS_PATH_MAX];
            WIN32_FIND_DATAA ffd;
            HANDLE hfind;
            if (as_join_path(root_dir, "*", pattern, sizeof(pattern)) == 0) {
                hfind = FindFirstFileA(pattern, &ffd);
                if (hfind != INVALID_HANDLE_VALUE) {
                    do {
                        const char *name = ffd.cFileName;
                        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
                        if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) continue;
                        if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0u) {
                            char sub[OW_AS_PATH_MAX];
                            if (as_join_path(root_dir, name, sub, sizeof(sub)) == 0) {
                                ow_asset_validation sval;
                                memset(&sval, 0, sizeof(sval));
                                if (ow_asset_validate_dir(sub, &sval) == OW_ASSET_OK && sval.valid) {
                                    as_copy_str(single_sub, sizeof(single_sub), sub);
                                    sub_count = 1;
                                    break;
                                }
                            }
                            sub_count++;
                        }
                    } while (FindNextFileA(hfind, &ffd) != 0);
                    FindClose(hfind);
                }
            }
        }
#else
        {
            DIR *d = opendir(root_dir);
            struct dirent *ent;
            if (d != NULL) {
                while ((ent = readdir(d)) != NULL) {
                    char sub[OW_AS_PATH_MAX];
                    struct stat st;
                    if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
                    if (as_join_path(root_dir, ent->d_name, sub, sizeof(sub)) != 0) continue;
                    if (lstat(sub, &st) == 0 && !S_ISLNK(st.st_mode) && S_ISDIR(st.st_mode)) {
                        ow_asset_validation sval;
                        memset(&sval, 0, sizeof(sval));
                        if (ow_asset_validate_dir(sub, &sval) == OW_ASSET_OK && sval.valid) {
                            as_copy_str(single_sub, sizeof(single_sub), sub);
                            sub_count = 1;
                            break;
                        }
                        sub_count++;
                    }
                }
                closedir(d);
            }
        }
#endif
        if (sub_count == 1 && single_sub[0] != '\0') {
            as_copy_str(candidate, sizeof(candidate), single_sub);
            found_nested = 1;
        }
    }

    if (found_nested) {
        if (as_move_tree_up(candidate, root_dir, 0) == 0) {
#if defined(_WIN32)
            (void)_rmdir(candidate);
#else
            (void)rmdir(candidate);
#endif
            memset(&val, 0, sizeof(val));
            if (ow_asset_validate_dir(root_dir, &val) == OW_ASSET_OK && val.valid) {
                if (out_val != NULL) *out_val = val;
                return 1;
            }
        }
    }

    if (out_val != NULL) *out_val = val;
    return 0;
}

/* ---------------------------------------------------------------------------
 * 1. Persistent Platform Configuration
 * --------------------------------------------------------------------------- */

void ow_asset_config_defaults(ow_asset_config *cfg)
{
    if (cfg == NULL) return;
    memset(cfg, 0, sizeof(*cfg));
    snprintf(cfg->callsign, sizeof(cfg->callsign), "Pilot");
    cfg->visual_mode = OW_VMODE_CLASSIC_D3D;
    cfg->width                = 0;
    cfg->height               = 0;
    cfg->audio_muted          = 0;
    cfg->mouse_x              = 5;
    cfg->mouse_y              = 5;
    cfg->letters_aim          = 0;
    cfg->update_check_enabled = 1;
    snprintf(cfg->update_channel, sizeof(cfg->update_channel), "stable");
}

int ow_asset_default_config_dir(char *out_dir, size_t out_cap)
{
    const char *env;
    int n;

    if (out_dir == NULL || out_cap < 8u) {
        return OW_ASSET_ERR_INVALID;
    }
    out_dir[0] = '\0';

    /* Explicit override for portable installs and deterministic unit tests. */
    env = getenv("OW_CONFIG_DIR");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }

#if defined(__EMSCRIPTEN__)
    n = snprintf(out_dir, out_cap, "/config/openoutwars");
    return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
#elif defined(__ANDROID__)
    env = getenv("OW_ANDROID_DATA_DIR");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }
    env = getenv("HOME");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s/openoutwars", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }
    n = snprintf(out_dir, out_cap, "/data/local/tmp/openoutwars");
    return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
#elif defined(_WIN32)
    env = getenv("APPDATA");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s\\OpenOutwars", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }
    env = getenv("USERPROFILE");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s\\AppData\\Roaming\\OpenOutwars", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }
    return OW_ASSET_ERR_NOT_FOUND;
#elif defined(__APPLE__)
    env = getenv("HOME");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s/Library/Application Support/OpenOutwars", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }
    return OW_ASSET_ERR_NOT_FOUND;
#else
    env = getenv("XDG_CONFIG_HOME");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s/openoutwars", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }
    env = getenv("HOME");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s/.config/openoutwars", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }
    return OW_ASSET_ERR_NOT_FOUND;
#endif
}

int ow_asset_default_missions_dir(char *out_dir, size_t out_cap)
{
    static const char name[] = "/missions";
    const int rc = ow_asset_default_config_dir(out_dir, out_cap);
    size_t n;
    if (rc != OW_ASSET_OK) return rc;
    n = strlen(out_dir);
    if (n + sizeof name > out_cap) {
        out_dir[0] = '\0';
        return OW_ASSET_ERR_IO;
    }
    memcpy(out_dir + n, name, sizeof name);
    return OW_ASSET_OK;
}

int ow_asset_default_data_dir(char *out_dir, size_t out_cap)
{
    const char *env;
    int n;

    if (out_dir == NULL || out_cap < 8u) {
        return OW_ASSET_ERR_INVALID;
    }
    out_dir[0] = '\0';

    env = getenv("OW_DATA_DIR");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }

#if defined(__EMSCRIPTEN__)
    n = snprintf(out_dir, out_cap, "/game");
    return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
#elif defined(__ANDROID__)
    env = getenv("OW_ANDROID_DATA_DIR");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s/game", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }
    env = getenv("HOME");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s/openoutwars/game", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }
    n = snprintf(out_dir, out_cap, "/data/local/tmp/openoutwars/game");
    return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
#elif defined(_WIN32)
    env = getenv("LOCALAPPDATA");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s\\OpenOutwars\\game", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }
    env = getenv("APPDATA");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s\\OpenOutwars\\game", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }
    return OW_ASSET_ERR_NOT_FOUND;
#elif defined(__APPLE__)
    env = getenv("HOME");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s/Library/Application Support/OpenOutwars/game", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }
    return OW_ASSET_ERR_NOT_FOUND;
#else
    env = getenv("XDG_DATA_HOME");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s/openoutwars/game", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }
    env = getenv("HOME");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(out_dir, out_cap, "%s/.local/share/openoutwars/game", env);
        return (n < 0 || (size_t)n >= out_cap) ? OW_ASSET_ERR_IO : OW_ASSET_OK;
    }
    return OW_ASSET_ERR_NOT_FOUND;
#endif
}

static char *trim_whitespace(char *s)
{
    size_t len;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') {
        s++;
    }
    len = strlen(s);
    while (len > 0u &&
           (s[len - 1u] == ' ' || s[len - 1u] == '\t' ||
            s[len - 1u] == '\r' || s[len - 1u] == '\n')) {
        s[--len] = '\0';
    }
    return s;
}

int ow_asset_config_load(ow_asset_config *out_cfg)
{
    char cfg_dir[OW_AS_PATH_MAX];
    char ini_path[OW_AS_PATH_MAX];
    char line[1024];
    FILE *fp;
    int rc;

    if (out_cfg == NULL) return OW_ASSET_ERR_INVALID;
    ow_asset_config_defaults(out_cfg);

    rc = ow_asset_default_config_dir(cfg_dir, sizeof(cfg_dir));
    if (rc != OW_ASSET_OK) return rc;
    if (as_join_path(cfg_dir, "config.ini", ini_path, sizeof(ini_path)) != 0) {
        return OW_ASSET_ERR_IO;
    }

    fp = fopen(ini_path, "rb");
    if (fp == NULL) {
        return OW_ASSET_ERR_NOT_FOUND;
    }

    while (fgets(line, (int)sizeof(line), fp) != NULL) {
        char *p = trim_whitespace(line);
        char *eq;
        char *k;
        char *v;

        if (*p == '\0' || *p == '#' || *p == ';' || *p == '[') {
            continue;
        }
        eq = strchr(p, '=');
        if (eq == NULL) continue;
        *eq = '\0';
        k = trim_whitespace(p);
        v = trim_whitespace(eq + 1);

        if (ow_vfs_stricmp(k, "game_dir") == 0) {
            as_copy_str(out_cfg->game_dir, sizeof(out_cfg->game_dir), v);
        } else if (ow_vfs_stricmp(k, "game_iso") == 0) {
            as_copy_str(out_cfg->game_iso, sizeof(out_cfg->game_iso), v);
        } else if (ow_vfs_stricmp(k, "overlay_dir") == 0) {
            as_copy_str(out_cfg->overlay_dir, sizeof(out_cfg->overlay_dir), v);
        } else if (ow_vfs_stricmp(k, "tex_pack_dir") == 0) {
            as_copy_str(out_cfg->tex_pack_dir, sizeof(out_cfg->tex_pack_dir), v);
        } else if (ow_vfs_stricmp(k, "sfx_pack_dir") == 0) {
            as_copy_str(out_cfg->sfx_pack_dir, sizeof(out_cfg->sfx_pack_dir), v);
        } else if (ow_vfs_stricmp(k, "music_dir") == 0) {
            as_copy_str(out_cfg->music_dir, sizeof(out_cfg->music_dir), v);
        } else if (ow_vfs_stricmp(k, "callsign") == 0 && v[0] != '\0') {
            as_copy_str(out_cfg->callsign, sizeof(out_cfg->callsign), v);
        } else if (ow_vfs_stricmp(k, "lobby_url") == 0) {
            as_copy_str(out_cfg->lobby_url, sizeof(out_cfg->lobby_url), v);
        } else if (ow_vfs_stricmp(k, "address") == 0) {
            as_copy_str(out_cfg->net_address, sizeof(out_cfg->net_address), v);
        } else if (ow_vfs_stricmp(k, "visual_mode") == 0) {
            out_cfg->visual_mode = (int32_t)strtol(v, NULL, 10);
        } else if (ow_vfs_stricmp(k, "width") == 0) {
            out_cfg->width = (int32_t)strtol(v, NULL, 10);
        } else if (ow_vfs_stricmp(k, "height") == 0) {
            out_cfg->height = (int32_t)strtol(v, NULL, 10);
        } else if (ow_vfs_stricmp(k, "audio_muted") == 0) {
            out_cfg->audio_muted = (int32_t)strtol(v, NULL, 10) ? 1 : 0;
        } else if (ow_vfs_stricmp(k, "mouse_x") == 0) {
            out_cfg->mouse_x = (int32_t)strtol(v, NULL, 10);
        } else if (ow_vfs_stricmp(k, "mouse_y") == 0) {
            out_cfg->mouse_y = (int32_t)strtol(v, NULL, 10);
        } else if (ow_vfs_stricmp(k, "letters_aim") == 0) {
            out_cfg->letters_aim = (int32_t)strtol(v, NULL, 10) ? 1 : 0;
        } else if (ow_vfs_stricmp(k, "check_on_startup") == 0 ||
                   ow_vfs_stricmp(k, "update_check_enabled") == 0) {
            out_cfg->update_check_enabled = (int32_t)strtol(v, NULL, 10) ? 1 : 0;
        } else if (ow_vfs_stricmp(k, "channel") == 0 ||
                   ow_vfs_stricmp(k, "update_channel") == 0) {
            if (ow_vfs_stricmp(v, "prerelease") == 0 || ow_vfs_stricmp(v, "stable") == 0) {
                as_copy_str(out_cfg->update_channel, sizeof(out_cfg->update_channel), v);
            }
        }
    }

    fclose(fp);
    return OW_ASSET_OK;
}

int ow_asset_config_save(const ow_asset_config *cfg)
{
    static uint32_t s_tmp_seq = 0u;
    char cfg_dir[OW_AS_PATH_MAX];
    char ini_path[OW_AS_PATH_MAX];
    char tmp_path[OW_AS_PATH_MAX];
    FILE *fp = NULL;
    int rc;

    if (cfg == NULL) return OW_ASSET_ERR_INVALID;

    rc = ow_asset_default_config_dir(cfg_dir, sizeof(cfg_dir));
    if (rc != OW_ASSET_OK) return rc;
    if (as_path_is_symlink(cfg_dir)) return OW_ASSET_ERR_SECURITY;
    if (as_mkdirs(cfg_dir) != 0) return OW_ASSET_ERR_IO;
    if (as_join_path(cfg_dir, "config.ini", ini_path, sizeof(ini_path)) != 0) {
        return OW_ASSET_ERR_IO;
    }
    if (as_path_is_symlink(ini_path)) {
        return OW_ASSET_ERR_SECURITY;
    }

    /* Create an exclusive, non-symlink unique temporary file next to config.ini. */
#if defined(_WIN32)
    {
        unsigned long pid = (unsigned long)GetCurrentProcessId();
        int attempt;
        for (attempt = 0; attempt < 32; attempt++) {
            char tmp_name[96];
            HANDLE h;
            snprintf(tmp_name, sizeof(tmp_name), "config.ini.%lu.%u.tmp",
                     pid, (unsigned)(++s_tmp_seq));
            if (as_join_path(cfg_dir, tmp_name, tmp_path, sizeof(tmp_path)) != 0) {
                return OW_ASSET_ERR_IO;
            }
            h = CreateFileA(tmp_path, GENERIC_WRITE, 0u, NULL, CREATE_NEW,
                            FILE_ATTRIBUTE_NORMAL, NULL);
            if (h != INVALID_HANDLE_VALUE) {
                CloseHandle(h);
                fp = fopen(tmp_path, "wb");
                break;
            }
        }
    }
#else
    {
        unsigned long pid = (unsigned long)getpid();
        int attempt;
        for (attempt = 0; attempt < 32; attempt++) {
            char tmp_name[96];
            int fd;
            snprintf(tmp_name, sizeof(tmp_name), "config.ini.%lu.%u.tmp",
                     pid, (unsigned)(++s_tmp_seq));
            if (as_join_path(cfg_dir, tmp_name, tmp_path, sizeof(tmp_path)) != 0) {
                return OW_ASSET_ERR_IO;
            }
            fd = open(tmp_path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
            if (fd >= 0) {
                fp = fdopen(fd, "wb");
                if (fp == NULL) {
                    close(fd);
                    (void)remove(tmp_path);
                    return OW_ASSET_ERR_IO;
                }
                break;
            }
            if (errno != EEXIST) {
                return (errno == ELOOP) ? OW_ASSET_ERR_SECURITY : OW_ASSET_ERR_IO;
            }
        }
    }
#endif
    if (fp == NULL) return OW_ASSET_ERR_IO;

    fprintf(fp,
            "# OpenOutwars persistent configuration\n"
            "[assets]\n"
            "game_dir=%s\n"
            "game_iso=%s\n"
            "overlay_dir=%s\n"
            "tex_pack_dir=%s\n"
            "sfx_pack_dir=%s\n"
            "music_dir=%s\n"
            "\n"
            "[runtime]\n"
            "callsign=%s\n"
            "visual_mode=%d\n"
            "width=%d\n"
            "height=%d\n"
            "audio_muted=%d\n"
            "\n"
            "[network]\n"
            "lobby_url=%s\n"
            "address=%s\n"
            "\n"
            "[controls]\n"
            "mouse_x=%d\n"
            "mouse_y=%d\n"
            "letters_aim=%d\n"
            "\n"
            "[updates]\n"
            "check_on_startup=%d\n"
            "channel=%s\n",
            cfg->game_dir,
            cfg->game_iso,
            cfg->overlay_dir,
            cfg->tex_pack_dir,
            cfg->sfx_pack_dir,
            cfg->music_dir,
            cfg->callsign[0] ? cfg->callsign : "Pilot",
            (int)cfg->visual_mode,
            (int)cfg->width,
            (int)cfg->height,
            cfg->audio_muted ? 1 : 0,
            cfg->lobby_url,
            cfg->net_address,
            (int)cfg->mouse_x,
            (int)cfg->mouse_y,
            cfg->letters_aim ? 1 : 0,
            cfg->update_check_enabled ? 1 : 0,
            cfg->update_channel[0] ? cfg->update_channel : "stable");

    if (fflush(fp) != 0 || ferror(fp)) {
        fclose(fp);
        (void)remove(tmp_path);
        return OW_ASSET_ERR_IO;
    }
#if !defined(_WIN32)
    (void)fsync(fileno(fp));
#endif
    fclose(fp);

#if defined(_WIN32)
    if (!MoveFileExA(tmp_path, ini_path, MOVEFILE_REPLACE_EXISTING)) {
        (void)remove(tmp_path);
        return OW_ASSET_ERR_IO;
    }
#else
    if (rename(tmp_path, ini_path) != 0) {
        (void)remove(tmp_path);
        return OW_ASSET_ERR_IO;
    }
#endif
    return OW_ASSET_OK;
}

/* ---------------------------------------------------------------------------
 * 2. Source Format Detection (Folder, ISO 9660/.bin, ZIP, GOG Inno Setup .exe)
 * --------------------------------------------------------------------------- */

static int mem_contains_ascii(const uint8_t *hay, size_t hay_len, const char *needle)
{
    size_t nlen = strlen(needle);
    size_t i;
    if (nlen == 0u || nlen > hay_len) return 0;
    for (i = 0u; i + nlen <= hay_len; i++) {
        if (hay[i] == (uint8_t)needle[0] && memcmp(hay + i, needle, nlen) == 0) {
            return 1;
        }
    }
    return 0;
}

static int probe_exe_installer_magic(const char *path, int *out_is_inno, int *out_is_installshield)
{
    FILE *fp;
    uint8_t buf[65536 + 64];
    size_t scanned = 0u;
    size_t overlap = 0u;
    int is_inno = 0;
    int is_ishield = 0;

    if (out_is_inno != NULL) *out_is_inno = 0;
    if (out_is_installshield != NULL) *out_is_installshield = 0;

    fp = fopen(path, "rb");
    if (fp == NULL) return 0;

    /* Must be a PE/MZ executable. */
    if (fread(buf, 1u, 2u, fp) != 2u || buf[0] != 'M' || buf[1] != 'Z') {
        fclose(fp);
        return 0;
    }
    rewind(fp);

    /* Scan up to first 2 MiB with 64-byte overlap across chunk boundaries. */
    while (scanned < 2u * 1024u * 1024u) {
        size_t nread = fread(buf + overlap, 1u, 65536u, fp);
        size_t total = overlap + nread;
        if (nread == 0u) break;

        if (mem_contains_ascii(buf, total, "Inno Setup Setup Data") ||
            mem_contains_ascii(buf, total, "Inno Setup Messages")) {
            is_inno = 1;
            break;
        }
        if (mem_contains_ascii(buf, total, "ISc(")) {
            is_ishield = 1;
        }

        scanned += nread;
        if (total >= 64u) {
            memmove(buf, buf + total - 64u, 64u);
            overlap = 64u;
        } else {
            overlap = total;
        }
    }
    fclose(fp);

    if (out_is_inno != NULL) *out_is_inno = is_inno;
    if (out_is_installshield != NULL) *out_is_installshield = is_ishield;
    return (is_inno || is_ishield) ? 1 : 0;
}

static int probe_iso_magic_file(const char *path)
{
    static const uint64_t offsets[3] = {
        16ULL * 2048ULL + 1ULL,
        16ULL * 2352ULL + 16ULL + 1ULL,
        16ULL * 2352ULL + 24ULL + 1ULL
    };
    FILE *fp = fopen(path, "rb");
    size_t i;

    if (fp == NULL) return 0;
    for (i = 0u; i < 3u; i++) {
        uint8_t sig[6];
        int ok = 0;
#if defined(_WIN32)
        ok = (_fseeki64(fp, (__int64)offsets[i], SEEK_SET) == 0);
#else
        ok = (fseeko(fp, (off_t)offsets[i], SEEK_SET) == 0);
#endif
        if (ok && fread(sig, 1u, sizeof(sig), fp) == sizeof(sig)) {
            if (memcmp(sig, "CD001", 5u) == 0 && sig[5] == 1u) {
                fclose(fp);
                return 1;
            }
        }
    }
    fclose(fp);
    return 0;
}

ow_asset_source_kind ow_asset_detect_source(const char *path)
{
    FILE *fp;
    uint8_t hdr[4];

    if (path == NULL || path[0] == '\0') {
        return OW_ASSET_SRC_UNKNOWN;
    }
    if (as_path_is_dir(path)) {
        return OW_ASSET_SRC_FOLDER;
    }
    if (!as_path_is_file(path)) {
        return OW_ASSET_SRC_UNKNOWN;
    }

    fp = fopen(path, "rb");
    if (fp != NULL) {
        size_t n = fread(hdr, 1u, sizeof(hdr), fp);
        fclose(fp);
        if (n >= 4u) {
            /* ZIP local header or empty EOCD signature. */
            if (hdr[0] == 'P' && hdr[1] == 'K' &&
                ((hdr[2] == 3u && hdr[3] == 4u) || (hdr[2] == 5u && hdr[3] == 6u))) {
                return OW_ASSET_SRC_ZIP;
            }
            /* PE executable -> inspect for Inno Setup / InstallShield magic. */
            if (hdr[0] == 'M' && hdr[1] == 'Z') {
                int is_inno = 0, is_is = 0;
                if (probe_exe_installer_magic(path, &is_inno, &is_is)) {
                    return OW_ASSET_SRC_INNO_GOG;
                }
                return OW_ASSET_SRC_UNKNOWN;
            }
        }
    }

    if (probe_iso_magic_file(path)) {
        return OW_ASSET_SRC_ISO;
    }
    if (as_ci_endswith(path, ".iso") || as_ci_endswith(path, ".bin")) {
        return OW_ASSET_SRC_ISO;
    }
    if (as_ci_endswith(path, ".zip")) {
        return OW_ASSET_SRC_ZIP;
    }
    return OW_ASSET_SRC_UNKNOWN;
}

/* ---------------------------------------------------------------------------
 * 3. Retail Layout Validation & Auto-Detection
 * --------------------------------------------------------------------------- */

static int validate_vfs_enum_cb(const ow_vfs_entry_view *entry, void *ctx)
{
    ow_asset_validation *v = (ow_asset_validation *)ctx;
    const char *k = entry->key_lower;

    if (as_ci_endswith(k, ".mis")) {
        if (as_ci_startswith(k, "misn/") || as_ci_startswith(k, "netmisn/") ||
            strchr(k, '/') == NULL) {
            v->mis_count++;
            v->has_misn = 1;
        }
    }
    if (as_ci_startswith(k, "structs/") &&
        (as_ci_endswith(k, ".dpc") || as_ci_endswith(k, ".tpc"))) {
        v->has_structs = 1;
    }
    if (as_ci_startswith(k, "shelldb/")) {
        v->has_shelldb = 1;
    }
    return 0;
}

int ow_asset_validate_vfs(const ow_vfs *vfs, ow_asset_validation *out_val)
{
    ow_asset_validation v;

    if (out_val != NULL) {
        memset(out_val, 0, sizeof(*out_val));
    }
    if (vfs == NULL) {
        return OW_ASSET_ERR_INVALID;
    }

    memset(&v, 0, sizeof(v));
    v.has_outwars_mml = (ow_vfs_exists(vfs, "outwars.mml") == 1) ? 1 : 0;
    v.has_outwars_cmp = (ow_vfs_exists(vfs, "outwars.cmp") == 1) ? 1 : 0;
    v.has_units_ff    = (ow_vfs_exists(vfs, "units.ff") == 1) ? 1 : 0;
    v.has_motion_ff   = (ow_vfs_exists(vfs, "motion.ff") == 1) ? 1 : 0;

    (void)ow_vfs_list_dir(vfs, NULL, validate_vfs_enum_cb, &v);

    /* Minimum playable retail/trial layout: at least one .mis mission plus
     * structural world data (structs/ or units.ff) and outwars.mml/structs. */
    v.valid = (v.has_misn && (v.has_structs || v.has_units_ff) &&
               (v.has_outwars_mml || v.has_structs)) ? 1 : 0;

    snprintf(v.summary, sizeof(v.summary),
             "%s (mis=%u mml=%d cmp=%d structs=%d units.ff=%d motion.ff=%d shelldb=%d)",
             v.valid ? "valid Outwars assets" : "incomplete Outwars assets",
             (unsigned)v.mis_count,
             v.has_outwars_mml, v.has_outwars_cmp, v.has_structs,
             v.has_units_ff, v.has_motion_ff, v.has_shelldb);

    if (out_val != NULL) {
        *out_val = v;
    }
    return OW_ASSET_OK;
}

int ow_asset_validate_dir(const char *dir_path, ow_asset_validation *out_val)
{
    ow_vfs *vfs = NULL;
    int rc;

    if (out_val != NULL) {
        memset(out_val, 0, sizeof(*out_val));
    }
    if (dir_path == NULL || dir_path[0] == '\0') {
        return OW_ASSET_ERR_INVALID;
    }
    if (!as_path_is_dir(dir_path)) {
        return OW_ASSET_ERR_NOT_FOUND;
    }

    if (ow_vfs_mount(&vfs, dir_path, NULL) != OW_VFS_OK) {
        return OW_ASSET_ERR_IO;
    }
    rc = ow_asset_validate_vfs(vfs, out_val);
    ow_vfs_unmount(vfs);
    return rc;
}

static int try_autodetect_candidate(const char *path, char *out_dir, size_t out_cap,
                                    ow_asset_validation *out_val)
{
    ow_asset_validation val;
    if (path == NULL || path[0] == '\0') return 0;
    if (!as_path_is_dir(path)) return 0;
    memset(&val, 0, sizeof(val));
    if (ow_asset_validate_dir(path, &val) == OW_ASSET_OK && val.valid) {
        as_copy_str(out_dir, out_cap, path);
        if (out_val != NULL) *out_val = val;
        return 1;
    }
    return 0;
}

int ow_asset_autodetect(char *out_dir, size_t out_cap, ow_asset_validation *out_val)
{
    ow_asset_config cfg;
    char data_dir[OW_AS_PATH_MAX];
    const char *env;

    if (out_dir == NULL || out_cap < 2u) {
        return OW_ASSET_ERR_INVALID;
    }
    out_dir[0] = '\0';
    if (out_val != NULL) memset(out_val, 0, sizeof(*out_val));

    /* 1. Explicit environment override. */
    env = getenv("OW_GAME_DIR");
    if (try_autodetect_candidate(env, out_dir, out_cap, out_val)) {
        return OW_ASSET_OK;
    }

    /* 2. Saved persistent config.ini. */
    if (ow_asset_config_load(&cfg) == OW_ASSET_OK) {
        if (try_autodetect_candidate(cfg.game_dir, out_dir, out_cap, out_val)) {
            return OW_ASSET_OK;
        }
    }

    /* 3. Previously imported default data directory. */
    if (ow_asset_default_data_dir(data_dir, sizeof(data_dir)) == OW_ASSET_OK) {
        if (try_autodetect_candidate(data_dir, out_dir, out_cap, out_val)) {
            return OW_ASSET_OK;
        }
    }

    /* 4. Standard GOG & retail CD install paths per platform. */
#if defined(_WIN32)
    {
        static const char *const win_paths[] = {
            "C:\\GOG Games\\Outwars",
            "C:\\Program Files (x86)\\GOG Galaxy\\Games\\Outwars",
            "C:\\Program Files\\GOG Galaxy\\Games\\Outwars",
            "C:\\Program Files (x86)\\Microsoft Games\\Outwars",
            "C:\\Program Files\\Microsoft Games\\Outwars",
            "D:\\GOG Games\\Outwars",
            "E:\\GOG Games\\Outwars"
        };
        size_t i;
        for (i = 0u; i < sizeof(win_paths) / sizeof(win_paths[0]); i++) {
            if (try_autodetect_candidate(win_paths[i], out_dir, out_cap, out_val)) {
                return OW_ASSET_OK;
            }
        }
    }
#elif defined(__ANDROID__)
    {
        const char *adir = getenv("OW_ANDROID_DATA_DIR");
        char buf[OW_AS_PATH_MAX];
        if (adir != NULL && adir[0] != '\0') {
            if (as_join_path(adir, "game", buf, sizeof(buf)) == 0 &&
                try_autodetect_candidate(buf, out_dir, out_cap, out_val)) {
                return OW_ASSET_OK;
            }
            if (try_autodetect_candidate(adir, out_dir, out_cap, out_val)) {
                return OW_ASSET_OK;
            }
        }
        if (try_autodetect_candidate("/storage/emulated/0/OpenOutwars", out_dir, out_cap, out_val) ||
            try_autodetect_candidate("/sdcard/OpenOutwars", out_dir, out_cap, out_val)) {
            return OW_ASSET_OK;
        }
    }
#elif !defined(__EMSCRIPTEN__)
    {
        const char *home = getenv("HOME");
        if (home != NULL && home[0] != '\0') {
            static const char *const rel_paths[] = {
                "Games/Outwars",
                "Games/outwars",
                "GOG Games/Outwars/game",
                "GOG Games/Outwars",
                ".local/share/openoutwars/game",
                ".wine/drive_c/GOG Games/Outwars",
                ".wine/drive_c/Program Files (x86)/Microsoft Games/Outwars"
            };
            size_t i;
            for (i = 0u; i < sizeof(rel_paths) / sizeof(rel_paths[0]); i++) {
                char buf[OW_AS_PATH_MAX];
                if (as_join_path(home, rel_paths[i], buf, sizeof(buf)) == 0 &&
                    try_autodetect_candidate(buf, out_dir, out_cap, out_val)) {
                    return OW_ASSET_OK;
                }
            }
        }
    }
#endif

    return OW_ASSET_ERR_NOT_FOUND;
}

/* ---------------------------------------------------------------------------
 * 4. Safe Subprocess Execution for GOG `innoextract` (NEVER uses system()!)
 * --------------------------------------------------------------------------- */

#if !defined(__EMSCRIPTEN__)

static int as_is_executable_file(const char *path)
{
    if (!as_path_is_file(path)) return 0;
#if defined(_WIN32)
    return 1;
#else
    return (access(path, X_OK) == 0) ? 1 : 0;
#endif
}

static int as_find_innoextract(char *out_exe, size_t out_cap)
{
    const char *env;
    char cand[OW_AS_PATH_MAX];

    if (out_exe == NULL || out_cap < 2u) return 0;
    out_exe[0] = '\0';

    /* 1. Explicit override (also used in automated tests). */
    env = getenv("OW_INNOEXTRACT_PATH");
    if (env != NULL && env[0] != '\0' && as_is_executable_file(env)) {
        as_copy_str(out_exe, out_cap, env);
        return 1;
    }

    /* 2. Local bundled tools paths relative to executable / working dir. */
#if defined(_WIN32)
    {
        char exe_dir[OW_AS_PATH_MAX];
        DWORD len = GetModuleFileNameA(NULL, exe_dir, (DWORD)sizeof(exe_dir));
        if (len > 0u && len < (DWORD)sizeof(exe_dir)) {
            char *sep = strrchr(exe_dir, '\\');
            if (sep != NULL) {
                *sep = '\0';
                if (as_join_path(exe_dir, "innoextract.exe", cand, sizeof(cand)) == 0 &&
                    as_is_executable_file(cand)) {
                    as_copy_str(out_exe, out_cap, cand);
                    return 1;
                }
                if (as_join_path(exe_dir, "tools\\innoextract-1.9\\innoextract.exe",
                                 cand, sizeof(cand)) == 0 &&
                    as_is_executable_file(cand)) {
                    as_copy_str(out_exe, out_cap, cand);
                    return 1;
                }
            }
        }
        if (as_is_executable_file("tools\\innoextract-1.9\\innoextract.exe")) {
            as_copy_str(out_exe, out_cap, "tools\\innoextract-1.9\\innoextract.exe");
            return 1;
        }
    }
#else
    if (as_is_executable_file("./innoextract")) {
        as_copy_str(out_exe, out_cap, "./innoextract");
        return 1;
    }
    if (as_is_executable_file("tools/innoextract-1.9/innoextract")) {
        as_copy_str(out_exe, out_cap, "tools/innoextract-1.9/innoextract");
        return 1;
    }
#endif

    /* 3. Search PATH safely. */
    env = getenv("PATH");
    if (env != NULL && env[0] != '\0') {
        const char *p = env;
#if defined(_WIN32)
        const char delim = ';';
        const char *bin_name = "innoextract.exe";
#else
        const char delim = ':';
        const char *bin_name = "innoextract";
#endif
        while (*p != '\0') {
            const char *end = strchr(p, delim);
            size_t seg_len = (end != NULL) ? (size_t)(end - p) : strlen(p);
            if (seg_len > 0u && seg_len < sizeof(cand) - 32u) {
                char dir[OW_AS_PATH_MAX];
                memcpy(dir, p, seg_len);
                dir[seg_len] = '\0';
                if (as_join_path(dir, bin_name, cand, sizeof(cand)) == 0 &&
                    as_is_executable_file(cand)) {
                    as_copy_str(out_exe, out_cap, cand);
                    return 1;
                }
            }
            if (end == NULL) break;
            p = end + 1;
        }
    }
    return 0;
}

#if defined(_WIN32)
static int win32_append_quoted_arg(char *dst, size_t cap, size_t *io_len, const char *arg)
{
    size_t len = *io_len;
    size_t i = 0u;

    if (len > 0u) {
        if (len + 1u >= cap) return -1;
        dst[len++] = ' ';
    }
    if (len + 1u >= cap) return -1;
    dst[len++] = '"';
    while (arg[i] != '\0') {
        size_t bs = 0u;
        while (arg[i] == '\\') {
            bs++;
            i++;
        }
        if (arg[i] == '\0') {
            bs *= 2u;
            while (bs-- > 0u) {
                if (len + 1u >= cap) return -1;
                dst[len++] = '\\';
            }
            break;
        } else if (arg[i] == '"') {
            bs = bs * 2u + 1u;
            while (bs-- > 0u) {
                if (len + 1u >= cap) return -1;
                dst[len++] = '\\';
            }
            if (len + 1u >= cap) return -1;
            dst[len++] = '"';
            i++;
        } else {
            while (bs-- > 0u) {
                if (len + 1u >= cap) return -1;
                dst[len++] = '\\';
            }
            if (len + 1u >= cap) return -1;
            dst[len++] = arg[i++];
        }
    }
    if (len + 1u >= cap) return -1;
    dst[len++] = '"';
    dst[len] = '\0';
    *io_len = len;
    return 0;
}
#endif

static int as_run_innoextract(const char *inno_exe, const char *src_exe, const char *dest_dir)
{
    char safe_src[OW_AS_PATH_MAX];
    const char *src_arg = src_exe;

    /* Protect against relative filenames starting with '-' being parsed as flags. */
    if (src_exe[0] == '-') {
#if defined(_WIN32)
        int n = snprintf(safe_src, sizeof(safe_src), ".\\%s", src_exe);
#else
        int n = snprintf(safe_src, sizeof(safe_src), "./%s", src_exe);
#endif
        if (n < 0 || (size_t)n >= sizeof(safe_src)) {
            return OW_ASSET_ERR_INVALID;
        }
        src_arg = safe_src;
    }

#if defined(_WIN32)
    {
        char cmdline[OW_AS_PATH_MAX * 3u];
        size_t cmdlen = 0u;
        STARTUPINFOA si;
        PROCESS_INFORMATION pi;
        DWORD exit_code = 1u;
        const char *args[8];
        size_t i;

        args[0] = inno_exe;
        args[1] = "--extract";
        args[2] = "--silent";
        args[3] = "--exclude-temp";
        args[4] = "--output-dir";
        args[5] = dest_dir;
        args[6] = "--";
        args[7] = src_arg;

        cmdline[0] = '\0';
        for (i = 0u; i < 8u; i++) {
            if (win32_append_quoted_arg(cmdline, sizeof(cmdline), &cmdlen, args[i]) != 0) {
                return OW_ASSET_ERR_IO;
            }
        }

        memset(&si, 0, sizeof(si));
        si.cb = sizeof(si);
        memset(&pi, 0, sizeof(pi));

        if (!CreateProcessA(inno_exe, cmdline, NULL, NULL, FALSE,
                            CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            return OW_ASSET_ERR_IO;
        }
        WaitForSingleObject(pi.hProcess, INFINITE);
        (void)GetExitCodeProcess(pi.hProcess, &exit_code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return (exit_code == 0u) ? OW_ASSET_OK : OW_ASSET_ERR_BAD_ARCHIVE;
    }
#else
    {
        pid_t pid;
        int status = 0;

        pid = fork();
        if (pid < 0) {
            return OW_ASSET_ERR_IO;
        }
        if (pid == 0) {
            char *argv_exec[9];
            /* Safe POSIX execv argument array — zero shell interpretation! */
            argv_exec[0] = (char *)(uintptr_t)inno_exe;
            argv_exec[1] = (char *)(uintptr_t)"--extract";
            argv_exec[2] = (char *)(uintptr_t)"--silent";
            argv_exec[3] = (char *)(uintptr_t)"--exclude-temp";
            argv_exec[4] = (char *)(uintptr_t)"--output-dir";
            argv_exec[5] = (char *)(uintptr_t)dest_dir;
            argv_exec[6] = (char *)(uintptr_t)"--";
            argv_exec[7] = (char *)(uintptr_t)src_arg;
            argv_exec[8] = NULL;
            execv(inno_exe, argv_exec);
            _exit(127);
        }

        while (waitpid(pid, &status, 0) < 0) {
            if (errno != EINTR) {
                return OW_ASSET_ERR_IO;
            }
        }
        if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
            return OW_ASSET_OK;
        }
        return OW_ASSET_ERR_BAD_ARCHIVE;
    }
#endif
}

#endif /* !__EMSCRIPTEN__ */

/* ---------------------------------------------------------------------------
 * 5. Unified Asset Importer (Folder, ISO, ZIP, GOG Inno Setup .exe)
 * --------------------------------------------------------------------------- */

typedef struct iso_extract_ctx {
    const ow_iso9660     *iso;
    const char           *dest_dir;
    ow_asset_progress_fn  progress_cb;
    void                 *progress_ctx;
    uint32_t              total_files;
    uint32_t              files_done;
    uint64_t              bytes_done;
    int                   err;
} iso_extract_ctx;

static int iso_extract_entry_cb(const ow_iso9660_entry *entry, void *ctx)
{
    iso_extract_ctx *ec = (iso_extract_ctx *)ctx;
    char full_dst[OW_AS_PATH_MAX];
    uint8_t *data = NULL;
    size_t sz = 0u;
    FILE *fp;
    char *sep;
    int rc;

    if (entry->is_dir) {
        if (as_join_path(ec->dest_dir, entry->rel_path, full_dst, sizeof(full_dst)) == 0) {
            (void)as_mkdirs(full_dst);
        }
        return 0;
    }

    if (as_join_path(ec->dest_dir, entry->rel_path, full_dst, sizeof(full_dst)) != 0) {
        ec->err = OW_ASSET_ERR_SECURITY;
        return 1;
    }

    rc = ow_iso9660_read_entry(ec->iso, entry, &data, &sz);
    if (rc != OW_ISO_OK) {
        ec->err = OW_ASSET_ERR_BAD_ARCHIVE;
        return 1;
    }

    sep = strrchr(full_dst, '/');
    {
        char *bsep = strrchr(full_dst, '\\');
        if (bsep != NULL && (sep == NULL || bsep > sep)) sep = bsep;
    }
    if (sep != NULL && sep != full_dst) {
        char saved = *sep;
        *sep = '\0';
        if (as_mkdirs(full_dst) != 0) {
            ow_iso9660_free(data);
            ec->err = OW_ASSET_ERR_IO;
            return 1;
        }
        *sep = saved;
    }

    {
        int sec_err = 0;
        fp = as_open_write_nofollow(full_dst, &sec_err);
        if (fp == NULL) {
            ow_iso9660_free(data);
            ec->err = sec_err ? OW_ASSET_ERR_SECURITY : OW_ASSET_ERR_IO;
            return 1;
        }
    }
    if (sz > 0u && fwrite(data, 1u, sz, fp) != sz) {
        fclose(fp);
        ow_iso9660_free(data);
        ec->err = OW_ASSET_ERR_IO;
        return 1;
    }
    fclose(fp);
    ow_iso9660_free(data);

    ec->files_done++;
    ec->bytes_done += (uint64_t)sz;
    if (ec->progress_cb != NULL) {
        ec->progress_cb("iso", ec->files_done, ec->total_files, ec->progress_ctx);
    }
    return 0;
}

static void fill_result(ow_asset_import_result *res, int status,
                        ow_asset_source_kind kind, uint32_t files, uint64_t bytes,
                        const char *dest, const char *msg)
{
    if (res == NULL) return;
    res->status         = status;
    res->source_kind    = kind;
    res->files_imported = files;
    res->bytes_imported = bytes;
    as_copy_str(res->dest_dir, sizeof(res->dest_dir), dest);
    as_copy_str(res->message, sizeof(res->message), msg);
}

int ow_asset_import(const char *src_path, const char *dest_dir,
                    ow_asset_progress_fn progress_cb, void *progress_ctx,
                    ow_asset_import_result *out_res)
{
    ow_asset_source_kind kind;
    char resolved_dest[OW_AS_PATH_MAX];
    ow_asset_validation val;

    if (out_res != NULL) memset(out_res, 0, sizeof(*out_res));
    if (src_path == NULL || src_path[0] == '\0') {
        fill_result(out_res, OW_ASSET_ERR_INVALID, OW_ASSET_SRC_UNKNOWN, 0u, 0u, "",
                    "Source path is empty.");
        return OW_ASSET_ERR_INVALID;
    }

    if (!as_path_is_dir(src_path) && !as_path_is_file(src_path)) {
        fill_result(out_res, OW_ASSET_ERR_NOT_FOUND, OW_ASSET_SRC_UNKNOWN, 0u, 0u, "",
                    "Source path does not exist.");
        return OW_ASSET_ERR_NOT_FOUND;
    }

    kind = ow_asset_detect_source(src_path);
    if (kind == OW_ASSET_SRC_UNKNOWN) {
        fill_result(out_res, OW_ASSET_ERR_UNSUPPORTED, kind, 0u, 0u, "",
                    "Unrecognized asset source. Supply an installed Outwars folder, "
                    ".iso/.bin CD image, .zip archive, or GOG Inno Setup installer (.exe).");
        return OW_ASSET_ERR_UNSUPPORTED;
    }

    if (dest_dir != NULL && dest_dir[0] != '\0') {
        as_copy_str(resolved_dest, sizeof(resolved_dest), dest_dir);
    } else if (kind == OW_ASSET_SRC_FOLDER) {
        as_copy_str(resolved_dest, sizeof(resolved_dest), src_path);
    } else {
        if (ow_asset_default_data_dir(resolved_dest, sizeof(resolved_dest)) != OW_ASSET_OK) {
            fill_result(out_res, OW_ASSET_ERR_IO, kind, 0u, 0u, "",
                        "Could not resolve default platform data directory.");
            return OW_ASSET_ERR_IO;
        }
    }

    /* -----------------------------------------------------------------------
     * Folder Source: validate directly or copy when a distinct dest_dir is given.
     * ----------------------------------------------------------------------- */
    if (kind == OW_ASSET_SRC_FOLDER) {
        const char *effective_src = src_path;
        char app_sub[OW_AS_PATH_MAX];

        memset(&val, 0, sizeof(val));
        if (ow_asset_validate_dir(src_path, &val) != OW_ASSET_OK || !val.valid) {
            if (as_join_path(src_path, "app", app_sub, sizeof(app_sub)) == 0 &&
                ow_asset_validate_dir(app_sub, &val) == OW_ASSET_OK && val.valid) {
                effective_src = app_sub;
            } else {
                fill_result(out_res, OW_ASSET_ERR_INCOMPLETE, kind, 0u, 0u, src_path,
                            val.summary[0] ? val.summary : "Folder does not contain Outwars retail files.");
                return OW_ASSET_ERR_INCOMPLETE;
            }
        }

        if (dest_dir == NULL || dest_dir[0] == '\0' || strcmp(effective_src, resolved_dest) == 0) {
            uint32_t fc = 0u;
            uint64_t bc = 0u;
            as_count_dir_files(effective_src, 0, &fc, &bc);
            fill_result(out_res, OW_ASSET_OK, kind, fc, bc, effective_src, val.summary);
            return OW_ASSET_OK;
        } else {
            uint32_t fc = 0u;
            uint64_t bc = 0u;
            if (as_copy_dir_recursive(effective_src, resolved_dest, 0, &fc, &bc,
                                      progress_cb, progress_ctx) != 0) {
                fill_result(out_res, OW_ASSET_ERR_IO, kind, fc, bc, resolved_dest,
                            "Failed copying Outwars folder into destination directory.");
                return OW_ASSET_ERR_IO;
            }
            memset(&val, 0, sizeof(val));
            (void)ow_asset_validate_dir(resolved_dest, &val);
            fill_result(out_res, OW_ASSET_OK, kind, fc, bc, resolved_dest, val.summary);
            return OW_ASSET_OK;
        }
    }

    /* -----------------------------------------------------------------------
     * ISO 9660 / Joliet (.iso or raw 2352B .bin) Source
     * ----------------------------------------------------------------------- */
    if (kind == OW_ASSET_SRC_ISO) {
        ow_iso9660 *iso = NULL;
        ow_iso9660_info info;
        iso_extract_ctx ec;
        int irc;

        irc = ow_iso9660_open_file(src_path, &iso);
        if (irc != OW_ISO_OK) {
            fill_result(out_res, OW_ASSET_ERR_BAD_ARCHIVE, kind, 0u, 0u, resolved_dest,
                        "Failed to parse ISO 9660 / Joliet image.");
            return OW_ASSET_ERR_BAD_ARCHIVE;
        }
        (void)ow_iso9660_get_info(iso, &info);

        if (as_mkdirs(resolved_dest) != 0) {
            ow_iso9660_close(iso);
            fill_result(out_res, OW_ASSET_ERR_IO, kind, 0u, 0u, resolved_dest,
                        "Failed to create destination directory for ISO extraction.");
            return OW_ASSET_ERR_IO;
        }

        memset(&ec, 0, sizeof(ec));
        ec.iso          = iso;
        ec.dest_dir     = resolved_dest;
        ec.progress_cb  = progress_cb;
        ec.progress_ctx = progress_ctx;
        ec.total_files  = (uint32_t)info.file_count;
        ec.err          = OW_ASSET_OK;

        (void)ow_iso9660_foreach(iso, iso_extract_entry_cb, &ec);
        ow_iso9660_close(iso);

        if (ec.err != OW_ASSET_OK) {
            fill_result(out_res, ec.err, kind, ec.files_done, ec.bytes_done, resolved_dest,
                        "Failed while extracting files from ISO 9660 image.");
            return ec.err;
        }

        if (!as_try_flatten_nested_root(resolved_dest, &val)) {
            fill_result(out_res, OW_ASSET_ERR_INCOMPLETE, kind, ec.files_done, ec.bytes_done,
                        resolved_dest,
                        val.summary[0] ? val.summary
                                       : "ISO extracted, but required Outwars game files were not found.");
            return OW_ASSET_ERR_INCOMPLETE;
        }

        fill_result(out_res, OW_ASSET_OK, kind, ec.files_done, ec.bytes_done,
                    resolved_dest, val.summary);
        return OW_ASSET_OK;
    }

    /* -----------------------------------------------------------------------
     * Pure-C ZIP Archive Source
     * ----------------------------------------------------------------------- */
    if (kind == OW_ASSET_SRC_ZIP) {
        uint32_t files = 0u;
        uint64_t bytes = 0u;
        int zrc = ow_zip_extract_file(src_path, resolved_dest, progress_cb, progress_ctx,
                                      &files, &bytes);
        if (zrc != OW_ASSET_OK) {
            const char *msg = (zrc == OW_ASSET_ERR_SECURITY)
                            ? "ZIP archive rejected by security guard (path traversal, symlink, or size limit)."
                            : "Failed to extract ZIP archive.";
            fill_result(out_res, zrc, kind, files, bytes, resolved_dest, msg);
            return zrc;
        }

        if (!as_try_flatten_nested_root(resolved_dest, &val)) {
            fill_result(out_res, OW_ASSET_ERR_INCOMPLETE, kind, files, bytes, resolved_dest,
                        val.summary[0] ? val.summary
                                       : "ZIP extracted, but required Outwars game files were not found.");
            return OW_ASSET_ERR_INCOMPLETE;
        }

        fill_result(out_res, OW_ASSET_OK, kind, files, bytes, resolved_dest, val.summary);
        return OW_ASSET_OK;
    }

    /* -----------------------------------------------------------------------
     * GOG Inno Setup / Retail Installer .exe Source
     * ----------------------------------------------------------------------- */
    if (kind == OW_ASSET_SRC_INNO_GOG) {
#if defined(__EMSCRIPTEN__)
        fill_result(out_res, OW_ASSET_ERR_UNSUPPORTED, kind, 0u, 0u, resolved_dest,
                    "Browser WebAssembly cannot execute native .exe installers. "
                    "Please extract locally or select an installed Outwars folder, .iso, or .zip.");
        return OW_ASSET_ERR_UNSUPPORTED;
#else
        int is_inno = 0;
        int is_ishield = 0;
        char inno_exe[OW_AS_PATH_MAX];
        uint32_t files = 0u;
        uint64_t bytes = 0u;
        int erc;

        (void)probe_exe_installer_magic(src_path, &is_inno, &is_ishield);
        if (!is_inno && is_ishield) {
            fill_result(out_res, OW_ASSET_ERR_UNSUPPORTED, kind, 0u, 0u, resolved_dest,
                        "Retail InstallShield installer detected. Mount the retail Outwars CD or "
                        ".iso image directly (--game-iso), or supply an installed Outwars folder.");
            return OW_ASSET_ERR_UNSUPPORTED;
        }

        if (!as_find_innoextract(inno_exe, sizeof(inno_exe))) {
            fill_result(out_res, OW_ASSET_ERR_EXTRACTOR_MISSING, kind, 0u, 0u, resolved_dest,
                        "GOG Inno Setup installer detected, but 'innoextract' was not found. "
                        "Install innoextract (https://constexpr.org/innoextract/) or place it in PATH "
                        "or tools/innoextract-1.9/, or supply an installed Outwars folder / .iso / .zip.");
            return OW_ASSET_ERR_EXTRACTOR_MISSING;
        }

        if (as_mkdirs(resolved_dest) != 0) {
            fill_result(out_res, OW_ASSET_ERR_IO, kind, 0u, 0u, resolved_dest,
                        "Failed to create destination directory for GOG installer extraction.");
            return OW_ASSET_ERR_IO;
        }

        if (progress_cb != NULL) {
            progress_cb("innoextract", 0u, 1u, progress_ctx);
        }
        erc = as_run_innoextract(inno_exe, src_path, resolved_dest);
        if (erc != OW_ASSET_OK) {
            fill_result(out_res, erc, kind, 0u, 0u, resolved_dest,
                        "innoextract failed to unpack the GOG installer.");
            return erc;
        }
        if (progress_cb != NULL) {
            progress_cb("innoextract", 1u, 1u, progress_ctx);
        }

        if (!as_try_flatten_nested_root(resolved_dest, &val)) {
            as_count_dir_files(resolved_dest, 0, &files, &bytes);
            fill_result(out_res, OW_ASSET_ERR_INCOMPLETE, kind, files, bytes, resolved_dest,
                        val.summary[0] ? val.summary
                                       : "GOG installer unpacked, but required Outwars game files were not found.");
            return OW_ASSET_ERR_INCOMPLETE;
        }

        as_count_dir_files(resolved_dest, 0, &files, &bytes);
        fill_result(out_res, OW_ASSET_OK, kind, files, bytes, resolved_dest, val.summary);
        return OW_ASSET_OK;
#endif
    }

    return OW_ASSET_ERR_UNSUPPORTED;
}

/* ---------------------------------------------------------------------------
 * 6. Native Desktop SDL3 File / Folder Dialogs (Clean Headless Fallback)
 * --------------------------------------------------------------------------- */

#if defined(OW_HAVE_SDL3) && OW_HAVE_SDL3 && !defined(__EMSCRIPTEN__)

typedef struct ow_sdl_dialog_ctx {
    ow_asset_picker_cb cb;
    void              *user_ctx;
} ow_sdl_dialog_ctx;

static const SDL_DialogFileFilter g_ow_asset_dialog_filters[4] = {
    { "All Outwars Asset Sources (*.iso, *.bin, *.zip, *.exe)", "iso;bin;zip;exe" },
    { "CD-ROM Images (*.iso, *.bin)",                           "iso;bin"         },
    { "ZIP Archives (*.zip)",                                   "zip"             },
    { "GOG Inno Setup Installers (*.exe)",                      "exe"             }
};

static int sdl_dialogs_available(void)
{
    const char *drv;
    if ((SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) == 0u) {
        return 0;
    }
    drv = SDL_GetCurrentVideoDriver();
    if (drv == NULL || drv[0] == '\0' ||
        ow_vfs_stricmp(drv, "offscreen") == 0 ||
        ow_vfs_stricmp(drv, "dummy") == 0) {
        return 0;
    }
    return 1;
}

static void SDLCALL ow_sdl_dialog_trampoline(void *userdata,
                                             const char *const *filelist,
                                             int filter)
{
    ow_sdl_dialog_ctx *dctx = (ow_sdl_dialog_ctx *)userdata;
    const char *chosen = NULL;
    (void)filter;

    if (dctx == NULL) return;
    if (filelist != NULL && filelist[0] != NULL && filelist[0][0] != '\0') {
        chosen = filelist[0];
    }
    if (dctx->cb != NULL) {
        dctx->cb(chosen, dctx->user_ctx);
    }
    free(dctx);
}

int ow_asset_show_open_folder_dialog(void *sdl_window, const char *default_location,
                                     ow_asset_picker_cb cb, void *ctx)
{
    ow_sdl_dialog_ctx *dctx;

    if (cb == NULL) return OW_ASSET_ERR_INVALID;
    if (!sdl_dialogs_available()) {
        return OW_ASSET_ERR_UNSUPPORTED;
    }
    dctx = (ow_sdl_dialog_ctx *)calloc(1u, sizeof(ow_sdl_dialog_ctx));
    if (dctx == NULL) return OW_ASSET_ERR_IO;
    dctx->cb       = cb;
    dctx->user_ctx = ctx;

    SDL_ShowOpenFolderDialog(ow_sdl_dialog_trampoline, dctx,
                             (SDL_Window *)sdl_window, default_location, false);
    return OW_ASSET_OK;
}

int ow_asset_show_open_file_dialog(void *sdl_window, const char *default_location,
                                   ow_asset_picker_cb cb, void *ctx)
{
    ow_sdl_dialog_ctx *dctx;

    if (cb == NULL) return OW_ASSET_ERR_INVALID;
    if (!sdl_dialogs_available()) {
        return OW_ASSET_ERR_UNSUPPORTED;
    }
    dctx = (ow_sdl_dialog_ctx *)calloc(1u, sizeof(ow_sdl_dialog_ctx));
    if (dctx == NULL) return OW_ASSET_ERR_IO;
    dctx->cb       = cb;
    dctx->user_ctx = ctx;

    SDL_ShowOpenFileDialog(ow_sdl_dialog_trampoline, dctx,
                           (SDL_Window *)sdl_window,
                           g_ow_asset_dialog_filters, 4,
                           default_location, false);
    return OW_ASSET_OK;
}

int ow_asset_open_url(const char *url)
{
    if (url == NULL || url[0] == '\0') return OW_ASSET_ERR_INVALID;
    return SDL_OpenURL(url) ? OW_ASSET_OK : OW_ASSET_ERR_UNSUPPORTED;
}

#else /* !OW_HAVE_SDL3 || __EMSCRIPTEN__ */

int ow_asset_open_url(const char *url)
{
    (void)url;
    return OW_ASSET_ERR_UNSUPPORTED;
}

int ow_asset_show_open_folder_dialog(void *sdl_window, const char *default_location,
                                     ow_asset_picker_cb cb, void *ctx)
{
    (void)sdl_window;
    (void)default_location;
    (void)cb;
    (void)ctx;
    return OW_ASSET_ERR_UNSUPPORTED;
}

int ow_asset_show_open_file_dialog(void *sdl_window, const char *default_location,
                                   ow_asset_picker_cb cb, void *ctx)
{
    (void)sdl_window;
    (void)default_location;
    (void)cb;
    (void)ctx;
    return OW_ASSET_ERR_UNSUPPORTED;
}

#endif /* OW_HAVE_SDL3 */

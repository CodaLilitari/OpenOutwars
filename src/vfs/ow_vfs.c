#if !defined(_WIN32)
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "vfs/ow_vfs.h"

#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

#define OW_VFS_MAX_DEPTH   32
#define OW_VFS_PATH_MAX    4096
#define OW_VFS_MAX_ENTRIES 65536u
#define OW_VFS_MAX_DIRS    4096u

typedef struct ow_vfs_node {
    char    *key_lower;
    char    *rel_orig;
    char    *os_path;
    uint64_t size;
    uint64_t hash;
    int      occupied;
} ow_vfs_node;

typedef struct ow_vfs_table {
    ow_vfs_node *slots;
    size_t       cap;
    size_t       count;
    size_t       dir_count;
} ow_vfs_table;

struct ow_vfs {
    char                         *base_dir;
    char                         *overlay_dir;
    ow_vfs_table                  base;
    ow_vfs_table                  overlay;
    const ow_vfs_virtual_backend *virtual_backend;
    void                         *virtual_impl;
};

static uint8_t ascii_lower(uint8_t c)
{
    if (c >= (uint8_t)'A' && c <= (uint8_t)'Z') {
        return (uint8_t)(c + 0x20u);
    }
    return c;
}

static int is_ascii_alpha(uint8_t c)
{
    return (c >= (uint8_t)'A' && c <= (uint8_t)'Z') ||
           (c >= (uint8_t)'a' && c <= (uint8_t)'z');
}

int32_t ow_vfs_stricmp(const char *a, const char *b)
{
    for (;;) {
        uint32_t ca = ascii_lower((uint8_t)*a);
        uint32_t cb = ascii_lower((uint8_t)*b);
        if (ca != cb || cb == 0u) {
            return (int32_t)ca - (int32_t)cb;
        }
        a++;
        b++;
    }
}

static char *ow_strdup(const char *s)
{
    size_t len = strlen(s);
    char *copy = (char *)malloc(len + 1u);
    if (copy == NULL) {
        return NULL;
    }
    memcpy(copy, s, len + 1u);
    return copy;
}

static uint64_t fnv1a_64(const char *s)
{
    uint64_t h = 14695981039346656037ULL;
    while (*s != '\0') {
        h ^= (uint64_t)(uint8_t)*s++;
        h *= 1099511628211ULL;
    }
    return h;
}

static int normalize_path_internal(const char *in_path, int fold_lower,
                                   char *out_buf, size_t out_cap)
{
    size_t out_len = 0;
    const char *p;

    if (in_path == NULL || out_buf == NULL || out_cap < 2u) {
        return OW_VFS_ERR_INVALID;
    }
    if (in_path[0] == '\0') {
        return OW_VFS_ERR_INVALID;
    }

    /* Reject absolute paths ('/' or '\') and Windows drive letters ('C:'). */
    if (in_path[0] == '/' || in_path[0] == '\\') {
        return OW_VFS_ERR_TRAVERSAL;
    }
    if (is_ascii_alpha((uint8_t)in_path[0]) && in_path[1] == ':') {
        return OW_VFS_ERR_TRAVERSAL;
    }

    p = in_path;
    while (*p != '\0') {
        const char *seg_start;
        size_t seg_len;
        size_t i;

        /* Skip separator runs between segments. */
        while (*p == '/' || *p == '\\') {
            p++;
        }
        if (*p == '\0') {
            break;
        }

        seg_start = p;
        while (*p != '\0' && *p != '/' && *p != '\\') {
            if ((uint8_t)*p < 0x20u) {
                return OW_VFS_ERR_INVALID;
            }
            p++;
        }
        seg_len = (size_t)(p - seg_start);

        /* Reject any '..' segment unconditionally (no parent traversal). */
        if (seg_len == 2u && seg_start[0] == '.' && seg_start[1] == '.') {
            return OW_VFS_ERR_TRAVERSAL;
        }
        /* Skip '.' segments. */
        if (seg_len == 1u && seg_start[0] == '.') {
            continue;
        }
        /* Reject embedded colons (alternate data streams / drive prefixes). */
        for (i = 0; i < seg_len; i++) {
            if (seg_start[i] == ':') {
                return OW_VFS_ERR_TRAVERSAL;
            }
        }

        if (out_len > 0u) {
            if (out_len + 1u >= out_cap) {
                return OW_VFS_ERR_TRUNCATED;
            }
            out_buf[out_len++] = '/';
        }
        if (out_len + seg_len >= out_cap) {
            return OW_VFS_ERR_TRUNCATED;
        }
        for (i = 0; i < seg_len; i++) {
            uint8_t c = (uint8_t)seg_start[i];
            out_buf[out_len++] = (char)(fold_lower ? ascii_lower(c) : c);
        }
    }

    if (out_len == 0u) {
        return OW_VFS_ERR_INVALID;
    }
    out_buf[out_len] = '\0';
    return OW_VFS_OK;
}

int ow_vfs_normalize_path(const char *in_path, char *out_buf, size_t out_cap)
{
    return normalize_path_internal(in_path, 1, out_buf, out_cap);
}

static void table_clear(ow_vfs_table *t)
{
    size_t i;
    if (t->slots != NULL) {
        for (i = 0; i < t->cap; i++) {
            if (t->slots[i].occupied) {
                free(t->slots[i].key_lower);
                free(t->slots[i].rel_orig);
                free(t->slots[i].os_path);
            }
        }
        free(t->slots);
    }
    t->slots = NULL;
    t->cap = 0;
    t->count = 0;
    t->dir_count = 0;
}

static int table_grow(ow_vfs_table *t, size_t new_cap)
{
    ow_vfs_node *new_slots;
    size_t i;
    size_t mask = new_cap - 1u;

    new_slots = (ow_vfs_node *)calloc(new_cap, sizeof(ow_vfs_node));
    if (new_slots == NULL) {
        return OW_VFS_ERR_NOMEM;
    }
    if (t->slots != NULL) {
        for (i = 0; i < t->cap; i++) {
            if (t->slots[i].occupied) {
                size_t idx = (size_t)(t->slots[i].hash & mask);
                while (new_slots[idx].occupied) {
                    idx = (idx + 1u) & mask;
                }
                new_slots[idx] = t->slots[i];
            }
        }
        free(t->slots);
    }
    t->slots = new_slots;
    t->cap = new_cap;
    return OW_VFS_OK;
}

static int table_insert(ow_vfs_table *t, const char *key_lower,
                        const char *rel_orig, const char *os_path,
                        uint64_t size)
{
    uint64_t h;
    size_t mask;
    size_t idx;

    if (t->cap == 0u) {
        int rc = table_grow(t, 256u);
        if (rc != OW_VFS_OK) {
            return rc;
        }
    } else if ((t->count + 1u) * 10u >= t->cap * 6u) {
        int rc = table_grow(t, t->cap * 2u);
        if (rc != OW_VFS_OK) {
            return rc;
        }
    }

    h = fnv1a_64(key_lower);
    mask = t->cap - 1u;
    idx = (size_t)(h & mask);
    while (t->slots[idx].occupied) {
        if (t->slots[idx].hash == h &&
            strcmp(t->slots[idx].key_lower, key_lower) == 0) {
            /* Update existing entry in place (deterministic). */
            char *new_rel = ow_strdup(rel_orig);
            char *new_os = ow_strdup(os_path);
            if (new_rel == NULL || new_os == NULL) {
                free(new_rel);
                free(new_os);
                return OW_VFS_ERR_NOMEM;
            }
            free(t->slots[idx].rel_orig);
            free(t->slots[idx].os_path);
            t->slots[idx].rel_orig = new_rel;
            t->slots[idx].os_path = new_os;
            t->slots[idx].size = size;
            return OW_VFS_OK;
        }
        idx = (idx + 1u) & mask;
    }

    t->slots[idx].key_lower = ow_strdup(key_lower);
    t->slots[idx].rel_orig = ow_strdup(rel_orig);
    t->slots[idx].os_path = ow_strdup(os_path);
    if (t->slots[idx].key_lower == NULL ||
        t->slots[idx].rel_orig == NULL ||
        t->slots[idx].os_path == NULL) {
        free(t->slots[idx].key_lower);
        free(t->slots[idx].rel_orig);
        free(t->slots[idx].os_path);
        t->slots[idx].key_lower = NULL;
        t->slots[idx].rel_orig = NULL;
        t->slots[idx].os_path = NULL;
        return OW_VFS_ERR_NOMEM;
    }
    t->slots[idx].size = size;
    t->slots[idx].hash = h;
    t->slots[idx].occupied = 1;
    t->count++;
    return OW_VFS_OK;
}

static const ow_vfs_node *table_find(const ow_vfs_table *t, const char *key_lower)
{
    uint64_t h;
    size_t mask;
    size_t idx;

    if (t->slots == NULL || t->cap == 0u || t->count == 0u) {
        return NULL;
    }
    h = fnv1a_64(key_lower);
    mask = t->cap - 1u;
    idx = (size_t)(h & mask);
    while (t->slots[idx].occupied) {
        if (t->slots[idx].hash == h &&
            strcmp(t->slots[idx].key_lower, key_lower) == 0) {
            return &t->slots[idx];
        }
        idx = (idx + 1u) & mask;
    }
    return NULL;
}

static int join_path(const char *a, const char *b, char sep,
                     char *out, size_t out_cap)
{
    size_t la = strlen(a);
    size_t lb = strlen(b);
    int need_sep = (la > 0u && a[la - 1u] != '/' && a[la - 1u] != '\\');
    size_t total = la + (need_sep ? 1u : 0u) + lb;

    if (total + 1u > out_cap) {
        return OW_VFS_ERR_TRUNCATED;
    }
    memcpy(out, a, la);
    if (need_sep) {
        out[la] = sep;
        memcpy(out + la + 1u, b, lb + 1u);
    } else {
        memcpy(out + la, b, lb + 1u);
    }
    return OW_VFS_OK;
}

static int scan_directory(ow_vfs_table *t, const char *os_dir,
                          const char *rel_prefix, int depth)
{
    char child_os[OW_VFS_PATH_MAX];
    char child_rel[OW_VFS_PATH_MAX];
    char child_key[OW_VFS_PATH_MAX];

    if (depth > OW_VFS_MAX_DEPTH) {
        return OW_VFS_OK;
    }

#if defined(_WIN32)
    {
        char pattern[OW_VFS_PATH_MAX];
        WIN32_FIND_DATAA ffd;
        HANDLE hfind;

        if (join_path(os_dir, "*", '\\', pattern, sizeof(pattern)) != OW_VFS_OK) {
            return OW_VFS_ERR_TRUNCATED;
        }
        hfind = FindFirstFileA(pattern, &ffd);
        if (hfind == INVALID_HANDLE_VALUE) {
            return (depth == 0) ? OW_VFS_ERR_IO : OW_VFS_OK;
        }
        do {
            const char *name = ffd.cFileName;
            if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
                continue;
            }
            if (join_path(os_dir, name, '\\', child_os, sizeof(child_os)) != OW_VFS_OK) {
                continue;
            }
            if (rel_prefix[0] == '\0') {
                if (strlen(name) + 1u > sizeof(child_rel)) {
                    continue;
                }
                strcpy(child_rel, name);
            } else {
                if (join_path(rel_prefix, name, '/', child_rel, sizeof(child_rel)) != OW_VFS_OK) {
                    continue;
                }
            }
            if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) {
                /* Skip symlinks / directory junctions so symlink cycles or escapes cannot be traversed. */
                continue;
            }
            if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0u) {
                int rc;
                if (t->dir_count >= OW_VFS_MAX_DIRS) {
                    FindClose(hfind);
                    return OW_VFS_ERR_IO;
                }
                t->dir_count++;
                rc = scan_directory(t, child_os, child_rel, depth + 1);
                if (rc != OW_VFS_OK) {
                    FindClose(hfind);
                    return rc;
                }
            } else {
                uint64_t fsz = ((uint64_t)ffd.nFileSizeHigh << 32) |
                               (uint64_t)ffd.nFileSizeLow;
                int rc;
                if (t->count >= OW_VFS_MAX_ENTRIES) {
                    FindClose(hfind);
                    return OW_VFS_ERR_IO;
                }
                rc = ow_vfs_normalize_path(child_rel, child_key, sizeof(child_key));
                if (rc == OW_VFS_OK) {
                    rc = table_insert(t, child_key, child_rel, child_os, fsz);
                    if (rc != OW_VFS_OK) {
                        FindClose(hfind);
                        return rc;
                    }
                }
            }
        } while (FindNextFileA(hfind, &ffd) != 0);
        FindClose(hfind);
    }
#else
    {
        DIR *dir = opendir(os_dir);
        struct dirent *ent;

        if (dir == NULL) {
            return (depth == 0) ? OW_VFS_ERR_IO : OW_VFS_OK;
        }
        while ((ent = readdir(dir)) != NULL) {
            struct stat st;
            const char *name = ent->d_name;

            if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
                continue;
            }
            if (join_path(os_dir, name, '/', child_os, sizeof(child_os)) != OW_VFS_OK) {
                continue;
            }
            if (rel_prefix[0] == '\0') {
                if (strlen(name) + 1u > sizeof(child_rel)) {
                    continue;
                }
                strcpy(child_rel, name);
            } else {
                if (join_path(rel_prefix, name, '/', child_rel, sizeof(child_rel)) != OW_VFS_OK) {
                    continue;
                }
            }
            if (lstat(child_os, &st) != 0) {
                continue;
            }
            if (S_ISLNK(st.st_mode)) {
                /* Skip symlinks outright to prevent directory cycles and escapes outside game_dir. */
                continue;
            }
            if (S_ISDIR(st.st_mode)) {
                int rc;
                if (t->dir_count >= OW_VFS_MAX_DIRS) {
                    closedir(dir);
                    return OW_VFS_ERR_IO;
                }
                t->dir_count++;
                rc = scan_directory(t, child_os, child_rel, depth + 1);
                if (rc != OW_VFS_OK) {
                    closedir(dir);
                    return rc;
                }
            } else if (S_ISREG(st.st_mode)) {
                int rc;
                if (t->count >= OW_VFS_MAX_ENTRIES) {
                    closedir(dir);
                    return OW_VFS_ERR_IO;
                }
                rc = ow_vfs_normalize_path(child_rel, child_key, sizeof(child_key));
                if (rc == OW_VFS_OK) {
                    rc = table_insert(t, child_key, child_rel, child_os,
                                      (uint64_t)st.st_size);
                    if (rc != OW_VFS_OK) {
                        closedir(dir);
                        return rc;
                    }
                }
            }
        }
        closedir(dir);
    }
#endif
    return OW_VFS_OK;
}

static char *strip_trailing_seps(const char *path)
{
    size_t len = strlen(path);
    char *copy = ow_strdup(path);
    if (copy == NULL) {
        return NULL;
    }
    while (len > 1u && (copy[len - 1u] == '/' || copy[len - 1u] == '\\')) {
        /* Preserve drive root like "C:\". */
        if (len == 3u && is_ascii_alpha((uint8_t)copy[0]) && copy[1] == ':') {
            break;
        }
        copy[--len] = '\0';
    }
    return copy;
}

int ow_vfs_mount(ow_vfs **out_vfs, const char *base_dir, const char *overlay_dir)
{
    ow_vfs *vfs;
    int rc;

    if (out_vfs == NULL || base_dir == NULL || base_dir[0] == '\0') {
        return OW_VFS_ERR_INVALID;
    }
    *out_vfs = NULL;

    vfs = (ow_vfs *)calloc(1u, sizeof(ow_vfs));
    if (vfs == NULL) {
        return OW_VFS_ERR_NOMEM;
    }

    vfs->base_dir = strip_trailing_seps(base_dir);
    if (vfs->base_dir == NULL) {
        ow_vfs_unmount(vfs);
        return OW_VFS_ERR_NOMEM;
    }

    rc = scan_directory(&vfs->base, vfs->base_dir, "", 0);
    if (rc != OW_VFS_OK) {
        ow_vfs_unmount(vfs);
        return rc;
    }

    if (overlay_dir != NULL && overlay_dir[0] != '\0') {
        vfs->overlay_dir = strip_trailing_seps(overlay_dir);
        if (vfs->overlay_dir == NULL) {
            ow_vfs_unmount(vfs);
            return OW_VFS_ERR_NOMEM;
        }
        rc = scan_directory(&vfs->overlay, vfs->overlay_dir, "", 0);
        if (rc != OW_VFS_OK) {
            ow_vfs_unmount(vfs);
            return rc;
        }
    }

    *out_vfs = vfs;
    return OW_VFS_OK;
}

void ow_vfs_unmount(ow_vfs *vfs)
{
    if (vfs == NULL) {
        return;
    }
    if (vfs->virtual_backend != NULL && vfs->virtual_backend->destroy != NULL) {
        vfs->virtual_backend->destroy(vfs->virtual_impl);
    }
    vfs->virtual_backend = NULL;
    vfs->virtual_impl = NULL;
    table_clear(&vfs->base);
    table_clear(&vfs->overlay);
    free(vfs->base_dir);
    free(vfs->overlay_dir);
    free(vfs);
}

typedef struct virtual_enum_state {
    ow_vfs     *vfs;
    const char *label;
    int         err;
} virtual_enum_state;

static int virtual_enum_trampoline(const ow_vfs_virtual_entry *entry, void *user_ctx)
{
    virtual_enum_state *st = (virtual_enum_state *)user_ctx;
    char key[OW_VFS_PATH_MAX];
    char rel_clean[OW_VFS_PATH_MAX];
    char virt_os[OW_VFS_PATH_MAX];
    int rc;

    if (entry == NULL || entry->rel_path == NULL || entry->rel_path[0] == '\0') {
        return 0;
    }
    if (entry->is_dir) {
        st->vfs->base.dir_count++;
        return 0;
    }
    rc = ow_vfs_normalize_path(entry->rel_path, key, sizeof(key));
    if (rc != OW_VFS_OK) {
        return 0; /* skip unsafe/unnormalizable entries inside untrusted archives */
    }
    rc = normalize_path_internal(entry->rel_path, 0, rel_clean, sizeof(rel_clean));
    if (rc != OW_VFS_OK) {
        return 0;
    }
    {
        int n = snprintf(virt_os, sizeof(virt_os), "virtual://%s/%s",
                         (st->label != NULL && st->label[0] != '\0') ? st->label : "vfs",
                         rel_clean);
        if (n < 0 || (size_t)n >= sizeof(virt_os)) {
            return 0;
        }
    }
    rc = table_insert(&st->vfs->base, key, rel_clean, virt_os, entry->size);
    if (rc != OW_VFS_OK) {
        st->err = rc;
        return 1;
    }
    return 0;
}

int ow_vfs_mount_virtual(ow_vfs **out_vfs,
                         const ow_vfs_virtual_backend *backend,
                         void *backend_impl,
                         const char *virtual_root_label,
                         const char *overlay_dir)
{
    ow_vfs *vfs;
    virtual_enum_state st;
    int rc;

    if (out_vfs == NULL || backend == NULL ||
        backend->enumerate == NULL || backend->read_all == NULL) {
        return OW_VFS_ERR_INVALID;
    }
    *out_vfs = NULL;

    vfs = (ow_vfs *)calloc(1u, sizeof(ow_vfs));
    if (vfs == NULL) {
        return OW_VFS_ERR_NOMEM;
    }

    vfs->base_dir = ow_strdup((virtual_root_label != NULL && virtual_root_label[0] != '\0')
                              ? virtual_root_label
                              : ((backend->name != NULL) ? backend->name : "virtual"));
    if (vfs->base_dir == NULL) {
        ow_vfs_unmount(vfs);
        return OW_VFS_ERR_NOMEM;
    }

    st.vfs   = vfs;
    st.label = (backend->name != NULL && backend->name[0] != '\0') ? backend->name : "virtual";
    st.err   = OW_VFS_OK;

    rc = backend->enumerate(backend_impl, virtual_enum_trampoline, &st);
    if (st.err != OW_VFS_OK) {
        ow_vfs_unmount(vfs);
        return st.err;
    }
    if (rc != OW_VFS_OK) {
        ow_vfs_unmount(vfs);
        return rc;
    }

    if (overlay_dir != NULL && overlay_dir[0] != '\0') {
        vfs->overlay_dir = strip_trailing_seps(overlay_dir);
        if (vfs->overlay_dir == NULL) {
            ow_vfs_unmount(vfs);
            return OW_VFS_ERR_NOMEM;
        }
        rc = scan_directory(&vfs->overlay, vfs->overlay_dir, "", 0);
        if (rc != OW_VFS_OK) {
            ow_vfs_unmount(vfs);
            return rc;
        }
    }

    /* Take ownership of backend_impl only after all setup steps succeed. */
    vfs->virtual_backend = backend;
    vfs->virtual_impl    = backend_impl;
    *out_vfs = vfs;
    return OW_VFS_OK;
}

int ow_vfs_is_virtual(const ow_vfs *vfs)
{
    return (vfs != NULL && vfs->virtual_backend != NULL) ? 1 : 0;
}

int ow_vfs_refresh_overlay(ow_vfs *vfs)
{
    if (vfs == NULL) {
        return OW_VFS_ERR_INVALID;
    }
    if (vfs->overlay_dir == NULL) {
        return OW_VFS_ERR_NO_OVERLAY;
    }
    table_clear(&vfs->overlay);
    return scan_directory(&vfs->overlay, vfs->overlay_dir, "", 0);
}

int ow_vfs_resolve(const ow_vfs *vfs, const char *rel_path,
                   char *out_os_path, size_t out_cap, int *out_is_overlay)
{
    char key[OW_VFS_PATH_MAX];
    const ow_vfs_node *node;
    int rc;
    int is_overlay = 0;

    if (vfs == NULL || rel_path == NULL || out_os_path == NULL || out_cap == 0u) {
        return OW_VFS_ERR_INVALID;
    }

    rc = ow_vfs_normalize_path(rel_path, key, sizeof(key));
    if (rc != OW_VFS_OK) {
        return rc;
    }

    node = table_find(&vfs->overlay, key);
    if (node != NULL) {
        is_overlay = 1;
    } else {
        node = table_find(&vfs->base, key);
    }

    if (node == NULL) {
        return 0;
    }

    if (strlen(node->os_path) + 1u > out_cap) {
        return OW_VFS_ERR_TRUNCATED;
    }
    strcpy(out_os_path, node->os_path);
    if (out_is_overlay != NULL) {
        *out_is_overlay = is_overlay;
    }
    return 1;
}

int ow_vfs_resolve_write(const ow_vfs *vfs, const char *rel_path,
                         char *out_os_path, size_t out_cap)
{
    char safe_rel[OW_VFS_PATH_MAX];
    int rc;
#if defined(_WIN32)
    char sep = '\\';
    size_t i;
#else
    char sep = '/';
#endif

    if (vfs == NULL || rel_path == NULL || out_os_path == NULL || out_cap == 0u) {
        return OW_VFS_ERR_INVALID;
    }
    if (vfs->overlay_dir == NULL) {
        return OW_VFS_ERR_NO_OVERLAY;
    }

    rc = normalize_path_internal(rel_path, 0, safe_rel, sizeof(safe_rel));
    if (rc != OW_VFS_OK) {
        return rc;
    }

#if defined(_WIN32)
    for (i = 0; safe_rel[i] != '\0'; i++) {
        if (safe_rel[i] == '/') {
            safe_rel[i] = '\\';
        }
    }
#endif

    return join_path(vfs->overlay_dir, safe_rel, sep, out_os_path, out_cap);
}

static int read_all_os_file(const char *os_path, uint8_t **out_data, size_t *out_size)
{
    FILE *fp;
    long len;
    uint8_t *buf;
    size_t nread;

    fp = fopen(os_path, "rb");
    if (fp == NULL) {
        return OW_VFS_ERR_IO;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return OW_VFS_ERR_IO;
    }
    len = ftell(fp);
    if (len < 0) {
        fclose(fp);
        return OW_VFS_ERR_IO;
    }
    if (fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return OW_VFS_ERR_IO;
    }

    buf = (uint8_t *)malloc((size_t)len + 1u);
    if (buf == NULL) {
        fclose(fp);
        return OW_VFS_ERR_NOMEM;
    }
    if (len > 0) {
        nread = fread(buf, 1u, (size_t)len, fp);
        if (nread != (size_t)len) {
            free(buf);
            fclose(fp);
            return OW_VFS_ERR_IO;
        }
    }
    buf[(size_t)len] = 0u;
    fclose(fp);

    *out_data = buf;
    *out_size = (size_t)len;
    return OW_VFS_OK;
}

FILE *ow_vfs_open_read(const ow_vfs *vfs, const char *rel_path)
{
    char os_path[OW_VFS_PATH_MAX];
    int is_overlay = 0;
    int found = ow_vfs_resolve(vfs, rel_path, os_path, sizeof(os_path), &is_overlay);
    if (found != 1) {
        return NULL;
    }
    if (!is_overlay && vfs->virtual_backend != NULL) {
        uint8_t *data = NULL;
        size_t size = 0u;
        FILE *tf;
        if (ow_vfs_read_all(vfs, rel_path, &data, &size) != OW_VFS_OK) {
            return NULL;
        }
        tf = tmpfile();
        if (tf == NULL) {
            ow_vfs_free(data);
            return NULL;
        }
        if (size > 0u && fwrite(data, 1u, size, tf) != size) {
            fclose(tf);
            ow_vfs_free(data);
            return NULL;
        }
        ow_vfs_free(data);
        rewind(tf);
        return tf;
    }
    return fopen(os_path, "rb");
}

int ow_vfs_read_all(const ow_vfs *vfs, const char *rel_path,
                    uint8_t **out_data, size_t *out_size)
{
    char key[OW_VFS_PATH_MAX];
    const ow_vfs_node *node;
    int rc;

    if (vfs == NULL || rel_path == NULL || out_data == NULL || out_size == NULL) {
        return OW_VFS_ERR_INVALID;
    }
    *out_data = NULL;
    *out_size = 0;

    rc = ow_vfs_normalize_path(rel_path, key, sizeof(key));
    if (rc != OW_VFS_OK) {
        return rc;
    }

    node = table_find(&vfs->overlay, key);
    if (node != NULL) {
        return read_all_os_file(node->os_path, out_data, out_size);
    }

    node = table_find(&vfs->base, key);
    if (node == NULL) {
        return OW_VFS_ERR_IO;
    }
    if (vfs->virtual_backend != NULL) {
        return vfs->virtual_backend->read_all(vfs->virtual_impl, key, out_data, out_size);
    }
    return read_all_os_file(node->os_path, out_data, out_size);
}

void ow_vfs_free(void *ptr)
{
    free(ptr);
}

size_t ow_vfs_base_file_count(const ow_vfs *vfs)
{
    return (vfs != NULL) ? vfs->base.count : 0u;
}

size_t ow_vfs_overlay_file_count(const ow_vfs *vfs)
{
    return (vfs != NULL) ? vfs->overlay.count : 0u;
}

size_t ow_vfs_dir_count(const ow_vfs *vfs)
{
    return (vfs != NULL) ? (vfs->base.dir_count + vfs->overlay.dir_count) : 0u;
}

int ow_vfs_foreach_base(const ow_vfs *vfs, ow_vfs_enum_fn cb, void *ctx)
{
    size_t i;
    if (vfs == NULL || cb == NULL) {
        return OW_VFS_ERR_INVALID;
    }
    for (i = 0; i < vfs->base.cap; i++) {
        if (vfs->base.slots[i].occupied) {
            ow_vfs_entry_view view;
            int rc;
            view.key_lower = vfs->base.slots[i].key_lower;
            view.rel_orig = vfs->base.slots[i].rel_orig;
            view.os_path = vfs->base.slots[i].os_path;
            view.size = vfs->base.slots[i].size;
            view.is_overlay = 0;
            rc = cb(&view, ctx);
            if (rc != 0) {
                return rc;
            }
        }
    }
    return OW_VFS_OK;
}

int ow_vfs_exists(const ow_vfs *vfs, const char *rel_path)
{
    char key[OW_VFS_PATH_MAX];
    int rc;

    if (vfs == NULL || rel_path == NULL) {
        return OW_VFS_ERR_INVALID;
    }
    rc = ow_vfs_normalize_path(rel_path, key, sizeof(key));
    if (rc != OW_VFS_OK) {
        return rc;
    }
    if (table_find(&vfs->overlay, key) != NULL) {
        return 1;
    }
    return (table_find(&vfs->base, key) != NULL) ? 1 : 0;
}

static int path_matches_dir_prefix(const char *key_lower, const char *dir_prefix, size_t dir_len)
{
    if (dir_len == 0u) {
        return 1;
    }
    return strncmp(key_lower, dir_prefix, dir_len) == 0 && key_lower[dir_len] == '/';
}

int ow_vfs_list_dir(const ow_vfs *vfs, const char *rel_dir,
                    ow_vfs_enum_fn cb, void *ctx)
{
    char prefix[OW_VFS_PATH_MAX];
    size_t prefix_len = 0u;
    size_t i;

    if (vfs == NULL || cb == NULL) {
        return OW_VFS_ERR_INVALID;
    }
    prefix[0] = '\0';
    if (rel_dir != NULL && rel_dir[0] != '\0') {
        int rc = ow_vfs_normalize_path(rel_dir, prefix, sizeof(prefix));
        if (rc != OW_VFS_OK) {
            return rc;
        }
        prefix_len = strlen(prefix);
    }

    for (i = 0; i < vfs->overlay.cap; i++) {
        if (vfs->overlay.slots[i].occupied &&
            path_matches_dir_prefix(vfs->overlay.slots[i].key_lower, prefix, prefix_len)) {
            ow_vfs_entry_view view;
            int rc;
            view.key_lower = vfs->overlay.slots[i].key_lower;
            view.rel_orig = vfs->overlay.slots[i].rel_orig;
            view.os_path = vfs->overlay.slots[i].os_path;
            view.size = vfs->overlay.slots[i].size;
            view.is_overlay = 1;
            rc = cb(&view, ctx);
            if (rc != 0) {
                return rc;
            }
        }
    }

    for (i = 0; i < vfs->base.cap; i++) {
        if (vfs->base.slots[i].occupied &&
            path_matches_dir_prefix(vfs->base.slots[i].key_lower, prefix, prefix_len)) {
            if (table_find(&vfs->overlay, vfs->base.slots[i].key_lower) != NULL) {
                continue; /* shadowed by overlay */
            }
            {
                ow_vfs_entry_view view;
                int rc;
                view.key_lower = vfs->base.slots[i].key_lower;
                view.rel_orig = vfs->base.slots[i].rel_orig;
                view.os_path = vfs->base.slots[i].os_path;
                view.size = vfs->base.slots[i].size;
                view.is_overlay = 0;
                rc = cb(&view, ctx);
                if (rc != 0) {
                    return rc;
                }
            }
        }
    }
    return OW_VFS_OK;
}

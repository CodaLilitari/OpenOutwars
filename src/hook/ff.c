/* The .ff archive layer's pure functions, transcribed from the GOG exe:
 * the case-insensitive compare at 0x5000FB, the bsearch clone at
 * 0x5057E5, and ff_init / ff_open_entry / ff_read / ff_seek / ff_close.
 *
 * Details that matter and are easy to get wrong, all from the disassembly:
 *
 * - ow_ff_stricmp returns tolower(a[i]) - tolower(b[i]) at the first
 *   differing byte, both bytes taken unsigned and folded A-Z -> a-z only.
 * - The binary search keeps `hi` pointing at the LAST candidate (not
 *   one past it), takes the middle via (count >> 1) in element units,
 *   and after the loop makes one final comparison at lo == hi. Counts of
 *   0 return NULL without comparing. Reproduce it, don't "improve" it:
 *   it decides which duplicate a search lands on.
 * - ff_open_entry copies the requested name into a stack dummy entry
 *   {u32 junk; char name[40]} before searching, because the comparator
 *   skips 4 bytes on both sides. We do the same, but bound the copy to
 *   the 40-byte name field - the original copies two bytes at a time
 *   with no length check and overflows its frame on names over 39 chars.
 * - ff_read either copies the full request or returns 0 without moving
 *   the cursor; there is no short read.
 * - ff_seek's bounds are strict: whence 0 and 1 cannot land on the end
 *   offset (== size), but whence 2 with offset 0 does exactly that. Any
 *   whence other than 0, 1 or 2 fails with -1. Its return value is the
 *   new position relative to the entry start.
 * - ff_close does nothing at all while pin_count (+0x12C) is nonzero:
 *   it is the view pin count the direct-pointer accessors at 0x4CD6E8 /
 *   0x4CD720 increment and decrement. Of the fields ff_close does clear
 *   it leaves pin_count and data_size alone (ff_init zeroes those). */
#include "owhook.h"
#include <string.h>

static uint32_t lower_byte(uint32_t c)
{
    if (c >= 'A' && c <= 'Z')
        c += 0x20;
    return c;
}

int32_t ow_ff_stricmp(const char *a, const char *b)
{
    for (;;) {
        uint32_t ca = lower_byte((uint8_t)*a);
        uint32_t cb = lower_byte((uint8_t)*b);
        if (ca != cb || cb == 0)
            return (int32_t)ca - (int32_t)cb;
        a++;
        b++;
    }
}

int32_t ow_ff_compare_names(const void *key, const void *elem)
{
    return ow_ff_stricmp((const char *)key + 4, (const char *)elem + 4);
}

const void *ow_ff_bsearch(const void *key, const void *base, uint32_t num,
                          uint32_t size, ow_ff_cmp_fn cmp)
{
    const uint8_t *lo, *hi;

    if (num == 0)
        return NULL;
    lo = (const uint8_t *)base;
    hi = lo + (size_t)(num - 1) * size;
    while (lo < hi) {
        const uint8_t *mid = lo + (size_t)(((hi - lo) / size) >> 1) * size;
        int32_t r = cmp(key, mid);
        if (r == 0)
            return mid;
        if (r > 0)
            lo = mid + size;
        else
            hi = mid;
    }
    if (lo != hi)
        return NULL;
    return cmp(key, lo) == 0 ? lo : NULL;
}

void ow_ff_init(ow_ff_archive *arc)
{
    arc->file_handle = 0;
    arc->mapping_handle = 0;
    arc->table = NULL;
    arc->view = NULL;
    arc->count = 0;
    arc->slots = NULL;
    arc->max_slots = 0;
    arc->data_size = 0;
    arc->pin_count = 0;
}

ow_ff_slot *ow_ff_open_entry(ow_ff_archive *arc, const char *name)
{
    const ow_ff_entry *found;
    uint32_t i;

    if (arc->table == NULL || name == NULL || name[0] == '\0')
        return NULL;

    {
        struct { uint32_t pad; char name[40]; } key;
        size_t n = strlen(name);
        /* The original copies the whole name into this buffer unboundedly;
         * we keep at most the 40-byte field (longer in-game names would
         * have smashed the original's frame - documented divergence). */
        memset(&key, 0, sizeof key);
        if (n > sizeof key.name - 1)
            n = sizeof key.name - 1;
        memcpy(key.name, name, n);
        found = (const ow_ff_entry *)ow_ff_bsearch(&key, arc->table, arc->count,
                                                    (uint32_t)sizeof(ow_ff_entry),
                                                    ow_ff_compare_names);
    }
    if (found == NULL || arc->max_slots == 0)
        return NULL;

    for (i = 0; i < arc->max_slots; i++) {
        ow_ff_slot *slot = &arc->slots[i];
        if (slot->in_use == 0) {
            const ow_ff_entry *next = found + 1;
            slot->in_use = 1;
            slot->cursor = found->offset;
            slot->size = next->offset - found->offset;
            slot->entry = found;
            return slot;
        }
    }
    return NULL;
}

uint32_t ow_ff_read(const ow_ff_archive *arc, ow_ff_slot *handle,
                    void *dst, int32_t size)
{
    uint32_t count;

    if (handle == NULL || handle->in_use != 1)
        return 0;
    if (size < 0)
        return 0;
    count = (uint32_t)size;
    /* signed compare on the wrapped 32-bit sum, as in the original */
    if ((int32_t)(handle->cursor + count) > (int32_t)(handle->entry + 1)->offset)
        return 0;
    memcpy(dst, arc->view + handle->cursor, count);
    handle->cursor += count;
    return count;
}

int32_t ow_ff_seek(ow_ff_slot *handle, int32_t offset, int32_t whence)
{
    const ow_ff_entry *e;
    uint32_t next_off;
    int32_t abs_pos;

    if (handle == NULL || handle->in_use != 1)
        return -1;
    e = handle->entry;
    next_off = (e + 1)->offset;

    if (whence == 0) {
        if (offset < 0 || offset >= (int32_t)handle->size)
            return -1;
        abs_pos = (int32_t)(e->offset + (uint32_t)offset);
    } else if (whence == 2) {
        if (offset < 0 || offset >= (int32_t)handle->size)
            return -1;
        abs_pos = (int32_t)(next_off - (uint32_t)offset);
    } else if (whence == 1) {
        abs_pos = (int32_t)handle->cursor + offset;
        if (abs_pos < (int32_t)e->offset || abs_pos >= (int32_t)next_off)
            return -1;
    } else {
        return -1;
    }
    handle->cursor = (uint32_t)abs_pos;
    return abs_pos - (int32_t)e->offset;
}

int32_t ow_ff_close_entry(ow_ff_slot *handle)
{
    if (handle == NULL || handle->in_use != 1)
        return 0;
    handle->in_use = 0;
    return 1;
}

/* The pointer pair's shared bounds test, transcribed as-is: offset+size
 * against the next entry's ABSOLUTE offset, signed, with neither the
 * cursor nor the entry base included. For a handle whose cursor sits at
 * its entry start the test is looser than ff_read's by exactly the entry
 * offset; that is the original's arithmetic, kept. */
static int ptr_bounds_ok(ow_ff_slot *handle, int32_t offset, int32_t size)
{
    if (handle == NULL || handle->in_use != 1)
        return 0;
    if (size < 0)
        return 0;
    return (int32_t)((uint32_t)offset + (uint32_t)size) <=
           (int32_t)(handle->entry + 1)->offset;
}

const uint8_t *ow_ff_get_ptr(ow_ff_archive *arc, ow_ff_slot *handle,
                             int32_t offset, int32_t size)
{
    if (!ptr_bounds_ok(handle, offset, size))
        return NULL;
    arc->pin_count++;
    return arc->view + handle->cursor + (uint32_t)offset;
}

int32_t ow_ff_release_ptr(ow_ff_archive *arc, ow_ff_slot *handle,
                          int32_t offset, int32_t size)
{
    if (!ptr_bounds_ok(handle, offset, size))
        return 0;
    arc->pin_count -= 1; /* the original subtracts in_use, known 1 here */
    return 1;
}

int32_t ow_ff_tell(const ow_ff_slot *handle)
{
    if (handle == NULL || handle->in_use != 1)
        return -1;
    return (int32_t)(handle->cursor - handle->entry->offset);
}

void ow_ff_close(ow_ff_archive *arc, const ow_ff_close_ops *ops)
{
    if (arc->pin_count != 0)
        return;
    if (arc->mapping_handle != 0 && arc->view != NULL)
        ops->unmap_view(arc->view);
    if (arc->mapping_handle != 0) {
        ops->close_handle(arc->mapping_handle);
        arc->mapping_handle = 0;
    }
    if (arc->file_handle != 0) {
        ops->close_handle(arc->file_handle);
        arc->file_handle = 0;
    }
    if (arc->slots != NULL) {
        ops->free_mem(arc->slots);
        arc->slots = NULL;
    }
    arc->view = NULL;
    arc->count = 0;
    arc->table = NULL;
    arc->max_slots = 0;
}

/* ff_close_wrap (0x4CD338): ff_close, returning the
 * archive pointer unchanged. */
ow_ff_archive *ow_ff_close_wrap(ow_ff_archive *arc,
                                const ow_ff_close_ops *ops)
{
    ow_ff_close(arc, ops);
    return arc;
}

int32_t ow_path_join(char *dst, uint32_t dst_size,
                     const char *dir, const char *name)
{
    /* separator is the "\" string at 0x52CFBA; the length test does not
     * count the NUL separately (total < size leaves room for it); the
     * original measures with lstrlen, which yields 0 for NULL */
    int32_t total;
    if (dir == NULL)
        dir = "";
    if (name == NULL)
        name = "";
    total = (int32_t)strlen(dir) + 1 + (int32_t)strlen(name);
    if (total >= (int32_t)dst_size)
        return 1;
    strcpy(dst, dir);
    strcat(dst, "\\");
    strcat(dst, name);
    return 0;
}

int32_t ow_ff_open(ow_ff_archive *arc, const char *path, uint32_t max_slots,
                   const ow_ff_open_ops *ops,
                   const ow_ff_search_dirs *search)
{
    arc->pin_count = 0; /* so the close below really runs */
    ops->close_archive(arc);

    /* the original lstrcpyA's the path into arc+0x00 unboundedly; the
     * copy is fitted to the 0x12C field here (documented divergence,
     * and the lookups use the caller's pointer, not this copy) */
    {
        size_t n = strlen(path);
        if (n > sizeof arc->path - 1)
            n = sizeof arc->path - 1;
        memcpy(arc->path, path, n);
        arc->path[n] = '\0';
    }

    arc->slots = ops->alloc_slots(max_slots * 16u);
    if (arc->slots == NULL)
        return 0;
    arc->max_slots = max_slots;

    {
        int32_t found = 0;
        const uint8_t *view = ops->resource_view(path, &found);
        if (found) {
            arc->view = view;
            if (view == NULL) {
                ops->close_archive(arc);
                return 0;
            }
        } else {
            arc->file_handle = ops->create_file(path);
            if (arc->file_handle == (uintptr_t)-1 && search != NULL &&
                search->count > 0) {
                char joined[0x12C];
                int32_t i = 0;
                for (;;) {
                    /* join's overflow return is ignored by the
                     * original: it opens whatever the buffer holds */
                    (void)ow_path_join(joined, (uint32_t)sizeof joined,
                                       search->dirs[i], path);
                    arc->file_handle = ops->create_file(joined);
                    if (arc->file_handle != (uintptr_t)-1)
                        break;
                    i++;
                    if (i >= search->count)
                        break;
                }
            }
            if (arc->file_handle == (uintptr_t)-1) {
                arc->file_handle = 0;
                ops->close_archive(arc);
                return 0;
            }
            arc->mapping_handle = ops->create_mapping(arc->file_handle);
            if (arc->mapping_handle == 0) {
                ops->close_archive(arc);
                return 0;
            }
            arc->view = ops->map_view(arc->mapping_handle);
            if (arc->view == NULL) {
                ops->close_archive(arc);
                return 0;
            }
        }
    }

    {
        const uint32_t *words = (const uint32_t *)arc->view;
        arc->count = words[0];
        arc->table = (const ow_ff_entry *)(arc->view + 4);
        /* cache of the sentinel offset (total data size); with a
         * count of 0 the original reads 44 bytes before the table -
         * kept, as real archives always carry at least the sentinel */
        arc->data_size = *(const uint32_t *)((const uint8_t *)arc->table +
                                             (size_t)(arc->count - 1) * 44u);
    }
    return 1;
}

void ow_ff_set_current(ow_ff_archive **current, uint32_t *current_flag,
                       ow_ff_archive *arc)
{
    *current = arc;
    *current_flag = 1;
}

int32_t ow_ff_open_shell_archive(ow_ff_archive *shell,
                                 ow_ff_archive **current,
                                 uint32_t *current_flag,
                                 const char *path, uint32_t max_slots,
                                 const ow_ff_open_ops *ops,
                                 const ow_ff_search_dirs *search)
{
    int32_t result = ow_ff_open(shell, path, max_slots, ops, search);
    /* current is set even when the open failed - transcribed */
    *current = shell;
    *current_flag = 1;
    return result;
}

void ow_ff_close_shell_archive(ow_ff_archive *shell,
                               ow_ff_archive **current,
                               uint32_t *current_flag,
                               const ow_ff_close_ops *ops)
{
    ow_ff_close(shell, ops);
    *current = NULL;
    *current_flag = 1;
}

/* file_set_buffer (0x4CE038): size first, then the
 * buffer pointer, as dumped. */
int32_t ow_file_set_buffer(int32_t buffer, int32_t size,
                           const ow_file_buffer_globals *g)
{
    *g->size_slot = size;
    *g->buffer_slot = buffer;
    return buffer;
}

/* Batch 172: file_size (0x4CE674). */
uint32_t ow_file_size(const char *path, void *const *ff_current,
                      const int32_t *ff_flag, const ow_file_size_ops *ops)
{
    ow_cb_args a;
    uint32_t size = 0;
    int32_t handle;
    void *cur;

    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)path;
    a.edx = (int32_t)(uintptr_t)&size;
    a.ebx = 0;
    a.ecx = 1;
    a.stack[0] = 0;
    handle = ops->call_regs(0x4CE158u, &a);
    if (handle == -1)
        return 0u;

    cur = *ff_current;
    if (cur != NULL && *ff_flag == 1) {
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)cur;
        a.edx = handle;
        (void)ops->call_regs(0x4CD6CCu, &a);
    } else {
        ops->close_handle((uintptr_t)(uint32_t)handle);
    }
    return size;
}

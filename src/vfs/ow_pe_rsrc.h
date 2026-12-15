#ifndef OW_PE_RSRC_H
#define OW_PE_RSRC_H

/* OpenOutwars: Portable PE32/PE32+ .rsrc RT_STRING (type 6) Reader.
 *
 * Reads Win32 string tables directly from the player's own owres.dll through
 * ow_vfs at runtime — zero retail strings are ever copied into source code.
 * Pure C11 with strict bounds/cycle/overflow validation against malformed
 * or truncated PE binaries.
 */

#include "vfs/ow_vfs.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ow_pe_string_table ow_pe_string_table;

/* Parse all non-empty RT_STRING (type 6) UTF-16LE entries from an in-memory
 * PE32/PE32+ image into a UTF-8 string table indexed by Win32 resource ID.
 * Returns 0 on success, -1 on invalid/malformed/truncated PE data or OOM. */
int ow_pe_string_table_parse(const uint8_t *data, size_t size,
                             ow_pe_string_table **out_tbl);

/* Load and parse a PE resource DLL (e.g. "owres.dll") through ow_vfs.
 * Returns 0 on success, -1 if the file is missing or malformed. */
int ow_pe_string_table_load_vfs(const ow_vfs *vfs, const char *rel_path,
                                ow_pe_string_table **out_tbl);

/* Free a parsed string table (NULL-safe). */
void ow_pe_string_table_free(ow_pe_string_table *tbl);

/* Look up a UTF-8 NUL-terminated string by Win32 resource ID.
 * Returns NULL if tbl is NULL or the ID is not present. */
const char *ow_pe_string_table_get(const ow_pe_string_table *tbl, uint32_t id);

/* Table summary accessors (all return 0 if tbl is NULL or empty). */
uint32_t ow_pe_string_table_count(const ow_pe_string_table *tbl);
uint32_t ow_pe_string_table_min_id(const ow_pe_string_table *tbl);
uint32_t ow_pe_string_table_max_id(const ow_pe_string_table *tbl);

#ifdef __cplusplus
}
#endif

#endif /* OW_PE_RSRC_H */

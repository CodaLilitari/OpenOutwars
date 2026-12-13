#ifndef OW_NET_HTTP_H
#define OW_NET_HTTP_H

/* OpenOutwars Phase 3 Milestone 3D: Sandboxed HTTP Custom .MIS Downloader.
 *
 * Uses libcurl on Linux/macOS and WinHTTP on Windows.
 * Security invariants:
 *   - Only http:// and https:// URLs are permitted.
 *   - Writes strictly inside the configured custom_missions overlay directory
 *     (never touches original game data).
 *   - Rejects path traversal (../, \, /, absolute paths, drive prefixes,
 *     control characters, non-.mis extensions).
 *   - Enforces <= OW_NET_MAX_MIS_BYTES (256 KB) streaming cap.
 *   - Validates Outwars .MIS Pascal header:
 *       byte 0 == 0x14 (20), bytes 1..20 == "Mission Builder v1.8" or "Mission Builder v1.9".
 */

#include "net/ow_net_transport.h"
#include "renderer/ow_sha256.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ow_net_http_download_result {
    uint32_t http_status;
    size_t   bytes_written;
    char     saved_path[512];
    char     sha256_hex[OW_SHA256_HEX_SIZE];
} ow_net_http_download_result;

/* Validate a destination custom mission filename (flat filename, .mis extension,
 * zero path separators or traversal components). Returns OW_NET_OK or OW_NET_ERR_SECURITY. */
int ow_net_http_validate_mis_name(const char *dest_name);

/* Validate an HTTP/HTTPS URL (rejects file://, control chars, etc.). */
int ow_net_http_validate_url(const char *url);

/* Validate raw .MIS bytes: size in [21, 262144] and exact Outwars Pascal magic
 * "\x14Mission Builder v1.8" or "\x14Mission Builder v1.9". */
int ow_net_http_validate_mis_bytes(const uint8_t *data, size_t len);

/* Download a custom .MIS from `url`, validate magic & size, and save into
 * `<custom_missions_dir>/<dest_name>`. Never modifies any file if validation fails.
 * timeout_ms == 0 uses a sensible default (10000 ms). */
int ow_net_http_download_mission(const char *url,
                                 const char *custom_missions_dir,
                                 const char *dest_name,
                                 uint32_t timeout_ms,
                                 ow_net_http_download_result *out_res);

#ifdef __cplusplus
}
#endif

#endif /* OW_NET_HTTP_H */

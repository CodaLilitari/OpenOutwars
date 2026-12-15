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
 * zero path separators or traversal components, no Windows DOS reserved stems).
 * Returns OW_NET_OK or OW_NET_ERR_SECURITY. */
int ow_net_http_validate_mis_name(const char *dest_name);

/* Returns 1 if `name` matches a retail Outwars stock mission filename (case-insensitive,
 * with or without .mis extension), 0 otherwise. */
int ow_net_http_is_stock_mission_name(const char *name);

/* Validate an HTTP/HTTPS URL (rejects non-http(s), userinfo '@', control chars,
 * backslashes, raw or percent-encoded path traversal %2e/%2f/%5c). */
int ow_net_http_validate_url(const char *url);

/* Normalize an HTTP(S) URL or host[:port] endpoint into canonical "scheme://host:port"
 * origin string. Rejects userinfo ('@') and invalid authorities. */
int ow_net_http_extract_origin(const char *url_or_endpoint,
                               char *out_origin, size_t out_cap);

/* Returns 1 if `url_a` and `url_b` share the exact same normalized scheme, host,
 * and port (with default ports 80/443), 0 otherwise. */
int ow_net_http_same_origin(const char *url_a, const char *url_b);

/* Returns 1 if `host` (IPv4, IPv6 without brackets, or hostname) refers to a
 * loopback, private RFC1918, CGNAT, link-local, ULA, multicast, or unspecified address. */
int ow_net_http_host_is_private_or_loopback(const char *host);

/* Verify `url` is strictly pinned to `allowed_origin` + "/mission/<flat_name>.mis"
 * (rejecting userinfo, redirects/traversal, off-origin hosts, private/loopback targets
 * when `allowed_origin` is public, DOS stems, and query/fragment suffixes). */
int ow_net_http_validate_pinned_mission_url(const char *url,
                                            const char *allowed_origin,
                                            char *out_flat_name,
                                            size_t name_cap);

/* Validate raw .MIS bytes: size in [21, 262144], exact Outwars Pascal magic
 * "\x14Mission Builder v1.8" or "\x14Mission Builder v1.9", and complete
 * structural integrity matching ow_mis_parse. */
int ow_net_http_validate_mis_bytes(const uint8_t *data, size_t len);

/* Download a custom .MIS from `url`, validate magic, structure & size, reject stock
 * mission overwrites, and save atomically into `<custom_missions_dir>/<dest_name>`.
 * Never modifies any file if validation fails. timeout_ms == 0 uses 10000 ms. */
int ow_net_http_download_mission(const char *url,
                                 const char *custom_missions_dir,
                                 const char *dest_name,
                                 uint32_t timeout_ms,
                                 ow_net_http_download_result *out_res);

/* Origin-pinned variant: additionally enforces `url` matches `allowed_origin` +
 * `/mission/<flat_name>.mis`, blocks private/loopback targets for public origins,
 * and verifies SHA-256 against `expected_sha256_opt` when provided. */
int ow_net_http_download_mission_pinned(const char *url,
                                        const char *allowed_origin,
                                        const char *expected_sha256_opt,
                                        const char *custom_missions_dir,
                                        const char *dest_name,
                                        uint32_t timeout_ms,
                                        ow_net_http_download_result *out_res);

#ifdef __cplusplus
}
#endif

#endif /* OW_NET_HTTP_H */

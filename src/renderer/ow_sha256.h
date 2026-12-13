#ifndef OW_SHA256_H
#define OW_SHA256_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_SHA256_DIGEST_SIZE 32u
#define OW_SHA256_HEX_SIZE    65u /* 64 lowercase hex digits + NUL */

typedef struct ow_sha256_ctx {
    uint32_t state[8];
    uint64_t bit_count;
    uint8_t  buffer[64];
    size_t   buffer_len;
} ow_sha256_ctx;

void ow_sha256_init(ow_sha256_ctx *ctx);
void ow_sha256_update(ow_sha256_ctx *ctx, const void *data, size_t len);
void ow_sha256_final(ow_sha256_ctx *ctx, uint8_t out_digest[OW_SHA256_DIGEST_SIZE]);

/* Single-shot convenience helpers. */
void ow_sha256_bytes(const void *data, size_t len,
                     uint8_t out_digest[OW_SHA256_DIGEST_SIZE]);
void ow_sha256_to_hex(const uint8_t digest[OW_SHA256_DIGEST_SIZE],
                      char out_hex[OW_SHA256_HEX_SIZE]);
void ow_sha256_hex(const void *data, size_t len,
                   char out_hex[OW_SHA256_HEX_SIZE]);

#ifdef __cplusplus
}
#endif

#endif /* OW_SHA256_H */

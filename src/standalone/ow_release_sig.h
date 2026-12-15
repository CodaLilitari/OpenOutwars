/*
 * OpenOutwars release signature checks (minisign format).
 *
 * A release's SHA256SUMS.txt is signed with minisign in its default
 * "prehashed" mode: Ed25519 over the BLAKE2b-512 hash of the file. The client
 * updater trusts only the public keys built into it (ow_release_keys.h) and
 * checks the signature before it reads any checksum. See docs/releasing.md.
 *
 * Formats (as written by minisign and tools/release_sign.py):
 *   public key  base64("Ed" || key_id[8] || public_key[32]), optionally after
 *               an "untrusted comment:" line
 *   signature   untrusted comment: <text>
 *               base64(algorithm[2] || key_id[8] || signature[64])
 *               trusted comment: <text>
 *               base64(global_signature[64])
 *   algorithm "ED" signs BLAKE2b-512(file); legacy "Ed" signs the file itself.
 *   The global signature signs signature[64] || <trusted comment text>.
 */
#ifndef OW_RELEASE_SIG_H
#define OW_RELEASE_SIG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_MINISIGN_KEY_ID_SIZE    8u
#define OW_MINISIGN_PUBKEY_SIZE   32u
#define OW_MINISIGN_SIG_SIZE      64u
#define OW_MINISIGN_TCOMMENT_CAP  1024u  /* trusted comment bytes, NUL included */
#define OW_MINISIGN_SIG_TEXT_MAX  4096u  /* longest .minisig file accepted */

typedef enum ow_sig_status {
    OW_SIG_OK            =  0,
    OW_SIG_ERR_FORMAT    = -1,  /* malformed key or signature text */
    OW_SIG_ERR_ALGORITHM = -2,  /* unknown algorithm, or legacy where prehashed is required */
    OW_SIG_ERR_KEY_ID    = -3,  /* signed by a key that is not trusted */
    OW_SIG_ERR_INVALID   = -4,  /* a signature does not verify */
    OW_SIG_ERR_NO_KEYS   = -5   /* this build trusts no release key */
} ow_sig_status;

typedef struct ow_minisign_pubkey {
    uint8_t key_id[OW_MINISIGN_KEY_ID_SIZE];
    uint8_t key[OW_MINISIGN_PUBKEY_SIZE];
} ow_minisign_pubkey;

typedef struct ow_minisign_sig {
    int     prehashed;   /* 1 = "ED" (BLAKE2b-512 of the file), 0 = legacy "Ed" */
    uint8_t key_id[OW_MINISIGN_KEY_ID_SIZE];
    uint8_t sig[OW_MINISIGN_SIG_SIZE];
    char    trusted_comment[OW_MINISIGN_TCOMMENT_CAP];
    size_t  trusted_comment_len;
    uint8_t global_sig[OW_MINISIGN_SIG_SIZE];
} ow_minisign_sig;

/* Parse a public key: its base64 line alone, or a two-line minisign .pub file. */
int ow_minisign_parse_pubkey(const char *text, size_t len, ow_minisign_pubkey *out);

/* Parse a four-line minisign .minisig file (LF or CRLF line ends). */
int ow_minisign_parse_sig(const char *text, size_t len, ow_minisign_sig *out);

/* Check `sig` over `msg` with one key: the signature and the global signature
 * over the trusted comment. allow_legacy accepts "Ed" signatures. */
int ow_minisign_verify(const ow_minisign_pubkey *pk, const ow_minisign_sig *sig,
                       const uint8_t *msg, size_t msg_len, int allow_legacy);

/* Check a release file (SHA256SUMS.txt) against its .minisig text with the
 * keys built into this client. Prehashed signatures only. On failure, writes a
 * one-sentence reason to err. Returns an ow_sig_status. */
int ow_release_verify_signed_file(const uint8_t *msg, size_t msg_len,
                                  const char *sig_text, size_t sig_len,
                                  char *err, size_t err_cap);

/* Number of trusted release keys, and how many of them fail to parse. */
size_t ow_release_key_count(void);
size_t ow_release_key_bad_count(void);

/* minisign's display form of a key id: 16 uppercase hex digits. */
void ow_minisign_key_id_hex(const uint8_t key_id[OW_MINISIGN_KEY_ID_SIZE], char out[17]);

const char *ow_sig_status_name(int status);

#if defined(OW_UPDATER_ENABLE_TEST_HOOKS) && OW_UPDATER_ENABLE_TEST_HOOKS
/* Tests only: trust these base64 public keys in place of the built-in list.
 * keys == NULL restores the built-in list. The strings must outlive their use. */
void ow_release_sig_test_set_keys(const char *const *keys, size_t count);
#endif

#ifdef __cplusplus
}
#endif

#endif /* OW_RELEASE_SIG_H */

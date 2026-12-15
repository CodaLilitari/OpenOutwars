/*
 * OpenOutwars release signature checks (minisign format). See ow_release_sig.h
 * and docs/releasing.md.
 *
 * Ed25519 and BLAKE2b come from Monocypher (cmake/FetchMonocypher.cmake). The
 * signature over a prehashed file is plain Ed25519 over the 64-byte BLAKE2b
 * hash, as minisign makes it; it is not RFC 8032's Ed25519ph.
 */
#include "standalone/ow_release_sig.h"
#include "standalone/ow_release_keys.h"

#include "monocypher.h"
#include "monocypher-ed25519.h"

#include <stdio.h>
#include <string.h>

#if defined(OW_UPDATER_ENABLE_TEST_HOOKS) && OW_UPDATER_ENABLE_TEST_HOOKS
static const char *const *g_test_keys = NULL;
static size_t             g_test_key_count = 0u;

void ow_release_sig_test_set_keys(const char *const *keys, size_t count)
{
    g_test_keys      = keys;
    g_test_key_count = (keys != NULL) ? count : 0u;
}
#endif

/* ---------------------------------------------------------------------------
 * Small helpers
 * --------------------------------------------------------------------------- */

static void sig_set_err(char *err, size_t cap, const char *msg)
{
    size_t n;
    if (err == NULL || cap == 0u) return;
    n = strlen(msg);
    if (n >= cap) n = cap - 1u;
    memcpy(err, msg, n);
    err[n] = '\0';
}

static int b64_val(unsigned char c)
{
    if (c >= 'A' && c <= 'Z') return (int)(c - 'A');
    if (c >= 'a' && c <= 'z') return (int)(c - 'a') + 26;
    if (c >= '0' && c <= '9') return (int)(c - '0') + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

/* Strict standard base64 with padding. The text must decode to exactly
 * out_len bytes; stray characters, misplaced padding and non-canonical
 * trailing bits are rejected. */
static int b64_decode_exact(const char *s, size_t len, uint8_t *out, size_t out_len)
{
    size_t i;
    size_t o = 0u;

    if (s == NULL || len == 0u || (len % 4u) != 0u) return -1;
    for (i = 0u; i < len; i += 4u) {
        int v[4];
        int k;
        int pad = 0;
        int nb;
        int j;
        uint32_t triple;
        uint8_t b[3];

        for (k = 0; k < 4; k++) {
            unsigned char c = (unsigned char)s[i + (size_t)k];
            if (c == '=') {
                if (i + 4u != len || k < 2) return -1;
                v[k] = 0;
                pad++;
            } else {
                if (pad != 0) return -1;
                v[k] = b64_val(c);
                if (v[k] < 0) return -1;
            }
        }
        if (pad == 1 && (v[2] & 0x03) != 0) return -1;
        if (pad == 2 && (v[1] & 0x0F) != 0) return -1;

        triple = ((uint32_t)v[0] << 18) | ((uint32_t)v[1] << 12) |
                 ((uint32_t)v[2] << 6)  |  (uint32_t)v[3];
        b[0] = (uint8_t)(triple >> 16);
        b[1] = (uint8_t)(triple >> 8);
        b[2] = (uint8_t)triple;
        nb = 3 - pad;
        for (j = 0; j < nb; j++) {
            if (o >= out_len) return -1;
            out[o++] = b[j];
        }
    }
    return (o == out_len) ? 0 : -1;
}

typedef struct sig_line {
    const char *p;
    size_t      len;
} sig_line;

/* Split text into lines (LF or CRLF). Fills at most `max` lines and returns
 * how many, with trailing empty lines dropped; returns -1 if the text holds a
 * NUL byte or a non-empty line beyond `max`. */
static int split_lines(const char *text, size_t len, sig_line *lines, int max)
{
    int n = 0;
    size_t start = 0u;
    size_t i;

    for (i = 0u; i < len; i++) {
        if (text[i] == '\0') return -1;
    }
    while (start < len) {
        size_t end = start;
        size_t l;
        while (end < len && text[end] != '\n') end++;
        l = end - start;
        if (l > 0u && text[start + l - 1u] == '\r') l--;
        if (n >= max) {
            if (l != 0u) return -1;
        } else {
            lines[n].p   = text + start;
            lines[n].len = l;
            n++;
        }
        start = end + 1u;
    }
    while (n > 0 && lines[n - 1].len == 0u) n--;
    return n;
}

static int line_starts_with(const sig_line *l, const char *prefix)
{
    size_t n = strlen(prefix);
    return (l->len >= n && memcmp(l->p, prefix, n) == 0) ? 1 : 0;
}

void ow_minisign_key_id_hex(const uint8_t key_id[OW_MINISIGN_KEY_ID_SIZE], char out[17])
{
    static const char k_hex[] = "0123456789ABCDEF";
    int i;
    size_t o = 0u;
    /* minisign prints the id as a little-endian 64-bit number. */
    for (i = (int)OW_MINISIGN_KEY_ID_SIZE - 1; i >= 0; i--) {
        out[o++] = k_hex[(key_id[i] >> 4) & 0x0F];
        out[o++] = k_hex[key_id[i] & 0x0F];
    }
    out[o] = '\0';
}

const char *ow_sig_status_name(int status)
{
    switch (status) {
    case OW_SIG_OK:            return "ok";
    case OW_SIG_ERR_FORMAT:    return "format";
    case OW_SIG_ERR_ALGORITHM: return "algorithm";
    case OW_SIG_ERR_KEY_ID:    return "untrusted_key";
    case OW_SIG_ERR_INVALID:   return "invalid";
    case OW_SIG_ERR_NO_KEYS:   return "no_keys";
    default:                   return "unknown";
    }
}

/* ---------------------------------------------------------------------------
 * minisign parsing and checking
 * --------------------------------------------------------------------------- */

int ow_minisign_parse_pubkey(const char *text, size_t len, ow_minisign_pubkey *out)
{
    sig_line lines[2];
    const sig_line *b64;
    uint8_t raw[2u + OW_MINISIGN_KEY_ID_SIZE + OW_MINISIGN_PUBKEY_SIZE];
    int n;

    if (out != NULL) memset(out, 0, sizeof(*out));
    if (text == NULL || out == NULL) return OW_SIG_ERR_FORMAT;
    n = split_lines(text, len, lines, 2);
    if (n == 1) {
        b64 = &lines[0];
    } else if (n == 2 && line_starts_with(&lines[0], "untrusted comment:")) {
        b64 = &lines[1];
    } else {
        return OW_SIG_ERR_FORMAT;
    }
    if (b64_decode_exact(b64->p, b64->len, raw, sizeof(raw)) != 0) return OW_SIG_ERR_FORMAT;
    if (raw[0] != 'E' || raw[1] != 'd') return OW_SIG_ERR_ALGORITHM;
    memcpy(out->key_id, raw + 2, OW_MINISIGN_KEY_ID_SIZE);
    memcpy(out->key, raw + 2 + OW_MINISIGN_KEY_ID_SIZE, OW_MINISIGN_PUBKEY_SIZE);
    return OW_SIG_OK;
}

int ow_minisign_parse_sig(const char *text, size_t len, ow_minisign_sig *out)
{
    static const char k_tc_prefix[] = "trusted comment: ";
    const size_t tc_prefix_len = sizeof(k_tc_prefix) - 1u;
    sig_line lines[4];
    uint8_t raw[2u + OW_MINISIGN_KEY_ID_SIZE + OW_MINISIGN_SIG_SIZE];
    size_t tc_len;

    if (out != NULL) memset(out, 0, sizeof(*out));
    if (text == NULL || out == NULL || len > OW_MINISIGN_SIG_TEXT_MAX) return OW_SIG_ERR_FORMAT;
    if (split_lines(text, len, lines, 4) != 4) return OW_SIG_ERR_FORMAT;

    if (b64_decode_exact(lines[1].p, lines[1].len, raw, sizeof(raw)) != 0) return OW_SIG_ERR_FORMAT;
    if (raw[0] == 'E' && raw[1] == 'D') {
        out->prehashed = 1;
    } else if (raw[0] == 'E' && raw[1] == 'd') {
        out->prehashed = 0;
    } else {
        return OW_SIG_ERR_ALGORITHM;
    }
    memcpy(out->key_id, raw + 2, OW_MINISIGN_KEY_ID_SIZE);
    memcpy(out->sig, raw + 2 + OW_MINISIGN_KEY_ID_SIZE, OW_MINISIGN_SIG_SIZE);

    if (!line_starts_with(&lines[2], k_tc_prefix)) return OW_SIG_ERR_FORMAT;
    tc_len = lines[2].len - tc_prefix_len;
    if (tc_len >= sizeof(out->trusted_comment)) return OW_SIG_ERR_FORMAT;
    memcpy(out->trusted_comment, lines[2].p + tc_prefix_len, tc_len);
    out->trusted_comment[tc_len] = '\0';
    out->trusted_comment_len = tc_len;

    if (b64_decode_exact(lines[3].p, lines[3].len, out->global_sig, OW_MINISIGN_SIG_SIZE) != 0) {
        return OW_SIG_ERR_FORMAT;
    }
    return OW_SIG_OK;
}

int ow_minisign_verify(const ow_minisign_pubkey *pk, const ow_minisign_sig *sig,
                       const uint8_t *msg, size_t msg_len, int allow_legacy)
{
    static const uint8_t k_empty[1] = { 0u };
    uint8_t hash[64];
    uint8_t global_msg[OW_MINISIGN_SIG_SIZE + OW_MINISIGN_TCOMMENT_CAP];
    int ok;

    if (pk == NULL || sig == NULL || (msg == NULL && msg_len != 0u) ||
        sig->trusted_comment_len >= OW_MINISIGN_TCOMMENT_CAP) {
        return OW_SIG_ERR_FORMAT;
    }
    if (msg == NULL) msg = k_empty;
    if (memcmp(pk->key_id, sig->key_id, OW_MINISIGN_KEY_ID_SIZE) != 0) return OW_SIG_ERR_KEY_ID;

    if (sig->prehashed) {
        crypto_blake2b(hash, sizeof(hash), msg, msg_len);
        ok = (crypto_ed25519_check(sig->sig, pk->key, hash, sizeof(hash)) == 0);
    } else if (allow_legacy) {
        ok = (crypto_ed25519_check(sig->sig, pk->key, msg, msg_len) == 0);
    } else {
        return OW_SIG_ERR_ALGORITHM;
    }
    if (!ok) return OW_SIG_ERR_INVALID;

    memcpy(global_msg, sig->sig, OW_MINISIGN_SIG_SIZE);
    memcpy(global_msg + OW_MINISIGN_SIG_SIZE, sig->trusted_comment, sig->trusted_comment_len);
    if (crypto_ed25519_check(sig->global_sig, pk->key, global_msg,
                             OW_MINISIGN_SIG_SIZE + sig->trusted_comment_len) != 0) {
        return OW_SIG_ERR_INVALID;
    }
    return OW_SIG_OK;
}

/* ---------------------------------------------------------------------------
 * Release keys
 * --------------------------------------------------------------------------- */

static size_t builtin_key_count(void)
{
    size_t n = 0u;
    while (k_ow_release_pubkeys[n] != NULL) n++;
    return n;
}

size_t ow_release_key_count(void)
{
#if defined(OW_UPDATER_ENABLE_TEST_HOOKS) && OW_UPDATER_ENABLE_TEST_HOOKS
    if (g_test_keys != NULL) return g_test_key_count;
#endif
    return builtin_key_count();
}

static const char *release_key_at(size_t i)
{
#if defined(OW_UPDATER_ENABLE_TEST_HOOKS) && OW_UPDATER_ENABLE_TEST_HOOKS
    if (g_test_keys != NULL) return g_test_keys[i];
#endif
    return k_ow_release_pubkeys[i];
}

size_t ow_release_key_bad_count(void)
{
    size_t i;
    size_t bad = 0u;
    size_t n = ow_release_key_count();
    for (i = 0u; i < n; i++) {
        ow_minisign_pubkey pk;
        const char *k = release_key_at(i);
        if (k == NULL || ow_minisign_parse_pubkey(k, strlen(k), &pk) != OW_SIG_OK) bad++;
    }
    return bad;
}

int ow_release_verify_signed_file(const uint8_t *msg, size_t msg_len,
                                  const char *sig_text, size_t sig_len,
                                  char *err, size_t err_cap)
{
    ow_minisign_sig sig;
    char id_hex[17];
    size_t i;
    size_t n = ow_release_key_count();
    int rc;

    sig_set_err(err, err_cap, "");
    if (n == 0u) {
        sig_set_err(err, err_cap, "This build of OpenOutwars trusts no release signing key.");
        return OW_SIG_ERR_NO_KEYS;
    }
    rc = ow_minisign_parse_sig(sig_text, sig_len, &sig);
    if (rc != OW_SIG_OK) {
        sig_set_err(err, err_cap, "SHA256SUMS.txt.minisig is not a minisign signature.");
        return rc;
    }
    if (!sig.prehashed) {
        sig_set_err(err, err_cap,
                    "SHA256SUMS.txt.minisig uses minisign's legacy format; sign with a current "
                    "minisign or tools/release_sign.py.");
        return OW_SIG_ERR_ALGORITHM;
    }
    for (i = 0u; i < n; i++) {
        ow_minisign_pubkey pk;
        const char *k = release_key_at(i);
        if (k == NULL || ow_minisign_parse_pubkey(k, strlen(k), &pk) != OW_SIG_OK) continue;
        if (memcmp(pk.key_id, sig.key_id, OW_MINISIGN_KEY_ID_SIZE) != 0) continue;
        rc = ow_minisign_verify(&pk, &sig, msg, msg_len, 0);
        if (rc == OW_SIG_OK) return OW_SIG_OK;
        sig_set_err(err, err_cap, "The signature on SHA256SUMS.txt does not verify.");
        return OW_SIG_ERR_INVALID;
    }
    ow_minisign_key_id_hex(sig.key_id, id_hex);
    if (err != NULL && err_cap > 0u) {
        snprintf(err, err_cap, "SHA256SUMS.txt is signed by key %s, which this build does not trust.",
                 id_hex);
    }
    return OW_SIG_ERR_KEY_ID;
}

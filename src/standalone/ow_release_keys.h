/*
 * Public keys trusted to sign OpenOutwars releases.
 *
 * Each entry is the base64 line of a minisign public key ("RW..."). The client
 * updater installs a release only if its SHA256SUMS.txt carries a valid
 * signature (SHA256SUMS.txt.minisig) from one of these keys. The matching
 * secret keys stay with the release signer and never go to GitHub; see
 * docs/releasing.md, which lists the same keys.
 *
 * While this list is empty the updater refuses to install anything.
 *
 * Include this header from ow_release_sig.c only.
 */
#ifndef OW_RELEASE_KEYS_H
#define OW_RELEASE_KEYS_H

static const char *const k_ow_release_pubkeys[] = {
    NULL
};

#endif /* OW_RELEASE_KEYS_H */

# Releasing

How a release is built, signed and published, and why.

## Why releases are signed

The client updater (`src/standalone/ow_updater.c`) downloads a newer version from GitHub Releases and installs it over the old one. `SHA256SUMS.txt` on its own only catches a damaged download: anyone able to replace a release's files could replace the checksum file as well. So every release's `SHA256SUMS.txt` is signed with a key that never goes to GitHub, and the client checks that signature against public keys built into it (`src/standalone/ow_release_keys.h`) before it reads any checksum. The file names the updater looks for in `SHA256SUMS.txt` carry the version tag (`OpenOutwars-v0.2.0-linux-x64.tar.gz`), so the signed checksum file of an old release cannot vouch for a newer one.

Signatures use [minisign](https://jedisct1.github.io/minisign/)'s default format (Ed25519 over the BLAKE2b-512 hash of the file), so anyone can check a release with minisign. The client checks them with [Monocypher](https://monocypher.org/) 4.0.3, fetched at build time by `cmake/FetchMonocypher.cmake` and used under CC0-1.0.

What the updater does with a release:

| The release | The updater |
| --- | --- |
| this client has no release key built in | installs nothing and points to the release page |
| has no `SHA256SUMS.txt.minisig` | installs nothing |
| is signed by a key the client does not trust, or the signature does not verify | installs nothing |
| is signed by a trusted key | checks the download against the signed `SHA256SUMS.txt`, then installs |

The Android app makes the same check before it offers the APK it staged. The browser build only shows that a release exists; it installs nothing.

## Once: make the release key

Do this on your own computer, not in CI and not in a cloud workspace.

1. `python -m pip install cryptography`
2. `python tools/release_sign.py keygen <folder outside the repository>/openoutwars-release.key`

   It asks twice for a passphrase of at least 12 characters, writes the encrypted secret key and `openoutwars-release.key.pub`, and prints the public key: one line starting with `RW`. Run it in PowerShell or cmd on Windows, so the passphrase prompt stays hidden.
3. Back up the key file and its passphrase offline, apart from each other. If both are lost, clients that trust only this key cannot take updates through the updater, and their users have to download one release by hand.
4. Add the public key to `src/standalone/ow_release_keys.h` and to [Release keys](#release-keys) below in the same commit; `tools/tests/test_release_sign.py` checks that the two lists agree. The public key is not secret.

A second key, made the same way and kept offline as a spare, lets a lost or leaked key be replaced without stranding anyone: put both public keys in the list.

minisign works too: `minisign -G` makes a key, and its public key goes in the same two places.

## Each release

1. Tag `vX.Y.Z` on `main` and push the tag. `.github/workflows/release.yml` builds every platform and creates a **draft** release with the bundles and `SHA256SUMS.txt`. Nothing is public yet; the job summary repeats these steps.
2. Download `SHA256SUMS.txt` from the draft release.
3. Sign it: `python tools/release_sign.py sign <key file> SHA256SUMS.txt`. It asks for the passphrase, writes `SHA256SUMS.txt.minisig` and checks it. (With minisign: `minisign -Sm SHA256SUMS.txt -s <secret key>`.)
4. Upload `SHA256SUMS.txt.minisig` to the draft, then publish the release.
5. Check it: `python tools/release_sign.py verify <RW... public key> SHA256SUMS.txt`, or `minisign -Vm SHA256SUMS.txt -P <public key>`. `openoutwars --check-update` from an older build shows the signature as present.

Running the workflow again for a draft rebuilds its bundles and removes the old signature, so sign again. A published release cannot be rebuilt: the workflow refuses, because its signed checksums must not change. Tag a new version instead.

## If a key is lost or leaked

- **Lost:** sign with the spare if there is one, and add a new spare in that release. Without a spare, make a new key and ship a release that trusts it; clients that trusted only the lost key need one manual download.
- **Leaked:** remove it from the list and release a version signed with another trusted key. Clients that have not updated still trust the leaked key, so say so in the release notes.

## Release keys

None yet. Until a key is listed here and in `src/standalone/ow_release_keys.h`, the updater installs nothing.

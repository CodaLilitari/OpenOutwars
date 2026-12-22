# Releasing

How a release is built, signed and published, and why.

## Where things stand

Signing is switched off until it is wanted. Nothing below needs doing to cut a release today.

| | Now: no key | Once a key is added |
| --- | --- | --- |
| **Release key** (`src/standalone/ow_release_keys.h`) | Releases publish as soon as they are built. The updater reports a newer release and links its page; it installs nothing. | Each release stays a draft until `SHA256SUMS.txt.minisig` is uploaded. The updater installs releases signed with the key. |
| **Android key** (two repository secrets) | The APK gets a throwaway key, so Android players uninstall the old APK before installing a new one. | Every APK carries one certificate, so Android installs each release over the last. |

Either can be switched on alone, whenever it is worth it: the [release key](#once-make-the-release-key) when automatic installs are wanted, the [Android key](#once-make-the-android-signing-key) when Android players should be able to update in place.

## Why releases are signed

The client updater (`src/standalone/ow_updater.c`) can download a newer version from GitHub Releases and install it over the old one. `SHA256SUMS.txt` on its own only catches a damaged download: anyone able to replace a release's files could replace the checksum file as well. So every release's `SHA256SUMS.txt` is signed with a key that never goes to GitHub, and the client checks that signature against public keys built into it (`src/standalone/ow_release_keys.h`) before it reads any checksum. The file names the updater looks for in `SHA256SUMS.txt` carry the version tag (`OpenOutwars-v0.2.0-linux-x64.tar.gz`), so the signed checksum file of an old release cannot vouch for a newer one.

Signatures use [minisign](https://jedisct1.github.io/minisign/)'s default format (Ed25519 over the BLAKE2b-512 hash of the file), so anyone can check a release with minisign. The client checks them with [Monocypher](https://monocypher.org/) 4.0.3, fetched at build time by `cmake/FetchMonocypher.cmake` and used under CC0-1.0.

What the updater does with a release:

| The release | The updater |
| --- | --- |
| this client has no release key built in (as now) | reports the release and links its page; installs nothing |
| has no `SHA256SUMS.txt.minisig` | installs nothing |
| is signed by a key the client does not trust, or the signature does not verify | installs nothing |
| is signed by a trusted key | checks the download against the signed `SHA256SUMS.txt`, then installs |

The check stays in the client while no key is built in: a build that installed updates without checking them could not be protected later, because the update that added the check would itself arrive unchecked. The Android app makes the same check before it offers the APK it staged, and links the release page while no key is built in. The browser build only shows that a release exists.

## Once: make the release key

Do this on your own computer, not in CI and not in a cloud workspace.

1. `python -m pip install cryptography`
2. `python tools/release_sign.py keygen <folder outside the repository>/openoutwars-release.key`

   It asks twice for a passphrase of at least 12 characters, writes the encrypted secret key and `openoutwars-release.key.pub`, and prints the public key: one line starting with `RW`. Run it in PowerShell or cmd on Windows, so the passphrase prompt stays hidden.
3. Back up the key file and its passphrase offline, apart from each other. If both are lost, clients that trust only this key cannot take updates through the updater, and their users have to download one release by hand.
4. Add the public key to `src/standalone/ow_release_keys.h` and to [Release keys](#release-keys) below in the same commit; `tools/tests/test_release_sign.py` checks that the two lists agree. The public key is not secret. From the next release on, the release workflow keeps each release as a draft until it is signed.

A second key, made the same way and kept offline as a spare, lets a lost or leaked key be replaced without stranding anyone: put both public keys in the list.

minisign works too: `minisign -G` makes a key, and its public key goes in the same two places.

## Once: make the Android signing key

Android installs a new APK over an old one only when both are signed with the same key, so release APKs are signed with one fixed key. GitHub keeps it as two repository secrets, and only the release workflow uses them; continuous integration builds debug APKs without them.

1. On your own computer: `python tools/release_sign.py android-key <folder outside the repository>/openoutwars-android.p12`

   It asks twice for a passphrase of at least 12 characters, writes the keystore and `openoutwars-android.p12.base64.txt`, and prints the certificate's SHA-256. No Java is needed.
2. On GitHub, open Settings → Secrets and variables → Actions → New repository secret, and add:
   - `OW_ANDROID_KEYSTORE_BASE64`: everything in `openoutwars-android.p12.base64.txt`
   - `OW_ANDROID_KEYSTORE_PASSWORD`: the passphrase

   With the GitHub CLI instead: `gh secret set OW_ANDROID_KEYSTORE_BASE64 < openoutwars-android.p12.base64.txt`, then `gh secret set OW_ANDROID_KEYSTORE_PASSWORD`, which asks for the value.
3. Delete the `.base64.txt` file. Back up the `.p12` file and its passphrase offline: GitHub never shows a secret again, and if the key is lost, players must uninstall the app, losing its data, before they can install an APK signed with a new key.
4. Put the certificate SHA-256 under [Android signing certificate](#android-signing-certificate) below. From then on the release workflow refuses an APK signed with any other certificate.

Until a certificate is recorded below, the release workflow gives the APK a throwaway key when the two secrets are missing and notes it in the job summary. Once one is recorded, missing secrets stop the release, and an APK signed with a debug key or any other certificate is refused. Each release's APK gets a version code that rises with the version: MAJOR × 1,000,000 + MINOR × 1,000 + PATCH.

## Each release

The tag is the version. `.github/workflows/release.yml` passes it to every build, and `tools/release_audit.py` then checks the bundles before anything is published: every platform's bundle is there, every client in them reports the tag's version, each bundle holds the license files, and none holds a file of the game.

The same workflow runs on every push to `main`, and on pull requests that change how releases are built, as a **rehearsal**: it builds and audits the bundles as `vX.Y.Z-ci.N` and stops before publishing. Rehearsals never see the signing secrets. Their bundles can be downloaded from the run's page for 14 days.

While no release key is built in (as now):

1. On GitHub, open Actions → OpenOutwars Multi-Platform Release and check that the newest rehearsal on `main` passed.
2. On the same page choose **Run workflow**, enter the tag (`vX.Y.Z`) and leave the draft box ticked. When the run is done, the release waits as a draft under Releases: nothing is public, and the tag does not exist yet.
3. Read the draft and publish it. That puts the tag on the commit that was built. The notes say that the release is unsigned.
4. Set `OW_CLIENT_VERSION` in `CMakeLists.txt` to the next release with `-dev`, such as `0.3.0-dev`. Builds from source report that version, newer than the release just made.

Pushing a tag `vX.Y.Z` on `main` works too, and publishes as soon as everything is built, without a draft to look at.

Once a release key is built in:

1. Run the workflow or push the tag as above. It builds every platform (signing the APK with the Android key if the secrets exist) and creates a **draft** release either way. Nothing is public yet; the job summary repeats these steps.
2. Download `SHA256SUMS.txt` from the draft release.
3. Sign it: `python tools/release_sign.py sign <key file> SHA256SUMS.txt`. It asks for the passphrase, writes `SHA256SUMS.txt.minisig` and checks it. (With minisign: `minisign -Sm SHA256SUMS.txt -s <secret key>`.)
4. Upload `SHA256SUMS.txt.minisig` to the draft, then publish the release.
5. Check it: `python tools/release_sign.py verify <RW... public key> SHA256SUMS.txt`, or `minisign -Vm SHA256SUMS.txt -P <public key>`. `openoutwars --check-update` from an older build shows the signature as present.

Running the workflow again for a draft rebuilds its bundles and removes the old signature, so sign again. A published release cannot be rebuilt: the workflow refuses, because its signed checksums must not change. Tag a new version instead.

## If a key is lost or leaked

- **Lost:** sign with the spare if there is one, and add a new spare in that release. Without a spare, make a new key and ship a release that trusts it; clients that trusted only the lost key need one manual download.
- **Leaked:** remove it from the list and release a version signed with another trusted key. Clients that have not updated still trust the leaked key, so say so in the release notes.

## Release keys

None yet. Until a key is listed here and in `src/standalone/ow_release_keys.h`, the updater installs nothing and releases are published unsigned.

## Android signing certificate

None yet. Once recorded here, anyone can check an APK with `apksigner verify --print-certs <apk>`: its "Signer #1 certificate SHA-256 digest" must match.

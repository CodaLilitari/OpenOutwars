#!/usr/bin/env python3
"""Make the OpenOutwars release signing key and sign releases (docs/releasing.md).

The client updater installs a release only when its SHA256SUMS.txt carries a
minisign signature, SHA256SUMS.txt.minisig, from a key built into the client
(src/standalone/ow_release_keys.h). Run this on your own computer. The secret
key file and its passphrase must never be committed, uploaded, pasted into a
chat or stored as a CI secret.

    python tools/release_sign.py keygen KEYFILE      make a key and print its public key
    python tools/release_sign.py pubkey KEYFILE      print the public key again
    python tools/release_sign.py sign KEYFILE SHA256SUMS.txt
                                                     write SHA256SUMS.txt.minisig
    python tools/release_sign.py verify PUBKEY SHA256SUMS.txt
                                                     check SHA256SUMS.txt.minisig
    python tools/release_sign.py android-key KEYSTORE.p12
                                                     make the Android APK signing key

PUBKEY is the public key line (RW...) or a minisign .pub file. Signatures use
minisign's default format (Ed25519 over the BLAKE2b-512 hash of the file), so
`minisign -Vm SHA256SUMS.txt -P <public key>` checks them as well.

The Android APK signing key is separate: the release workflow signs APKs with
it from two GitHub secrets, so Android can install each release over the last.

Needs the cryptography package:  python -m pip install cryptography
"""

from __future__ import annotations

import argparse
import base64
import binascii
import getpass
import hashlib
import os
import secrets
import sys
import time
from pathlib import Path

KEYFILE_MAGIC = "openoutwars release signing key v1"
PUBLIC_PREFIX = "public key: "
TRUSTED_PREFIX = "trusted comment: "
PUBKEY_ALG = b"Ed"
SIG_PREHASHED = b"ED"
SIG_LEGACY = b"Ed"
ANDROID_KEY_ALIAS = "openoutwars"


class SignError(Exception):
    """A key, a signature or a file is not what it should be."""


def _crypto():
    try:
        from cryptography.exceptions import InvalidSignature
        from cryptography.hazmat.primitives import serialization
        from cryptography.hazmat.primitives.asymmetric.ed25519 import (
            Ed25519PrivateKey,
            Ed25519PublicKey,
        )
    except ImportError as exc:  # pragma: no cover - depends on the machine
        raise SignError(
            "this tool needs the cryptography package: python -m pip install cryptography"
        ) from exc
    return Ed25519PrivateKey, Ed25519PublicKey, serialization, InvalidSignature


def _b64decode(text: str, size: int, what: str) -> bytes:
    try:
        raw = base64.b64decode(text.strip(), validate=True)
    except (binascii.Error, ValueError) as exc:
        raise SignError(f"{what} is not valid base64") from exc
    if len(raw) != size:
        raise SignError(f"{what} has the wrong length")
    return raw


def key_id_hex(key_id: bytes) -> str:
    """minisign's display form: the id as a little-endian 64-bit number."""
    return key_id[::-1].hex().upper()


def encode_pubkey(key_id: bytes, public_key: bytes) -> str:
    return base64.b64encode(PUBKEY_ALG + key_id + public_key).decode("ascii")


def pubkey_file_text(key_id: bytes, public_key: bytes) -> str:
    return (
        f"untrusted comment: minisign public key {key_id_hex(key_id)}\n"
        f"{encode_pubkey(key_id, public_key)}\n"
    )


def parse_pubkey(text: str) -> tuple[bytes, bytes]:
    """Return (key_id, public_key) from an RW... line or a minisign .pub file."""
    lines = [line.strip() for line in text.strip().splitlines() if line.strip()]
    if len(lines) == 2 and lines[0].startswith("untrusted comment:"):
        line = lines[1]
    elif len(lines) == 1:
        line = lines[0]
    else:
        raise SignError("not a minisign public key")
    raw = _b64decode(line, 42, "the public key")
    if raw[:2] != PUBKEY_ALG:
        raise SignError("not an Ed25519 minisign public key")
    return raw[2:10], raw[10:]


def make_keyfile(passphrase: bytes, seed: bytes | None = None,
                 key_id: bytes | None = None) -> tuple[str, str]:
    """Return (key file text, public key line). seed and key_id are for tests."""
    Ed25519PrivateKey, _, serialization, _ = _crypto()
    secret = Ed25519PrivateKey.from_private_bytes(seed) if seed is not None \
        else Ed25519PrivateKey.generate()
    if key_id is None:
        key_id = secrets.token_bytes(8)
    if len(key_id) != 8:
        raise SignError("a key id is 8 bytes")
    public = secret.public_key().public_bytes(serialization.Encoding.Raw,
                                              serialization.PublicFormat.Raw)
    encryption = (serialization.BestAvailableEncryption(passphrase) if passphrase
                  else serialization.NoEncryption())
    pem = secret.private_bytes(serialization.Encoding.PEM,
                               serialization.PrivateFormat.PKCS8,
                               encryption).decode("ascii")
    pub_line = encode_pubkey(key_id, public)
    return f"{KEYFILE_MAGIC}\n{PUBLIC_PREFIX}{pub_line}\n{pem}", pub_line


def keyfile_public_line(text: str) -> str:
    lines = text.splitlines()
    if len(lines) < 3 or lines[0] != KEYFILE_MAGIC or not lines[1].startswith(PUBLIC_PREFIX):
        raise SignError("not an OpenOutwars release key file")
    line = lines[1][len(PUBLIC_PREFIX):].strip()
    parse_pubkey(line)
    return line


def load_keyfile(text: str, passphrase: bytes):
    """Return (secret key, key_id, public key) from a key file."""
    Ed25519PrivateKey, _, serialization, _ = _crypto()
    key_id, public = parse_pubkey(keyfile_public_line(text))
    pem = "\n".join(text.splitlines()[2:]).encode("ascii") + b"\n"
    try:
        secret = serialization.load_pem_private_key(pem, password=passphrase or None)
    except (ValueError, TypeError) as exc:
        raise SignError("wrong passphrase, or the key file is damaged") from exc
    if not isinstance(secret, Ed25519PrivateKey):
        raise SignError("the key file does not hold an Ed25519 key")
    derived = secret.public_key().public_bytes(serialization.Encoding.Raw,
                                               serialization.PublicFormat.Raw)
    if derived != public:
        raise SignError("the key file's public key does not match its secret key")
    return secret, key_id, public


def sign_bytes(secret, key_id: bytes, data: bytes, file_name: str,
               timestamp: int | None = None) -> str:
    """Sign data as minisign does by default and return the .minisig text."""
    if any(c in file_name for c in "\t\r\n"):
        raise SignError("the file name holds a tab or a line break")
    signature = secret.sign(hashlib.blake2b(data, digest_size=64).digest())
    stamp = int(time.time()) if timestamp is None else int(timestamp)
    trusted = f"timestamp:{stamp}\tfile:{file_name}\thashed"
    global_sig = secret.sign(signature + trusted.encode("utf-8"))
    return (
        f"untrusted comment: signature from OpenOutwars release key {key_id_hex(key_id)}\n"
        f"{base64.b64encode(SIG_PREHASHED + key_id + signature).decode('ascii')}\n"
        f"{TRUSTED_PREFIX}{trusted}\n"
        f"{base64.b64encode(global_sig).decode('ascii')}\n"
    )


def parse_sig(text: str) -> dict:
    lines = text.split("\n")
    lines = [line[:-1] if line.endswith("\r") else line for line in lines]
    while lines and lines[-1] == "":
        lines.pop()
    if len(lines) != 4 or not lines[2].startswith(TRUSTED_PREFIX):
        raise SignError("not a minisign signature")
    raw = _b64decode(lines[1], 74, "the signature")
    if raw[:2] not in (SIG_PREHASHED, SIG_LEGACY):
        raise SignError("unknown minisign signature algorithm")
    return {
        "prehashed": raw[:2] == SIG_PREHASHED,
        "key_id": raw[2:10],
        "signature": raw[10:],
        "trusted_comment": lines[2][len(TRUSTED_PREFIX):],
        "global_signature": _b64decode(lines[3], 64, "the global signature"),
    }


def verify_bytes(pubkey_text: str, sig_text: str, data: bytes,
                 allow_legacy: bool = False) -> dict:
    """Check sig_text over data with the given public key; return the parsed signature."""
    _, Ed25519PublicKey, _, InvalidSignature = _crypto()
    key_id, public = parse_pubkey(pubkey_text)
    sig = parse_sig(sig_text)
    if sig["key_id"] != key_id:
        raise SignError(f"signed by key {key_id_hex(sig['key_id'])}, not {key_id_hex(key_id)}")
    if sig["prehashed"]:
        message = hashlib.blake2b(data, digest_size=64).digest()
    elif allow_legacy:
        message = data
    else:
        raise SignError("legacy minisign signature; only prehashed signatures are accepted")
    verifier = Ed25519PublicKey.from_public_bytes(public)
    try:
        verifier.verify(sig["signature"], message)
        verifier.verify(sig["global_signature"],
                        sig["signature"] + sig["trusted_comment"].encode("utf-8"))
    except InvalidSignature as exc:
        raise SignError("the signature does not verify") from exc
    return sig


def make_android_keystore(passphrase: bytes, years: int = 50,
                          key_size: int = 4096) -> tuple[bytes, str]:
    """Return (PKCS#12 keystore, certificate SHA-256 in lowercase hex) for APK signing.

    One RSA key and a self-signed certificate under the alias "openoutwars",
    protected by the passphrase with PBES2 (AES-256, SHA-256), which JDK 17 and
    later read; the release workflow signs with it through Gradle.
    """
    import datetime

    from cryptography import x509
    from cryptography.hazmat.primitives import hashes
    from cryptography.hazmat.primitives.asymmetric import rsa
    from cryptography.hazmat.primitives.serialization import PrivateFormat, pkcs12
    from cryptography.x509.oid import NameOID

    _crypto()
    if not passphrase:
        raise SignError("the Android keystore needs a passphrase")
    key = rsa.generate_private_key(public_exponent=65537, key_size=key_size)
    name = x509.Name([
        x509.NameAttribute(NameOID.COMMON_NAME, "OpenOutwars"),
        x509.NameAttribute(NameOID.ORGANIZATION_NAME, "OpenOutwars"),
    ])
    now = datetime.datetime.now(datetime.timezone.utc).replace(microsecond=0)
    cert = (
        x509.CertificateBuilder()
        .subject_name(name)
        .issuer_name(name)
        .public_key(key.public_key())
        .serial_number(x509.random_serial_number())
        .not_valid_before(now - datetime.timedelta(days=1))
        .not_valid_after(now + datetime.timedelta(days=365 * years))
        .add_extension(x509.SubjectKeyIdentifier.from_public_key(key.public_key()),
                       critical=False)
        .sign(key, hashes.SHA256())
    )
    encryption = (
        PrivateFormat.PKCS12.encryption_builder()
        .kdf_rounds(100_000)
        .key_cert_algorithm(pkcs12.PBES.PBESv2SHA256AndAES256CBC)
        .hmac_hash(hashes.SHA256())
        .build(passphrase)
    )
    data = pkcs12.serialize_key_and_certificates(
        ANDROID_KEY_ALIAS.encode("ascii"), key, cert, None, encryption)
    return data, cert.fingerprint(hashes.SHA256()).hex()


# ---------------------------------------------------------------------------
# Command line
# ---------------------------------------------------------------------------

def _read_passphrase(confirm: bool, what: str = "the release key") -> bytes:
    first = getpass.getpass(f"Passphrase for {what}: ")
    if confirm:
        if len(first) < 12:
            raise SignError("use a passphrase of at least 12 characters")
        if getpass.getpass("Same passphrase again: ") != first:
            raise SignError("the two passphrases differ")
    if not first:
        raise SignError("no passphrase given")
    return first.encode("utf-8")


def _write_new(path: Path, content: str | bytes, force: bool, private: bool) -> None:
    flags = (os.O_WRONLY | os.O_CREAT | getattr(os, "O_BINARY", 0)
             | (os.O_TRUNC if force else os.O_EXCL))
    try:
        fd = os.open(path, flags, 0o600 if private else 0o644)
    except FileExistsError as exc:
        raise SignError(f"{path} already exists; use --force to replace it") from exc
    data = content.encode("ascii") if isinstance(content, str) else content
    with os.fdopen(fd, "wb") as fh:
        fh.write(data)


def cmd_keygen(args) -> int:
    key_path = Path(args.keyfile)
    if key_path.exists():
        raise SignError(f"{key_path} already exists; this tool never replaces a key file")
    passphrase = _read_passphrase(confirm=True)
    text, pub_line = make_keyfile(passphrase)
    key_id, public = parse_pubkey(pub_line)
    _write_new(key_path, text, force=False, private=True)
    pub_path = key_path.with_name(key_path.name + ".pub")
    _write_new(pub_path, pubkey_file_text(key_id, public), force=args.force, private=False)
    print(f"Wrote the secret key to {key_path} and the public key to {pub_path}.")
    print("Back up the key file and its passphrase somewhere offline: without them no")
    print("further release can be signed for clients that trust this key.")
    print()
    print("Public key (safe to share; it goes into src/standalone/ow_release_keys.h):")
    print(pub_line)
    return 0


def cmd_pubkey(args) -> int:
    line = keyfile_public_line(Path(args.keyfile).read_text(encoding="ascii"))
    key_id, public = parse_pubkey(line)
    sys.stdout.write(pubkey_file_text(key_id, public))
    return 0


def cmd_sign(args) -> int:
    key_text = Path(args.keyfile).read_text(encoding="ascii")
    target = Path(args.file)
    data = target.read_bytes()
    secret, key_id, public = load_keyfile(key_text, _read_passphrase(confirm=False))
    sig_text = sign_bytes(secret, key_id, data, target.name)
    verify_bytes(encode_pubkey(key_id, public), sig_text, data)
    sig_path = target.with_name(target.name + ".minisig")
    _write_new(sig_path, sig_text, force=args.force, private=False)
    print(f"Wrote {sig_path} (key {key_id_hex(key_id)}).")
    print("Upload it to the draft release next to SHA256SUMS.txt, then publish the release.")
    return 0


def cmd_verify(args) -> int:
    pub = args.pubkey
    if not pub.startswith("RW") and Path(pub).is_file():
        pub = Path(pub).read_text(encoding="ascii")
    target = Path(args.file)
    sig_path = Path(args.sig) if args.sig else target.with_name(target.name + ".minisig")
    sig = verify_bytes(pub, sig_path.read_text(encoding="utf-8"), target.read_bytes())
    print(f"OK: {target.name} is signed by key {key_id_hex(sig['key_id'])}.")
    print(f"Trusted comment: {sig['trusted_comment']}")
    return 0


def cmd_android_key(args) -> int:
    path = Path(args.keystore)
    b64_path = path.with_name(path.name + ".base64.txt")
    for existing in (path, b64_path):
        if existing.exists():
            raise SignError(f"{existing} already exists; this tool never replaces a key")
    passphrase = _read_passphrase(confirm=True, what="the Android signing key")
    data, fingerprint = make_android_keystore(passphrase)
    _write_new(path, data, force=False, private=True)
    _write_new(b64_path, base64.b64encode(data).decode("ascii") + "\n", force=False, private=True)
    print(f"Wrote the Android signing key to {path} and its base64 to {b64_path}.")
    print(f"Certificate SHA-256: {fingerprint}")
    print()
    print("On GitHub, add two repository secrets (Settings > Secrets and variables >")
    print("Actions > New repository secret):")
    print(f"  OW_ANDROID_KEYSTORE_BASE64    everything in {b64_path.name}")
    print("  OW_ANDROID_KEYSTORE_PASSWORD  the passphrase you just chose")
    print(f"Then delete {b64_path.name}. Back up {path.name} and its passphrase offline:")
    print("GitHub never shows a secret again, and without this key Android cannot")
    print("install a later release over an earlier one.")
    print()
    print("The certificate SHA-256 above is public; it goes into docs/releasing.md.")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("keygen", help="make a release key")
    p.add_argument("keyfile")
    p.add_argument("--force", action="store_true", help="replace an existing .pub file")
    p.set_defaults(func=cmd_keygen)
    p = sub.add_parser("pubkey", help="print the public key of a key file")
    p.add_argument("keyfile")
    p.set_defaults(func=cmd_pubkey)
    p = sub.add_parser("sign", help="sign a file (SHA256SUMS.txt)")
    p.add_argument("keyfile")
    p.add_argument("file")
    p.add_argument("--force", action="store_true", help="replace an existing .minisig")
    p.set_defaults(func=cmd_sign)
    p = sub.add_parser("verify", help="check a file's .minisig")
    p.add_argument("pubkey", help="public key line (RW...) or .pub file")
    p.add_argument("file")
    p.add_argument("--sig", help="signature file (default: FILE.minisig)")
    p.set_defaults(func=cmd_verify)
    p = sub.add_parser("android-key", help="make the Android APK signing keystore")
    p.add_argument("keystore", help="path for the new .p12 keystore")
    p.set_defaults(func=cmd_android_key)
    args = parser.parse_args(argv)
    try:
        return args.func(args)
    except (SignError, OSError) as exc:
        print(f"release_sign: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())

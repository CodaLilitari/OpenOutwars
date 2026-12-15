"""Tests for tools/release_sign.py (docs/releasing.md).

Needs the cryptography package; skipped without it.
"""

from __future__ import annotations

import base64
import io
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import release_sign as rs  # noqa: E402

try:
    import cryptography  # noqa: F401
    HAVE_CRYPTO = True
except ImportError:  # pragma: no cover - depends on the machine
    HAVE_CRYPTO = False

# Real minisign signatures over b"test", from the minisign-verify crate's tests.
MV_PUB = "RWQf6LRCGA9i53mlYecO4IzT51TGPpvWucNSCh1CBM0QTaLn73Y7GFO3"
MV_LEGACY = (
    "untrusted comment: signature from minisign secret key\n"
    "RWQf6LRCGA9i59SLOFxz6NxvASXDJeRtuZykwQepbDEGt87ig1BNpWaVWuNrm73YiIiJbq71Wi+dP9eKL8OC351vwIasSSbXxwA=\n"
    "trusted comment: timestamp:1555779966\tfile:test\n"
    "QtKMXWyYcwdpZAlPF7tE2ENJkRd1ujvKjlj1m9RtHTBnZPa5WKU5uWRs5GoP5M/VqE81QFuMKI5k/SfNQUaOAA==\n"
)
MV_PREHASHED = (
    "untrusted comment: signature from minisign secret key\n"
    "RUQf6LRCGA9i559r3g7V1qNyJDApGip8MfqcadIgT9CuhV3EMhHoN1mGTkUidF/z7SrlQgXdy8ofjb7bNJJylDOocrCo8KLzZwo=\n"
    "trusted comment: timestamp:1556193335\tfile:test\n"
    "y/rUw2y8/hOUYjZU71eHp/Wo1KZ40fGy2VJEDl34XMJM+TX48Ss/17u3IvIfbVR1FkZZSNCisQbuQY+bHwhEBg==\n"
)

# The fixed, test-only vector that tests/phase4/test_updater.c verifies in C.
VECTOR_SEED = bytes(range(0x40, 0x60))
VECTOR_KEY_ID = b"OWTEST01"
VECTOR_MSG = b"OpenOutwars release signing test vector\n"
VECTOR_PUB = "RWRPV1RFU1QwMSVDuS/xCVURR2rcg2nbbdyTNmWhGXjdoUBO4QZsqVWd"
VECTOR_SIG = (
    "untrusted comment: signature from OpenOutwars release key 313054534554574F\n"
    "RURPV1RFU1QwMdrknrIXc32UuJQ6NnUJwF8O7ccwlSdrDbrTd5bfMQrAHplNdtGSR5SFgEchtHzKiURmfPFOWQuU56pHYtommQQ=\n"
    "trusted comment: timestamp:1765800000\tfile:SHA256SUMS.txt\thashed\n"
    "bvhVFHmTkWs1icMMNSVE4uguj+fIYCUSPLN5oVf71BWsvZl9VvxCKZ1TN7tKA1UU41lUK+vi5SnpYgqJ1g7sDw==\n"
)


@unittest.skipUnless(HAVE_CRYPTO, "needs the cryptography package")
class ReleaseSignTests(unittest.TestCase):
    def test_real_minisign_signatures(self):
        key_id, _ = rs.parse_pubkey(MV_PUB)
        self.assertEqual(rs.key_id_hex(key_id), "E7620F1842B4E81F")
        sig = rs.verify_bytes(MV_PUB, MV_PREHASHED, b"test")
        self.assertEqual(sig["trusted_comment"], "timestamp:1556193335\tfile:test")
        rs.verify_bytes(MV_PUB, MV_LEGACY, b"test", allow_legacy=True)
        with self.assertRaises(rs.SignError):
            rs.verify_bytes(MV_PUB, MV_LEGACY, b"test")
        with self.assertRaises(rs.SignError):
            rs.verify_bytes(MV_PUB, MV_PREHASHED, b"Test")

    def test_vector_matches_the_c_test(self):
        text, pub = rs.make_keyfile(b"", seed=VECTOR_SEED, key_id=VECTOR_KEY_ID)
        self.assertEqual(pub, VECTOR_PUB)
        secret, key_id, _ = rs.load_keyfile(text, b"")
        self.assertEqual(rs.sign_bytes(secret, key_id, VECTOR_MSG, "SHA256SUMS.txt",
                                       timestamp=1765800000), VECTOR_SIG)
        c_test = (ROOT / "tests" / "phase4" / "test_updater.c").read_text(encoding="utf-8")
        for line in [VECTOR_PUB] + VECTOR_SIG.splitlines():
            if not line.startswith(("untrusted", "trusted")):
                self.assertIn(line, c_test)

    def test_key_file_round_trip(self):
        text, pub = rs.make_keyfile(b"a long test passphrase")
        self.assertTrue(pub.startswith("RW"))
        self.assertEqual(rs.keyfile_public_line(text), pub)
        with self.assertRaises(rs.SignError):
            rs.load_keyfile(text, b"the wrong passphrase")
        secret, key_id, _ = rs.load_keyfile(text, b"a long test passphrase")
        data = b"0" * 64 + b"  OpenOutwars-v0.2.0-linux-x64.tar.gz\n"
        sig = rs.sign_bytes(secret, key_id, data, "SHA256SUMS.txt")
        rs.verify_bytes(pub, sig, data)
        rs.verify_bytes(pub, sig.replace("\n", "\r\n"), data)
        with self.assertRaises(rs.SignError):
            rs.verify_bytes(pub, sig, data.replace(b"0", b"1", 1))
        edited = re.sub(r"timestamp:(\d)", lambda m: "timestamp:" + str((int(m.group(1)) + 1) % 10),
                        sig, count=1)
        with self.assertRaises(rs.SignError):
            rs.verify_bytes(pub, edited, data)
        _, other_pub = rs.make_keyfile(b"another passphrase here")
        with self.assertRaises(rs.SignError):
            rs.verify_bytes(other_pub, sig, data)

    def test_command_line(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            key = tmp / "release.key"
            sums = tmp / "SHA256SUMS.txt"
            sums.write_bytes(b"f" * 64 + b"  OpenOutwars-v0.2.0-windows-x64.zip\n")
            out = io.StringIO()
            with mock.patch("getpass.getpass", side_effect=["a long test passphrase"] * 2), \
                    redirect_stdout(out):
                self.assertEqual(rs.main(["keygen", str(key)]), 0)
            pub = [line for line in out.getvalue().splitlines() if line.startswith("RW")][-1]
            self.assertTrue((tmp / "release.key.pub").is_file())
            err = io.StringIO()
            with redirect_stderr(err):
                self.assertEqual(rs.main(["keygen", str(key)]), 1)
            self.assertIn("never replaces", err.getvalue())
            with mock.patch("getpass.getpass", return_value="a long test passphrase"), \
                    redirect_stdout(io.StringIO()):
                self.assertEqual(rs.main(["sign", str(key), str(sums)]), 0)
            with redirect_stdout(io.StringIO()):
                self.assertEqual(rs.main(["verify", pub, str(sums)]), 0)
                self.assertEqual(rs.main(["verify", str(tmp / "release.key.pub"), str(sums)]), 0)
            sums.write_bytes(b"e" * 64 + b"  OpenOutwars-v0.2.0-windows-x64.zip\n")
            with redirect_stderr(io.StringIO()):
                self.assertEqual(rs.main(["verify", pub, str(sums)]), 1)
            with mock.patch("getpass.getpass", return_value="the wrong passphrase"), \
                    redirect_stderr(io.StringIO()):
                self.assertEqual(rs.main(["sign", "--force", str(key), str(sums)]), 1)


@unittest.skipUnless(HAVE_CRYPTO, "needs the cryptography package")
class AndroidKeystoreTests(unittest.TestCase):
    PASS = b"a long test passphrase"

    def test_keystore_holds_the_release_alias(self):
        from cryptography.hazmat.primitives import hashes
        from cryptography.hazmat.primitives.serialization import pkcs12

        data, fingerprint = rs.make_android_keystore(self.PASS, key_size=2048)
        bundle = pkcs12.load_pkcs12(data, self.PASS)
        self.assertEqual(bundle.cert.friendly_name, rs.ANDROID_KEY_ALIAS.encode("ascii"))
        cert = bundle.cert.certificate
        self.assertEqual(cert.fingerprint(hashes.SHA256()).hex(), fingerprint)
        lifetime = cert.not_valid_after_utc - cert.not_valid_before_utc
        self.assertGreaterEqual(lifetime.days, 365 * 49)
        with self.assertRaises(ValueError):
            pkcs12.load_pkcs12(data, b"the wrong passphrase")

    @unittest.skipUnless(shutil.which("keytool"), "needs Java's keytool")
    def test_java_reads_the_keystore(self):
        data, fingerprint = rs.make_android_keystore(self.PASS, key_size=2048)
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "k.p12"
            path.write_bytes(data)
            env = dict(os.environ, OW_TEST_STOREPASS=self.PASS.decode("ascii"))
            out = subprocess.run(
                ["keytool", "-list", "-v", "-storetype", "pkcs12", "-keystore", str(path),
                 "-storepass:env", "OW_TEST_STOREPASS", "-alias", rs.ANDROID_KEY_ALIAS],
                capture_output=True, text=True, env=env, timeout=120, check=False)
        self.assertEqual(out.returncode, 0, out.stderr)
        self.assertIn("PrivateKeyEntry", out.stdout)
        self.assertIn(":".join(fingerprint[i:i + 2] for i in range(0, 64, 2)).upper(), out.stdout)

    def test_command_line(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "openoutwars-android.p12"
            out = io.StringIO()
            real_make = rs.make_android_keystore
            with mock.patch("getpass.getpass", side_effect=[self.PASS.decode()] * 2), \
                    mock.patch.object(rs, "make_android_keystore",
                                      lambda p: real_make(p, key_size=2048)), \
                    redirect_stdout(out):
                self.assertEqual(rs.main(["android-key", str(path)]), 0)
            self.assertTrue(path.is_file())
            b64 = (Path(tmp) / "openoutwars-android.p12.base64.txt").read_text(encoding="ascii")
            self.assertEqual(base64.b64decode(b64), path.read_bytes())
            self.assertIn("OW_ANDROID_KEYSTORE_BASE64", out.getvalue())
            with redirect_stderr(io.StringIO()):
                self.assertEqual(rs.main(["android-key", str(path)]), 1)


class ReleaseKeyListTests(unittest.TestCase):
    """The keys built into the client and the list in docs/releasing.md agree."""

    def test_header_and_docs_list_the_same_keys(self):
        header = (ROOT / "src" / "standalone" / "ow_release_keys.h").read_text(encoding="utf-8")
        built_in = re.findall(r'^\s*"(RW[A-Za-z0-9+/=]+)",', header, re.M)
        docs = (ROOT / "docs" / "releasing.md").read_text(encoding="utf-8")
        section = docs.split("## Release keys", 1)[1].split("\n## ", 1)[0]
        listed = re.findall(r"`(RW[A-Za-z0-9+/=]+)`", section)
        self.assertEqual(sorted(built_in), sorted(listed))
        if HAVE_CRYPTO:
            for key in built_in:
                rs.parse_pubkey(key)

    def test_release_workflow_follows_the_key_list(self):
        """Releases publish unsigned while ow_release_keys.h is empty, and draft once it is not."""
        workflow = (ROOT / ".github" / "workflows" / "release.yml").read_text(encoding="utf-8")
        self.assertIn("src/standalone/ow_release_keys.h", workflow)
        self.assertIn('if [ -n "${RELEASE_KEYS}" ]; then', workflow)
        self.assertIn("--draft", workflow)
        self.assertIn("DISPATCH_DRAFT", workflow)
        self.assertIn("OW_ANDROID_RELEASE_KEY", workflow)

    def test_android_signing_setup_agrees(self):
        workflow = (ROOT / ".github" / "workflows" / "release.yml").read_text(encoding="utf-8")
        for name in ("OW_ANDROID_KEYSTORE_BASE64", "OW_ANDROID_KEYSTORE_PASSWORD"):
            self.assertIn("secrets." + name, workflow)
        self.assertIn("OW_ANDROID_KEY_ALIAS: " + rs.ANDROID_KEY_ALIAS, workflow)
        self.assertIn("-alias " + rs.ANDROID_KEY_ALIAS, workflow)
        docs = (ROOT / "docs" / "releasing.md").read_text(encoding="utf-8")
        section = docs.split("## Android signing certificate", 1)[1].split("\n## ", 1)[0]
        fingerprints = re.findall(r"\b[0-9a-f]{64}\b", section)
        self.assertTrue(len(fingerprints) == 1 or ("None yet" in section and not fingerprints))


if __name__ == "__main__":
    unittest.main()

"""Tests for tools/release_audit.py (docs/releasing.md), on bundles made up here."""

from __future__ import annotations

from contextlib import redirect_stderr, redirect_stdout
import hashlib
import io
from pathlib import Path
import re
import sys
import tarfile
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import release_audit as ra  # noqa: E402

TAG = "v0.2.0"
WORKFLOW = (ROOT / ".github" / "workflows" / "release.yml").read_text(encoding="utf-8")


def client(version: str) -> bytes:
    return b"\x7fELF code OW_CLIENT_VERSION=" + version.encode("ascii") + b"\0 more code"


def files_of(suffix: str, tag: str = TAG, version: str = "0.2.0") -> dict:
    """The files of a good bundle, as its release job stages them."""
    top = re.sub(r"\.(tar\.gz|zip|apk)$", "", ra.bundle_name(tag, suffix))
    clients, others = ra.BUNDLES[suffix]
    files = {name.format(top=top): client(version) for name in clients}
    files.update({name.format(top=top): b"x" for name in others})
    folder = "assets/" if suffix.endswith(".apk") else (top + "/" if any("{top}" in n for n in clients) else "")
    files.update({folder + name: b"terms" for name in ra.LICENSE_FILES})
    return files


def write_bundle(path: Path, files: dict) -> None:
    if path.name.endswith(".tar.gz"):
        with tarfile.open(path, "w:gz") as tar:
            for name, data in files.items():
                info = tarfile.TarInfo(name)
                info.size = len(data)
                tar.addfile(info, io.BytesIO(data))
    else:
        with zipfile.ZipFile(path, "w") as archive:
            for name, data in files.items():
                archive.writestr(name, data)


class AuditTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.dist = Path(folder.name)
        for suffix in ra.BUNDLES:
            self.write(suffix, files_of(suffix))

    def write(self, suffix, files):
        write_bundle(self.dist / ra.bundle_name(TAG, suffix), files)

    def run_check(self, tag=TAG):
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            code = ra.main(["check", str(self.dist), tag])
        return code, err.getvalue()

    def assert_refused(self, *expected):
        """The audit fails with exactly these problems and leaves no sums."""
        (self.dist / "SHA256SUMS.txt").write_text("from an earlier run")
        code, err = self.run_check()
        self.assertEqual(code, 1)
        self.assertEqual(sorted(err.splitlines()), sorted("ERROR: " + line for line in expected))
        self.assertFalse((self.dist / "SHA256SUMS.txt").exists())

    def test_good_bundles_pass_and_get_their_sums(self):
        code, err = self.run_check()
        self.assertEqual((code, err), (0, ""))
        lines = (self.dist / "SHA256SUMS.txt").read_text(encoding="ascii").splitlines()
        self.assertEqual(len(lines), len(ra.BUNDLES))
        for line in lines:
            digest, name = line.split("  ")
            self.assertEqual(digest, hashlib.sha256((self.dist / name).read_bytes()).hexdigest())
        self.assertEqual(self.run_check()[0], 0)   # its own sums are no stray file

    def test_every_client_must_report_the_tags_version(self):
        for suffix, (clients, _) in ra.BUNDLES.items():
            for index, name in enumerate(files_of(suffix)):
                if index >= len(clients):
                    break
                with self.subTest(suffix=suffix, client=name):
                    bundle = ra.bundle_name(TAG, suffix)
                    for content, reported in ((client("0.1.0"), "0.1.0"), (b"no label", "none"),
                                              (client("0.1.0") + client("0.2.0"), "0.1.0 and 0.2.0")):
                        self.write(suffix, {**files_of(suffix), name: content})
                        self.assert_refused(f"{bundle}: {name} reports version {reported}, not 0.2.0")
                    self.write(suffix, files_of(suffix))
        self.assertEqual(self.run_check()[0], 0)

    def test_a_bundle_under_another_tag_is_missing_and_unexpected(self):
        code, err = self.run_check("v0.3.0")
        self.assertEqual(code, 1)
        self.assertEqual(err.count("missing: "), len(ra.BUNDLES))
        self.assertEqual(err.count("unexpected: "), len(ra.BUNDLES))

    def test_missing_bundle_and_stray_file(self):
        name = ra.bundle_name(TAG, "macos-x64.tar.gz")
        (self.dist / name).unlink()
        (self.dist / "notes.txt").write_text("x")
        self.assert_refused(f"missing: {name}", "unexpected: notes.txt")

    def test_missing_files(self):
        for suffix in ra.BUNDLES:
            for name in files_of(suffix):
                with self.subTest(suffix=suffix, name=name):
                    files = files_of(suffix)
                    del files[name]
                    self.write(suffix, files)
                    short = name.rsplit("/", 1)[-1] if name.endswith(ra.LICENSE_FILES) else name
                    self.assert_refused(f"{ra.bundle_name(TAG, suffix)}: lacks {short}")
            self.write(suffix, files_of(suffix))

    def test_game_files_are_refused_whatever_their_case(self):
        for suffix in ("windows-x64.zip", "linux-x64.tar.gz", "android-universal.apk"):
            for name in ("misn/Mik01.MIS", "UNITS.FF", "a/b/scout_ma.dpc", "OUTWARS.EXE", "owres.dll",
                         "SinTab.dat", "track02.ogg", "main.spt", "mwalk1.mc"):
                with self.subTest(suffix=suffix, name=name):
                    self.write(suffix, {**files_of(suffix), name: b"x"})
                    self.assert_refused(f"{ra.bundle_name(TAG, suffix)}: holds the game's file {name}")
            self.write(suffix, files_of(suffix))
        for name in ("openoutwars.exe", "dinput.dll", "README.txt", "LICENSE", "owformats-0.1.0-cp310-abi3.whl"):
            self.assertFalse(ra.is_game_file(name), name)

    def test_damaged_bundle(self):
        for suffix in ("windows-x64.zip", "linux-x64.tar.gz"):
            path = self.dist / ra.bundle_name(TAG, suffix)
            path.write_bytes(path.read_bytes()[:40])
            code, err = self.run_check()
            self.assertEqual(code, 1)
            self.assertIn(f"{path.name}: cannot be read", err)
            self.write(suffix, files_of(suffix))


class VersionTest(unittest.TestCase):
    def test_release_tags(self):
        for tag, version in (("v0.2.0", "0.2.0"), ("v1.10.3", "1.10.3"), ("v0.2.0-rc.1", "0.2.0-rc.1"),
                             ("v0.2.0-dev", "0.2.0-dev"), ("v0.2.0-ci.57", "0.2.0-ci.57")):
            self.assertEqual(ra.version_of_tag(tag), version)
        for tag in ("0.2.0", "v0.2", "v0.2.0.1", "v01.2.0", "v0.2.0-", "v0.2.0-rc..1", "v0.2.0-01",
                    "v0.2.0+build", "V0.2.0", "v0.2.0 ", "v0.2.0\n", "v0.2.0;ls", "latest", ""):
            with self.subTest(tag=tag), self.assertRaises(ra.AuditError):
                ra.version_of_tag(tag)

    def test_rehearsals_come_before_the_next_release(self):
        base = ra.source_version().split("-")[0]
        self.assertEqual(ra.rehearsal_tag(57), f"v{base}-ci.57")
        out = io.StringIO()
        with redirect_stdout(out):
            self.assertEqual(ra.main(["rehearsal-tag", "57"]), 0)
        self.assertEqual(out.getvalue(), f"v{base}-ci.57\n")


class SourcesAgreeTest(unittest.TestCase):
    """The label, the bundle names and the workflow, where the sources spell them."""

    def test_the_client_carries_the_label(self):
        updater = (ROOT / "src/standalone/ow_updater.c").read_text(encoding="utf-8")
        self.assertIn('#define OW_CLIENT_VERSION_LABEL "OW_CLIENT_VERSION="', updater)
        self.assertIn("k_client_version[] = OW_CLIENT_VERSION_LABEL OW_CLIENT_VERSION;", updater)

    def test_the_updater_looks_for_these_bundles(self):
        updater = (ROOT / "src/standalone/ow_updater.c").read_text(encoding="utf-8")
        wanted = set(re.findall(r'match_expected_asset_pattern\(asset_name, tag_name, "([^"]+)"\)', updater))
        self.assertIn("windows-x64.zip", wanted)
        # A one-architecture APK is optional; a release has the universal one.
        self.assertEqual(wanted - {"android-arm64.apk"}, set(ra.BUNDLES) - {"hook-gog-1.00.zip"})

    def test_the_workflow_builds_them_with_the_tags_version(self):
        configures = len(re.findall(r"^ +(?:emcmake )?cmake -S \. -B ", WORKFLOW, re.MULTILINE))
        versions = re.findall(r"-DOW_CLIENT_VERSION=(\S+)", WORKFLOW)
        self.assertEqual(configures, 5)
        self.assertEqual(len(versions), configures)
        self.assertEqual(set(versions), {"%OW_VERSION%", '"${OW_VERSION}"'})
        self.assertIn('-PowVersionName="${OW_VERSION}"', WORKFLOW)
        self.assertIn('python3 tools/release_audit.py check dist "${RELEASE_TAG}"', WORKFLOW)
        gradle = (ROOT / "android/app/build.gradle").read_text(encoding="utf-8")
        self.assertIn('"-DOW_CLIENT_VERSION=${owVersionName}"', gradle)

    def test_a_rehearsal_cannot_publish(self):
        head, jobs = WORKFLOW.split("\njobs:\n")
        self.assertRegex(head, r"\npermissions:\n  contents: read\n")
        publish = jobs[jobs.index("\n  publish-release:\n"):]
        self.assertIn("if: needs.release-version.outputs.rehearsal == 'false'", publish)
        self.assertIn("contents: write", publish)
        self.assertEqual(jobs.count("contents: write"), 1)
        self.assertEqual(jobs.count("gh release create"), publish.count("gh release create"))
        # The Android signing key stays out of rehearsals too.
        for line in WORKFLOW.splitlines():
            if "secrets.OW_ANDROID" in line:
                self.assertIn("needs.release-version.outputs.rehearsal == 'false' && ", line)


if __name__ == "__main__":
    unittest.main()

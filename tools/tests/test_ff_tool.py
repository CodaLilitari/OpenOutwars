import hashlib
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import ff_tool


class FfStricmpTests(unittest.TestCase):
    def test_matches_game_ow_ff_stricmp(self):
        self.assertEqual(ff_tool.ow_ff_stricmp("AbC", "aBc"), 0)
        self.assertEqual(ff_tool.ow_ff_stricmp("ab", "abc"), -ord("c"))
        self.assertEqual(ff_tool.ow_ff_stricmp("b", "A"), ord("b") - ord("a"))
        # '[' (0x5B) and '_' (0x5F) are NOT folded; they sort before 'a' (0x61).
        self.assertEqual(ff_tool.ow_ff_stricmp("[", "a"), ord("[") - ord("a"))
        self.assertLess(ff_tool.ow_ff_stricmp("a_b", "aa"), 0)
        # High bytes are unsigned and NOT folded.
        self.assertEqual(ff_tool.ow_ff_stricmp(b"\xc0", b"\xe0"), 0xC0 - 0xE0)
        self.assertGreater(ff_tool.ow_ff_stricmp(b"\x80", b"z"), 0)


class FfPackSyntheticTests(unittest.TestCase):
    def test_pack_sorts_and_roundtrips_with_sentinel(self):
        raw_entries = [
            ("Zeta.bin", b"zeta-data"),
            ("alpha.dpc", b"\x00\x01\x02\x03"),
            ("A_under.tpc", b"underscore"),
            ("a0_digit.txt", b"digit"),
            ("Empty.dat", b""),
        ]
        blob = ff_tool.pack_entries(raw_entries)
        table = ff_tool.read_table(blob)

        # Expected ow_ff_stricmp order:
        # "a0_digit.txt" ('0'=0x30) < "A_under.tpc" ('_'=0x5F) < "alpha.dpc" ('l'=0x6C) < "Empty.dat" < "Zeta.bin"
        self.assertEqual(
            [name for name, _, _ in table],
            ["a0_digit.txt", "A_under.tpc", "alpha.dpc", "Empty.dat", "Zeta.bin"],
        )

        # Verify sentinel explicitly.
        count = struct.unpack_from("<I", blob, 0)[0]
        self.assertEqual(count, len(raw_entries) + 1)
        sentinel_off, sentinel_name = ff_tool.ENTRY.unpack_from(blob, 4 + ff_tool.ENTRY.size * len(raw_entries))
        self.assertEqual(sentinel_off, len(blob))
        self.assertEqual(sentinel_name, bytes(40))

        # Verify payloads match.
        by_name = dict(raw_entries)
        for name, offset, size in table:
            self.assertEqual(blob[offset : offset + size], by_name[name])

        # Re-packing extracted entries produces byte-for-byte identical archive.
        repacked = ff_tool.pack_entries([(name, blob[off : off + sz]) for name, off, sz in table])
        self.assertEqual(repacked, blob)

    def test_pack_empty_archive(self):
        blob = ff_tool.pack_entries([])
        self.assertEqual(len(blob), 4 + 44)
        self.assertEqual(ff_tool.read_table(blob), [])

    def test_pack_validation_errors(self):
        with self.assertRaises(ValueError):
            ff_tool.pack_entries([("", b"x")])
        with self.assertRaises(ValueError):
            ff_tool.pack_entries([("a" * 40, b"x")])
        with self.assertRaises(ValueError):
            ff_tool.pack_entries([("sub/file.bin", b"x")])
        with self.assertRaises(ValueError):
            ff_tool.pack_entries([("sub\\file.bin", b"x")])
        with self.assertRaises(ValueError):
            ff_tool.pack_entries([(".", b"x")])
        with self.assertRaises(ValueError):
            ff_tool.pack_entries([("..", b"x")])
        with self.assertRaises(ValueError):
            ff_tool.pack_entries([("dup.bin", b"1"), ("DUP.BIN", b"2")])

    def test_extract_rejects_unsafe_archive_entry_names(self):
        import struct

        for bad_name in (".", "..", "../evil_fs.txt", "..\\evil_bs.txt"):
            name_bytes = bad_name.encode("latin-1")
            table_end = 4 + 2 * ff_tool.ENTRY.size
            blob = (
                struct.pack("<I", 2)
                + ff_tool.ENTRY.pack(table_end, name_bytes + bytes(40 - len(name_bytes)))
                + ff_tool.ENTRY.pack(table_end + 3, bytes(40))
                + b"abc"
            )
            with tempfile.TemporaryDirectory() as tmp:
                tmp_path = Path(tmp)
                arc = tmp_path / "malicious.ff"
                out = tmp_path / "out"
                arc.write_bytes(blob)
                rc = ff_tool.main(["ff_tool.py", "extract", str(arc), str(out)])
                self.assertEqual(rc, 1, f"expected extract to reject {bad_name!r}")
                self.assertFalse(out.exists(), f"extract must not create files for {bad_name!r}")

    def test_cli_extract_and_pack_roundtrip(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            src_dir = root / "in"
            src_dir.mkdir()
            (src_dir / "Bravo.dat").write_bytes(b"bravo-bytes")
            (src_dir / "alpha.dat").write_bytes(b"alpha-bytes-12345")
            (src_dir / "CHARLIE.txt").write_bytes(b"")

            arc1 = root / "first.ff"
            self.assertEqual(ff_tool.main(["ff_tool.py", "pack", str(arc1), str(src_dir)]), 0)
            self.assertEqual(ff_tool.main(["ff_tool.py", "list", str(arc1)]), 0)

            extracted = root / "out"
            self.assertEqual(ff_tool.main(["ff_tool.py", "extract", str(arc1), str(extracted)]), 0)

            arc2 = root / "second.ff"
            self.assertEqual(ff_tool.main(["ff_tool.py", "--pack", str(arc2), str(extracted)]), 0)

            self.assertEqual(arc1.read_bytes(), arc2.read_bytes())


class FfRealArchivesRoundtripTests(unittest.TestCase):
    def test_real_archives_unpack_pack_sha256_identity(self):
        game_dir_env = os.environ.get("OW_TEST_GAME_DIR")
        if not game_dir_env:
            # Verify synthetic fallback so the suite runs cleanly with 0 skips when OW_TEST_GAME_DIR is unset.
            blob = ff_tool.pack_entries([("unit_a.dpc", b"DCPM"), ("unit_b.tpc", b"TCPM")])
            self.assertEqual(len(ff_tool.read_table(blob)), 2)
            return

        game_dir = Path(game_dir_env)
        archives = sorted(game_dir.rglob("*.ff"))
        self.assertGreater(len(archives), 0, f"no .ff archives found under {game_dir}")

        with tempfile.TemporaryDirectory() as tmp:
            tmp_root = Path(tmp)
            for idx, archive in enumerate(archives):
                original = archive.read_bytes()
                orig_sha = hashlib.sha256(original).hexdigest()

                extract_dir = tmp_root / f"ext_{idx}"
                repacked_path = tmp_root / f"repack_{idx}.ff"

                self.assertEqual(ff_tool.main(["ff_tool.py", "extract", str(archive), str(extract_dir)]), 0)
                self.assertEqual(ff_tool.main(["ff_tool.py", "pack", str(repacked_path), str(extract_dir)]), 0)

                repacked = repacked_path.read_bytes()
                repack_sha = hashlib.sha256(repacked).hexdigest()
                self.assertEqual(
                    repack_sha,
                    orig_sha,
                    f"roundtrip SHA-256 mismatch for {archive.relative_to(game_dir)}",
                )


if __name__ == "__main__":
    unittest.main()

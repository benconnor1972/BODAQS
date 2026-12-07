"""Exercise the public web release package, independent of firmware storage."""
import hashlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import unittest


TOOL = Path(__file__).with_name("web_bundle.py")


class BundleReleaseTest(unittest.TestCase):
    def test_release_roundtrip_and_corruption(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / "source"
            source.mkdir()
            (source / "index.html").write_text("<!doctype html><h1>Logger</h1>")
            (source / "app.js").write_text("export const title = 'Logger';")
            archive = root / "release.tar"
            subprocess.run([sys.executable, str(TOOL), "build", "--source", str(source),
                            "--output", str(archive), "--version", "1.0.0"], check=True)
            subprocess.run([sys.executable, str(TOOL), "verify", str(archive)], check=True)
            original = archive.read_bytes()
            with tarfile.open(archive) as stream:
                members = stream.getmembers()
                self.assertTrue(members[0].name.endswith("/manifest.json"))
                manifest = json.load(stream.extractfile(members[0]))
                self.assertEqual(manifest["api_min"], 1)
                self.assertEqual(manifest["api_max"], 1)
                self.assertEqual(manifest["config_api_min"], 2)
                self.assertEqual(manifest["config_api_max"], 2)
                self.assertIn("recording_profiles", manifest["requires"])
                self.assertEqual(len(manifest["files"]), 2)
                self.assertEqual(manifest["files"][1]["sha256"],
                                 hashlib.sha256((source / "index.html").read_bytes()).hexdigest())
            damaged = bytearray(original)
            position = original.index(b"<!doctype html>")
            damaged[position] = ord("?")
            archive.write_bytes(damaged)
            result = subprocess.run([sys.executable, str(TOOL), "verify", str(archive)], capture_output=True)
            self.assertNotEqual(result.returncode, 0)

    def test_release_rejects_unsafe_version_and_missing_entry(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "app.js").write_text("// no entry point")
            result = subprocess.run([sys.executable, str(TOOL), "build", "--source", str(root),
                                    "--output", str(root / "bundle.tar"), "--version", "../escape"],
                                    capture_output=True)
            self.assertNotEqual(result.returncode, 0)


if __name__ == "__main__":
    unittest.main()

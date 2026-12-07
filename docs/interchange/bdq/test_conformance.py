"""Exercise the portable checker through its public command-line boundary."""
import json
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


PACKAGE = Path(__file__).resolve().parent


class ConformanceBoundaryTests(unittest.TestCase):
    def test_incorrect_reader_fails_and_correct_reader_passes(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'sample.bdq').write_bytes(b'test input')
            (root / 'expected.json').write_text('{"variant":"original"}')
            (root / 'manifest.json').write_text(json.dumps({'cases': [{
                'id': 'literal', 'capability': 'core', 'file': 'sample.bdq',
                'expected': 'expected.json',
            }]}))
            adapter = root / 'adapter.py'
            command = [sys.executable, str(PACKAGE / 'check.py'),
                       '--manifest', str(root / 'manifest.json'),
                       '--capabilities', 'core', '--',
                       sys.executable, str(adapter)]
            adapter.write_text('print(\'{"variant":"profile"}\')')
            bad = subprocess.run(command, capture_output=True, text=True)
            self.assertNotEqual(bad.returncode, 0)
            self.assertIn('literal', bad.stdout + bad.stderr)
            adapter.write_text('print(\'{"variant":"original"}\')')
            good = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(good.returncode, 0, good.stdout + good.stderr)

    def test_expectation_line_endings_are_portable_but_content_is_verified(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'sample.bdq').write_bytes(b'input')
            expected = b'{\n  "variant": "original"\n}\n'
            (root / 'expected.json').write_bytes(expected.replace(b'\n', b'\r\n'))
            (root / 'manifest.json').write_text(json.dumps({'cases': [{
                'id': 'portable', 'capability': 'core', 'file': 'sample.bdq',
                'expected': 'expected.json',
                'expected_sha256': hashlib.sha256(expected).hexdigest(),
            }]}))
            adapter = root / 'adapter.py'
            adapter.write_text('print(\'{"variant":"original"}\')')
            command = [sys.executable, str(PACKAGE / 'check.py'), '--manifest',
                       str(root / 'manifest.json'), '--capabilities', 'core', '--',
                       sys.executable, str(adapter)]
            good = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(good.returncode, 0, good.stdout + good.stderr)
            (root / 'expected.json').write_bytes(expected.replace(b'original', b'changed'))
            changed = subprocess.run(command, capture_output=True, text=True)
            self.assertNotEqual(changed.returncode, 0)
            self.assertIn('digest mismatch', changed.stdout)


if __name__ == '__main__':
    unittest.main()

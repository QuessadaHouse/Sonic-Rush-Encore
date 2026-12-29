"""Security regression tests using benign in-memory ZIP/text fixtures only."""
import io
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'desktop'))
from gpu_sdk import verify_cached_member

class TestGpuCache(unittest.TestCase):
    def test_verified_extraction_and_reuse(self):
        with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(io.BytesIO(), 'w') as z:
            root = Path(tmp) / 'cache'
            z.writestr('bin/', b'')
            z.writestr('bin/fixture.txt', b'trusted text fixture')
            verify_cached_member(z, 'bin/', root)
            verify_cached_member(z, 'bin/fixture.txt', root)
            verify_cached_member(z, 'bin/fixture.txt', root)
            self.assertEqual((root / 'bin/fixture.txt').read_bytes(), b'trusted text fixture')
            (root / 'bin/fixture.txt').write_bytes(b'changed text fixture')
            with self.assertRaisesRegex(ValueError, 'integrity check failed'):
                verify_cached_member(z, 'bin/fixture.txt', root)
            self.assertEqual((root / 'bin/fixture.txt').read_bytes(), b'changed text fixture')

    def test_archive_traversal_rejected(self):
        with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(io.BytesIO(), 'w') as z:
            z.writestr('../escape.txt', b'harmless')
            with self.assertRaisesRegex(ValueError, 'escapes cache'):
                verify_cached_member(z, '../escape.txt', Path(tmp) / 'cache')
            self.assertFalse((Path(tmp) / 'escape.txt').exists())

if __name__ == '__main__':
    unittest.main(verbosity=2)

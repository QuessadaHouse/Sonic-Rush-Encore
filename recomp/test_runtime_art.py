import hashlib
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from recomp import runtime_art


class ArtImport(unittest.TestCase):
    def test_wrong_rom_preserves_existing_import(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            source = root / "input.nds"
            source.write_bytes(b"bad!")
            installed = root / "game.nds"
            installed.write_bytes(b"known")
            with patch.object(runtime_art,"ROM_SIZE",4):
                with self.assertRaisesRegex(ValueError,"unmodified"):
                    runtime_art.prepare(source,root,windows=True)
            self.assertEqual(installed.read_bytes(),b"known")
            self.assertEqual(sorted(p.name for p in root.iterdir()),["game.nds","input.nds"])

    def test_build_failure_preserves_art_and_save(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            source = root / "game.nds"
            source.write_bytes(b"rom")
            (root / "lcd-font.bin").write_bytes(b"font")
            (root / "rush.sav").write_bytes(b"save")
            with patch.object(runtime_art,"ROM_SIZE",3), \
                 patch.object(runtime_art,"USA_SHA256",hashlib.sha256(b"rom").hexdigest()), \
                 patch.object(runtime_art.Rom,"load"), \
                 patch.object(runtime_art,"build",side_effect=ValueError("bad art")):
                with self.assertRaisesRegex(ValueError,"bad art"):
                    runtime_art.prepare(source,root)
            self.assertEqual((root / "lcd-font.bin").read_bytes(),b"font")
            self.assertEqual((root / "rush.sav").read_bytes(),b"save")


    def test_reimport_valid_readonly_rom_preserves_attributes_and_save(self):
        import stat
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder)
            source=root/"game.nds"
            source.write_bytes(b"rom")
            (root/"rush.sav").write_bytes(b"save")
            source.chmod(stat.S_IREAD)
            before=source.stat()
            try:
                def artwork(rom,font):
                    font.write_bytes(b"font")
                    return b"art"
                with patch.object(runtime_art,"ROM_SIZE",3), \
                     patch.object(runtime_art,"USA_SHA256",hashlib.sha256(b"rom").hexdigest()), \
                     patch.object(runtime_art.Rom,"load"), \
                     patch.object(runtime_art,"build",side_effect=artwork), \
                     patch("recomp.desktop.metadata.desktop_bars",return_value=b"bars"), \
                     patch("recomp.encore_assets.generate"):
                    runtime_art.prepare(source,root,windows=True)
                self.assertEqual(source.read_bytes(),b"rom")
                self.assertEqual(source.stat().st_mtime_ns,before.st_mtime_ns)
                self.assertEqual(source.stat().st_mode,before.st_mode)
                self.assertEqual((root/"rush.sav").read_bytes(),b"save")
                self.assertEqual((root/"viewport-art.bin").read_bytes(),b"art")
            finally: source.chmod(stat.S_IREAD|stat.S_IWRITE)

    def test_existing_wrong_rom_never_overwritten(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder)
            source=root/"input.nds";source.write_bytes(b"rom")
            existing=root/"game.nds";existing.write_bytes(b"bad")
            (root/"rush.sav").write_bytes(b"save")
            with patch.object(runtime_art,"ROM_SIZE",3), \
                 patch.object(runtime_art,"USA_SHA256",hashlib.sha256(b"rom").hexdigest()), \
                 patch.object(runtime_art,"build") as build:
                with self.assertRaisesRegex(ValueError,"Existing game.nds"):
                    runtime_art.prepare(source,root,windows=True)
                build.assert_not_called()
            self.assertEqual(existing.read_bytes(),b"bad")
            self.assertEqual((root/"rush.sav").read_bytes(),b"save")

    def test_publish_new_rom_without_overwrite(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);staged=root/"staged.nds";target=root/"game.nds"
            staged.write_bytes(b"rom")
            with patch.object(runtime_art,"ROM_SIZE",3), \
                 patch.object(runtime_art,"USA_SHA256",hashlib.sha256(b"rom").hexdigest()):
                runtime_art.publish_windows_rom(staged,target)
                self.assertEqual(target.read_bytes(),b"rom")
                self.assertFalse(staged.exists())
                staged.write_bytes(b"rom")
                before=target.stat().st_mtime_ns
                runtime_art.publish_windows_rom(staged,target)
                self.assertTrue(staged.exists())
                self.assertEqual(target.stat().st_mtime_ns,before)

    def test_access_denied_on_create_reports_without_partial_write(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);staged=root/"staged.nds";target=root/"game.nds"
            staged.write_bytes(b"rom")
            with patch.object(runtime_art.Path,"rename",side_effect=PermissionError("fixture locked")), \
                 patch.object(runtime_art.os,"link",side_effect=PermissionError("fixture locked")):
                with self.assertRaisesRegex(OSError,"Cannot place game.nds"):
                    runtime_art.publish_windows_rom(staged,target)
            self.assertFalse(target.exists())
            self.assertEqual(staged.read_bytes(),b"rom")

"""Produce private Encore superform assets from a user's verified USA cartridge.

No assets are shipped with this tool. The vendored model retargeter is MIT,
SanicSlopball/SonicRushTrilogy, revision in reference/COMMIT.txt.
The caller supplies compatible Python/NumPy. No network or ROM modification.
"""
from __future__ import annotations

import argparse
import hashlib
import os
from pathlib import Path
import runpy
import sys
import tempfile

ROM_SHA256 = "9fb3c797f08fd69d7f52f1266d2f0ab6c37727a3b4e808910d5d5a9599b26986"
PACKS = {
    "sr_super_son.bin": (114876, "78c09664bae2127bb794a43e04cf2bd842e317a279ad88d1ae4573fcc273f0b8"),
    "sr_super_blz.bin": (124580, "1ad520faa41f011abcbb6966fcaf9f4ed3bd3f18364672383ea9cdb9bd2f966c"),
    "sr_super_son_easy.bin": (90156, "f1088c75edfe5346675a143fb12168d8811b9d56f6a02d0a7c1c4f3c91b2ac8e"),
    "sr_super_blz_easy.bin": (100036, "541f064421e04e172e24190e6e270452005f6e4888ae6e02ef68fce97decc117"),
}
VENDOR = Path(__file__).resolve().parent / "reference"

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", type=Path)
    parser.add_argument("output", type=Path, help="New private directory; never overwrite")
    parser.add_argument("--numpy-path", type=Path, help="Optional local Python dependency directory")
    args = parser.parse_args()
    rom = args.rom.resolve(strict=True)
    out = args.output.resolve()
    if not rom.is_file() or rom.stat().st_size != 67108864:
        parser.error("A clean 64 MiB USA Sonic Rush ROM is required.")
    with rom.open("rb") as source:
        digest = hashlib.file_digest(source, "sha256").hexdigest()
    if digest != ROM_SHA256:
        parser.error("Unsupported ROM revision or modified ROM. Nothing changed.")
    if out.exists() or not out.parent.is_dir():
        parser.error("Output directory must not exist yet, and its parent must exist.")
    if args.numpy_path:
        sys.path.insert(0, str(args.numpy_path.resolve(strict=True)))
    sys.path.insert(0, str(VENDOR))
    sys.dont_write_bytecode = True
    try:
        import numpy
    except ImportError as exc:
        parser.error(f"Compatible local NumPy is required: {exc}")
    import extract
    original_cwd, original_argv = Path.cwd(), sys.argv.copy()
    with tempfile.TemporaryDirectory(prefix=".encore-super-", dir=out.parent) as temp:
        work = Path(temp).resolve(strict=True)
        if work.parent != out.parent:
            raise RuntimeError("Temporary directory escaped its destination")
        packs = work / "packs"
        packs.mkdir()
        try:
            extract.extract("sr", str(rom), str(work))
            os.chdir(work)
            sys.argv = [str(VENDOR / "build_r1col.py"), str(packs)]
            runpy.run_path(sys.argv[0], run_name="__main__")
        finally:
            os.chdir(original_cwd)
            sys.argv = original_argv
        for name, (size, sha) in PACKS.items():
            data = (packs / name).read_bytes()
            if len(data) != size or data[:4] != b"SRSM" or hashlib.sha256(data).hexdigest() != sha:
                raise RuntimeError(f"Unexpected generated pack: {name}; no files installed.")
        # Original Extra menu pose, shared by both forms. Never shipped.
        with rom.open("rb") as source:
            source.seek(0xFE5C00)
            archive = source.read(10948)
        if hashlib.sha256(archive).hexdigest() != "bdfa27949c78e78ba3cebadc2f7838d45a1be2081e05af0f93e4a06103fa851a":
            raise RuntimeError("Unexpected original pose archive.")
        pose = archive[0x64:0x64 + 9700]
        if hashlib.sha256(pose).hexdigest() != "f5d6f2c8717942fea35172d95b1eb32632a7ad2a113213852d3d163533b583ea":
            raise RuntimeError("Unexpected result pose.")
        (packs / "sr_super_result_pose.bin").write_bytes(pose)
        # Derive the short optional transformation atlas from the same
        # verified private ROM; never bundle the generated asset in source.
        sys.path.insert(0,str(VENDOR.parent))
        from generate_transform_atlas import generate as generate_transform
        atlas=generate_transform(rom,VENDOR)
        if len(atlas)!=183320 or hashlib.sha256(atlas).hexdigest()!="861dcbd9d48c52d4c0f4b202dc55aea68fce8ba92bdf9295e4ad898759779860":
            raise RuntimeError("Unexpected native transformation atlas.")
        (packs / "sr_super_transform.bin").write_bytes(atlas)
        if out.exists():
            raise FileExistsError(out)
        packs.rename(out)
    print(f"Generated {len(PACKS)} verified private model packs and native result pose in {out}")

if __name__ == "__main__":
    main()
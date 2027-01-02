"""Pack the portable Windows ZIP (also used by RecompLauncher) from a reviewed launcher."""
import argparse
import hashlib
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile, ZipInfo

ROOT = Path(__file__).resolve().parents[1]
VERSION = "1.2.1"
NAME = f"SonicRushEncore-v{VERSION}-Windows-x64.zip"
# Explicit allowlist: no ROM, save, soundtrack, voice pack or extracted asset.
TEXT = ("recomplauncher.json", "LICENSE", "NOTICE.md", "SECURITY.md")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--launcher", required=True, type=Path)
    parser.add_argument("--launcher-sha", required=True)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    launcher = args.launcher.read_bytes()
    if hashlib.sha256(launcher).hexdigest() != args.launcher_sha.lower():
        raise SystemExit("Launcher does not match the reviewed artifact")
    target = args.output / NAME
    if target.exists():
        raise SystemExit("Output already exists; preserve the previous candidate")
    args.output.mkdir(parents=True, exist_ok=True)
    with ZipFile(target, "x") as archive:
        for name, data, method in [("SonicRushEncore.exe", launcher, ZIP_STORED),
                                   *((n, (ROOT / n).read_bytes(), ZIP_DEFLATED) for n in TEXT)]:
            info = ZipInfo(name, (2027, 1, 2, 0, 0, 0))
            info.external_attr = 0o644 << 16
            info.compress_type = method
            archive.writestr(info, data)
    print(f"{hashlib.sha256(target.read_bytes()).hexdigest()}  {NAME}")


if __name__ == "__main__":
    main()

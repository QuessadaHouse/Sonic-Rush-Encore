"""Compile the desktop wizard using an independently reviewed launcher file."""
import argparse
import hashlib
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--iscc", required=True, type=Path, help="Verified Inno Setup 6 compiler")
    parser.add_argument("--launcher", required=True, type=Path)
    parser.add_argument("--launcher-sha", required=True, help="Expected SHA-256 of the reviewed launcher")
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    launcher = args.launcher.resolve(strict=True)
    compiler = args.iscc.resolve(strict=True)
    if digest(launcher) != args.launcher_sha.lower():
        raise SystemExit("Launcher does not match the reviewed artifact")
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    setup = output / "SonicRushEncore-Setup-1.1.0.exe"
    if setup.exists():
        raise SystemExit("Output already exists; preserve the previous candidate")
    subprocess.run([str(compiler), f"/DSourceRoot={ROOT}", f"/DLauncherPath={launcher}",
                    f"/DOutputPath={output}", str(ROOT / "recomp/windows/installer/Encore.iss")],
                   cwd=ROOT, check=True)
    if not setup.is_file():
        raise SystemExit("Setup output is missing")
    print(f"Setup candidate: {setup}\nSHA-256: {digest(setup)}")


if __name__ == "__main__":
    main()

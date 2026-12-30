"""Validate a USA cartridge and generate game artwork on first launch."""
import hashlib
import os
from pathlib import Path
import sys
import tempfile

# The packaged runtime is verified byte for byte on every launch.
# Do not write Python bytecode into its immutable cache.
sys.dont_write_bytecode = True

if __package__:
    from .viewport_art import Rom, build
else:
    from viewport_art import Rom, build

USA_SHA256 = "9fb3c797f08fd69d7f52f1266d2f0ab6c37727a3b4e808910d5d5a9599b26986"
ROM_SIZE = 64 * 1024 * 1024


def verified_existing_rom(target):
    """Preserve an already-imported valid ROM, even if it cannot be overwritten."""
    try:
        with target.open("rb") as reader:
            data = reader.read(ROM_SIZE + 1)
    except FileNotFoundError:
        return False
    except OSError as error:
        raise OSError("Cannot read existing game.nds. Close the game and any program using it. "
                      "Your ROM and save have not been changed.") from error
    if len(data) != ROM_SIZE or hashlib.sha256(data).hexdigest() != USA_SHA256:
        raise ValueError("Existing game.nds is not the required unmodified USA revision 0 ROM. "
                         "It has not been changed. Back it up or choose a new installation folder; keep your save.")
    return True


def publish_windows_rom(staged, target):
    """Install only if absent; never replace an existing cartridge."""
    if verified_existing_rom(target):
        return
    try:
        if os.name == "nt":
            # On Windows rename fails if the destination exists.
            staged.rename(target)
        else:
            # Portable no-clobber behavior for tests on POSIX, same volume.
            os.link(staged, target)
            staged.unlink()
    except OSError as error:
        # A valid cartridge may have appeared concurrently. Reuse it, but
        # never overwrite or remove a destination (including an invalid one).
        if verified_existing_rom(target):
            return
        raise OSError("Cannot place game.nds in the installation folder. "
                      "Close Encore and any program using the ROM, or choose a writable folder. "
                      "Do not disable security protection or delete your save.") from error


def prepare(source, destination, windows=False):
    if source.stat().st_size != ROM_SIZE:
        raise ValueError("Choose a Sonic Rush USA revision 0 ROM (64 MiB).")
    destination.mkdir(parents=True, exist_ok=True)
    # Work on the same bytes we verify, and keep the previous import usable
    # if validation or artwork extraction fails.
    with tempfile.TemporaryDirectory(dir=destination) as temporary:
        work = Path(temporary)
        staged_rom = work / "game.nds"
        with source.open("rb") as reader, staged_rom.open("wb") as writer:
            data = reader.read(ROM_SIZE + 1)
            if hashlib.sha256(data).hexdigest() != USA_SHA256:
                raise ValueError("Choose an unmodified Sonic Rush USA revision 0 ROM.")
            writer.write(data)
        del data
        if windows:
            verified_existing_rom(destination / "game.nds")
        rom = Rom.load(staged_rom)
        art = work / "viewport-art.bin"
        font = work / "lcd-font.bin"
        art.write_bytes(build(rom, font))
        names = [art, font]
        if windows:
            if __package__:
                from .desktop.metadata import desktop_bars
            else:
                from desktop.metadata import desktop_bars
            bars = work / "desktop-bars.bin"
            bars.write_bytes(desktop_bars(rom))
            names.append(bars)
            if __package__:
                from .encore_assets import generate
            else:
                from encore_assets import generate
            generate(staged_rom, work)
            names.extend(x for x in work.iterdir() if x.suffix in {'.rum', '.bb'} or x.name=='language-bars.bin')
        for file in names:
            file.replace(destination / file.name)
        if windows:
            publish_windows_rom(staged_rom, destination / staged_rom.name)


if __name__ == "__main__":
    try:
        prepare(Path(sys.argv[1]), Path(sys.argv[2]), windows="--windows" in sys.argv[3:])
    except (ValueError, OSError) as error:
        sys.exit(str(error))

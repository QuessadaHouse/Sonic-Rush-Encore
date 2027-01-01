"""Build the Windows host from the generated, Android-patched USA runner."""
from pathlib import Path
import hashlib
import os
import shutil
import subprocess
import sys
sys.path.insert(0, str(Path(__file__).absolute().parent))
from gpu_sdk import prepare
from metadata import modes, desktop_bars
from optimize_banks import optimize

runtime_only = "--runtime-only" in sys.argv[1:]

root = Path("build/recomp").absolute()
assets = root / "assets"
if not runtime_only:
    with (assets / "game.nds").open("rb") as rom:
        if hashlib.file_digest(rom, "sha256").hexdigest() != "9fb3c797f08fd69d7f52f1266d2f0ab6c37727a3b4e808910d5d5a9599b26986":
            raise ValueError("Desktop requires the USA revision 0 ROM")
host = root / "host"
out = root / "desktop"
src = out / "nds/runner"
base = host / "nds/runner"
for folder in ["cmake", "external", "generated", "vendor", "bios", "recompiler", "runner"]:
    shutil.copytree(host / "nds" / folder, out / "nds" / folder, dirs_exist_ok=True)
# Android replaces GL buffer layouts and readback with GLES-specific code.
# Restore the pinned desktop sources while preserving the shared geometry hooks.
sys.path.insert(0, str(Path(__file__).absolute().parent.parent))
from banner_icon import banner_ico, read_banner
from compute import texture_handoff
if runtime_only:
    from public_icon import write_icon
    write_icon(out/"game.ico")
else:
    with (assets / "game.nds").open("rb") as rom:
        (out / "game.ico").write_bytes(banner_ico(*read_banner(rom)))
(out / "game.rc").write_text('1 ICON "game.ico"\n')
subprocess.run(["windres", "game.rc", "-O", "coff", "-o", "game-icon.obj"], cwd=out, check=True)
icon_object = f'"{out.as_posix()}/game-icon.obj"'

for name in ("PlatformOGL.h", "GPU3D_Compute.cpp", "GPU3D_TexcacheOpenGL.cpp"):
    path = src / "vendor/melonds" / name
    shutil.copyfile(path.with_suffix(".android-base"), path)
gpu = src / "src/gpu3d.cpp"
gpu.write_text(texture_handoff(gpu.with_suffix(".android-base").read_text(encoding="utf8")), encoding="utf8")
cmake = (base / "CMakeLists.txt").read_text()
if "add_library(nds_runner SHARED" not in cmake:
    raise ValueError("Generate the Android host and run port.py first")
(src / "CMakeLists.txt").write_text(cmake.replace("add_library(nds_runner SHARED", "add_executable(nds_runner"))
here = Path(__file__).absolute().parent
# Overlay Encore's maintained runner sources after upstream Android-to-desktop conversion.
overrides = here.parent / "runner-overrides"
for source in sorted(overrides.rglob("*")):
    if source.is_file():
        target = src / source.relative_to(overrides)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, target)
# Android keeps the generated banks; the desktop compiles an equivalent, denser set.
banks = out / "title-banks"
optimize(host / "title-banks", banks)
# The renderer and ROM-derived bar sheet must use the same indices.
(out/"resolutions.inc").write_text("".join(f"{{{w},{h}}},\n" for w,h in modes))
sdl = prepare(out, here)
(src / "Rush05Runner.cmake").write_text(f"""
# Keep the upstream interactive SDL frontend disabled. Only ComputeHost needs SDL.
set_property(SOURCE src/frontend.cpp APPEND PROPERTY COMPILE_OPTIONS "-UNDS_HAVE_SDL3")
set_property(SOURCE vendor/melonds/GPU3D.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "{root.as_posix()}/shaders")
target_sources(nds_runner PRIVATE {icon_object} src/sonic_diag_log.cpp "{here.as_posix()}/windows.cpp")
target_include_directories(nds_runner PRIVATE "{out.as_posix()}" "{sdl.as_posix()}/include" "{here.parent.as_posix()}")
target_link_libraries(nds_runner PRIVATE synchronization winmm gdi32 user32 xinput9_1_0 d3d11 dxgi ole32 uuid "{sdl.as_posix()}/lib/libSDL3.dll.a")
target_compile_definitions(nds_runner PRIVATE NOMINMAX ENCORE_PRIVATE_HOVER_OFFSCREEN ENCORE_PRIVATE_HOVER_PRESENT_VERIFIED ENCORE_QA_MANUAL_ELIGIBILITY=1)
# ENCORE_QA_MANUAL_ELIGIBILITY must cover windows.cpp as well as tier3.cpp: the
# launcher reports a completed save through it. Without it Super never starts.
# Super Forms: shared eligibility and skin headers live beside recomp/.
target_include_directories(nds_runner PRIVATE "{here.parent.parent.as_posix()}/manual-header" "{here.parent.parent.as_posix()}/mod-header" "{here.parent.as_posix()}/desktop")
set_property(SOURCE src/tier3.cpp APPEND PROPERTY COMPILE_DEFINITIONS ENCORE_QA_BOSS_DIRECT_MANUAL=1)
target_link_options(nds_runner PRIVATE -mwindows -static -Wl,--stack,16777216)
""")
compiler = out / "shaders.exe"
subprocess.run(["g++", here/"shaders.cpp", "-o", compiler, "-ld3dcompiler_47"], check=True)
subprocess.run([compiler, out/"display.inc"], check=True)
# A static x64 image under 2 GB needs no .refptr indirection for its globals.
# Only the runner is C++, so LTO never includes the generated C banks.
flags = dict(CMAKE_BUILD_TYPE="Release", NDS_BOOTSTRAP_FIRMWARE="ON",
             NDS_ENABLE_COMPUTE_RENDERER="ON", NDS_SDL_BACKEND="SDL3", SDL3_DIR=sdl/"lib/cmake/SDL3",
             NDSRECOMP_COMPILE_JOBS=min(6, int(os.environ.get("RUSH_JOBS", "4"))), NDSRECOMP_COMPILER_CACHE="OFF", CMAKE_POLICY_VERSION_MINIMUM="3.5",
             CMAKE_C_FLAGS_RELEASE="-O2 -DNDEBUG -march=x86-64 -mtune=generic -mcmodel=small",
             CMAKE_CXX_FLAGS_RELEASE=f"-O3 -DNDEBUG -march=x86-64 -mtune=generic -mcmodel=small -flto={int(os.environ.get('RUSH_JOBS', '2'))} -ffat-lto-objects", NDSRECOMP_TOMLPP_HEADER=root/"deps/toml.hpp",
             NDS_RECOMP_UI_ROOT=host/"ui", NDS_TITLE_BANK_DIR=banks,
             NDS_TITLE_ROM_SHA1="bc617530bb9b6e4179f2e54d7816c38676812dde", NDS_TITLE_VERSION="rush05-recomp")
# Optional profile-guided build, in this same folder: RUSH_PGO=generate, play the
# training scenes with the instrumented runner (--bench), then RUSH_PGO=use.
# Guest code stays untouched; only the runner's own layout and inlining change.
pgo = os.environ.get("RUSH_PGO", "").upper()
if pgo:
    if pgo not in ("GENERATE", "USE"):
        raise ValueError("RUSH_PGO must be generate or use")
    flags.update(NDS_PGO_MODE=pgo, NDS_PGO_PARTIAL_TRAINING="ON")
    flags["CMAKE_CXX_FLAGS_RELEASE"] += " -Wno-error=coverage-mismatch -Wno-coverage-mismatch"
subprocess.run(["cmake","-G","Ninja","-S",src,"-B",out,*[f"-D{k}={str(v).replace(chr(92),'/')}" for k,v in flags.items()]],check=True)
subprocess.run(["ninja","-C",out,"-j" + os.environ.get("RUSH_JOBS","16"),"nds_runner"],check=True)
play = Path(os.environ.get("RUSH_PLAY_DIR", out / "play"))
play.mkdir(exist_ok=True)
shutil.copy2(out / "nds_runner.exe", play / "SonicRushEncore.exe")
shutil.copy2(sdl/"bin/SDL3.dll",play)
shutil.copy2(sdl.parent/"LICENSE.txt",play/"SDL3-LICENSE.txt")
if runtime_only:
    shutil.copy2(Path(os.environ.get("RUSH_GAME_CONFIG", "../rush05-review/config/game.toml")), play/"game.toml")
    print("ROM picker runtime:", play)
    sys.exit(0)
for name in ["game.toml", "game.nds", "viewport-art.bin", "lcd-font.bin"]:
    shutil.copy2(root / "assets" / name, play / name)
sys.path.insert(0, str(here.parent))
from viewport_art import Rom
rom = Rom.load(assets/"game.nds")
(play/"desktop-bars.bin").write_bytes(desktop_bars(rom))
print("Private development build:", play)

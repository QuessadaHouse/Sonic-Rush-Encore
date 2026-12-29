# Build and verify Encore on Windows

> The withdrawn beta must not be redistributed. See the current [security status](SECURITY.md).

## Prerequisites

- Windows x64, Python 3.11 or later, Git, and a MinGW toolchain containing CMake, Ninja, GCC/G++ and windres.
- Your own verified Sonic Rush (USA) revision 0 cartridge dump (64 MiB). The SHA-256 is documented in the README and validated by the build driver.
- Read [NOTICE.md](NOTICE.md) and the pinned dependency license notices.

From the Encore checkout root:

```powershell
python tools/build_windows.py "C:\path\to\your-copy.nds" --toolchain "C:\path\to\mingw" --jobs 4
```

The build driver downloads or reuses hash-verified pinned dependencies, recompiles the title banks from the supplied ROM, prepares the upstream host, applies the Encore runner sources and compiles the Windows runtime. It packages the ROM picker and audits its exact contents. No prebuilt objects from the previous installation are required. You may pass `--cache <verified-archive-cache>` to reuse dependency archives; this does not reuse game code or binaries. `--resume-ported` is only for resuming an already generated host whose title-bank digest is checked against the approved baseline.

Output: `build/recomp/rom-picker/SonicRushEncore.exe`. Keep generated files out of Git. Run `python recomp/audit_picker.py windows` to repeat the binary/payload audit.

To smoke-test a newly built package in a fresh private directory:

```powershell
python tools/test_installer.py "C:\path\to\your-copy.nds" build/recomp/rom-picker/SonicRushEncore.exe qa-local/clean-test
```

The optional `--approved` parameter is for maintainer regression comparisons with the prior local installation only. Never publish the QA folder or local cartridge. The installer requires the ROM first; after that, the optional `--import-cd` mode imports only validated tracks from your own album using a local FFmpeg executable.

Windows is the initial release target. The inherited Android build code is not certified for Encore and must not be distributed as an Encore Android release without separate work. The historical [TESTING.md](TESTING.md) describes the Rescreened upstream workflow; this document describes Encore's Windows workflow.

## Standard Windows Setup

Use the Inno Setup 6 compiler and the audited launcher from the Windows build. See `tools/build_setup.py --help` for the exact packaging arguments, including the launcher SHA-256. The setup wizard includes the installation directory, cartridge selection, shortcuts and uninstaller. Keep all generated installers out of Git.

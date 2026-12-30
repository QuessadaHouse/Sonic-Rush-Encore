# Changelog

## v1.0.1 - Windows launcher hotfix

- Prevent Python bytecode cache creation during local ROM and CD-audio import, which could cause an integrity error on relaunch.
- New runtime fingerprint keeps the previous cache separate; no saves are removed.
- Retain strict runtime integrity verification.

## v1.0.0-beta.1 – first public Windows beta (2026-12-29)

- Independent name, launcher and icon; upstream Rescreened authorship and history retained.
- Original six localizations selectable, plus Brazilian Portuguese dialogue and interface.
- Contextual single-screen camera, map/HUD refinements and cutscene frame-pacing fixes.
- Controller/mouse Special Stages, adjusted action prompts, retry.
- Optional locally imported CD audio with verified cue mapping and DS fallback.
- ROM-picker package, local asset reconstruction, reproducible source build and strict distribution audit.

Known limitations: a visual stretch during the glider landing transition in Altitude Limit, and compatibility beyond the tested Windows x64 system has not yet been certified.

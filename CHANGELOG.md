# Changelog

## v1.1.1 - Extra Zone and boss screen hotfix

- Follow the native Extra Zone battle screen rather than retaining the previous DS screen during the character handoff.
- Extend the Extra Zone arena and follow the boss during the vertical transition; adapt the HUD, ring visibility, team attack, results and farewell to the expanded view.
- Protect regular boss battles from selecting their status LCD when the native status panel can be identified unambiguously.
- Optional Japanese ROM page in the Windows installer: import original Japanese voice samples during setup or skip and retain your existing voice settings.
- Preserve manual screen selection, original gameplay, and existing saves. No new super-form or mod features are included.
- Clarify the AI-assisted development credit for Encore itself.

## v1.1.0 - Japanese voices, controls and performance

- Optional Japanese voices imported locally from a verified Japanese cartridge dump, independently of game text language and soundtrack.
- Remappable keyboard and controller buttons through Options or F1, with saved bindings, reset and cancel.
- SDL3 Gamepad fallback for mapped non-XInput controllers; existing XInput path retained. Special Stage prompts reflect configured bindings.
- Redraw Special Stage intro labels at the final screen grid in all seven languages to prevent downscaling artifacts; keep the native panel, blink, title and character artwork.
- Optimized Windows CPU emulation/rendering work, without reducing resolution, features, audio or visuals. Across 39 paired instrumented cases the measured CPU work reductions ranged from 9% to 34%; in one local Windows two-logical-CPU simulation, the measured route improved from 47.88 to 59.69 FPS. These are sample-based, hardware-specific results, not a general minimum-spec or universal 60 FPS claim.
- Optional Hardware (default) or Software 3D renderer, localized in seven languages and persistent independently from display settings. Software mode performance and visual differences may vary; Windows low-end-device performance is not yet certified.
- Optional rate-limited stable release notifications, with opt-out and no automatic downloads or installs.
- Retain the strict runtime cache verification and the 1.0.1 relaunch fix; fix a Windows import failure when a valid installed cartridge is read-only, preserving it and rejecting invalid existing cartridges without overwrite.
- No ROM, extracted voice samples or commercial music included.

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

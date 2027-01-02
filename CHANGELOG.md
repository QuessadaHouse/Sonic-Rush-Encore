# Changelog

## v1.2.1 - boss screen, Special Stage mouse and air moves hotfix

- Fixed the second DS screen (black screen with the rotating logo) that could appear after leaving a boss fight and entering a boss again.
- Fixed the same black/loading screen at the start of the Extra Zone / Last Act. The story scene was playing on the hidden screen.
- Fixed mouse and touch input in Special Stages with Vulkan and Direct3D 12.
- Stomp, Homing Rush and Air Boost now respond after springs, ramps and in free fall, where they were blocked before. After a spring, A with no target keeps the original trick.
- Restart is now available in the seven zone boss fights when the optional Restart setting is on. It does not cost a life. The Extra Zone is not included.
- Portable Windows ZIP with RecompLauncher support. Encore's own update notice stays off when it is started from RecompLauncher.
- All features, settings and saves from v1.2.0 are kept.

Measured on Ryzen 5 5600G / RTX 2060 SUPER, Hardware 1x, 1080p: 7.72 ms of active work per frame versus 7.66 ms in v1.2.0, both at 60 FPS in 12 runs each. This is a correction release, not a performance one.

## v1.2.0 - public preview

- Optional 1x-4x internal 3D resolution, Low Spec mode and an in-game graphics detector. Low Spec may reduce displayed frames without intentionally slowing simulation or audio.
- Performance: the independently audited PGO candidate averaged 7.22 ms active work/frame versus 9.90 ms for the instrumented 1.1.1 build across 29 fixed routes on Ryzen 5 5600G / RTX 2060 SUPER. No frames exceeded 25 ms in those runs; this is not a universal FPS guarantee. The exact final Windows build must be benchmarked separately.
- Shader caching and cleanup address boss 2 stalls and memory growth; safe graphics fallback after a video failure.
- English (Japanese Script) option; optional Japanese voice import stays separate from text.
- Optional quality-of-life features: Air Boost, Homing Rush, Stomp (Down+A), restart act, and unlockable Super Sonic / Burning Blaze. Original and Encore presets are selectable; gameplay features can be changed individually. The maintainer manually tested both Super Sonic and Burning Blaze in the private Windows build; transformation worked in ordinary acts and the supported regular bosses. See known issues below.
- Local skin mod manager, expanded Extra Zone presentation, version label, revised setup and optional CD audio import.
- Hardware 1x/2x and Software 1x passed on the audited PC. 3x/4x may miss frame deadlines. Intel HD, AMD GPUs and Steam Deck have not yet been validated on real hardware. No minimum specification is certified.
- No ROMs, saves, extracted voice samples or commercial music are distributed.

### Known issues / limitations

- Mirage Road (Boss 3): Super Forms may be unavailable; this encounter relies on its special native damage mechanic. Complete it using the original mechanics.
- (Fixed in v1.2.1) Last Act / Extra Zone: the incorrect secondary-screen or status-panel view can still occur intermittently despite earlier camera fixes. If it occurs, try backing out and re-entering the encounter and report the route, character and screenshot. This is not a guaranteed workaround.
- 3x and 4x rendering can cause slowdown on some systems. Use Detect Best Settings, 1x/2x, or Low Spec if needed. Intel HD, AMD and Steam Deck have not been validated on real hardware.
- CD Audio supports eleven individually mapped cues; the original DS music plays elsewhere. The Mod Manager supports cosmetic palette skins only.
- Maintainer manual QA: Super Sonic, Burning Blaze, QoL, retry/restart, mouse in Special Stages and apparent smooth performance were reported working; this is not universal hardware certification.

## v1.1.1 - Extra Zone and boss screen hotfix

- Expanded Extra Zone widescreen, dynamic battle-screen selection and HUD, rings, team attack, results and farewell presentation.
- Preventive safeguards against the secondary DS status screen during regular boss encounters; manual layouts remain unchanged.
- Optional Japan ROM selection after verified USA ROM in the installer, preserving prior preferences when skipped.
- No experimental super forms or mods in this hotfix.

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

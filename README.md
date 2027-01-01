<p align="center"><img src="assets/sonic-rush-encore-icon.png" alt="Encore icon" width="96"></p>

# Sonic Rush Encore

Sonic Rush Encore is a native PC port (recompilation) of Sonic Rush (2005) for the Nintendo DS, based on Sonic Rush Rescreened.

**An independent fan-made enhancement fork of Sonic Rush Rescreened.** Built by Quessada House, based on [Sonic Rush Rescreened v0.9.2 beta](https://github.com/lachateauquay/Sonic-Rush-Rescreened) by laChateauQuay. Encore has its own direction and is not a replacement for Rescreened.

> **Security notice:** The withdrawn beta installer was flagged by Microsoft Defender. The new 1.0 Windows installer was built separately, tested by the maintainer and scanned without a new detection. No antivirus vendor has confirmed the earlier alert was a false positive. Do not run the withdrawn beta or disable security protections. See [SECURITY.md](SECURITY.md).

**Community / Comunidade:** [Join Quessada House on Discord](https://discord.gg/WtcTfzYFkU) for downloads, installation help and feedback.

## What's new

- Eight selectable text options: English, Japanese, French, German, Italian, Spanish, Brazilian Portuguese, and English (Japanese Script), translated from Japanese by Windii Gaylord. Voice selection stays independent.
- Brazilian Portuguese dialogue, menus, stage selection and results; restored language selection for the original localized versions.
- Contextual camera adaptations to make hazards, routes and movement originally split across two screens readable on one display.
- Special Stages playable with controller or mouse, adjusted action prompts and retry support.
- Optional locally imported CD-quality soundtrack for verified cues; original Nintendo DS soundtrack remains available and is the default.
- Frame-pacing, cutscene audio and visual fixes.
- Customizable keyboard/controller bindings and optional locally imported Japanese voices, separate from the text language.

## How to play (Windows)

1. Download the current Windows setup from the [Releases page](https://github.com/QuessadaHouse/Sonic-Rush-Encore/releases).
2. Open the setup wizard, choose your installation directory and optionally select your cartridge dump.
3. Supply **your own unmodified Sonic Rush (USA) revision 0 Nintendo DS cartridge dump** during setup or on first launch. This verified ROM contains all six original languages. Encore prepares the artwork and applies localization patches locally, without modifying your original ROM file.
4. Adjust language, voice language, controls, camera and soundtrack in the game's options. Back up your save before changing builds.

Supported cartridge: 64 MiB (67,108,864 bytes), CRC32 `3D630830`, SHA-256 `9fb3c797f08fd69d7f52f1266d2f0ab6c37727a3b4e808910d5d5a9599b26986`.

### Optional CD audio

The installer does not contain commercial music. To use an album you already own, run `SonicRushEncore.exe --import-cd` after the first ROM import. Select the local album FLAC folder and your local FFmpeg executable. The importer validates the supported tracks; missing or mismatched tracks continue using DS audio. Only the verified cues are currently supported.

The importer expects these exact filenames in your own local FLAC directory (no online music download):
- 10. What U Need is Remix.flac
- 14. Ska Cha Cha.flac
- 15. Ska Cha Cha (Blazy Mix).flac
- 17. Ethno Circus.flac
- 18. Ethno Circus (Blazy Mix).flac
- 23. Back 2 Back (Blazy Mix).flac
- 26. Jeh Jeh Rocket.flac
- 27. Jeh Jeh Rocket (Blazy Mix).flac
- 30. Get Edgy (Blazy Mix).flac
- 32. What U Need.flac
- 33. What U Need (Blazy Mix).flac

Use **Options > Soundtrack > CD Audio**, confirm and restart. Switch back to Vanilla to use the original DS soundtrack. If a filename, decoded PCM size or verified hash does not match, the original game audio remains. The eleven verified cues above do not replace every track.


## Português (Brasil)

Encore é um fork independente do Sonic Rush Rescreened. O instalador exige a ROM original **Sonic Rush (USA) revision 0**, gera os arquivos localmente e preserva o dump fornecido. São sete idiomas, incluindo tradução PT-BR dos diálogos e menus, câmera adaptativa, Special Stages no controle ou mouse, retry e opção de importar sua própria trilha de CD. Não distribuímos ROM, saves ou músicas comerciais.

## Build from source

See [BUILD-ENCORE.md](BUILD-ENCORE.md) for the tested Windows build and package audit workflow. The pre-release build requires a locally supplied cartridge and pinned open-source dependencies; generated banks, private test data and binaries are excluded from Git.

## Credits and license

- Original game: SEGA, Sonic Team and Dimps.
- Original PC/Android port, single-screen foundation and upstream work: **laChateauQuay / Sonic Rush Rescreened**.
- English (Japanese Script): translated from Japanese by **Windii Gaylord** ([YouTube](https://www.youtube.com/@WindiiGitlord), [blog](https://browniehideout.wordpress.com)).
- Encore additions: **Wesley Quessada / Quessada House**, fan translation, localization, adaptations, implementation and testing.
- **AI disclosure:** Sonic Rush Encore is an AI-assisted adaptation. AI tools were used for development, debugging and testing assistance, under the direction and review of Wesley Quessada.
- Encore is free. If you want to support Wesley as a creator and his free projects, [Quessada House on Ko-fi](https://ko-fi.com/quessadahouse) is entirely optional; no payment, account or Discord membership is required to play.
- On the first launch of a fresh installation, choose Original or Encore, then choose text and voice languages independently. Both start at native 1x internal resolution; Original disables Quality of Life options, while Encore enables verified optional features. Super Forms still require legitimate Extra Zone completion. Existing saves and preferences are not replaced, and settings can be changed later.
- Other upstream contributors and libraries: see [NOTICE.md](NOTICE.md).

GPL-covered source remains **GPL-3.0-or-later**. See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md) for upstream dependency terms. This unofficial fan project is unaffiliated with SEGA. No original ROM, commercial soundtrack, extracted game asset package, save or proprietary game data archive is included.

## Feedback

Use [GitHub Issues](https://github.com/QuessadaHouse/Sonic-Rush-Encore/issues). Include the Encore version, operating system, hardware, language, zone/act, what happened, and reproducible steps. Do not upload ROMs, saves containing personal information, commercial audio or private credentials.


## Controls (Windows)

Open **Options > Controls** or press **F1**. Set each game action to a keyboard key and controller button, then save the bindings. Reset Defaults restores the original controls; Cancel discards changes. Left stick movement, trigger/stick-click camera shortcuts and F1-F4 remain fixed.

Xbox-compatible controllers continue using XInput. SDL3 Gamepad is available as a fallback for other mapped controllers, with physical button labels in controller-assisted Special Stages. Native DualShock USB/Bluetooth compatibility awaits physical-device testing.

### Optional Japanese voices (Windows)

Import your own unmodified Sonic Rush USA revision 0 cartridge first, then
use **Import Japanese Voices** from the Start menu (or run
`SonicRushEncore.exe --import-jp-voices`) and select your own original
Japanese-region cartridge dump. The local importer validates both complete
ROM hashes and all mapped voice samples. Only the locally generated voice
overlay is stored in the installation directory. Select **Voice Language**
in the game options, choose English or Japanese, and press A to restart.
Text language, music options, original cartridge, and save remain separate.
No ROM, voices, or music are distributed by this source change.

Existing 1.1 Japanese voice packs remain compatible and keep all 424 original imported references. To include the additional regional title cue, use Import Japanese Voices again with your own original Japanese ROM. If you no longer have that ROM, your old pack still works; the title cue remains the USA version. Text language and soundtrack options remain independent.


### Release notifications (Windows)

By default Encore checks the public official GitHub releases/latest endpoint
at most once per 24 hours while playing. It checks only stable version tags and
notifies you after closing the game, so the check cannot hold up startup or
steal gameplay focus. You choose whether to open the official Releases page;
nothing is downloaded, installed or executed automatically. Offline play
continues normally. Use **Update Notifications** in the Start menu or run
SonicRushEncore.exe --update-settings to enable or disable checks. For a
portable installation you can also use --updates-off or --updates-on.
The preference and check timestamps are local; no telemetry, account, ROM, save,
or device identifier is sent. The Nintendo DS runtime network mode is unchanged.


### 3D renderer (Windows)

Hardware remains the default. In Options > Display > 3D Renderer, select
Hardware or Software and press A to confirm/restart. Software is an
alternative for machines where GPU support or performance is limited, not a
promise of higher FPS on all PCs. Driver fallback and rendering precision can
differ. Short local route checks found equal PCM and RAM state, 34/34 unchanged
Hardware screenshots, and limited Software rendering differences (up to
8.6% of pixels in one boss screenshot); those checks do not certify every
scene, and Windows hardware-specific FPS was not measured.

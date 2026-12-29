<p align="center"><img src="assets/sonic-rush-encore-icon.png" alt="Encore icon" width="96"></p>

# Sonic Rush Encore

**An independent fan-made enhancement fork of Sonic Rush Rescreened.** Built by Quessada House, based on [Sonic Rush Rescreened v0.9.2 beta](https://github.com/lachateauquay/Sonic-Rush-Rescreened) by laChateauQuay. Encore has its own direction and is not a replacement for Rescreened.

> **Security notice — source review only.** The Windows installer for `v1.0.0-beta.1` was flagged by Microsoft Defender as `Trojan:Win32/Wacatac.B!ml`. We suspect a false positive, but no independent verdict has confirmed it. The installer has been withdrawn; do not execute previously downloaded copies, bypass security controls, or build and run this version while the investigation is pending. The source is retained for transparent review. See [SECURITY.md](SECURITY.md) and the [release notice](https://github.com/QuessadaHouse/Sonic-Rush-Encore/releases/tag/v1.0.0-beta.1).
>
> **Aviso de segurança — apenas código-fonte para revisão.** O instalador da versão `v1.0.0-beta.1` foi detectado pelo Microsoft Defender como `Trojan:Win32/Wacatac.B!ml`. Suspeitamos de um falso positivo, mas isso ainda não foi confirmado. O download foi suspenso. Não execute cópias anteriores, desative proteções ou compile e execute esta versão enquanto a investigação está pendente. Consulte [SECURITY.md](SECURITY.md).

## What's new

- Seven selectable languages: English, Japanese, French, German, Italian, Spanish, and Brazilian Portuguese.
- Brazilian Portuguese dialogue, menus, stage selection and results; restored language selection for the original localized versions.
- Contextual camera adaptations to make hazards, routes and movement originally split across two screens readable on one display.
- Special Stages playable with controller or mouse, adjusted action prompts and retry support.
- Optional locally imported CD-quality soundtrack for verified cues; original Nintendo DS soundtrack remains available and is the default.
- Frame-pacing, cutscene audio and visual fixes.

## How to play (Windows — download suspended)

1. Wait until the security investigation is complete and a verified installer is made available on the [official Releases page](https://github.com/QuessadaHouse/Sonic-Rush-Encore/releases).
2. Put it in a new writable folder separate from your Rescreened installation.
3. Open it and select **your own unmodified Sonic Rush (USA) revision 0 Nintendo DS cartridge dump**. The verified ROM contains all six original languages. Encore prepares the artwork and applies localization patches locally, without modifying your original ROM file.
4. Later launches use the locally imported cartridge. Adjust language, camera and soundtrack in the game's options. Back up `rush.sav` before changing builds.

Supported cartridge: 64 MiB (67,108,864 bytes), CRC32 `3D630830`, SHA-256 `9fb3c797f08fd69d7f52f1266d2f0ab6c37727a3b4e808910d5d5a9599b26986`.

### Optional CD audio

The installer does not contain commercial music. To use an album you already own, run `SonicRushEncore.exe --import-cd` after the first ROM import. Select the local album FLAC folder and your local FFmpeg executable. The importer validates the supported tracks; missing or mismatched tracks continue using DS audio. Only the verified cues are currently supported.

## Português (Brasil)

Encore é um fork independente do Sonic Rush Rescreened. O instalador exige a ROM original **Sonic Rush (USA) revision 0**, gera os arquivos localmente e preserva o dump fornecido. São sete idiomas, incluindo tradução PT-BR dos diálogos e menus, câmera adaptativa, Special Stages no controle ou mouse, retry e opção de importar sua própria trilha de CD. Não distribuímos ROM, saves ou músicas comerciais.

## Build from source

See [BUILD-ENCORE.md](BUILD-ENCORE.md) for the tested Windows build and package audit workflow. The pre-release build requires a locally supplied cartridge and pinned open-source dependencies; generated banks, private test data and binaries are excluded from Git.

## Credits and license

- Original game: SEGA, Sonic Team and Dimps.
- Original PC/Android port, single-screen foundation and upstream work: **laChateauQuay / Sonic Rush Rescreened**.
- Encore additions: **Wesley Quessada / Quessada House**, fan translation, localization, adaptations, implementation and testing.
- Other upstream contributors and libraries: see [NOTICE.md](NOTICE.md).

GPL-covered source remains **GPL-3.0-or-later**. See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md) for upstream dependency terms. This unofficial fan project is unaffiliated with SEGA. No original ROM, commercial soundtrack, extracted game asset package, save or proprietary game data archive is included.

## Feedback

Use [GitHub Issues](https://github.com/QuessadaHouse/Sonic-Rush-Encore/issues). Include the Encore version, operating system, hardware, language, zone/act, what happened, and reproducible steps. Do not upload ROMs, saves containing personal information, commercial audio or private credentials.

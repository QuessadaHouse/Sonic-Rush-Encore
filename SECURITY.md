# Security status / Situação de segurança

**Release status: 1.0.0 candidate independently rebuilt, scanned and tested by the maintainer. The earlier beta remains withdrawn.**

## Incident: v1.0.0-beta.1 (29 December 2026)

- Artifact: `SonicRushEncore.exe` (Windows ROM import / launcher).
- Microsoft Defender Antivirus detection: `Trojan:Win32/Wacatac.B!ml`.
- SHA-256 of the withdrawn artifact: `3280a929950b59159d9697c339ef27f553e332f3af6fa839a3b86b13ceecc755`.
- Status: suspected false positive; earlier artifact withdrawn. No vendor determination has been received. Functional tests and package content checks do not certify malware safety.

Do not run the withdrawn executable, restore quarantined copies, disable antivirus, or create exclusions. Source availability is not an assurance of safety. There are no ROMs, commercial music, private saves or release executables in this repository.

## Source review findings (29 December 2026)

- Eight locally cached dependency files match the project's pinned SHA-256 values: Python, the upstream source archive, ndsrecomp, arm-recomp-core, recomp-ui, toml++, SDL3, and DXC. This verifies consistency against the pins, not an independent endorsement by each publisher.
- The 102 selected SDK files already extracted from the SDL3 and DXC archives also matched their archived bytes (no mismatch or missing file in that selection).
- The ROM importer now checks its embedded runtime fingerprint, verifies the cache against the embedded archive before starting child processes, and rejects missing, altered, substituted, unexpected, or redirected files. Text-fixture tests passed eight checks including malformed paths and modified files.
- The SDK cache now compares extracted files with the verified archives before compiler tools are used. Two text-fixture regression tests passed. Python source syntax checked.
- A targeted Defender scan of the Encore folder completed at 16:59 with no new Wacatac detection; the withdrawn installer was no longer present. The user reported other antivirus scans also found no threats. The earlier whole-device scan was interrupted; these results do not validate the withdrawn artifact.
## Version 1.0.0 (29 December 2026)

- A new candidate was rebuilt using the verified dependencies and the hardened ROM importer. The maintainer reported successful testing on another PC with no antivirus alert.
- The conventional branded Windows installation wizard was built from the matching launcher and scanned locally without a new Defender detection. The maintainer confirmed the new setup worked successfully.
- Setup SHA-256: `ceb81bbd72c9655a556e506a2f19b703fe674365d4ccc1a38aa6adcfd847de2c`.
- Publisher metadata is not a digital signature. These checks are not a guarantee of malware safety or a vendor determination about the withdrawn beta. If any protection flags the current artifact, stop and report the exact hash and detection.

## Before executable distribution resumes

1. Complete device remediation and review the installer, source changes, third-party dependencies and package manifest.
2. Verify provenance using pinned dependency integrity checks, a clean build environment and a recorded artifact SHA-256. Review and test any genuinely necessary security fixes.
3. If the exact artifact is still detected, request review through the [Microsoft Security Intelligence submission portal](https://www.microsoft.com/en-us/wdsi/filesubmission) or official support. Do not claim a vendor-confirmed false positive without a determination.
4. Test the verified candidate with normal security protections in an isolated environment before publishing. Document the evidence, remaining limitations, and new artifact hash. Consider trusted code signing for future releases, which is a separate publisher-identity mechanism.

Please report security concerns through GitHub's private vulnerability reporting if available, or an issue containing only the affected version, detection name, file hash and reproducible details. Do not attach suspicious executables, commercial game assets, personal information or credentials to public issues.

## Português (Brasil)

A versão 1.0.0 foi recompilada, escaneada e testada pelo responsável pelo projeto. O instalador beta anterior permanece retirado. A suspeita de falso positivo do beta não foi confirmada oficialmente. Não execute a versão antiga, não recupere arquivos em quarentena e não desative a proteção. Se houver novo alerta, interrompa a instalação e informe a versão, a detecção e o hash do arquivo.

## Optional release notifications (Windows)

The launcher may make one direct HTTPS GET to the public GitHub stable-release
metadata endpoint for QuessadaHouse/Sonic-Rush-Encore per 24 hours. Requests are
bounded in time and size, do not follow redirects, and use no credentials,
cookies, proxy authentication, account or persistent device identifier.
No ROM, save data, controls, audio or paths are transmitted. The returned
version is parsed; remote-provided URLs and other data are not used.
Notifications only open the fixed project Releases page after explicit user
consent. There is no automatic download, installation or execution. Turn off
checks in Update Notifications or with --updates-off. No networking change is
made to the Nintendo DS runtime.

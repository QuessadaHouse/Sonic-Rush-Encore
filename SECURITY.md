# Security status / Situação de segurança

**Release status: source review only. Windows executable distribution is suspended.**

## Incident: v1.0.0-beta.1 (29 December 2026)

- Artifact: `SonicRushEncore.exe` (Windows ROM import / launcher).
- Microsoft Defender Antivirus detection: `Trojan:Win32/Wacatac.B!ml`.
- SHA-256 of the withdrawn artifact: `3280a929950b59159d9697c339ef27f553e332f3af6fa839a3b86b13ceecc755`.
- Status: suspected false positive; investigation ongoing. No vendor determination has been received. Functional tests and package content checks do not certify malware safety.

Do not run the withdrawn executable, restore quarantined copies, disable antivirus, create exclusions, or build and run this version while the review is pending. Source availability is intended for inspection, not a replacement download or an assurance of safety. There are no ROMs, commercial music, private saves or release executables in this repository.

## Source review findings (29 December 2026)

- Eight locally cached dependency files match the project's pinned SHA-256 values: Python, the upstream source archive, ndsrecomp, arm-recomp-core, recomp-ui, toml++, SDL3, and DXC. This verifies consistency against the pins, not an independent endorsement by each publisher.
- The 102 selected SDK files already extracted from the SDL3 and DXC archives also matched their archived bytes (no mismatch or missing file in that selection).
- The ROM importer now checks its embedded runtime fingerprint, verifies the cache against the embedded archive before starting child processes, and rejects missing, altered, substituted, unexpected, or redirected files. Text-fixture tests passed eight checks including malformed paths and modified files.
- The SDK cache now compares extracted files with the verified archives before compiler tools are used. Two text-fixture regression tests passed. Python source syntax checked.
- A targeted Defender scan of the Encore folder completed at 16:59 with no new Wacatac detection; the withdrawn installer was no longer present. The user reported other antivirus scans also found no threats. The earlier whole-device scan was interrupted; these results do not validate the withdrawn artifact.
- No new installer has been built or run as part of this source review. The security status remains pending a verified candidate. Publisher metadata is not a digital signature.

## Before executable distribution resumes

1. Complete device remediation and review the installer, source changes, third-party dependencies and package manifest.
2. Verify provenance using pinned dependency integrity checks, a clean build environment and a recorded artifact SHA-256. Review and test any genuinely necessary security fixes.
3. If the exact artifact is still detected, request review through the [Microsoft Security Intelligence submission portal](https://www.microsoft.com/en-us/wdsi/filesubmission) or official support. Do not claim a vendor-confirmed false positive without a determination.
4. Test the verified candidate with normal security protections in an isolated environment before publishing. Document the evidence, remaining limitations, and new artifact hash. Consider trusted code signing for future releases, which is a separate publisher-identity mechanism.

Please report security concerns through GitHub's private vulnerability reporting if available, or an issue containing only the affected version, detection name, file hash and reproducible details. Do not attach suspicious executables, commercial game assets, personal information or credentials to public issues.

## Português (Brasil)

A distribuição do executável Windows permanece suspensa. Há suspeita de falso positivo, mas ainda não existe confirmação oficial. O código-fonte é apresentado para revisão técnica. Não execute o instalador anterior, não recupere arquivos em quarentena, não desative o antivírus e não compile e execute esta versão até concluir a investigação. A nova distribuição depende de auditoria de procedência, avaliação da detecção e validação em ambiente isolado, com a proteção normal habilitada.

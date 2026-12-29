# Security status / Situação de segurança

**Release status: source review only. Windows executable distribution is suspended.**

## Incident: v1.0.0-beta.1 (29 December 2026)

- Artifact: `SonicRushEncore.exe` (Windows ROM import / launcher).
- Microsoft Defender Antivirus detection: `Trojan:Win32/Wacatac.B!ml`.
- SHA-256 of the withdrawn artifact: `3280a929950b59159d9697c339ef27f553e332f3af6fa839a3b86b13ceecc755`.
- Status: suspected false positive; investigation ongoing. No vendor determination has been received. Functional tests and package content checks do not certify malware safety.

Do not run the withdrawn executable, restore quarantined copies, disable antivirus, create exclusions, or build and run this version while the review is pending. Source availability is intended for inspection, not a replacement download or an assurance of safety. There are no ROMs, commercial music, private saves or release executables in this repository.

## Before executable distribution resumes

1. Complete device remediation and review the installer, source changes, third-party dependencies and package manifest.
2. Verify provenance using pinned dependency integrity checks, a clean build environment and a recorded artifact SHA-256. Review and test any genuinely necessary security fixes.
3. Request review through the [Microsoft Security Intelligence submission portal](https://www.microsoft.com/en-us/wdsi/filesubmission) or official support when the sample cannot be submitted. Do not claim a false positive without a vendor determination.
4. Test the verified candidate with normal security protections in an isolated environment before publishing. Document the evidence, remaining limitations, and new artifact hash. Consider trusted code signing for future releases, which is a separate publisher-identity mechanism.

Please report security concerns through GitHub's private vulnerability reporting if available, or an issue containing only the affected version, detection name, file hash and reproducible details. Do not attach suspicious executables, commercial game assets, personal information or credentials to public issues.

## Português (Brasil)

A distribuição do executável Windows permanece suspensa. Há suspeita de falso positivo, mas ainda não existe confirmação oficial. O código-fonte é apresentado para revisão técnica. Não execute o instalador anterior, não recupere arquivos em quarentena, não desative o antivírus e não compile e execute esta versão até concluir a investigação. A nova distribuição depende de auditoria de procedência, avaliação da detecção e validação em ambiente isolado, com a proteção normal habilitada.

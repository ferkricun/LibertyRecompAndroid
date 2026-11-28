# Android security baseline

Offline Android app; broad storage permissions and custom driver loading disabled. SAF copies selected documents into private storage; ADB staging avoids the extra copy. Successful installs and replacement remove private staged copies. Interrupted copies may leave temporary files. Use only independently verified game images and updates.

Release APKs are unsigned; sign locally with an owner-controlled key outside Git. Host shader archives and Gradle distributions use published SHA-256 pins. All Actions are manual. Full native compilation and device smoke tests remain required before calling this baseline validated.

Deferred: descriptor-based zero-copy installation, comprehensive SBOM/CVE audit, native parser fuzzing and cryptographic build attestations. These limitations are not claims that the corresponding components are safe.

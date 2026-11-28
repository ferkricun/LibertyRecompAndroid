# Android security baseline

This draft removes network and broad storage permissions. Installation currently requires ADB staging in the app-owned external files/install directory. The native installer uses path-based sources; direct SAF selection requires a descriptor-aware native reader and is not implemented. Do not merge until the picker workflow is restored and device tests pass.

Release APKs are unsigned; use an owner-controlled signing key outside Git. Host shader archives require independently verified DXC_SHA256 and GLSLANG_SHA256. Never substitute a digest calculated from an untrusted download as proof of authenticity.

Gradle 8.11.1 distribution and wrapper JAR SHA-256 values are pinned from https://gradle.org/release-checksums/. The document picker now stages selected content into internal storage; direct zero-copy is still pending, as are lifecycle and cleanup tests.

# Android build cost policy

All GitHub Actions workflows are manual-only (workflow_dispatch), including static checks and inherited desktop workflows. Run lightweight static checks once the accumulated PR is ready for validation. Do not compile the native engine automatically on every push or PR. Full native builds must be explicitly dispatched, with a bounded timeout. Reuse verified native artifacts only when the complete native source, toolchain, dependency, flags and resource fingerprint matches. Java-only changes should package against matching native artifacts without recompiling the engine. Native changes invalidate the corresponding artifacts. Release signing is separate and owner-controlled. No untrusted PR may publish trusted build artifacts. Do not silently skip a required native validation before release.

The native build workflow and artifact reuse are not yet implemented; this policy is their acceptance criterion.

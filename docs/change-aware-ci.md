# Continuous integration (current behavior)

The workflow `.github/workflows/ci.yml` runs on pull requests into `master`, pushes to `master` and manual dispatch. The current native matrix uses Ubuntu 26.04, macOS 26 and Windows 2022, each with Qt 6.10.1 and Eigen. It downloads the digest-verified official Filament v1.82.0 SDK, builds the bridge and independent tests, then builds the native GUI, CLI and shared scientific library, runs CTest, verifies bridge ABI/staging and inspects executable/library dependencies for obsolete Coin/SoQt links. No third-party Coin/SoQt builds, cache or patch scripts are needed. The numerical library and headless-only build do not require Filament.

The earlier Markdown-only change classifier is not used by the current workflow; the full matrix runs for its configured triggers. Checkpoint branches can be validated by manual workflow dispatch. The separate release workflow performs full package staging and nonpublishing rehearsal on all three platforms. The current source version is 0.2.0.0; use that version in the simulated tag. Actual publication remains blocked pending explicit maintainer approval.

A CI or package rehearsal pass does not establish physical GPU/GUI behavior or a new 500-million-ray scientific acceptance. See [developer setup](developer-setup.md) and [release acceptance](release-acceptance-v0.2.0.0.md).

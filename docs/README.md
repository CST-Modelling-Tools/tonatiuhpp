# Tonatiuh++ documentation

This folder documents **the current codebase**, not the sequence of changes used to build it. The authoritative implementation is the source and its tests. Scientific reference files and example scenes live under `examples/benchmarks/` and must not be changed as part of documentation cleanup.

## Start here

- [Architecture](architecture.md): shared simulation and scripting services, permanent GUI/CLI separation, and official plugins.
- [Build and test](developer-setup.md): development setup, native testing, and safe local build practices.
- [Headless commands and benchmark](headless-benchmark.md): CLI usage, script interface, photon File export, and benchmark file formats.
- [External Python automation](python-automation.md): optional subprocess adapter to the compiled CLI, bounded tests, and scope limits.
- [Scientific validation](scientific-validation.md): reproducibility checks, immutable benchmark inputs, and the mandatory manual full-scale release verification.
- [Integrated Surface Power Analysis](integrated-surface-power.md): GUI, file-first CLI and scripting usage.
- [Testing architecture and commands](testing.md)
- [Test-name migration](test-naming-migration.md)
- [Continuous integration](change-aware-ci.md): which checks run for documentation-only and code changes.
- [Release-cycle acceptance and performance](release-cycle-checklist.md): release-before-cycle-switch and previous-release speed comparison gates.
- [Benchmark configuration schema](benchmark_config_schema_v1.json): current machine-readable benchmark configuration contract.

## Other maintained files

- [v0.1.8.30 release notes](release-notes-v0.1.8.30.md) and [acceptance record](release-acceptance-v0.1.8.30.md) document the previous published release.
- [v0.1.8.31 release notes](release-notes-v0.1.8.31.md) and [acceptance record](release-acceptance-v0.1.8.31.md) document the published stable release.
- [v0.1.8.32 release notes](release-notes-v0.1.8.32.md) and [candidate acceptance record](release-acceptance-v0.1.8.32.md) document the latest published stable release.
- [v0.2.0.0 release notes](release-notes-v0.2.0.0.md) and [acceptance record](release-acceptance-v0.2.0.0.md) document the validated native candidate and remaining publication gate.
- [Desktop integration](desktop-integration.md) documents platform installation and file associations.
- [Graphics benchmark](graphics-benchmark.md), [render diagnostics](render-diagnostics.md) and [instancing experiment](instancing-experiment.md) document optional development benchmarks.

- `../PROJECT_STATUS.md` holds a concise snapshot of the current project state and outstanding work.
- `../AGENTS.md` contains persistent engineering and review rules.
- The application help sources in `../help/` are separate from this developer documentation.

Historical milestones, superseded design plans, prior-release notes, and dated acceptance diaries are not maintained in this folder. Git history retains earlier versions if they are ever needed.

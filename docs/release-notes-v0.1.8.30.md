# Tonatiuh++ v0.1.8.30 — proposed release notes

This candidate introduces Integrated Surface Power Analysis (ISPA) and a focused engineering-quality improvement cycle relative to v0.1.8.29. The release has not yet been published.

## Integrated Surface Power Analysis

- Calculate incident, absorbed, reflected and transmitted power for any selected surface occurrence and explicit incidence side. Front and back are independent; no combined-side row is reported.
- Use the existing scientific kernel and categorical material roulette outcomes; no additional random draws, saved photon histories or duplicated propagation implementation.
- Analyze the current in-memory scene from the GUI, including unsaved and script-generated scenes, using the existing symbolic tree and 3D selection.
- Support file-first CLI experiments with JSON job inputs, surface discovery and standardized JSON/CSV outputs; also support the explicit per-side trace option and native `tn.runSurfacePowerAnalysis(options)` in GUI and headless scripts. See [ISPA usage](integrated-surface-power.md).

## GUI and engineering quality

- Synchronized multi-object selection, single-object editing safeguards, and recovery of windows to connected displays.
- Compact ISPA dialog, remembered output parent, Run toolbar entry, numerical result sorting/filtering, full-precision tooltips and selected-row TSV copy; reset the view without changing scientific results.
- Defer selection-driven 3D redraw via the viewer scheduler while retaining immediate authoritative selection and editing safeguards.
- Correct aperture and Coin object/sensor lifetime issues; empirical scene-load and repeated-preparation stress tests no longer show continuing private-memory growth in the tested fixtures.
- Correct Flux Analysis displayed minimum, peak, peak position and area-weighted mean. Unify GUI and script TSV flux values with the same computed grid, retaining layout and script entry points. **Numerical compatibility note:** corrected export values may differ on curved or nonuniform-area cells; round-trip precision may also change textual representation. Existing TSV files are not guaranteed byte-identical.
- Add optional compile-time phase timing for profiling (normal Release builds default OFF, diagnostic timing compiled out). See [headless benchmark and phase timing](headless-benchmark.md).

## Validation and release limitations

- Engineering and version-preparation candidates: 224/224 Windows Release CTests passed (latest 265.53 s), zero production lambda findings across 455 files; latest Python tooling 58 passed, three expected Windows symlink-privilege skips. Separate ON/OFF builds matched bounded scientific outputs exactly.
- Fresh canonical 500,000,000-ray simulation (seed 123456789, 16 workers) completed in 107.940 s. The independently audited binary flux grid exactly matches the accepted v0.1.8.29 grid; power 42.20696058499865 MW, peak 19.48813968933321 MW/m². Historical reference files are preserved; their pre-existing physics-related difference is not a new regression.
- Controlled 70M comparison against v0.1.8.29: exact scientific equality and +2.243% paired elapsed-time effect; stability failed. Two identical-binary controls also failed stability. Formal performance verdict **INCONCLUSIVE / UNSTABLE ENVIRONMENT**, expressly accepted by the maintainer on 2026-12-22; neither a performance PASS nor a confirmed regression.
- The ISPA feature passed three-platform CI. The version-preparation local regression/tooling checks passed; the full engineering/versioned revision still requires cross-platform CI, packaging rehearsal and installer acceptance. See the [candidate acceptance record](release-acceptance-v0.1.8.30.md).

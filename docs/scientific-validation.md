# Scientific validation of the current codebase

## v0.2.0.0 native scientific acceptance

The maintainer accepted a fresh 500-million-ray candidate against v0.1.8.32 and the intact historical reference. Cross-version grids intentionally differ after the native architecture migration; power and peak pass the established tolerances, and independent cellwise metrics plus exact within-version reproducibility are recorded in [the v0.2.0.0 acceptance record](release-acceptance-v0.2.0.0.md). Do not overwrite or regenerate either historical reference.


## What must remain stable

Scientific refactoring must preserve the accepted scene interpretation, sun and tracker preparation, ray propagation, random-number streams, photon records, cancellation behavior, and flux/power normalization unless a separately approved physics change explicitly changes the reference.

The frozen heliostat scene, the 500-million-ray v2 reference JSON, and its binary/CSV grids live under `examples/benchmarks/`. **Do not edit or regenerate them during a code or documentation cleanup.** Keep uncommitted benchmark outputs and console transcripts in the ignored local build tree.

## E1 stage 1: exact ray-termination accounting (merged)

The shared production tracer checks exact per-chunk and aggregate launched-ray
coverage. The final event counts can never exceed or omit launched rays in an
accepted run. Cancellation and exporter failure are separate failure modes.

## E1 stage 2: mandatory optical outcomes and scientifically validated roulette

`MaterialRT::interact()` is a **nonvirtual kernel-owned entry point**. Every
supported material overrides the pure virtual `probabilities()` and `scatter()`
contracts, but none can replace the material-event selector. It validates
finite, nonnegative `specular`, `diffuse`, and `transmission` probabilities whose
sum is at most 1, consumes one categorical random draw, and treats the
remaining probability as true physical absorption. On continuation, the kernel
forces the outgoing origin to the physical hit and validates the ray direction.
The old ambiguous Boolean `OutputRay` interface is removed. All officially
built-in materials and the official dynamically loaded `MaterialSpecular`
plugin use this contract, including deterministic absorber/transparent/virtual
materials. They must be rebuilt together before running any trace.

Nearest-hit geometry is selected before consuming material random numbers, and
atmospheric survival is sampled on finite surface-to-surface segments (after
first incidence) before the receiving material. Escaping rays are not treated
as infinitely long air paths. This eliminates sampling of occluded surfaces
and air-absorbed photons. A one-million
interaction limit rejects trapped/unstable ray paths rather than looping
indefinitely. Invalid optical parameters, degenerate microfacet geometry and nonfinite
rays are scientific failures, **never** counted as absorption. For a rough
phenomenological surface, sampled normals that would reflect into the wrong
macroscopic hemisphere are rejected and resampled conditional on a valid
outgoing direction; the reflect/absorb roulette event is not reselected.

`RayEnergyBudget::surfaceAbsorbed` is the explicit physical surface-absorption
count for an accepted run under the supported material contract. Each
simulated ray carries equal input power; multiplication of absorbed-ray counts
by power per ray gives the corresponding analog Monte Carlo power estimator.
This accounting proves internal conservation of the **modeled** fates for
successful simulations; it does not prove that the optical model represents
all physical phenomena in an experiment.

**Atmosphere convention:** Tonatiuh++ interprets the user-specified ground-level
DNI as irradiance available at the first optical surface. Therefore, it does
not attenuate the sun-to-first-surface path a second time. Air transmission
is applied only after the first interaction. This is an explicit model
assumption, not a claim that arbitrary first surfaces receive identical DNI.

**Scientific acceptance:** A fixed-seed path may change because the old rough
material's independent draws and material-sampling-before-nearest-hit
are corrected. Do not force new physical
results to reproduce those mistakes. Independent deterministic and statistical
tests (including 90% reflectivity and Fresnel normal incidence) take priority.
Use bounded fixtures for routine scientific regression and runtime studies. For every proposed release, perform a separately authorized fresh 500-million-ray **candidate** simulation while preserving the immutable historical benchmark reference, as specified in `docs/release-cycle-checklist.md`.

## Historical material plugins removed from the current tree

Four unused implementations of the obsolete Tonatiuh `TMaterial` API have
been deleted, not shipped or silently updated. Their original behavior,
equations, parameters and known limitations are recorded in
[`docs/legacy-material-models.md`](legacy-material-models.md). The source
remains recoverable in Git history. Only supported, built material plugins
are allowed in the program's release package.

## Routine checks

With a configured build and the necessary native dependencies available:

```powershell
python tests/scientific/verify_reference_v2.py
python -m unittest discover -s tests/scientific -p test_audit_500m_benchmark.py -v
ctest --test-dir build -C Release --output-on-failure
```

These checks validate the frozen reference integrity, the audit tool's error handling, and the configured CTest suite (including bounded scientific/headless comparisons). They **do not** perform a new 500-million-ray simulation. On Linux/macOS single-config builds, omit `-C Release` if unnecessary.

The source contains more targeted tests for canonical photon exports, fixed-seed scene hits, ordered per-ray histories, script data, flux analysis, tracker behavior, and independent CLI-process repeatability and GUI-style scientific checks. The active test definitions are in `tests/CMakeLists.txt` and `tests/scientific/CMakeLists.txt`.

## Immutable historical full-scale flux reference

The historical M5 merge candidate was tested with an explicit Windows Release run of **500,000,000 rays**, seed **123456789**, **50,000 chunks of 10,000 rays**, and a **100 x 100** front-side receiver flux grid bounded by `[-2, 2] x [-2, 2]`.

| Measure | Expected result |
| --- | --- |
| Total collected power | `42.217052166502086 MW` |
| Maximum flux | `19.52519778288914 MW/m2` |
| Exact binary grid SHA-256 | `36c7dc17cee8e7fdef820f08d4482e7c3dcdee3b5eed4748ea3949a6cf4af472` |

On 2026-11-10, the Windows M5 Release executable with SHA-256 `8482dad2cfea7623850c6a269a81a1539be14e8548273c72c2fe9f9dee16e278` produced the **exact frozen grid**, accepted power and peak flux, and passed `tests/scientific/audit_500m_benchmark.py`. The M5 code was merged into `master` in [PR #39](https://github.com/CST-Modelling-Tools/tonatiuhpp/pull/39), merge commit `8c6fa58f8038e9b44e5592cf4ab7658a721251d7`. This accepted evidence is sufficient for the documented M5 scientific scope; it is not a claim of release/installer readiness or of universal physical correctness.

## Latest published release's scientific evidence

The [v0.1.8.29 acceptance record](release-acceptance-v0.1.8.29.md) documents a fresh 500-million-ray Windows Release candidate run at feature source `46ddd5e92e679cefa7aa1046f0c06ed183e04916` (seed 123456789, 16 workers, 50,000 chunks of 10,000 rays). It completed in 108.595 s. All 10,000 binary/CSV cells were independently checked, with collected power of 42.20696058499865 MW, peak flux of 19.48813968933321 MW/m² and binary-grid SHA-256 `c92f5e2bd4ef664707dd7b135e20e283db7fcd0067b01c63a8ec65b57989adab`. This grid is identical to the v0.1.8.28 candidate grid but differs from the immutable historical reference because of previously released material/physics changes. Historical power and peak tolerances are satisfied; historical exact-grid equality is not claimed. The formal timing-stability verdict remains **INCONCLUSIVE / UNSTABLE ENVIRONMENT**. The observed speedup is not a controlled performance PASS. The fresh 500M run was on the feature source, not the published installer.

## Published v0.1.8.31 scientific acceptance

The [v0.1.8.31 acceptance record](release-acceptance-v0.1.8.31.md) documents a fresh 500M normal Windows Release run at engineering SHA `a4e67728164ffa4d622e85847f677f371be12bcb` (108.627 s). The accepted v0.1.8.30 grid matched exactly, all 10,000 generated binary/CSV cells were independently verified and historical numerical tolerances pass. The immutable historical grid remains unchanged. Controlled 70M timing was inconclusive; the maintainer accepted the unresolved risk on 2026-12-23. Final versioned CI and production publication succeeded. Independent installed-package validation remains unreported.

## v0.1.8.32 scientific candidate

No intentional physics changes are included. Require a fresh canonical 500M Release run with exact accepted v0.1.8.31 grid SHA-256 `c92f5e2bd4ef664707dd7b135e20e283db7fcd0067b01c63a8ec65b57989adab`, independent binary/CSV and flux-statistics audit, and historical power and peak tolerances. The immutable historical reference is not replaced. The fresh normal Windows Release run completed in 106.758 s (16 workers); exact preceding-release grid, independent CSV/binary and statistics checks, historical power/peak tolerances, and before/after immutable reference verification all passed. The separate 70M paired performance comparison was scientifically exact but formally inconclusive; the maintainer explicitly accepted the unresolved timing uncertainty. See [candidate acceptance](release-acceptance-v0.1.8.32.md).

## Mandatory 500-million-ray candidate release verification

A fresh full-scale **candidate** simulation is a required manual gate for each proposed release; it is not part of routine CTest/CI and must not regenerate or edit the immutable historical reference. Preserve provenance and independently validate all 10,000 cells of generated binary/CSV grids. For unchanged physics, require exact grid equality with the accepted preceding-release canonical result. When that result also matches the immutable historical grid, use the existing exact-historical full-mode runner and auditor below. When a previously released, accepted physics correction already differs from the immutable historical grid (as in v0.1.8.29 and the v0.1.8.30 candidate), preserve the original historical reference, run an external configuration without its obsolete exact-hash constraint, independently audit the output and require exact equality to the accepted preceding-release hash and historical numerical tolerances. Do not report the historical exact-hash auditor as passing. For intentional physics changes, that historical exact-hash requirement is not by itself appropriate: run the canonical 500M inputs with the obsolete `reference_file` key omitted from a copy of the run configuration, save outputs externally, audit the files independently, compare power (historical 0.1% tolerance), peak flux (historical 5% tolerance), and all 100 x 100 cellwise differences; separately review the changed material physics. The existing `tests/scientific/audit_500m_benchmark.py` is an **exact-reference** auditor and cannot certify a changed-physics run. The v0.1.8.28 candidate evidence and cellwise findings are recorded in `docs/release-acceptance-v0.1.8.28.md`. Do not invent spatial acceptance thresholds post hoc.

## Historical exact-reference 500-million-ray manual verification

**Exact-grid unchanged-physics procedure only: run deliberately as a manual release gate when historical byte-for-byte equivalence applies, never as a routine CI step.** The test is computationally expensive. From the Windows repository root, first build the Release executable, ensure a clean source revision, and check that the frozen reference is intact.

```powershell
$root = (Get-Location).Path
$exe = (Resolve-Path 'build/bin/Release/tonatiuhpp-cli.exe').Path
$evidence = Join-Path $root ('build/a0-full-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $evidence -Force | Out-Null

Start-Transcript -Path (Join-Path $evidence 'console.log')
try {
    python tests/scientific/verify_reference_v2.py
    if ($LASTEXITCODE -ne 0) { throw 'Frozen reference integrity failed.' }

    Remove-Item Env:TONATIUHPP_TEST_TRACE_SIGNATURE_FILE -ErrorAction SilentlyContinue
    Remove-Item Env:TONATIUHPP_TEST_RAY_HISTORY_FILE -ErrorAction SilentlyContinue

    $cmakeArgs = @(
        "-DTEST_EXECUTABLE=$exe",
        "-DTEST_WORKING_DIRECTORY=$(Split-Path $exe -Parent)",
        "-DSOURCE_CONFIG=$root/examples/benchmarks/benchmark_config_v2.example.json",
        "-DSCENE_FILE=$root/examples/benchmarks/benchmark_heliostat_field_v1.tnhpp",
        "-DOUTPUT_DIR=$evidence",
        '-DMODE=full', '-P', 'tests/cmake/run_heliostat_benchmark.cmake'
    )
    & cmake @cmakeArgs
    if ($LASTEXITCODE -ne 0) { throw 'Full benchmark failed.' }

    $run = @(Get-ChildItem $evidence -Directory -Filter 'm5_full_*')
    if ($run.Count -ne 1) { throw 'Expected exactly one benchmark run.' }
    python tests/scientific/audit_500m_benchmark.py $run[0].FullName
    if ($LASTEXITCODE -ne 0) { throw 'Independent audit failed.' }

    Get-FileHash (Join-Path $run[0].FullName 'grid_1.bin') -Algorithm SHA256
}
finally {
    Stop-Transcript
}
```

Preserve the result JSON, binary/CSV grid, native stdout/stderr logs, benchmark configuration, exact commit identifier, executable SHA-256, and console transcript. The post-run auditor verifies the numerical files but cannot, by itself, prove that a particular binary actually executed. Do not substitute copied reference artifacts for a real run.

## Boundaries

The accepted Windows full-scale run and hosted Windows/Linux/macOS CI establish behavior for the tested scientific fixtures and platform builds. They do not replace interactive GUI tests, installed-runtime deployment checks on every platform, or future feature-specific regression coverage. A documentation-only change does not justify rerunning the full benchmark.

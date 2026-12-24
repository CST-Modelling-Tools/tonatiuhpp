# Tonatiuh++ v0.1.8.31 — release acceptance record

**Published release:** v0.1.8.31, source `345e76b270f6d1f1b03c0350983d1d6fb57308aa` (PR #79). **Previous published release:** v0.1.8.30, source `e94a906658da0c9e1c37db6af57cb7039b691438` (PR #78). **Scientifically tested engineering revision:** `a4e67728164ffa4d622e85847f677f371be12bcb`, branch `fix/camera-projection-windows-gui`. The maintainer merged PR #79 after successful cross-platform CI and published v0.1.8.31. The production workflow succeeded (run #51449317976).

## Acceptance gates

| Gate | Verdict | Evidence |
| --- | --- | --- |
| Camera and Windows startup corrections | PASS (local) | Maintainer confirmed sky, compass, projection/navigation and standalone GUI startup |
| Large-scene construction and dependencies | PASS (local) | Coin delay queue and SoQt scheduling, symbolic tree optimization, reproducible dependency patches |
| Normal Windows Release | PASS (local) | 227/227 CTests, including 187 scientific and six native GUI tests; instrumentation OFF |
| Python tooling | PASS (local) | 76 passed, three expected permission skips (79 total, 63.080 s) |
| Production lambda audit | PASS (local) | Zero findings across 458 production files |
| Optional GPU instancing feasibility | PASS (local, experimental only) | Identical pixels in matched synthetic workloads; no production renderer replacement |
| Fresh 500M canonical benchmark | PASS (local) | Exact preceding-release binary grid; immutable reference checked before and after |
| Generated grid audit | PASS (local read-only) | All 10,000 CSV/binary cells bitwise identical, finite/nonnegative; independent statistics and historical numerical tolerances |
| Controlled performance comparison | INCONCLUSIVE; explicit exception accepted | All three ABBA blocks favor the candidate, but stability criteria failed |
| Versioned local validation | PASS (local) | 227/227 CTests (260.80 s); Python tooling 76 passed, three expected skips (59.000 s); zero production lambda findings across 458 files; immutable reference verifier PASS |
| Windows/Linux/macOS CI | PASS | PR #79, all three jobs passed |
| Optimized packaging | PASS (hosted) | Release run #51449317976; five packages and companion checksums published |
| Independent installed-runtime and checksum verification | PENDING | Download/hash packages and validate installed runtime |
| Previous-version GUI update check | FAIL | v0.1.8.29/.30 GUI rejects successful IFW XML response; direct MaintenanceTool check succeeds |
| Tag and production publication | PASS | Maintainer authorized release; production run #51449317976 succeeded |

## Changes and graphics evidence

The camera uses authored azimuth/elevation (north = +Y), synchronized position and explicit perspective angle/orthographic height. Sky rendering has independent angular position and clipping; the Windows GUI no longer starts with a console, while the CLI retains its console. The maintainer manually verified these corrections.

Coin delay-queue management and SoQt notification/timer scheduling reduce large-scene construction costs; indexed scene-tree display queries preserve identity and editing/undo behavior. On the tested Windows laptop, 70k planar fixture script construction declined from approximately 479 s to 20–22 s (about 96% reduction). 100k mirrors completed in approximately 36 s vs an interrupted baseline. These are fixture measurements, not guaranteed speedups for every plant or hardware. Reproducible dependency revision/patch management and centralized build requirements were introduced.

M5.1 compact display mesh changes were reverted because no meaningful rendering gain was observed. M5.2 identified visible geometry processing/submission as the dominant cost on that system. M5.3's separate desktop OpenGL 3.3 experiment reported 7.31–7.50x paired speedup at 10k and 25.23–27.01x at 70k synthetic unique-focus parabolic panels, with zero differing pixels. At 70k, mean run-median draw time was 34.93 ms vs 1.33 ms. This is not a full Coin viewer benchmark. Real scene geometry, shadows, picking, tracking, interaction equivalence and hardware fallback remain future work. The maintainer chose to freeze functionality for v0.1.8.31; production instancing is deferred to v0.1.8.32. See [graphics benchmark](graphics-benchmark.md), [render diagnostics](render-diagnostics.md) and [instancing experiment](instancing-experiment.md).

## Fresh 500-million-ray acceptance (2026-12-23)

Normal Windows Release, 500,000,000 rays, seed 123456789, 16 workers, 50,000 chunks of 10,000 rays, photon export OFF, receiver side 1, 100 × 100 grid on [-2, 2] × [-2, 2] m. Candidate completed in 108.627 s at 4,602,907.196 rays/s. All scientific quantities and the binary SHA-256 exactly match the accepted v0.1.8.30 results. Independently read the archived local binary and CSV, verified every cell and recalculated summary statistics.

| Quantity | Value |
| --- | --- |
| Power (MW) | 42.20696058499865 |
| Minimum flux (MW/m²) | 0.07779745468364178 |
| Mean flux (MW/m²) | 2.6379350365624195 |
| Peak flux (MW/m²) | 19.48813968933321 |
| Candidate / preceding-release grid SHA-256 | `c92f5e2bd4ef664707dd7b135e20e283db7fcd0067b01c63a8ec65b57989adab` |
| Immutable historical grid SHA-256 | `36c7dc17cee8e7fdef820f08d4482e7c3dcdee3b5eed4748ea3949a6cf4af472` |
| Candidate CLI SHA-256 | `21c58ac56caf46c34356a021a47c1bd6352f78d16ec88986cd5ed7a84b0c7ce2` |
| Canonical scene SHA-256 | `fda26c7939649a8ad51537ccbc955ecdd800beb25a873fcadd6400433cc3a580` |

The immutable historical scene and grid verified before and after the trace and during preparation. Historical power and peak deviations are -0.023904041% and -0.189796252%, within 0.1% and 5% limits respectively. The historical exact grid differs because of already released physics changes; no new changed-physics acceptance is claimed. Preserve both the historical artifacts and the preceding-release acceptance record. The full-scale trace is a separate gate from reduced-ray timing.

Evidence directory (maintainer's external archive): `v0.1.8.31-500M-20261223-203023-019`. Candidate binary and scene hashes were recomputed locally during preparation. This is an engineering revision run, not a released installer run.

## Controlled performance comparison and explicit exception

Previous release: official installed Windows v0.1.8.30, installation metadata confirmed; CLI SHA-256 `543d9df297835d5afbb71eebce0e64af2cb5aeaaa0efbc125f04e47e877b5555`. Candidate: locally compiled Windows Release, SHA-256 above. The binaries have different build environments; observed effects cannot be attributed solely to source changes. Same physical laptop, scene, seed, 16 workers, 70M rays, four warm-up pairs and three measured ABBA blocks. Strict scientific equality within and between versions, grid SHA-256 `d7f009abf34b3af3a61e1e1310fd87790a0d46595a65b8156224c0b512e75b5c`.

| Metric | Value |
| --- | ---: |
| Baseline median elapsed (s) | 17.079 |
| Candidate median elapsed (s) | 16.075 |
| Overall median elapsed change | -5.876% |
| Overall median throughput change | +6.242% |
| Paired median ABBA effect (decision metric) | -5.896% |
| Block effects | -5.8957%, -5.7613%, -8.0523% |
| Baseline / candidate within-block drift | 4.709% / 4.936% |
| Baseline / candidate between-block spread | 3.533% / 5.961% |
| ABBA effect disagreement | 2.291 percentage points |

All three blocks favor the candidate, but all five stability checks exceeded the unchanged thresholds (3% drift/spread, 2 percentage points agreement). Prior-cycle identical-binary A/A controls on this laptop also failed stability; causes are not measured. The 500M elapsed comparison (108.627 s vs 107.940 s) is descriptive only.

**Verdict: INCONCLUSIVE / UNSTABLE ENVIRONMENT.** On 2026-12-23 the maintainer explicitly accepted Option B: accept the residual uncertainty without lowering stability thresholds or claiming a performance PASS. No confirmed regression or controlled speedup is established. Preserve `v0.1.8.30-vs-v0.1.8.31-20261223-204955-206/report.md` and `report.json` in the external archive.

## Post-publication follow-up

Direct MaintenanceTool checks from the v0.1.8.18, v0.1.8.29 and v0.1.8.30 installations returned exit code 0 and valid update XML for v0.1.8.31. The older v0.1.8.29 and v0.1.8.30 GUI reports an unrecognized response because the common update service recognizes prose but not the XML. The source in v0.1.8.31 is unchanged. This establishes a response-classification defect, not failure to retrieve update metadata; it does not establish when the defect first became observable. Successful direct upgrade and independent package hash checks remain unreported. The corrective milestone is tracked in PROJECT_STATUS.md for v0.1.8.32; existing release artifacts and scientific reference remain unchanged.

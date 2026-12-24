# Tonatiuh++ v0.1.8.32 — candidate acceptance record

**Previous published release:** v0.1.8.31, source `345e76b270f6d1f1b03c0350983d1d6fb57308aa`. **Engineering PR:** #80, last validated head `1d7cd4c840e387a60c906c6ef43fae3db1b52c02`. The candidate is not merged or published.

## Acceptance gates

| Gate | Verdict | Evidence |
| --- | --- | --- |
| M1–M4 Windows Release regression | PASS (engineering local) | 229/229 CTests, 187 scientific, six GUI, 127.22 s; four concurrent tests |
| M1–M4 Python tooling | PASS (engineering local) | 78 tests, six expected skips, 62 subtests; 50.19 s with four workers; eight installer mock cases |
| M1–M4 cross-platform CI | PASS (engineering PR) | [Run #51610399159](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/51610399159), Windows/Linux/macOS |
| Real IFW per-user install/purge | PASS (hosted) | Registry/icon and removal checks; artifact 17779503356, SHA-256 `556362fb7d61a671b4541c1fe143bc5e5ae1067a8229b50eeec88b3cbeb20562` |
| Renderer experiment | REJECTED / REVERTED | 70k shadows median frame time 54.77 vs 915.43 ms |
| Versioned normal Release build and CTests | PASS (local) | All optional timing/graphics flags OFF; 229/229 Windows CTests, 187 scientific, six GUI, 144.88 s |
| Versioned Python tooling and production lambda audit | PASS (local) | 83 passed, six expected platform/permission skips, 68 subtests, 59.86 s; eight installer mock cases; zero findings across 459 production C/C++ files |
| Fresh 500M execution and independent grid audit | PASS (local) | Exact preceding-release grid; all 10,000 binary/CSV cells identical, independently calculated statistics agree |
| Immutable historical reference / tolerances | PASS (local) | Authentic reference verified before and after; power and peak within historical tolerances |
| Controlled previous-release performance | INCONCLUSIVE; explicit exception accepted | All three blocks favor candidate; baseline drift/spread and block-effect disagreement exceed unchanged limits |
| Final candidate CI | PENDING | All three operating systems, including hosted Windows installer transaction |
| Package verification and desktop acceptance | PARTIAL / PENDING | Hosted clean per-user IFW install/purge passed; native interactive desktop, all-users, installed prior-version upgrade, independent final-package validation outstanding |
| Merge, tag and publication | NOT AUTHORIZED | Require explicit maintainer approval |

## Installer and desktop evidence

The earlier CI run #51601223729 exposed a custom ProgID undo defect in IFW 4.7. Reversible GlobalConfig operations corrected it. The subsequent CI verified all 20 expected HKCU values, all 20 HKLM values untouched, one embedded icon group, all tracked values absent after purge, and both executables removed. Explorer UserChoice was absent throughout, so preservation of a previously selected alternative was not demonstrated. This is not a previous-version upgrade test or an interactive Explorer/Default Apps test. Linux and macOS CI passed; native installed desktop interaction remains outstanding. The maintainer deferred automated prior-version upgrade testing due to the release deadline; any residual publication exception requires explicit acceptance.

## Graphics closure

The temporary forced Coin cache was tested using the actual viewer at 10k and 70k planar mirrors, both shadow modes, two runs per condition. With shadows, mean run-median frame times rose from 16.57 to 129.67 ms and from 54.77 to 915.43 ms. Without shadows there was no useful gain, and sampled private memory increased. The maintainer reversed the experiment. No production instancing or renderer acceleration is claimed.

## Fresh scientific acceptance (2026-12-24)

Normal Windows Release at engineering PR head `1d7cd4c840e387a60c906c6ef43fae3db1b52c02` with uncommitted v0.1.8.32 version and documentation changes. The executable SHA-256 is `ce8df0c5f3f9a7c89bb0b7f73a369650f909c698e571f3d4b22e44801e5f163d`. All optional timing/graphics flags were OFF. Canonical scene SHA-256 `fda26c7939649a8ad51537ccbc955ecdd800beb25a873fcadd6400433cc3a580`; 500,000,000 rays, seed 123456789, 16 workers, 50,000 chunks of 10,000 rays, photon export off, target side 1, 100 × 100 grid on [-2, 2] × [-2, 2] m.

| Quantity | Value |
| --- | ---: |
| Execution time (s) | 106.758 |
| Throughput (rays/s) | 4,683,489.761891381 |
| Total power (MW) | 42.20696058499865 |
| Minimum flux (MW/m²) | 0.07779745468364178 |
| Mean flux (MW/m², independent sum) | 2.637935036562415 |
| Maximum flux (MW/m²) | 19.48813968933321 |
| Historical power deviation | -0.023904041% |
| Historical peak deviation | -0.189796252% |

Candidate and accepted preceding-release grid SHA-256: `c92f5e2bd4ef664707dd7b135e20e283db7fcd0067b01c63a8ec65b57989adab`. The immutable historical grid SHA-256 is `36c7dc17cee8e7fdef820f08d4482e7c3dcdee3b5eed4748ea3949a6cf4af472`. Historical exact-grid identity differs because of already released and accepted physics corrections; no new physics change is included.

Full-scale execution PASS; output integrity PASS; all 10,000 finite nonnegative cells exactly match the preceding release and the candidate CSV/binary files match bit-for-bit; independently calculated statistics agree; historical tolerances PASS (power 0.1%, peak 5%); immutable reference verified before and after. Changed-physics acceptance is not applicable. The maintainer supplied the completed audit JSON and simulation transcript; preserve the full external archive `v0.1.8.32-500M-20261224-170316`. This is a versioned local candidate run, not a released installer run.

## Controlled performance and explicit exception

Previous release: official v0.1.8.31 Windows installer payload extracted with Qt IFW devtool without installing, CLI SHA-256 `ab884660262ce55f87fb506140946f3cc5ede647ec210ca9ece6821f17c19601`. Candidate executable hash matches the 500M audit. The build environments differ, so any measured speedup cannot be attributed solely to source changes. Same laptop, same frozen scene, 70,000,000 rays, seed 123456789, four warm-up pairs, three ABBA blocks, strict cross-version scientific equality. Within-version reproducibility and cross-version scientific equality PASS; grid SHA-256 `d7f009abf34b3af3a61e1e1310fd87790a0d46595a65b8156224c0b512e75b5c`. This reduced-ray harness is separate from the successful full-scale scientific acceptance.

| Metric | Value |
| --- | ---: |
| Baseline median elapsed (s) | 16.705 |
| Candidate median elapsed (s) | 15.3865 |
| Overall median elapsed change | -7.893% |
| Overall throughput change | +8.569% |
| Paired median ABBA effect (decision metric) | -8.214% |
| ABBA block effects | -10.953%, -8.214%, -5.433% |
| Baseline / candidate maximum within-block drift | 5.440% / 1.202% |
| Baseline / candidate between-block spread | 4.567% / 2.785% |
| ABBA effect disagreement | 5.520 percentage points |

All three blocks favor the candidate, but baseline within-block drift, baseline between-block spread, and effect disagreement exceed the unchanged limits (3% drift/spread and 2 percentage points for agreement). Neither a confirmed regression nor a proven speedup is established.

**Verdict: INCONCLUSIVE / UNSTABLE ENVIRONMENT.** On 2026-12-24 the maintainer explicitly accepted Option B: accept the residual performance uncertainty without lowering stability thresholds or claiming a performance PASS. The supplied report JSON records timestamp 2026-12-24T16:12:48Z; preserve it and the corresponding report.md and logs in the external performance archive. This decision does not waive final CI, package acceptance or publication authorization.

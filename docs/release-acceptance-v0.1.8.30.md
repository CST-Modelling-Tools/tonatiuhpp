# Tonatiuh++ v0.1.8.30 — release acceptance record (CANDIDATE)

**Proposed version:** v0.1.8.30 (not published). **Previous published release:** [v0.1.8.29](release-acceptance-v0.1.8.29.md), source `732e7dc767fe52c885d74573cc586221b58fb15c`. **Scientifically tested engineering candidate:** `3459bdc861556f5e91f59e28cbc2968c7c93b7be` on `fix/aperture-flux-summary`. Versioned candidate commit, integration/merge SHA, CI run IDs, packaging rehearsal and final tag are not yet established. This record neither authorizes a tag nor publication.

## Acceptance checklist

| Gate | Verdict | Evidence / outstanding work |
| --- | --- | --- |
| ISPA feature integration | PASS, merged | [PR #77](https://github.com/CST-Modelling-Tools/tonatiuhpp/pull/77), merge `ccc1ffaaa8afb921f4d5ddd477d3ca24ed4f26a2`; [PR CI #50422310214](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/50422310214) and [post-merge CI #50425880015](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/50425880015) passed on Windows, Ubuntu and macOS |
| Engineering candidate Windows Release | PASS, maintainer-reported | 224/224 CTests (272.02 s), phase instrumentation OFF; 184 scientific-labeled tests, six native GUI tests; overlapping labels |
| Production C++ audit | PASS, maintainer-reported | Zero lambda-shaped candidates across 455 production files; whitespace check clean |
| Memory-lifetime correction | PASS for tested workloads | Stable private-memory measurements after aperture, SunKit and TCameraKit ownership fixes; not a comprehensive leak-sanitizer result |
| Profiling vs normal scientific equivalence | PASS, maintainer-reported | OFF focused 13/13, ON focused 2/2; exact 200,001-ray cylinder ISPA and 5M canonical benchmark outputs |
| Fresh 500M candidate execution | PASS, corroborated | 500M rays, 16 workers, 107.940 s, native completion log and empty stderr |
| Independent scientific artifact audit | PASS | 30/30 checks; 10,000 finite nonnegative cells; bitwise CSV/binary equality; exact preceding-release grid hash and independently recomputed statistics |
| Historical reference integrity | PASS, maintainer-reported | Verified before and after fresh run; historical verification lines missing from archived transcript but provided in console evidence |
| Historical power and peak tolerances | PASS | −0.023904041% power and −0.189796252% peak; historical exact-grid equality not claimed |
| Controlled performance comparison | INCONCLUSIVE; explicit exception accepted | Same-machine previous-release comparison and two identical-binary controls fail stability; see below |
| Versioned local regression validation | PASS, maintainer-reported | 224/224 CTests (265.53 s); Python tooling 58 passed, three expected Windows symlink-privilege skips (61 total, 5.439 s); lambda audit zero findings across 455 files; frozen reference verifier PASS |
| Versioned commit and integration review | PENDING | Review metadata and complete branch diff; citation-line CRLF whitespace warning requires scoped check before commit |
| Final engineering/versioned cross-platform CI | PENDING | Prior PR #77 CI is feature evidence only |
| Nonpublishing packaging rehearsal and artifact integrity | PENDING | Windows x64, Linux x64 and macOS arm64; record versions/checksums |
| Native installer and update validation | PENDING | Record actual platform coverage and any separately accepted limitations |
| Tag and production publication | NOT AUTHORIZED | Require explicit maintainer authorization; record final tag/source and production evidence after release |

## Engineering scope and validation

The release adds independent front/back Integrated Surface Power Analysis (ISPA) via the graphical interface, file-first CLI and shared scripting API. It reuses the existing material roulette outcomes and random streams, with no photon-buffer requirement. GUI analysis uses the current scene in memory, including unsaved/script-created scenes. The shared selection model supports multiple selected occurrences and protects single-object editing. Results use a typed presentation model with numeric sorting/filtering, precise copy/export and view restoration.

Engineering changes correct retained allocations/references in aperture preparation, SunKit and TCameraKit; correct native Flux Analysis minimum, peak, peak position and area-weighted average; and unify exported TSV values with the existing computed grid. TSV layout and script entry points are preserved, but corrected numerical values (especially for curved/nonuniform-area cells) and round-trip precision are not a legacy byte-compatibility guarantee. Ray propagation and canonical flux-grid accumulation are unchanged. Selection redraw is deferred without delaying selection or editing guards. Optional phase timing is compile-time disabled by default; a separate profiling build does not change scientific results.

The maintained [testing evidence](testing.md) describes the incremental regressions and memory stress fixtures. The 10,000-scene/320,000-preparation workload stabilized at 7.39 MiB private memory after both Coin ownership fixes, versus a 93.46 MiB maximum before the SunKit correction; 50,000 scene-lifecycle repetitions stabilized after the camera-sensor correction (7.31 MiB maximum versus 26.14 MiB). These establish stability of the specific tested workloads, not absence of all leaks. Independent manual high-DPI, toolbar/clipboard and detailed graphics-timing assessments have not been separately reported. On 2026-12-22, the maintainer supplied the complete version-preparation CTest and tooling output on the working copy atop engineering SHA `3459bdc861556f5e91f59e28cbc2968c7c93b7be`: 224/224 CTests PASS (265.53 s), including 184 scientific-labeled and six GUI tests; Python tooling 58 passed, three expected Windows symlink-privilege skips, no failures (61 tests, 5.439 s); lambda audit zero findings across 455 files and frozen reference verification PASS. The versioned revision itself was not yet committed. Git reported a trailing CR at the modified citation version line; verify CRLF-aware whitespace handling for this file before committing without suppressing ordinary whitespace checks elsewhere.

## Fresh 500-million-ray scientific evidence

On 2026-12-22 the maintainer ran the normal Windows Release build at the engineering source SHA above with the immutable canonical heliostat scene, seed 123456789, 500,000,000 rays, 16 workers and 50,000 chunks of 10,000 rays, photon export OFF, receiver side 1, 100 × 100 grid on original bounds [-2, 2] × [-2, 2]. The run finished in **107.940 s** (4,632,203.075782842 rays/s). Output was written outside the repo under `TonatiuhPP-Scientific-Acceptance/v0.1.8.30-500M-20261222-134635-424/`. The phase-timing diagnostics were OFF; the manifest identifies Windows 11 Pro, Intel Core i5-1350P, HP Optimized power scheme and a clean source checkout.

| Metric | v0.1.8.30 result | v0.1.8.29 accepted result |
| --- | ---: | ---: |
| Collected power (MW) | 42.20696058499865 | identical |
| Minimum flux (MW/m²) | 0.07779745468364178 | identical |
| Mean flux (MW/m²) | 2.6379350365624195 | identical |
| Peak flux (MW/m²) | 19.48813968933321 | identical |
| Binary-grid SHA-256 | `c92f5e2bd4ef664707dd7b135e20e283db7fcd0067b01c63a8ec65b57989adab` | identical |

The independent read-only audit of `tonatiuhpp-v0.1.8.30-500M-scientific-evidence.zip` passed **30/30 checks**. All eight archive members and CRCs were valid. The grid contained 80,000 bytes, and all 10,000 doubles were finite/nonnegative and bitwise-identical to their CSV values. Recalculated power was 42.20696058499865 MW; mean flux was 2.637935036562415 MW/m² (floating-point rounding); minimum and peak were exact. Config/result metadata, native completion, paths, elapsed time/throughput and the manifest were consistent; stderr was empty.

| Evidence identifier | SHA-256 |
| --- | --- |
| Evidence ZIP (independently computed) | `3cb8ea87e626dc855613a437ef8980fb8b4b586d008c98a3542e8ff5e89fb54e` |
| Config JSON (independently computed) | `ab330a9ae0a48cf49d6e55147e0b7585c040052d02d08c392d2b8844397f24bd` |
| Candidate executable (manifest; matches 70M comparison) | `d1e752c0d591c8f23028b4307d73edf18b7739ca8bb6c4d21783ac853c319d7f` |
| Scene (manifest; matches 70M comparison) | `fda26c7939649a8ad51537ccbc955ecdd800beb25a873fcadd6400433cc3a580` |

The scene and executable bytes were not included and their hashes could not be independently recomputed. The audit corroborates execution but cannot cryptographically prove the binary-to-run/source linkage. Detailed compiler/dependency provenance should be retained from the local build cache with release evidence. No packaging or versioned-build run is implied.

The older immutable historical reference SHA-256 remains `36c7dc17cee8e7fdef820f08d4482e7c3dcdee3b5eed4748ea3949a6cf4af472`. Its difference from the accepted preceding-release grid is inherited from already released v0.1.8.28 material/physics changes. The new candidate's exact preceding-release hash establishes identical cells to that accepted result. Historical collected power and peak deviations are −0.023904041% and −0.189796252%, passing the existing 0.1% and 5% limits; no new changed-physics spatial acceptance or historical exact-grid auditor PASS is claimed. Preserve the historical files and the earlier distribution review unchanged. This canonical test does not alone establish universal physical correctness or the correctness of every newly introduced analysis output.

## Controlled performance and maintainer exception

The 70,000,000-ray ABBA comparison used the exact published previous-release source baseline (recorded executable SHA-256 `f88d08f5fc83d56d833a4a86ab181ba9caf8f3ccfc45b1fe633f1caa247d235e`) against the normal candidate above, same scene hash, seed 123456789, 16 workers, four warm-up pairs and three measured ABBA blocks. All scientific quantities and the 70M flux-grid hash `d7f009abf34b3af3a61e1e1310fd87790a0d46595a65b8156224c0b512e75b5c` matched exactly within/between versions. The harness is not the independent full-scale gate.

| Metric | Actual A/B | Identical v0.1.8.29 A/A (HP) | Identical v0.1.8.29 A/A (Balanced) |
| --- | ---: | ---: | ---: |
| Overall median elapsed change | +1.023% | +2.763% | −3.650% |
| Paired median ABBA effect (decision metric) | +2.243% | +1.569% | −1.616% |
| Block effects (%) | −1.4061, +2.2433, +2.4565 | +1.5690, +1.2266, +4.5777 | −1.6165, −1.3291, −3.2627 |
| Baseline endpoint drift | 4.144% | 3.352% | 6.888% |
| Candidate pair drift | 2.909% | 6.126% | 3.723% |
| Baseline block spread | 3.581% | 4.485% | 6.837% |
| Candidate block spread | 1.098% | 7.580% | 5.049% |
| ABBA effect disagreement (percentage points) | 3.863 | 3.351 | 1.934 |
| Failed stability checks | 3 | 5 | 4 |

The unchanged drift/spread limit was 3%, block agreement limit 2 percentage points and slowdown investigation trigger 2%. Both A/A controls used copied v0.1.8.29 runtimes with identical executable hashes and matched scientific results. The difference in signed A/A median effects was 3.185 percentage points. Neither scheme stabilized sustained timings; thermal/power/other environmental causes are plausible but unmeasured. Do not subtract A/A effects from A/B or infer a confidence interval. HP Optimized was restored after the Balanced control.

**Formal verdict: INCONCLUSIVE / UNSTABLE ENVIRONMENT.** On 2026-12-22 the maintainer explicitly selected Option B for v0.1.8.30: accept the unresolved performance-validation risk for this release without relaxing thresholds or claiming a performance PASS. No regression has been reliably established, and its absence has not been demonstrated. A repeat on stable hardware remains desirable. The 500M time of 107.940 s versus the earlier v0.1.8.29 session's 108.595 s is a descriptive reduction of 0.603%, not controlled timing acceptance. Preserve the A/B report and the controls under `TonatiuhPP-Performance-Comparisons/Control-AA-v0.1.8.29-20261222-131638-893/` and `Control-AA-Balanced-20261222-132550-016/` externally; raw comparison reports were supplied as console text, not independently audited archives.

## Remaining release preparation

The local version-preparation regression/tooling/reference checks have passed. Confirm project/citation version metadata, check citation line endings and review the complete branch diff before committing; verify clean final versioned source and cross-platform CI. The version metadata is separate from the scientific source SHA; any subsequent scientific code/input change requires renewed scientific acceptance. Run a nonpublishing packaging rehearsal from the approved versioned revision and verify distribution checksums, IFW component versions and actual installer/runtime behavior. Obtain explicit authorization for any tag or production publication, and update this record and PROJECT_STATUS after verified integration and publication. v0.1.8.29 remains the published stable baseline until then.

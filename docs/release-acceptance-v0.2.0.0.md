# Tonatiuh++ v0.2.0.0 — M4 scientific and release preparation acceptance

Accepted by the maintainer on 2027-01-02. The candidate is not yet published. The scientific and performance evidence applies to the rehearsed native revision `01a5ced83e641565483dc3d0f5f990e3c9af39eb`, before final version/dependency-tool cleanup. Records are under `TonatiuhPP-M46-20270102-022125-016399` on the maintainer's machine.

## Platform and functional evidence

- Windows: 51/51 CTests passed; staged GUI and actual Christmas field, including Sun edit and automatic tracker changes, passed visual acceptance.
- [Native CI 53223596580](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/53223596580) passed on Windows, Ubuntu 26.04 and macOS; [release rehearsal 53225619404](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/53225619404) at the above source SHA passed all three platform package jobs, publication skipped.
- The final v0.2.0.0 clean-source local build and all 51 CTests passed. On source commit `d38282bcd9579ca30cd704937f4ec28946e2deeb`, [final CI 53233515083](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/53233515083) completed all three native application/Filament jobs successfully. [Final release rehearsal 53233540607](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/53233540607) completed Windows x64, Linux x64 and macOS arm64 packaging and the rehearsal gate successfully; the publish job was skipped.
- Physical Linux/macOS GUI use is not claimed to have been visually tested. Known product gaps are documented in [GUI functionality parity](gui-functionality-parity.md).


### Retained versioned package artifacts

The final rehearsal reported the following six artifacts (GitHub artifact IDs; archive digests are recorded by GitHub, not the individual installer checksums). The release jobs generated separate SHA-256 files for distribution files. Download and preserve the artifacts before expiry.

| Artifact | ID |
|---|---:|
| asset-windows | 18438114936 |
| asset-Linux | 18439104566 |
| asset-macos-arm64 | 18440105421 |
| ifw-repository-windows | 18439586476 |
| ifw-repository-linux | 18438823258 |
| ifw-repository-macos | 18439373920 |

The rehearsal was a package build and staged-runtime validation, not a live update of an existing installation. The v0.1.8.32 MaintenanceTool-to-v0.2.0.0 upgrade against a staged IFW repository and physical Linux/macOS desktop association/interaction checks have not been independently demonstrated. Do not equate packaging success with those checks.

## Full scientific comparison

The published v0.1.8.32 installer and rehearsed installer SHA-256 digests were verified before unpacking; the authentic canonical 9,413,273-byte scene matched Zenodo MD5 `e42985c98b965f084a958226851ed626`. Both installed-package binaries ran 500,000,000 rays with seed 123456789, 16 workers, 50,000 deterministic 10,000-ray chunks, 100x100 target grid over [-2, 2] m in both coordinates, front side (1). Output was independently audited against the unchanged historical benchmark. Numerical and spatial differences are reviewed rather than described as bitwise cross-version equivalence.

| Quantity | Published v0.1.8.32 | Native candidate |
|---|---:|---:|
| Total receiver power (MW) | 42.20696058499865 | 42.20699606000137 |
| Peak flux (MW/m2) | 19.48813968933321 | 19.490099467817444 |
| Average flux (MW/m2) | 2.6379350365624195 | 2.6379372537500805 |
| Minimum flux (MW/m2) | 0.07779745468364178 | 0.07804285824979787 |
| Elapsed time (s) | 119.039 | 104.501 |

Published binary grid SHA-256 `c92f5e2bd4ef664707dd7b135e20e283db7fcd0067b01c63a8ec65b57989adab` exactly reproduces the accepted previous release. Candidate grid SHA-256 `d1fb6e89c3ece0a6f22adbfb2a6264f0c6d9e6bfb654373d7e95df31dbac0098`. The immutable historical reference was independently verified before/after, with SHA-256 `36c7dc17cee8e7fdef820f08d4482e7c3dcdee3b5eed4748ea3949a6cf4af472`. Neither reference was changed.

| Difference metric | Candidate vs published | Candidate vs historical |
|---|---:|---:|
| Power change (%) | +0.00008405012403844836 | -0.023820011072905878 |
| Peak change (%) | +0.010056262503632674 | -0.1797590757439349 |
| Relative grid L1 (%) | 0.029820287350103385 | 0.7684981591838449 |
| Mean absolute flux error (MW/m2) | 0.000786639808011967 | 0.02027732929757825 |
| RMS flux error (MW/m2) | 0.0011357419722605394 | 0.03044746865323867 |
| Max absolute flux error (MW/m2) | 0.007360516109649495 | 0.24787500670051088 |
| P95 absolute flux error (MW/m2) | 0.00245469387729802 | 0.06528155393454105 |
| Pearson correlation | 0.9999999485590947 | 0.9999630713044705 |

Both comparisons pass the established 0.1% power and 5% peak guardrails. Spatial metrics are descriptive and reviewed; there are no independently established spatial pass/fail thresholds. The maintainer explicitly accepts the scientific differences.

## Fresnel legacy limitation

The officially published v0.1.8.32 binary generated the Fresnel scene, then could not trace elevation 30 degrees: `Scene BVH requires finite, conservative world-space bounds.` The native candidate traced the same scene with 1M rays, seed 12345, trackers updated. The front absorber received and absorbed 324878 rays (97536.949426161475 W of 300226.3909103155 W input, 32.4878%); exact reproduction of the previously tested native result. The legacy failure prevents direct cross-version quantitative comparison for this configuration.

## Controlled performance — not a formal PASS

The identical benchmark at 70M rays, seed 123456789, 16 workers, four warmup pairs and three ABBA blocks was executed from separately unpacked release packages. Scientific repeatability within each version was exact including warmups. Cross-version differences were explicitly permitted for performance analysis and assessed separately above. Baseline/candidate medians 17.880/14.530 seconds; elapsed difference -18.736%, overall median throughput +23.056%, decision metric paired median elapsed effect -17.283%. Block effects -17.2829%, -19.098%, -17.0463%; all 20 executions favor the candidate by version (every candidate time below every baseline time).

**Verdict: INCONCLUSIVE / UNSTABLE ENVIRONMENT.** Baseline/candidate maximum within-block drift 9.659%/4.118%, between-block spread 10.294%/9.979%, above 3% limit; effect disagreement 2.052 percentage points exceeds 2.00 limit. Separate 500M measurements show 14.538 s less elapsed time, not controlled confirmation. Evidence `performance/report.md`, `performance/report.json`, `full-science.json` and `fresnel/published.log`.

The maintainer accepts the unresolved measurement risk as allowed in [release policy](release-cycle-checklist.md). This is not a certified speedup or a change to the performance thresholds. No observed regression; no additional performance experiment required for closure.

## Final closure and publication

M3, M4.6 and M4 are closed. The maintainer selected v0.2.0.0 for the architectural transition. The final development revision `fe8d4434fdc05c98c0e9dbb80271b3916d2394d6` passed [PR CI 53235970410](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/53235970410) and the [nonpublishing rehearsal 53236831281](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/53236831281): all three platform jobs succeeded. [PR #81](https://github.com/CST-Modelling-Tools/tonatiuhpp/pull/81) merged at `23c9c16f4d2be0a76a82fc6f5e6f97dfd3c27ee2`, with exactly the same tree `0940f5414fe5ef132ff1fd706143866351c8a6f6`. [Post-merge CI 53237828186](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/53237828186) passed all three jobs. No scientific algorithms or frozen references were changed after the accepted numerical comparison.

The annotated v0.2.0.0 tag points to that merged revision. [Official release run 53238983085](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/53238983085) passed the tag guard, Windows x64, Ubuntu 26.04 x64 and macOS 26 arm64 packaging jobs, and the publication job. GitHub Pages deployment of the three IFW repositories and publication of GitHub release assets succeeded. The [stable release](https://github.com/CST-Modelling-Tools/tonatiuhpp/releases/tag/v0.2.0.0) was published 2027-01-02 at 03:07:12 UTC; it is neither a draft nor a prerelease. It contains five packages/archives and five SHA-256 companion files. The release tag and published artifacts remain immutable for this closeout.

The actual previous-release MaintenanceTool upgrade and physical Linux/macOS desktop checks remain unverified. The existing citation DOI is retained; applicability to v0.2.0.0 was not independently confirmed. The reviewed scientific differences and explicitly accepted inconclusive performance verdict remain as recorded above. The published v0.2.0.0 is the baseline for the next release; the immutable historical scientific reference is unchanged.

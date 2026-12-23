# Tonatiuh++ — current project status

## Published release and development focus

- **Latest published stable release:** [v0.1.8.30](https://github.com/CST-Modelling-Tools/tonatiuhpp/releases/tag/v0.1.8.30), source `e94a906658da0c9e1c37db6af57cb7039b691438` ([PR #78](https://github.com/CST-Modelling-Tools/tonatiuhpp/pull/78)); [production run #51084072924](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/51084072924). CI/release workflow succeeded; full previous installer/checksum closeout has not been reported.
- **Current cycle:** v0.1.8.31 release preparation. Functionality frozen by maintainer. Engineering source `a4e67728164ffa4d622e85847f677f371be12bcb`; version metadata and acceptance documentation prepared, not published. See [release notes](docs/release-notes-v0.1.8.31.md) and [acceptance record](docs/release-acceptance-v0.1.8.31.md).
- **Next cycle:** production GPU instancing feasibility/integration subject to verified real-scene visual and interaction equivalence, shadows and hardware capability fallback; do not begin before v0.1.8.31 acceptance/publication.

## Current application and architecture

Tonatiuh++ is a concentrated-solar-thermal optical ray tracer with a Qt/SoQt GUI, true-headless CLI, one shared scientific kernel, scripting services, photon export, flux analysis and ISPA. Canonical scene occurrences and a read-only shared BVH provide deterministic intersections and occurrence identity; ISPA supports independent front/back power through all three interfaces. Existing memory ownership fixes, unified Flux Analysis statistics/export and typed ISPA results remain in place. See [architecture](docs/architecture.md), [ISPA](docs/integrated-surface-power.md), [scientific validation](docs/scientific-validation.md) and [testing](docs/testing.md).

- **Camera and Windows GUI:** fixed authored camera projection, north alignment, independent sky clipping and GUI subsystem startup; manual Windows validation passed. Orthographic height is now explicit, and old views may need reframing.
- **M3–M4 (committed):** optional graphics/construction diagnostics, optimized Coin delay queues, SoQt notification/timer scheduling and symbolic scene-tree queries. The tested 70k planar fixture construction fell from about 479 s to 20–22 s; 100k completed in about 36 s. Reproducible dependency patch management and centralized build requirements are in place. See [graphics benchmark](docs/graphics-benchmark.md).
- **M5.1 rejected:** compact/shared meshes reverted after no meaningful responsiveness gain.
- **M5.2/M5.3 (committed):** visible geometry processing/submission implicated by rendering diagnostics. Isolated OpenGL 3.3 synthetic per-panel/instanced drawing achieved 25.23–27.01x at 70k with zero differing pixels on Intel UHD Graphics; this is not full-viewer acceleration. Production hardware instancing deferred to v0.1.8.32 by maintainer decision. Normal builds retain Coin, with instrumentation compiled out. See [render diagnostics](docs/render-diagnostics.md) and [instancing experiment](docs/instancing-experiment.md).

## Current validation and scientific results

- **Engineering Windows Release:** 227/227 CTests passed (187 scientific-labeled, six native GUI); Python tooling 76 passed, three expected permission skips; zero production lambda findings across 458 files. All three optional Tonatiuh++ timing/graphics flags OFF. Expected full inventory 227 Windows / 226 Linux and macOS; without native GUI 221 / 220. Versioned candidate validation also passed: 227/227 CTests (260.80 s), 76 Python tests passed with three expected skips (59.000 s), zero production lambda findings and immutable reference verification PASS.
- **Fresh 500M acceptance:** 108.627 s, seed 123456789, 16 workers, power 42.20696058499865 MW, peak 19.48813968933321 MW/m². Exact previous-release binary grid SHA-256 `c92f5e2bd4ef664707dd7b135e20e283db7fcd0067b01c63a8ec65b57989adab`. Read-only audit verified every generated CSV/binary cell and independent statistics. Immutable historical reference verified; historical numerical tolerances passed.
- **Controlled performance:** strict 70M exact scientific equivalence; installed v0.1.8.30 vs locally built candidate, paired effect -5.896%, all blocks favor candidate. Formal verdict INCONCLUSIVE / UNSTABLE ENVIRONMENT. Maintainer explicitly accepted unresolved performance risk on 2026-12-23; no performance PASS or proven causal speedup. See [acceptance record](docs/release-acceptance-v0.1.8.31.md).

## Remaining release gates

Final versioned diff review; PR and Windows/Linux/macOS CI; optimized installation package checks and publication only on explicit approval. Preserve historical benchmark artifacts. Update integration SHA, run IDs and release evidence after verified merge/publication. Follow [release-cycle checklist](docs/release-cycle-checklist.md) and [AGENT.md](AGENT.md).

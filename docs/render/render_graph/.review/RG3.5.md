# RG3.5 review — 2026-11-29

Scope: [RG3.5](../.plan/RG3.5.md), against a599624 and the existing authoring plan.
Evidence: [execution journal](../../../../.spec/journal/2026-11-29-render-graph-rg3.5.md),
[implemented declaration contract](../declarations.md).

## Findings and resolution

| Finding | Resolution and evidence |
| --- | --- |
| A disabled preserving-write branch could hide a predecessor on another resource | Static lowering validates all predecessor roots/fallbacks; negative component test passes |
| Repeated empty fragments could expand without hitting the native-pass budget | Expansion also bounds component contexts at 512; bounded-expansion test passes |
| Binding inspection pointed at a producer export rather than the authored connection | Retain concrete input/target binding and scalar override origins; provenance assertions and live inspection pass |
| Legacy failure projection queried unqualified names | Project unique qualified leaf aliases, reject ambiguity, copy same-frame failure snapshots; renderer regression and live PT failure/recovery pass |
| A PT root could overwrite loading-scene readiness | Native preparation consumes the root mode request; compilation intersects it with resolved facts. The authored raster fallback serves loading; readiness tests and final selected-PT startup pass |

## Accepted boundary

Explicit roots, typed fragments, immutable source refresh/bundles, whole-context
native limits, qualified inspection and the production extraction have scoped CPU
and Vulkan/OpenGL evidence. The 1,024 access variants pass; selected dependency,
export and lifetime coverage agrees with the versioned v1 baseline. Two renderer
consumers keep independent context/state; source-only SSAO/TAA edits were exercised
without a C++ build, and the accepted revision remained pinned during workspace
edits. Native GPU owners and submission/retirement remain in their existing seams.

No unresolved finding remains inside this accepted scope. Source refresh here
prepares a separate immutable CPU candidate; it does not publish into a live
renderer. RG3.6 still owns indexing, affected recipes and the warm agent loop;
RG4 owns publication/rollback and history isolation for running candidates.
General sub-resolution contracts, shader ABI/content provenance, broader fixtures
and performance acceptance retain their existing gates. Audio's standalone startup
phase reporting/capture registration remains a separate pre-existing limitation.

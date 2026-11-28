# RG7 — Agent-Usable Optimization Strategies

- Status: proposed.
- Parent: [overview](../overview.md), [roadmap](../TODO.md).
- Dependencies: RG2 observations and RG4 transactions; RG5/RG6 supply executable
  strategies. Catalog metadata and baseline protocol can be designed earlier.

## Owner and principle

Render owns deterministic applicability, legal parameters and strategy execution
within its domain. Runtime commands request experiments and return copied status.
Reuse settings, graph definitions, profile windows and capture/replay services.
Agents choose evidence-backed experiments; no LLM or opaque autonomous search
belongs in the frame executor.

## RG7.1 — Define the strategy contract

Each strategy entry includes stable ID/version, owner, supported scope, parameter
schema, prerequisites, required capabilities, affected graph/draw/light contracts,
expected metric, memory/quality budget, determinism category, validation recipe,
rollback handle and concurrency/exclusion rules. Applicability returns reasons
and evidence IDs for both acceptance and rejection; no promised speedup.

Keep equivalent-output transformations separate from explicit quality presets.
Changing SPP, bounce limits, resolution or light admission cannot count as
equivalent-work optimization. Histories and stochastic captures need a declared
comparison procedure.

## RG7.2 — Register concrete first strategies

| Proposed ID | Operation | Applicability/evidence |
| --- | --- | --- |
| `draw.instance_static` | RG5 automatic repeated-geometry grouping | Instance ABI/capabilities, compatible groups and split reasons |
| `draw.opaque_order` | State/depth/bucket ordering policy | Reorderable domain and measured binding-versus-overdraw cost |
| `lighting.cluster_local` | RG6 assignment and grid/path choice | Same admitted lights, correct overflow path and density/cost |
| `pass.reuse_output` | Existing pass-owner cache reuse | Complete invalidation signature and accepted prior output |
| `pipeline.prune_diagnostic_inputs` | Exact requested diagnostic dependencies | Actual consumer bindings match the narrower declaration |

Register only implemented strategies. Memory aliasing, fusion, async queues,
indirect draws and GPU occlusion remain unavailable entries or explicit future
gates until their own consumers/contracts/evidence exist. Agents receive reasons
such as unsupported ABI, ordered transparency or insufficient residency.

## RG7.3 — Make experiments reproducible

1. Pin source commit/working-tree description, executable/build identity, pipeline
   and shader revisions, GPU/driver/API/capabilities and validation state.
2. Fix fixture, camera/replay, viewport, actual raster/ray-query/PT mode,
   material/texture residency, warm-up, seed/history protocol and sample window.
3. Capture the baseline and correctness oracle. Predeclare numeric regression,
   image and memory limits from baseline evidence before applying a candidate.
4. Apply one bounded strategy through RG4 at a safe boundary. Verify the
   effective policy; requested settings alone do not prove activation.
5. Warm up equivalently and sample without concurrent builds/tests. Run repeated
   paired or interleaved control/candidate windows to estimate variance.
6. Compare prepare/sort/upload/record CPU, GPU/total frame distributions,
   emitted work, image/error metrics, memory and failures. Reject changes within
   noise as unproven; an inconclusive experiment is a valid result.
7. Roll back on correctness/budget failure. Retain provenance and a structured
   result; persisting a new project default is a distinct explicit action.

Debug Vulkan validation runs establish correctness; separately rebuilt
RelWithDebInfo runs establish performance. Do not disable normal Debug validation
to claim acceptance. A driver/device failure is not equivalent to a recoverable
candidate validation rejection.

## RG7.4 — Expose bounded control

Proposed APIs: `render.optimization.list`, `render.optimization.explain`,
`render.optimization.experiment`, `render.optimization.status` and
`render.optimization.rollback`. Use expected pipeline revision and experiment ID.
Only one mutating experiment runs per active pipeline; read-only inspection can
continue. Cancel/supersede requests have terminal outcomes and retained cleanup.
No new scheduler service or future automation is implied.

Results reference snapshots, capture artifacts, baseline/candidate manifests,
applicability decisions and acceptance thresholds. Commands use the existing
pending/poll transport. Runtime observations are from the live engine; a headless
registry process cannot measure rendering owned by another process.

## Validation and exit

Test deterministic eligibility, rejected parameters, revision mismatch, exclusion,
cancellation, partial failure and restore using fake measurement inputs. Validate
the experiment comparison against known distributions/limits without writing
tests that only mirror field serialization.

Live acceptance: explain one eligible and one ineligible batch; measure a real
instancing experiment; measure clustered versus full lighting; inject a candidate
failure and observe rollback. Preserve captures and manifests under task-owned
validation paths. Verify current mode/residency and timing association.

- [ ] An agent can enumerate, explain, apply, measure and undo implemented strategies.
- [ ] Every recommendation points to workload evidence and declared limitations.
- [ ] No silent quality reduction or light truncation is called optimization.
- [ ] No regression, cancellation or failed experiment silently changes defaults.

Risks: noisy measurements, hidden mode changes, adaptive histories and stale
baselines. Automatic production adaptation beyond bounded deterministic policies
needs a separate workload/stability contract.

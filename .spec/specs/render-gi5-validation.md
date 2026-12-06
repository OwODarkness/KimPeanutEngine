# GI5 quality and performance validation

- Status: completed Cornell comparison; broader acceptance failures remain recorded
- Baseline: `6afd93b`; unrelated Live2D changes are preserved.
- Parent: [GI roadmap](../../docs/render/realtime_gi/TODO.md).
- Evidence: [journal](../journal/2026-12-06-render-gi5-validation.md).

## Objective and boundary

Finish the current tier's quality/performance investigation before GI6/GI7.
The original broader phase keeps PT disabled; the later Cornell-only reference
exception is specified below. Use deterministic
64-sample raster area visibility as the shadow oracle, analytic isolation for
thin-wall leakage, and repeated settled images for temporal stability. Physical
multi-bounce/PT-equivalence cannot be established by these references.

Keep 256 screen-probe directions, 16 fallback rays, 64 traversal iterations,
512 world updates and 128 world directions. Compare current GI5 to matched
screen-only, GI-off and original 64-query area-shadow controls. Record any missed
budget; do not lower quality or raise budgets to turn a failure into a pass.

## Operations, owners and validation

Reuse `tools/validation/r6/runtime_replay.py::RuntimeClient` for bounded continuous
sampling, because the MCP tools expose individual snapshots rather than a
distinct-frame sampling window. MCP owns launches, readiness and primary
commands/captures. A focused GI5 validation harness owns temporary copied graph
variants, guards, sample aggregation and image comparisons. It does not access
backend objects or change rendering ownership. Placement evidence precedes edits.

Temporary pipeline variants live in ignored asset validation directories and
preserve relative graph dependencies. Restore any temporary editor layout after
testing; an exact 1920x1080 scene viewport must fit on the visible desktop.

## Ordered checks

1. Debug Vulkan ordinary validation: Cornell shadow reference/static/motion,
   off-screen light response, thin-wall/edge/camera/rigid movement and Sponza
   material residency. Inspect actual PT/query/world modes and history epochs.
2. Exercise resize and the supported OpenGL screen fallback. Reuse unchanged
   numerical/owner/graph tests; additional checks follow changed code or failures.
3. Rebuild RelWithDebInfo; no builds/tests during sampling. Three matched windows
   of at least 120 distinct completed GPU frames per condition, with warm-up,
   camera, extent, definition, residency, history and minimized-window guards.
4. Compare GPU/CPU p50/p95, memory, cold/dirty response and quality. Targets from
   PLANS: added GI GPU p95 <=5 ms, GI CPU p95 <=0.75 ms, added payload <=256 MiB,
   total-frame p95 <=16.67 ms; step response 90% within 0.5 s at 60 Hz.
5. Journal measured passes/failures and update the roadmap. Acceptance remains
   open where evidence fails or the PT-disabled scope cannot establish it.

## User scope correction — Cornell only

The latest request narrows the remaining work to Cornell Box, path tracing
versus GI5, for quality and performance. It explicitly authorizes temporary PT
for this reference, superseding the earlier PT-off constraint for these runs.
Stop additional Sponza/control work. Use the same Cornell fixture, canonical
camera and 1920x1080 viewport; TAA off in all comparison modes. Measure three
120-frame windows for GI5 and raw PT at 1/4 spp, eight continuation bounces.
Capture converged PT at >=4096 and >=8192 accumulated samples and current settled
GI5 without exposure/brightness adjustment. Restore PT disabled afterward.

# CG6 — Core Integrated Acceptance

- Status: proposed. Dependencies: [CG0](CG0.md)-[CG5](CG5.md).
- Scope: offline compatible hierarchy, GPU cut, resident indexed rasterization.
- Exit status: [roadmap](../TODO.md); operational recipe: [usage](../usage.md).

## Concrete outcome

Accept the complete core against frozen correctness, lifetime, quality and
performance gates. CG7 occlusion, streaming and specialized rasterization remain
separate. Failed gates stay visible; a working demo does not close the program.

## Validation plan

1. Reuse unchanged stage test evidence and select only affected contract/direct-
   consumer regressions. Record actual test names/counts after CTest preview.
   Public RHI/catalog changes need their bounded integration closure. Do not
   run full repository CTest merely because a full engine build is needed.
2. In Debug Vulkan with validation enabled, compare source full detail,
   CPU-selected, and GPU-selected modes on seam/terminal/near-plane fixtures.
   Check identities, replacement coverage, boundary/depth errors and GPU access
   diagnostics. Cover perspective/orthographic, scale, viewport resize, 0.5/1/2/4
   px sweeps, rigid motion, material changes, empty scenes and rejected frames.
3. Capture canonical textured Sponza base color/scene color after residency,
   dense unique geometry, many instances, mixed fallback, picking/selection,
   and shadow/RT/GI coexistence. Disabled mode matches the pre-feature baseline;
   full-detail clustered mode meets frozen parity tolerances; simplified mode
   meets the fixture's silhouette/depth/normal/color thresholds with no new cracks.
4. Test low-memory admission, corrupt/missing product, forced queue saturation,
   shader failure, source reload, activation/rollback, repeated start/stop and
   normal close. Require no partial cut, double draw, stale binding, unsafe
   reuse, validation errors, or leaked owned resources. Verify GLFW on Default
   desktop for visible launches; use MCP before any transport fallback.
5. Verify OpenGL remains on the conventional path with a reported unsupported
   reason and unchanged textured output. Do not claim cross-API cluster support.
6. Rebuild RelWithDebInfo, freeze actual RT/GI/shadow settings and residency,
   then run three paired 300-completed-frame windows after >=120 warm-up frames.
   Record revision/dirty tree, GPU/driver, API/config/validation, fixture/hash,
   camera/path, viewport, error, modes, memory, and sample frame identities.
   No build/test concurrency during sampling; Debug timings are diagnostic only.

## Performance comparisons

Use three distinct comparisons to avoid conflating simplification and submission:

| Pair | Establishes |
| --- | --- |
| Conventional full detail with existing instancing vs GPU clustered LOD | End-to-end value at accepted visual quality |
| CPU oracle cut vs GPU cut at equal threshold and matched selected sets | Selection/submission cost attributable to GPU operation |
| Feature disabled / unsupported fallback vs pre-feature baseline | Cost of carrying the feature on ordinary scenes |

Apply the numeric targets frozen in [CG0](CG0.md): proposed 75% far-view triangle
reduction, <=1 ms selection p95, >=20% many-instance Render CPU median reduction,
>=10% dense-scene graph GPU median reduction, bounded p95 regressions, and
64 MiB view-scratch/512 MiB resident-product caps. Include original RT/shadow
geometry and old generations in total memory; report logical payload and native
allocation separately. Record useful/zero indirect command counts and native
call counts. Do not call lower CPU time a GPU win or hide selection cost inside
an unnamed graph pass. If a target fails, record the bottleneck and leave that
acceptance gate open.

## TODO and completion evidence

- [ ] Collect bounded contract/consumer regression results and stage evidence.
- [ ] Pass structural cut, boundary, textured visual and temporal/picking gates.
- [ ] Pass failure/admission/rescue/reload/resize/retirement/normal-close cases.
- [ ] Pass actual Vulkan validation and OpenGL conventional fallback cases.
- [ ] Collect paired optimized dense, many-instance, and small-scene results.
- [ ] Meet frozen CPU/GPU/quality/memory targets or leave failed gates open.
- [ ] Record exact scope, limitations, reuse, files, commands, skipped checks,
  and remaining risks in the execution journal and task-scoped CG6 review.
- [ ] Update roadmap/status only after evidence exists; open CG7 independently.

There is no acceptance based solely on compilation, screenshots, triangle count,
or a maximum theoretical source-triangle count.

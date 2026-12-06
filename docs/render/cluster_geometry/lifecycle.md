# Cluster Geometry Lifecycle

**Status: offline publication, residency and CPU diagnostics implemented; GPU stages proposed.** [CG1](.plan/CG1.md), [CG3](.plan/CG3.md), and
[CG4](.plan/CG4.md) implement these transitions.

## Offline cook and publication

Asset supplies immutable mesh/source-section data. Resource cooks and validates
on CPU outside rendering. Cache by exact input/settings/dependency revision;
validate ranges, hashes, finite values, DAG links, monotonic transition metrics,
and coverage before publishing a new immutable product. Validate expensive
structure once per new revision; unchanged products reuse evidence. A corrupt or
stale cache rebuilds offline or leaves the source on the conventional path.

Initial implementation provides an explicit offline tool operation and cache
load during Runtime preparation. CG1 provides `cook-clusters`; CG3 adds decoded `--native-product` cooking. No
automatic render-thread cook, interactive-frame stall, source-file mutation,
or speculative worker service is introduced.

Runtime extends the existing preparation transaction and publishes the catalog
only after required conventional assets are ready. A missing optional cluster
product is a diagnosed conventional fallback, not a failure of otherwise valid
scene assets. Explicit strict fixture mode may reject missing products to
prevent a benchmark silently testing the fallback.

## Resident generations

Render's resolver builds a candidate resident generation through Graphics, with
all geometry, metadata, binding sets, and allocation bounds available before
admission. Partial upload failure destroys only unsubmitted candidate resources.
Never replace a ready generation piecemeal. Publish at a frame boundary; keep
the last good generation or conventional mesh until replacement is ready.

Allocate admitted instance/section command ranges using worst-case all-cluster
and all-search-node counts with checked arithmetic. Budget rejection assigns
whole domains to conventional rendering before recording. Admission may be
cached by product/scene/material revision, while frame-slot readiness and
handle generations remain immediate checks. Preallocation is not unlimited
admission: report requested and admitted bytes separately.

## Per frame

1. Capture the existing immutable scene snapshot and one resolved view/mode.
2. Resolve eligibility, stable bins, current transforms, and previous-submitted
   transforms. Reserve conventional fallback work before cluster recording.
3. Acquire a safe Graphics frame slot. Upload instance/view data through the
   existing frame owner; no CPU cut is computed on the normal path.
4. Graph reset/seed/setup/traversal passes produce selection and indirect data.
   All producer/consumer bindings retain product and scene generations.
5. Graph raster passes read the final arguments/instance data. Emit one geometry
   path per admitted domain. Shadows/RT use their independent conventional inputs.
6. Advance transform/history/metrics state only after successful submission.
   Diagnostic GPU readback is delayed and tagged with original frame, product,
   scene, and submission identities; it never decides current-frame draws.

Queues are capacity-proven at admission. Still guard every GPU append and index.
An impossible overflow sets an error, and a finalization pass zeroes every
cluster draw for the affected instance and enables prebuilt conventional rescue
arguments for all of that instance's admitted domains. This preserves coverage
in the same frame without CPU readback. CG4 must implement/test this rescue or
reject that frame before presentation; silently clamping a partial cut is invalid.

## Invalidation and retirement

Camera/threshold changes invalidate selection, not immutable geometry. Extent
changes resize view scratch and invalidate future occlusion/history state.
Source/product changes replace resident generations; material changes rebuild
affected bins/ABI readiness. Deletion invalidates instance identity immediately,
while submitted packets retain referenced generations until completion.

On shutdown, stop publication, release frame views/bindings, retire scratch and
resident generations by completed Graphics serial, and then release CPU catalog
references. No UI, Gameplay, or Resource object destroys submitted GPU buffers.
Repeated shutdown and failed/rejected frames must not double-release or advance
previous-frame state. Normal close, reload, resize, and low-budget rejection are
required CG6 runtime cases.


## CG3 diagnostic implementation

`Asset::LoadClusterMeshCached` reads and checks the immutable artifact during
preparation. Deserialization establishes structure once; source coverage is then
checked separately without repeating the structural scan. Strict level flags
fail the preparation transaction on a miss. No Render file I/O or simplifier.

`ClusterResidency` is composed under `RenderResourceResolver`. It owns three
immutable handle allocations per mesh generation (packed vertices, indices with
rescue ranges, metadata), one safe-slot scratch allocation and retiring lists.
Candidates are complete before publication; partial failure releases only the
candidate. Destruction waits for Graphics completed serials; resolver shutdown
runs after RenderSystem's existing WaitIdle/drain sequence. Active plus retiring
allocations count against the configured cap; shrinking a cap starts retirement
and retains whole-instance conventional fallback while completion catches up.

Only explicit CPU reference modes traverse and validate a replacement cut. Full
cuts cache independently of camera; flat/BVH cuts cache by view/product/settings.
The diagnostic uses existing per-object PBR bindings and direct indexed draws.
GPU reset/traversal/indirect-rescue consumption remains CG4. Cluster-color view
can temporarily request a full cut without changing reference settings; its
firstInstance value is cluster ID + 1, with zero reserved for gray fallback.

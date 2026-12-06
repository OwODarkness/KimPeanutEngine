# Cluster Geometry Architecture

**Status: CG4 GPU cut/indirect path implemented with Animals baseline evidence;
CG5 integration and CG6 broader acceptance remain open.** Entry: [overview](overview.md); status: [TODO](TODO.md).

## Boundary and existing baseline

The question is whether KimPeanutEngine can select spatially varying detail
within an opaque static mesh on the GPU, preserving surface coverage and
existing shading while reducing geometry/submission work. Core acceptance is
defined in [CG6](.plan/CG6.md), not by merely generating meshlets.

Current `SceneVisibility` filters CPU object/section bounds. `SceneDrawRecorder`
records conventional section draws and bounded instancing. CG2 extends the common
RHI with reflected compute pipelines, writable storage, bounded dispatch and
indexed indirect submission, plus graph stage/access contracts. Vulkan passes
the producer/raster fixture; OpenGL retains conventional rendering. Existing
Hi-Z is a fragment-built linear-depth interval hierarchy. Resident products and
GPU cut selection remain separate stages. See [dependencies](dependencies.md).

## Offline representation

Extend Resource with a CPU-only cluster cooker and a private adapter around a
pinned meshoptimizer dependency. Start from `MeshData`; do not introduce a second
mesh loader. The reference algorithm is cluster -> group -> simplify with group
borders locked -> recluster -> regroup across earlier interior borders.

For the first cooker, use a 128-triangle/128-vertex maximum per cluster, group
target 16 clusters, and target simplification ratio 0.5 as initial settings,
not hardware constants. Partition output can exceed its target: allocate from
actual counts and validated bounds. Disable sloppy fallback, vertex updates,
border dilation, and lossy quantization. Emit terminal groups when simplification
cannot progress. Preserve section borders, UV/normal seams, material identity,
and open boundaries; do not weld coincident disconnected surfaces indiscriminately.
These choices can reduce simplification efficiency; measure rather than relax
coverage guarantees. [CG1](.plan/CG1.md) owns the exact configuration and adapter.

Proposed serialized records use explicit widths/offsets, not dumped C++ structs:

| Record | Required contents |
| --- | --- |
| Product header | Schema/cooker/dependency revisions, source-content hash, settings hash, section/vertex-layout provenance, counts, checked section offsets, payload hash |
| Vertex/index payload | Existing vertex attributes; uint32 index ranges for every cluster/LOD; no GPU objects |
| Cluster | Index range, containing group, refined/generating group or original-geometry sentinel, section/material slot, tight culling bounds |
| Group | Cluster range, LOD level, conservative simplified-transition sphere and accumulated error, explicit terminal flag |
| Search node | Conservative transition sphere/error, children or group leaf; one root per LOD level |
| Section summary | Source section identity, product ranges, original-source rescue index range, exact resource/capacity upper bounds |

The immutable engine product hides third-party types. The LOD DAG records
replacement ancestry across regrouping. A separate BVH forest searches groups
per level. Tight cluster bounds serve culling; they must not replace the
expanded monotonic transition bounds used for LOD. Cache identity covers the
source bytes, attributes, import/cooker options, and pinned implementation.

## Valid cut rule

Use the convention in meshoptimizer `demo/clusterlod.h`. For a group `g`, let
`S(g)` mean that its **simplified-transition** projected error is strictly above
the selected pixel threshold. A cluster `c` belonging to `g` is selected iff:

```text
S(g) && (c.refined_group == ORIGINAL || !S(c.refined_group))
```

Here `refined_group` is the finer group whose simplification produced `c`.
It is not a conventional tree parent. Terminal groups have `S=true` explicitly;
original clusters have no generating group. Use the same strict/non-strict
threshold pairing throughout. Traversing a group without the second predicate
can select overlapping coarse and fine geometry.

For perspective views, start with the reference estimate:

```text
error_px = error_world * (viewport_height * abs(projection[1][1]) / 2)
           / max(distance(camera, sphere_center_world) - sphere_radius_world,
                 positive_near_distance)
```

Orthographic projection omits the distance denominator. Initially admit only
rigid transforms with positive uniform scale; scale radius and error together.
Other transforms use conventional rendering. For near-plane intersections or
camera-inside bounds, force refinement conservatively through the same shared
predicate. Validate that this policy preserves monotonicity and terminal/leaf
coverage. Invalid inputs take fallback rather than propagate NaNs.

The estimator is an approximate geometric error metric, not a certified bound on
final shaded pixel differences. Expanded bounds and accumulated errors must be
monotonic along replacement relationships so independently evaluated predicates
define one cut. [CG3](.plan/CG3.md) establishes a CPU oracle and structural cut
checks before the GPU port. Do not add per-cluster hysteresis: inconsistent
threshold state can break replacement agreement. Freeze one threshold per view.

## Resident GPU path

Render's existing resolver composes a focused resident cluster resource owner;
Graphics owns the actual vertex/index/storage/indirect buffers and completion
serials. Runtime publishes prepared, validated products before Render sees them.
Missing, stale, malformed, over-budget, or unsupported products select the
conventional mesh path. No per-frame cooking or file loading is allowed.

Reuse conventional vertex input and a packed resident index arena. CPU scene
preparation builds stable bins by geometry arena, material instance/bindings,
pipeline/layout revision, vertex ABI, and raster state. One cluster has one
material slot. This avoids requiring bindless textures or per-triangle material
resolution. Bin topology changes with scene/material/product revisions, not with
the camera's LOD cut.

GPU passes reset scratch, seed roots for admitted instances, traverse the search
forest, evaluate the cut, conservatively frustum-test selected clusters, and
append indirect commands into reserved bin ranges. Commands contain indexed
draw fields; `firstInstance` indexes a draw record that maps to the per-frame
Render-owned instance table and stable cluster/triangle identities.
A material shader variant explicitly consumes that table for transforms,
previous transforms, and picking identity. Existing fragment shading/G-buffer
semantics remain authoritative.

Use bounded breadth-first queues and setup-generated indirect dispatch arguments
for the search, with a CPU-known maximum number of levels; avoid a persistent
kernel/global cross-workgroup spin protocol. Queue and output capacities are
proven from all search nodes/clusters for admitted instances. Compact commands
within each bin, zero unused argument tails, and issue a fixed maximum number
of commands in one indexed multi-draw per compatible bin. No indirect-count
extension or CPU visibility readback is required. Benchmark the zero tails;
indirect count/mesh shaders remain evidence-gated optimizations.

Expose compute-write -> compute-read, argument-read, index-read, and vertex-
shader-storage-read hazards through the graph and RHI. `StorageRead` alone does
not describe an indirect-command fetch. The chosen buffers need combinations
of access roles; a single existing `BufferRole::Storage` is not enough without
extending creation/validation/backend mapping. [CG2](.plan/CG2.md) owns that work.

## Scope of rendering compatibility

Core admission is opaque, non-deforming, explicitly compatible material variants.
Fallback is per whole instance/section domain and fixed before recording that
domain. Unsupported sections retain conventional drawing with shared source
borders locked by the cooker. Rendering a section in both paths is forbidden.
Shadow maps and RT initially consume the original conventional geometry, not the
camera's cut; no off-screen geometry is removed from ray-query visibility.
Their approximation mismatch must be characterized before CG6 acceptance.
See [CG5](.plan/CG5.md) and [risks](risks.md).

## Stage designs

1. [CG0 — Baseline, fixtures, and admission](.plan/CG0.md).
2. [CG1 — Offline hierarchy cooker and CPU product](.plan/CG1.md).
3. [CG2 — Compute, indirect commands, and graph hazards](.plan/CG2.md).
4. [CG3 — Residency and CPU cut oracle](.plan/CG3.md).
5. [CG4 — GPU cut and indexed indirect rasterization](.plan/CG4.md).
6. [CG5 — Renderer compatibility and fallback](.plan/CG5.md).
7. [CG6 — Integrated acceptance](.plan/CG6.md).
8. [CG7 — Optional conservative occlusion](.plan/CG7.md).

CG1 and CG2 can be developed independently after CG0 freezes their contracts;
CG3 needs CG1; CG4 needs CG2/CG3. CG5 and CG6 close the complete core. CG7 starts
only after the core is accepted. No runtime dependency or implementation is
introduced by these documents.

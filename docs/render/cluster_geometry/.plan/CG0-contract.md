# CG0 Frozen Implementation Contract

Version: **1, 2026-12-06**. Parent: [CG0](CG0.md). This freezes the input/output
and acceptance contract; it does not implement or advertise GPU cluster support.
Changing a frozen value requires a dated rationale before measuring the changed
implementation. Evidence belongs in the [CG0 journal](../../../../.spec/journal/2026-12-06-render-cg0.md).

## Workload and admission

The primary scene is [the Animals level](../../../../asset/level/threedscans_animals.level),
with 7,877,084 unique / 8,267,234 instantiated triangles. Use the original scene
and layout, its matte override, and its authored shadow maps. Supplemental
`cg0_isolated.level` contains the 2,820,810-triangle rhino; `cg0_many.level` uses
256 instances of the 222,114-triangle fourth animal (56,861,184 source triangles).
Their shadows are disabled to isolate geometry/submission cost. Do not compare
their absolute times as if lighting/shadow conditions matched the primary scene.
The analytic fixture/oracle is supplemental CPU/topology evidence only.

[Manifest](../../../../tools/validation/cluster_geometry/cg0_fixtures.json) freezes
level/source hashes, camera poses, near/approach/return path, counts, and viewport.
Source blobs and derived products remain ignored; the deterministic
[preparer](../../../../tools/validation/cluster_geometry/prepare_cg0.py) regenerates
the supplemental sources. Import through AssetTool, not through Render.

Admit finite, triangle-list, non-deforming, indexed static geometry with the
existing position/normal/UV/tangent/bitangent layout, opaque standard PBR, an
explicit cluster vertex-shader variant, and a positive uniform rigid transform.
Use perspective and orthographic projections. Section borders, source open
edges, attribute discontinuities and disconnected sheets remain distinct.

Fallback reason precedence is: unsupported backend/capability, invalid source or
product revision, unsupported topology/layout/deformation, unsupported transform,
unsupported material/ABI, resident resource not ready, capacity/budget rejection,
then GPU rescue. Nonuniform, shear, reflection, and masked/blended inputs fall back in version 1.
CG1's dated correction below admits finite nonmanifold edge fans only with
incident-vertex locks, preserved source coverage and strict simplification. Singular/NaN transforms are rejected as invalid.
No section is drawn by both conventional and cluster paths. Runtime receives
immutable prepared products; no file decoding/cooking occurs in frame recording.

## Offline dependency and lifetime boundary

Pin meshoptimizer at `a225a5772c29aef9fc8c182791dcaba048817cf9`, including
`demo/clusterlod.h`. Its inspected `LICENSE.md` is MIT, copyright 2016-2026
Arseny Kapoulkine; retain its notice in distributions that include the dependency.
CG1 uses a separate static dependency target with demo/gltfpack/shared builds
disabled and a Resource-private adapter translation unit. Include the demo
header privately and define its implementation in exactly one translation unit.
Do not edit `third_party/`, copy NVIDIA's fork, or expose dependency types.
CG1 will select the repository's actual pinned acquisition wiring; no dependency
is downloaded or installed by CG0. A changed source/config/dependency revision
changes product identity. See the pinned [reference study](../references.md).

Asset owns source identity/import, Resource owns CPU derivation, Runtime owns
prepared publication, Render owns policy/handle generations, and Graphics owns
native allocation, execution and completion serials. A submitted frame retains
the product generation, bins, bindings and frame slot it used. Reset/rescue and
scratch belong with the cluster pass. No new central mutable context is allowed.

## Product schema v1

All integer fields are little-endian fixed width; floats are finite IEEE float32.
Serialization uses explicit writes, never C++ struct dumps. GPU layouts use
explicit offsets mirrored by shader layout tests. IDs are table indices;
`0xffffffff` is invalid/original sentinel, distinguished by field context.

The 256-byte header has these offsets:

| Offset | Field |
| --- | --- |
| 0 | Eight-byte magic/version tag `KPCGEO01` |
| 8 / 12 | uint32 schema / flags |
| 16 / 48 / 80 / 112 | 32-byte source / settings / cooker-dependency / payload SHA-256 |
| 144..172 | Eight uint32: vertex-layout ID, sections, clusters, groups, nodes, roots, vertices, indices |
| 176 | uint64 payload byte count |
| 184..232 | Seven uint64 file offsets: vertices, indices, clusters, groups, nodes, sections, roots |
| 240..255 | Reserved zero bytes |

Every table starts at a 16-byte boundary except uint32 roots, which may use
4-byte alignment. Ranges cannot overlap or escape file bounds. Reserved fields
must be zero. Policy limits, not just integer representability, gate allocation.

| Record | Stride | Ordered fields |
| --- | --- | --- |
| Vertex | 56 bytes | float32 position[3], normal[3], UV[2], tangent[3], bitangent[3] |
| Index / root | 4 bytes | uint32 vertex / node index |
| Cluster | 64 bytes | Eight uint32: first index, index count, containing group, refined group, section, material slot, unique vertex count, flags; float32 culling center[3]/radius; 16 reserved bytes |
| Group | 48 bytes | Four uint32: first cluster, cluster count, level, flags; transition center[3]/radius/error float32; 12 reserved bytes |
| Search node | 48 bytes | Four uint32: first child, child count, group or invalid, flags; transition center[3]/radius/error float32; 12 reserved bytes |
| Section | 64 bytes | Ten uint32: source section, material slot, first cluster/count, first group/count, first root/count, original rescue first index/count; float32 bounds min[3]/max[3] |

Terminal groups use a flag; they do not serialize infinity. Original clusters
have invalid refined-group ID. Child/group references and level direction are
validated once per immutable product. Source vertices are unchanged in v1;
coarse clusters use index-only simplification. No lossy position quantization,
sloppy fallback, dilation, or in-place vertex/attribute update is permitted.
Header layout ID 1 names the 56-byte payload layout, not an assumption about
native math-type padding. CG1/CG3 pack/unpack explicitly.

## GPU ABI and command/bin limits

Instance table stride is 192 bytes: current matrix at 0, previous submitted matrix
at 64, existing temporal-state vec4 at 128, temporal-identity vec4 at 144, then
eight uint32 at 160..188: stable source index/generation, product index/generation,
section-map base, command-range base, flags, and reserved zero. Matrices
follow the existing transposed GPU convention. The diagnostic enum belongs only
to Render's per-frame/view information, supplied in pass constants; it is not
Editor input state and is not duplicated per instance. Shader layout is std430 with
16-byte record alignment; CPU tests assert every offset before GPU use.

Per-command ABI is 20 bytes: uint32 indexCount, instanceCount, firstIndex;
int32 vertexOffset; uint32 firstInstance. firstInstance indexes a parallel
16-byte draw record: uint32 frame-instance index, stable cluster ID, triangle
base, flags. The shader resolves the instance through that record. This gives
both instance and cluster identity without relying on native draw ID. Rescue
records use invalid cluster ID and their source triangle base. Metadata is part
of the admitted scratch budget, not a free diagnostic allocation.
The explicit cluster variant shares readonly instance/draw tables at set 0
bindings 10/11 in vertex and fragment stages; legacy per-object/64-instance UBO
variants stay unchanged. These bindings follow the existing material 0..9 ABI.
Triangle IDs are cluster-local primitive IDs plus a cooked triangle base, not
`gl_VertexIndex / 3` on indexed geometry.

### CG4 compute control binding (2026-12-06)

The compute ABI uses ten scalar storage descriptors at set 0: immutable metadata,
instances, read-only view control, input/output queues, indexed arguments, draw
records, instance state, section mappings, and indirect dispatch arguments.
View control is a 240-byte std430 record in a 256-byte instance slice. It uses
safe-slot storage because the CG2 compute contract deliberately excludes uniform
buffers. Raster tables remain bindings 10/11; product serialization is unchanged.

Bin key: geometry/arena generation, material instance+binding revision,
pipeline+layout+shader revision, vertex ABI, pass/order domain, raster/depth state.
Only opaque reorderable work is admitted. A cluster never spans material slots.
CPU prepares stable bins on scene/product/material revisions, not camera cuts.

Fixed policy caps: 512 MiB resident cluster payload, 64 MiB per-view selection
scratch/arguments, at most 32 search levels, 128 triangles/128 vertices per
cluster, group target 16, simplify ratio 0.5, 64-lane initial traversal workgroup.
All size sums/products use checked uint64 arithmetic before narrowing. Queue
capacity covers every admitted search node and output capacity every admitted
cluster. Reserve source-section rescue commands separately. Admission rejects
whole instances before recording if bounds do not fit. Runtime append guards
remain immediate; finalization replaces every admitted section of a failed
instance with source rescue work in the same frame. Zero partial cuts allowed.

## Device feasibility versus effective RHI support

Standalone `vulkaninfo` identifies RTX 4070 Laptop, NVIDIA 617.42, Vulkan 1.4.351.
Raw support: multiDrawIndirect=true, drawIndirectFirstInstance=true,
maxDrawIndirectCount=4294967295, workgroup count=[2147483647,65535,65535],
workgroup size=[1024,1024,64], 1024 invocations, 49152 shared-memory bytes,
storage range=4294967295 bytes, storage offset alignment=16 bytes.

These are hardware facts, not common-RHI availability. Inspected
`GraphicsCapabilities` exposes storage range/alignment but no compute/indirect
contract. Vulkan logical-device creation does not enable multiDrawIndirect or
drawIndirectFirstInstance today. CG2 must query/enable those features, expose
effective neutral capabilities/limits only after its pipeline/recorder/graph
consumer works, and keep OpenGL conventional. No backend object is inspected
through Runtime. Hardware probing used a separate Vulkan utility. CG0 closes
feasibility and records this gap; it does not pre-implement CG2 or advertise
unsupported features merely to make a capability checkbox green.

## Diagnostics and Editor input

Freeze Render's data-only view enum: 0 Lit, 1 ClusterID, 2 Triangles, 3 LODLevel.
SceneEditor owns V handling, cycling and focus/text-capture rules; Render sees
only immutable frame diagnostic information. No Render dependency on keys,
Editor classes or workspace APIs. Releasing V and holding V must not cause
frame-rate-dependent cycling. A diagnostic view changes output shading only;
it does not alter the selected cut, material assets, residency or budgets.
Standalone consumers default to Lit and need no Editor input implementation.

Cluster colors hash stable product+cluster identity, not transient command order.
Triangle visualization uses a stable primitive identity or explicit barycentric
data with a capability-gated implementation. LOD colors derive from cooked
group level. Do not add required mesh/geometry shaders, fillModeNonSolid, or
fragment barycentric extensions just for diagnostics. Wire the real Render
cluster/LOD views with CG4; their full Editor integration belongs to CG5.
The early triangle shader and Editor shortcut are pulled forward below.
CG0 freezes this interface; it does not fabricate cluster IDs before cooking.

## Frozen acceptance and measurement policy

Retain CG0's initial targets: 1 px nominal error with 0.5/1/2/4 sweep; >=75% fewer
triangles at the isolated far view; selection/setup <=1 ms GPU p95; >=20% lower
many-instance preparation+record CPU median against existing instancing; dense
total GPU median >=10% lower, many-instance GPU p95 <=+5%; fallback CPU median
increase <=max(0.05 ms,5%) and GPU p95 <=max(0.10 ms,5%). Include selection,
zero-command tails, rescue storage, original RT/shadow geometry and retirement
overlap in accounting. No target is reported achieved by CG0.

Quality gates at 1920x1080, TAA/SSAO/fog off, PT/query shadows off, fixed exposure
and authored lighting: disabled image is byte-identical under stable inputs;
full-detail clustered coverage has zero new holes and color mean error <=1/255,
p99 <=2/255; normal angular p99 <=0.5 degrees; relative linear-depth p99 <=1e-4.
At nominal 1 px simplified detail, silhouette symmetric-difference area <=0.1%
of reference foreground and p99 contour distance <=2 px; normal angular p99 <=5
degrees and relative linear-depth p99 <=0.005 on common foreground interiors.
Exclude a documented 2-pixel silhouette band for interior depth/normal tests;
do not hide cracks there. Analytic shared-boundary cracks/overlaps are zero.
Material/seam regions additionally require base-color mean <=2/255 and p99
<=8/255. These are future implementation thresholds, not inferred measurements.
Diagnostic depth PNGs are normalized; quantitative physical depth/normal gates
require float readback or an analytic CPU oracle in CG3/CG4, not lossy PNGs alone.

Freeze three near/far pairs of 300 distinct completed-frame observations per
geometry fixture after >=120 warm-up frames per pose. These are conventional
repeatability baselines, not feature-on/off speedups. Capture actual graph hash,
API/config/driver/validation, revisions, modes, residency, source/visible work,
camera, viewport, native counts, and both CPU/GPU frame identities. No builds,
imports or tests during performance sampling. Native summary windows freeze
after their first 300 samples; later `summary_*` values are not fresh windows.
Use independently tagged observations. Each accepted window keeps one observed
foreground owner while the engine remains visible/non-minimized. Foreground
transitions discard the current observations and restart warm-up; record whether
the engine itself is foreground and match that state in later comparisons. No
foreground focus is claimed for background windows. MCP handles launch/ready/config/captures;
its catalog has no timed-replay/bulk-sample command, so the bounded sampler
reuses the existing JSON-lines client only for that missing operation.

### Early triangle diagnostic

The user pulled real triangle coloring forward into CG0. Editor V toggles only
Lit/Triangles while the scene canvas is hovered or keyboard-focused, excluding text entry,
modifiers and repeated key events. Render receives a frame diagnostic enum and
reports availability/effective mode; no key handling or Editor dependency enters
Render. Separate bound/instanced opaque PBR pipelines color raster PrimitiveId
through emission. Primitive identity is draw-local, not a persistent source ID.
No mesh expansion or fabricated cluster IDs. Unsupported materials/capabilities
retain their conventional pipeline. Cluster/LOD views remain unavailable until
the cooker and cut consumer supply their actual IDs. Triangle mode temporarily
uses raster without TAA/AO/fog; authored settings are restored on Lit return.

### CG1 source-admission correction (2026-12-06)

Both original Animals and isolated rhino contain nonmanifold edges. Blanket
rejection prevents the chosen scanned workload from being cooked. The pinned
regular simplifier supports explicit vertex locks. Adapter revision v2 locks
vertices on all source edges with incidence other than two, plus seams and
disconnected coincident vertices. It retains original geometry and terminal
stalls, with no welding, repair or permissive/sloppy simplification. Failed
coverage/structure/budget checks still reject the whole product. This changes
source admission, not the binary layout or numeric budgets. CG3 still must
establish geometric/cut/image correctness; no manifold-source guarantee is made.

The same source also contains repeated-index (raster-degenerate) triangles.
Adapter v3 preserves those triangles in full-detail/rescue coverage, locks all
incident vertices, and permits clusters with 1/2 unique vertices. No source
triangle filtering is performed. Invalid indices, nonfinite data and malformed
section ranges remain rejected. The dependency fingerprint changes; the ABI
stride/limits stay unchanged.

### CG3 bounds correction (2026-12-06)

Native Sponza exposed a sphere that missed an emitted vertex. Adapter v4
recomputes cluster radii against emitted geometry in double precision, rounds
outward, and propagates expanded bounds. Source geometry and ABI remain intact;
the dependency fingerprint invalidates earlier derived caches. Runtime caches
are cooked from decoded native vertices, whose compact precision differs from
foreign-source imports. See [CG3 evidence](../../../../.spec/journal/2026-12-06-render-cg3.md).

### Validation-cost correction (2026-12-06)

The user explicitly rejects full geometry re-audits, including normal offline
cook checks. Cook construction and focused fixtures establish the geometry;
normal serialization/load retain identity, integrity, decoded index bounds and
metadata/link checks. Do not re-walk every cluster's vertices, rebuild unique
vertex sets or sort source triangles for coverage. Product bytes/schema/cache
identity are unchanged. [CG4 evidence](../../../../.spec/journal/2026-12-06-render-cg4.md).

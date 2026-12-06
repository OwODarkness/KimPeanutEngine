# CG2 — Compute, Indirect Submission, and Graph Hazards

- Status: complete, 2026-12-06; bounded Vulkan/OpenGL evidence linked below. Dependencies: [CG0](CG0.md).
- Owners: Graphics/RHI command/device lifetime; Render graph scheduling/access.
- Consumer: [CG4](CG4.md); status: [roadmap](../TODO.md).

## Concrete outcome

Extend existing neutral pipeline, binding, buffer, recorder, capability and graph
contracts for one compute-produced indexed-draw consumer. Existing shaderc stage
support and storage descriptors are reusable; they do not constitute a complete
compute pipeline or safe indirect-buffer API today.

## Plan

1. Add a focused compute pipeline description/handle through the existing
   pipeline owner/cache and shader preparation path. Describe compute storage
   access and descriptor stage visibility explicitly. Validate workgroup counts,
   shader/layout compatibility, offsets/ranges, storage access, and device limits.
   Compute dispatch must occur outside graphics render-target recording scopes.
2. Extend buffer creation usages to express storage-write plus indirect-read and
   vertex/index/storage combinations. Preserve existing `BufferRole` callers;
   audit creation, validation, backend mappings, fake backend and reflection.
   Do not merely reinterpret a storage allocation as indirect-capable.
3. Add checked direct compute dispatch, setup-generated indirect compute
   dispatch, and indexed multi-draw indirect operations. Define the five 32-bit
   indexed argument fields including signed vertex offset, checked stride/range,
   alignment, maximum count, and zero-count behavior. No count-buffer extension
   is required; command arrays have CPU-known capacity and zero tails.
4. Capability-gate the complete Vulkan path, including compute/storage support,
   `multiDrawIndirect`, nonzero indirect first-instance support, and relevant
   per-stage limits. Split bins at device draw-count limits. Unsupported paths
   return explicit unsupported results; keep OpenGL on conventional geometry
   rather than add untested compute implementations or partial advertised support.
5. Extend graph buffer usages/stage intent and checked recording/provenance for
   compute read/write, indirect argument fetch, index/vertex input, and vertex
   shader storage reads. Declare reset -> setup -> traversal -> finalization ->
   raster dependencies and read/write versions, including argument buffers.
   Cover native source/access/destination masks and queue ownership on the
   existing graphics queue; no async compute queue is introduced.
6. Add a tiny GPU producer that writes one valid indexed command plus zero
   commands, and verify its raster result. Exercise same-buffer producer/consumer
   hazards, empty dispatches, invalid ranges, failed bindings, and skipped/failed
   required passes. Native GPU resource retirement follows existing serials.

## TODO and acceptance

- [x] Map concrete changes to existing owners and run placement evidence.
- [x] Implement compute pipelines, binding access/visibility, and capabilities.
- [x] Implement composable buffer usages and checked indirect ABI.
- [x] Implement dispatch/indirect dispatch/indexed multi-draw on Vulkan.
- [x] Extend graph declarations, compiler, resource bindings, and checked recorder.
- [x] Update fake backends and targeted Graphics/graph/command-consumer contracts.
- [x] Run Debug Vulkan MCP producer/consumer raster fixture with zero validation
  errors; capture failure/recovery and no-resource-leak evidence.
- [x] Verify OpenGL conventional rendering and explicit unsupported operations.

Validation: common RHI/public-header changes require the affected dependency and
direct-consumer build/test closure, not automatic full CTest. Start with
`GraphicsContractTest`, `RenderGraphTest`, `RenderSystemTest`, and `GraphicsSmoke`;
select actual affected cases after CTest preview. Build the engine for MCP
runtime evidence. No performance claim is based on the tiny fixture.

## Implemented contract

`ComputePipelineDesc` uses the existing Graphics pipeline handle/manager and
RenderResourceResolver cache. Creation reflects prepared SPIR-V once: fixed
local sizes, effective invocation limits, scalar storage buffers in set zero,
and exact descriptor access/visibility. This initial contract rejects images,
uniforms, push constants, specialization local sizes and shared variables.
`max_compute_shared_bytes` is consequently zero. No backend types enter Render.

`BufferDesc.usages` explicitly replaces its legacy role when nonzero; old
role-only callers retain their vertex/index/read-only-storage behavior.
GPU-only allocations have one native buffer per frame slot. Writable storage
and indirect usages are declared at allocation. Sets referencing frame-slot
buffers are frame-local; persistent sets cannot capture one slot accidentally.

Indexed arguments are 20 bytes: index count, instance count, first index,
signed vertex offset, first instance. Dispatch arguments are three uint32 words.
Offsets and strides are four-byte aligned; the final argument must fit the
allocation. A zero count emits no draw after validating state and range. Vulkan
splits CPU-known capacities at maxDrawIndirectCount; tails contain zero commands.
GPU producers bound dispatch counts and indexed fields. Normal submission never
reads GPU arguments back.

Graph buffers carry compute storage, indirect-fetch, vertex/index-input and
vertex-shader storage intents. Checked descriptors validate access and stage
provenance; required producer rejection prevents dependent commands. Vulkan
barriers stay on the graphics queue, with ignored queue-family indices,
all-command memory dependencies and precise destination stage/access masks.
Pipeline/buffer callers retire submitted users before destruction; the fixture
waits for the submission serial and readback before releasing resources.

The opt-in `render.geometry.compute_fixture` command owns a 96x96 graph with
reset/setup/traversal/finalization/raster passes. It checks one green indexed
triangle, three zero commands, vertex offset -1 and first instance 7 through GPU
pixel readback. Empty and rejected-pass modes exercise recovery. OpenGL returns
explicit unsupported results and continues conventional scene rendering.
See the [execution journal](../../../../.spec/journal/2026-12-06-render-cg2.md)
for observed evidence and outstanding gates.

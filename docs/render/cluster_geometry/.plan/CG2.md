# CG2 — Compute, Indirect Submission, and Graph Hazards

- Status: proposed. Dependencies: [CG0](CG0.md).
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

- [ ] Map concrete changes to existing owners and run placement evidence.
- [ ] Implement compute pipelines, binding access/visibility, and capabilities.
- [ ] Implement composable buffer usages and checked indirect ABI.
- [ ] Implement dispatch/indirect dispatch/indexed multi-draw on Vulkan.
- [ ] Extend graph declarations, compiler, resource bindings, and checked recorder.
- [ ] Update fake backends and targeted Graphics/graph/command-consumer contracts.
- [ ] Run Debug Vulkan MCP producer/consumer raster fixture with zero validation
  errors; capture failure/recovery and no-resource-leak evidence.
- [ ] Verify OpenGL conventional rendering and explicit unsupported operations.

Validation: common RHI/public-header changes require the affected dependency and
direct-consumer build/test closure, not automatic full CTest. Start with
`GraphicsContractTest`, `RenderGraphTest`, `RenderSystemTest`, and `GraphicsSmoke`;
select actual affected cases after CTest preview. Build the engine for MCP
runtime evidence. No performance claim is based on the tiny fixture.

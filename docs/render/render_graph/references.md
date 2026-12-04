# Render Graph Completion Reference Study

Date: 2026-11-28. Questions: how to separate editable composition from compiled
pass algorithms, and how to divide clustered-light assignment, GPU storage and
shading. This study informs [RG3](.plan/RG3.md) and [RG6](.plan/RG6.md).
Source was read through the GitHub connector; web fetch returned cache misses.
No source is imported and no reference license or backend assumption is inherited.

## Existing foundation: Sakura

The [pinned Sakura study](sakura_analysis.md) remains authoritative for the
original Render/Graphics split. This chat also inspected dependency-analysis
source at `c0fdb2bb30074058cb98df98b8134559d13d67b0`. It retains access/state
dependency records and exposes dependency/topology inspection. Adopt inspectable
reason records, while retaining explicit content versions and physical storage
hazards rather than copying its last-access model.

## External composition: Falcor

Repository: NVIDIAGameWorks/Falcor, `master`, inspected commit
`759aad033ff610fb0d82c74f7e0a508d0096d5f2`.

- [scripts/MinimalPathTracer.py](https://github.com/NVIDIAGameWorks/Falcor/blob/759aad033ff610fb0d82c74f7e0a508d0096d5f2/scripts/MinimalPathTracer.py)
  creates registered passes, sets parameters, connects named ports and marks
  an output outside the C++ renderer.
- [Source/Falcor/RenderGraph/RenderGraph.h](https://github.com/NVIDIAGameWorks/Falcor/blob/759aad033ff610fb0d82c74f7e0a508d0096d5f2/Source/Falcor/RenderGraph/RenderGraph.h)
  exposes pass/edge/output mutation, compilation and execution, and records
  recompile state when the graph changes.

KimPeanut adaptation: use a typed native pass catalog plus external composition;
start with strict JSON for deterministic validation and source-mapped edits.
Preserve the existing compiler and Graphics ownership. Keep shader/native ABI
validation and candidate retirement explicit. Do not copy Python execution,
pass-to-pass mutable dictionaries, string-driven native binding or assume that
graph compilation alone provides transactional reload safety.

## Clustered lighting: Filament

Repository: google/filament, `main`, inspected commit
`863e7d72420e99f4efbed8cafa6a343f3407018d`.

[filament/src/Froxelizer.h](https://github.com/google/filament/blob/863e7d72420e99f4efbed8cafa6a343f3407018d/filament/src/Froxelizer.h)
separates view/projection preparation, light assignment, packed froxel/record
data and GPU commit. It exposes cluster dimensions and CPU-visible records for
inspection. This header supports studying a CPU assignment path independently
of a GPU compute implementation; it does not establish a KimPeanut speedup.

KimPeanut adaptation: Render owns conservative assignment and a versioned
grid/index ABI, while Graphics owns physical buffers and publication. Use a CPU
oracle before adding GPU assignment. Derive capacities, indexing and depth
conventions from current consumers; do not copy packed limits or assume Vulkan/
OpenGL storage/compute contracts already exist.

## Modular authoring follow-up (2026-11-29)

Question: how to keep per-pipeline authority while making a local agent edit
small and testable? Re-read Falcor's pinned MinimalPathTracer.py and RenderGraph.h
at `759aad033ff610fb0d82c74f7e0a508d0096d5f2` through GitHub MCP.

The script builds a named graph in a factory function, creates registered pass
instances, connects public named ports and marks its output, then registers the
graph with the host. RenderGraph.h exposes per-graph create/name/update/output
operations; updatePass documents recreation in place and mRecompile records
graph changes. Those sources support scoped graph composition and inspectable
native interfaces. They do not establish JSON fragments, incremental validation
certificates or safe transactional GPU rollback.

KimPeanut design inference: use explicit per-renderer roots, feature-owned typed
fragments and immutable closure revisions; flatten to the existing compiler.
Cache unchanged source/native-contract checks, but retain complete assembled
hazard analysis for structural edits. A warm trial still requires owner-scoped
history/export/AS isolation under RG4. Avoid copying mutable in-place updates or
assuming that splitting files alone gives independent runtime state.
Concrete adaptations: [RG3.5](.plan/RG3.5.md), [RG3.6](.plan/RG3.6.md).

## Local constraints that override reference convenience

RG5 instance-capacity reference (2026-12-03): bgfx
[`examples/05-instancing/instancing.cpp`](https://github.com/bkaradzic/bgfx/blob/692400475b7f1edb7987c154ee15bb465d84300a/examples/05-instancing/instancing.cpp)
selects explicit scalar/instanced programs and checks available transient instance
capacity. Adopt bounded frame ownership and comparative measurement. KimPeanut
keeps complete scalar fallback instead of omitting instances when capacity is
exhausted, and uses an ABI retaining previous transforms, identity and selection.

- Asset/Resource own loading and CPU preparation; Render consumes prepared data.
- Common contracts contain no native backend types.
- Logical versions, physical overlap, failed output and submitted history must
  be explicit before graph transforms are automated.
- Draw instancing and clustered lighting optimize different work granularities.
- Performance claims require matched local experiments and correct fallbacks.

## RG6 implementation follow-up (2026-12-04)

Re-read the pinned Filament `Froxelizer.h` above. Its distinct prepare,
light-assignment, CPU-readable records and GPU commit operations support a CPU
oracle independently of compute. KimPeanut uses its own conservative view-cell
AABBs, shared-corner/depth preparation and per-depth candidate filter. Render owns
that algorithm/cache/ABI; existing frame and backend owners retain allocation and
submission safety. No reference source, packed light limit or native type was
imported. The measured workload and limitations live in the RG6 journal.

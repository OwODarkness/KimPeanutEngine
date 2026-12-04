# Render Graph Plans

**Status: RG1 foundation changes implemented with scoped correctness evidence;
RG2 current-consumer measurement/inspection is implemented (2026-11-29); RG3's
production declaration migration, RG3.5 modular authoring and RG3.6's CPU agent
workflow and RG4's scoped native transactions are verified; broader RG4 stress
and RG7--RG8 remain open. RG5's bounded opaque G-buffer consumer has scoped
correctness and performance evidence (2026-12-03); RG6 CPU clustered lighting has
scoped Vulkan/OpenGL correctness and optimized Sponza evidence (2026-12-04).**
Read the [completion overview](overview.md) for the current component map and
[RG0 analysis](.review/RG0.md) for source-backed capability and correctness gaps.
The R3 design below is preserved as foundation/history; its stage non-goals and
future-tense migration descriptions do not describe current feature completion.

**Parent module:** [Render plans](../PLANS.md)

**Roadmap:** [Render Graph TODO](TODO.md)

**Concrete stages:** [completion roadmap](TODO.md#completion-program), historical
[R3](../.plan/R3.md), [R4](../.plan/R4.md), and affected [R5](../.plan/R5.md).

## Completion architecture

One resolved composition per renderer context lowers into the existing
Render-owned graph. Native pass contracts define typed ports, parameters,
requirements and callbacks.
Asset loads source and tracks dependencies; Resource prepares neutral CPU
artifacts; Render performs semantic lowering using its catalog. No loader may
introduce an Asset-to-Render cycle or make Render open arbitrary files.

RG3.5 implements modular authoring over the verified v1 migration baseline, with
explicit per-context root selection and thin pipeline roots over
feature-owned typed fragments. Asset/Resource publish an immutable dependency
closure; Render resolves namespaces/interfaces and checks the assembled graph.
Shared immutable definitions do not share native mutable history or activation.
See [RG3.5](.plan/RG3.5.md) for source boundaries and migration, and
[declarations](declarations.md) for implemented syntax and startup selection.

Agents discover one component's source/interface/consumers and validate only
changed inputs plus their necessary consumer closure. Reuse revision-matched
evidence, with expensive assembled checks in bounded background work; required
pending checks cannot authorize a candidate. [RG3.6](.plan/RG3.6.md) defines the
focused recipe and warm test loop. [Agent workflow](agent_workflow.md) documents
the implemented CPU contract; [RG4](.plan/RG4.md) owns safe live activation.

Compiled plans retain content dependencies, physical ordering, liveness/export
provenance and source locations. A frame pins coherent plan, parameters, scene,
shader revisions and bindings. Execution checks declared command contracts and
publishes outcomes; Graphics retains physical state and safe retirement.
Logical versions do not imply distinct physical allocations.

Measurement derives from graph instances and execution/resource events. Baseline
timing, work counts and outcomes extend automatically with graph edits; inspector
and agent exports consume one dynamic catalog. Native query capacity/retirement
stays in Graphics. Domain-specific metrics have typed producers; fixed Render
pass enums cannot remain the measurement registration authority.

External declarations express supported composition without C++ rebuilds. They
cannot invent a native operation. Shader edits use shader processing and ABI/
pipeline validation. Candidate preparation and first-frame recovery must retain
last-good state; publication alone cannot undo GPU writes.

Render draw scheduling extends existing draw-list/recorder owners inside explicit
ordering domains. Clustered assignment belongs to Render lighting and reduces
local-light shading separately. Strategies describe legal transformations and
evidence; agents inspect/choose experiments over Runtime commands. The frame
executor embeds neither an LLM nor unrestricted optimization search.

Concrete designs: [core](.plan/RG1.md), [inspection](.plan/RG2.md),
[external declarations](.plan/RG3.md), [activation](.plan/RG4.md),
[modular authoring](.plan/RG3.5.md), [agent iteration](.plan/RG3.6.md),
[draw scheduling](.plan/RG5.md), [clustered lighting](.plan/RG6.md),
[strategies](.plan/RG7.md), [acceptance](.plan/RG8.md).
The [reference study](references.md) records pinned source and adaptation limits.

CPU clustered local lighting extends the existing deferred pass under [RG6](.plan/RG6.md).
Render/light owns conservative assignment, versioned packing and exact-input reuse;
FrameContext owns fence-safe upload handles. Graphics extends its existing buffer
and descriptor owners with common read-only storage. Both lighting paths consume
the same bounded admitted records. The graph records this CPU-uploaded data as a
retained external read; GPU assignment would require explicit buffer writes/reads.

## Implemented RG1 contracts

Compiled passes retain content-read, preserving-write, explicit-success and
storage-order dependencies. Only the first three propagate failed content.
Content liveness is established before storage anti-dependencies; old-version
readers precede later overwrites of the same allocation. Conflicting constraints
fail compilation. Logical versions share storage; they do not request copies.
Unproduced exports and unsupported ranges/kind combinations fail validation.

The compiled resource catalog carries imported/transient ownership and optional
neutral target/buffer descriptions. Production texture descriptions reuse target
and history owners. Frame-relative extents are explicit. Bindings check storage
compatibility, version consistency, mutable aliases and executable attachment
operations. Attachment recording currently covers one complete physical target;
partial-target writes, feedback sampling and unsupported load overrides fail.

Every declared usage reaches Graphics with stage intent. Graphics owns physical
state, shader-stage visibility and write hazards. OpenGL uses its implicit
synchronization contract. Vulkan handles same-layout writes and changed reader
stages, including fragment ray-query consumption. Imported targets retain backend
state across frames; graph completion never resets them to an invented state.
Failed recording may still submit the already recorded commands during the normal
frame unwind. Those transitions remain real; the failed output is not accepted
as history. Recovery from a native submission/device failure requires backend
recovery and is not established by graph failure tests.

Renderer callbacks receive a local checked recorder. Typed frames reject the
unchecked CPU cursor adapters. The executor owns attachment
brackets, transitions and transient leases. Descriptor descriptions are retained
at creation, and actual bindings are checked against declared attachment scopes,
storage read/write intent and AS/buffer groups. Prepared immutable mesh, material,
uniform, environment and reference-table reads use the explicit retained-input
contract. This is a native pass ABI promise, not shader-instruction reflection.
The external application presentation callback retains its host-owned contract.

Binding validation reuses a bounded set of four exact certificates over immutable graph identity and
generational physical bindings. Unchanged bindings reconstructed for another frame
reuse that certificate; changed bindings receive full checks before recording.
Descriptor checks are cached per pass/handle. Heavy structural graph analysis
stays at compile time. Necessary native readiness and generation checks remain
immediate; no asynchronous result is treated as a safety proof.

Outcomes distinguish recorded execution, reused output, failure and dependency
skips. Reuse relies on the pass owner's signature and records no write transitions
or attachment clears. Scene transforms, TAA/PT histories, shadow caches and AS
build caches are committed or invalidated at submitted-frame acceptance.

Transient texture leases borrow Graphics pool handles. Views expire on release,
the next acquisition, abort or executor destruction. Returning a lease does not
destroy an imported target or imply GPU completion: Graphics quarantines pooled
storage by submission serial. Logical first/last use is a different interval.
The existing live/pooled/quarantined estimates and native allocation metrics keep
their separate meanings. General transient storage buffers remain consumer-gated
in RG6; current AS input/scratch groups are Graphics-owned imports. Eager variants
remain intact and coverage uses all current condition bits.

## Preserved R3 foundation design

The following describes the original raster migration and its contracts. The
completion architecture extends it; historical R3 gates remain historical.

## Objective

Replace the closed, manually executed fixed pass schedule with one declarative
graph that becomes the authority for pass dependencies, stable ordering,
conditional reachability, logical resource versions, and cross-pass lifetime
and transition planning. Preserve the current renderer, frame lifecycle,
material system, command-recording seam, and Vulkan/OpenGL behavior while
creating a clean dependency surface for later ray tracing.

The graph solves this specific problem:

> Render currently declares coarse pass reads and writes, but a separate fixed
> cursor executes the passes and backend-private target code performs state
> transitions without whole-frame dependency knowledge. Ray-tracing builds,
> storage outputs, and raster consumers would multiply those hidden ordering
> and synchronization relationships.

## Architectural boundary

```text
Runtime / Editor
      ↓
RenderSystem
  frame bracket, failure policy, external presentation hook
      ↓
DeferredRenderer
  scene policy, visibility, lights, materials, pipelines, frame packet
      ↓ declare
RenderGraphBuilder
  pass nodes, logical resource versions, access/usage/stage declarations
      ↓ compile
CompiledRenderGraph
  validated DAG, stable order, live passes, lifetimes, transition intents
      ↓ execute
RenderGraphExecutor
  physical resolution, barriers/pass boundaries, pass callbacks, profiling
      ↓
Graphics/RHI
  allocation, native translation, command streams, synchronization, retirement
```

The renderer is not replaced. `DeferredRenderer` stops manually invoking a
second authored pass order, but it remains the owner of deferred-rendering
policy and the implementation of each pass's recording work.

## Declaration, compilation, and execution

### Declaration

Declaration is CPU-only and makes no Graphics calls. A pass supplies:

- a stable name or typed identity;
- logical resource reads and writes;
- usage, pipeline stage, and attachment operations where relevant;
- an execution callback;
- optional condition, side-effect, external-owner, and profiling metadata.

The declaration API describes the render pipeline, not GPU pipeline objects.
`graphics::PipelineHandle` remains immutable executable state selected by the
renderer/material system and bound inside the execution callback.

### Compilation

Compilation validates and produces an immutable plan:

- reject invalid handles, cycles, reads without producers, incompatible uses,
  ambiguous writes, and illegal external/terminal dependencies;
- preserve declaration order as the deterministic tie-break between otherwise
  independent nodes;
- find passes reachable from exported outputs or explicit side effects;
- calculate logical-resource first/last use;
- produce portable transition intents without native Vulkan/OpenGL values;
- cache the plan until topology or resource descriptions change.

Compilation should normally occur outside an active backend frame. Per-frame
values and visibility change the execution packet, not the topology. A feature
whose I/O shape changes must select or rebuild a graph variant explicitly.

The immutable compiled plan is distinct from a short-lived frame instance. The
frame instance supplies current imported handles, enabled conditions, and
references to the immutable render packet. Pass callbacks therefore do not
capture frame-local references when the structural plan is compiled.

### Execution

The executor receives a valid compiled graph, the active `FrameContext`, the
common `CommandRecorder`, current imported resources, and the immutable render
frame packet. For every live pass it:

1. resolves logical resources to Graphics-owned physical handles or views;
2. applies the compiled transition intent through the common Graphics contract;
3. begins the declared attachment/presentation boundary when supported;
4. invokes the pass callback with a short-lived `RenderGraphPassContext`;
5. ends the boundary, records the outcome/profiling data, and releases
   transients after their last safe use.

The callback records `BindPipeline`, bindings, draw/dispatch, and later
acceleration-structure or ray commands. It never receives a Vulkan/OpenGL
command buffer or native resource.

## Resource model

### Logical handles and versions

Use distinct typed logical handles for textures and buffers, with an extension
point for acceleration structures:

```cpp
struct GraphTextureHandle { uint32_t resource; uint32_t version; };
struct GraphBufferHandle  { uint32_t resource; uint32_t version; };
```

The resource flow is an SSA-style chain and is authoritative for dependency
meaning: every write consumes the caller-selected prior version and returns a
new version for later passes. Fluent `pass.write()` helpers may improve caller
ergonomics, but they must preserve this explicit version lineage and must not
allow two writes to the same logical resource in one pass.

Exact representation is an implementation decision, but the semantic rules
are fixed:

- a handle identifies one logical resource version inside one graph;
- a handle also carries or is validated against a graph generation/compile
  epoch, so cross-graph and stale-handle use is rejected deterministically;
- a write produces a new version; readers name the version they consume;
- logical handles do not imply physical ownership or expose API-native state;
- physical handles are resolved only by the executing pass context and are not
  retained after their documented lifetime;
- graph handles do not enter `RenderWorld`, Gameplay, Asset, or persistent
  material records.

### Resource kinds

- **Imported:** an existing persistent resource owned by a renderer or Graphics
  manager. The graph references it and never destroys it. Its import declares a
  portable initial usage and execution reports its final usage to the Graphics
  state owner.
- **Transient:** declared by description; Graphics allocates/reuses the physical
  object, while the graph computes its logical lifetime.
- **Exported:** an output whose lifetime or side effect must survive graph
  culling, such as SceneColor, capture output, or presentation.

R3 first imports the current persistent targets. Transient creation lands only
after raster execution parity. Aliasing is a later measured optimization.

### Access vocabulary

`Read`/`Write` alone is not enough to infer synchronization. Each use needs at
least:

```text
logical handle + access + usage + pipeline stage
```

Initial usages cover color/depth attachment, sampled, storage, transfer source,
transfer destination, and presentation. R3 starts with whole-resource ranges
and one graphics queue. Subresources, queue ownership transfer, async compute,
and acceleration-structure-specific usages are gated extensions.

Do not require every immutable mesh or material texture to become a graph node
in the first stage. Track resources that carry hazards or lifetime relationships
between passes; expand coverage when a concrete producer/consumer requires it.

## Ownership and lifetime

| Concern | Owner |
| --- | --- |
| Scene, material, visibility, and pass policy | `DeferredRenderer` / Render |
| Frame bracket and application failure policy | `RenderSystem` |
| Logical graph and compiled dependency plan | Render Graph / Render |
| Persistent render targets and GPU objects | Existing Render owner through Graphics handles |
| Physical transient allocation and recycling | Graphics/RHI |
| Native layouts, barriers, queues, submission | Vulkan/OpenGL backend |
| Command contents of one pass | Render pass callback through common recorder |
| Safe retirement after submitted work | Graphics/RHI |

The graph may compute a logical lifetime interval, but it never frees a native
object directly. Imported resources retain their original owner; transient
resources retire through Graphics frame/fence safety.

## Relationship to current classes

- `RenderSystem` remains the Runtime-facing facade and frame-lifecycle owner.
- `RenderSceneCoordinator` continues publishing one immutable frame-scoped
  scene input.
- `DeferredRenderer` prepares the frame packet and declares the graph.
- Existing `Record*Pass` methods initially become execution callbacks; do not
  create a speculative virtual class hierarchy per pass.
- The compiled plan replaced the fixed sequence as the execution authority once
  per-frame parity against it was proven on both APIs; the fixed sequence and
  its executor no longer exist.
- `FrameContext` remains the owner of frame-local uniform ranges and binding
  sets; the graph does not absorb it in R3.
- Graphics remains an executor, allocator, and synchronization owner rather
  than the owner of scene/pass policy.

## Conditional and external work

Conditional capture and Editor composition must stay explicit:

- a pass needed only for diagnostic conversion may be disabled or absent in a
  compiled variant, but its producer/consumer rules remain statically valid;
- a SceneColor capture exports the existing target and does not invent a
  conversion write;
- Editor composition is an external terminal side effect that reads SceneColor;
- a required producer cannot depend solely on a condition that its consumer
  does not share;
- execution failure preserves the existing failed-frame rule: do not present
  partial required output as a successful frame.

## Ray-tracing extension path

R3 does not implement ray tracing. It must, however, leave a direct extension
path:

```text
geometry buffers → BLAS build/cache
BLAS + instances → TLAS build/update
GBuffer + TLAS   → ray-query lighting or ray-tracing output
RT output        → composite / tone map / capture
```

Render will declare which geometry/instances participate and when a build or
update is required. Graphics will own native acceleration structures, scratch
storage, build commands, synchronization, and retirement. OpenGL may omit these
passes through an explicit capability/fallback path; it must not emulate native
ray-tracing objects in the common contract.

The user-planned ray-tracing work now unlocks this extension as the separate
[R4 stage](../.plan/R4.md). R4 first selects one consumer and restores a clean
validation baseline; it does not treat the existing raster graph as already
capable of buffer/AS synchronization or ray dispatch. The initial integration
imports a Graphics-owned TLAS, following the incremental pattern established by
the Sakura study, before graph-scheduled AS builds expand the contract.

R4.6 is a bounded validation extension beyond the hybrid shadow consumer. It
uses a dedicated RT-pipeline graph variant whose primary visibility comes from
camera rays rather than the raster G-buffer, while the graph remains
authoritative for TLAS consumption, accumulation history, storage output,
resolve, and capture ordering. The execution design lives in the
[R4.6 plan](../.plan/R4.6.md), while the canonical contract lives in the
[R4.6 spec](../../../.spec/specs/render-r4-6-cornell-path-tracing.md); it does not
make a general path-tracing renderer part of this architecture.

## Performance policy

The graph is justified by correctness and dependency pressure, not an assumed
speedup. The current issue-9.7 evidence makes per-frame CPU cost a first-class
constraint:

- compiled topology is reused while unchanged;
- declaration/compilation/execution CPU times are reported separately;
- the raster migration must not materially regress the fixed Sponza profile;
- graph work does not claim to solve draw submission, descriptor, or packet
  costs that exist inside pass callbacks.

## Reference gate

The Sakura source study is complete at pinned commit
`c0fdb2bb30074058cb98df98b8134559d13d67b0`; see the
[source-backed analysis](sakura_analysis.md). It confirms the renderer/graph/RHI
ownership split while refining the handle generation, cached-plan/frame-instance,
and imported-state contracts.

Sakura's explicit phase pipeline, typed frame-scoped handles, resource pools,
and imported-state tracking are useful. KimPeanut deliberately does not copy
its every-frame compilation, unversioned last-access dependencies, string-based
automatic binding, raw CGPU pass contexts, or incomplete multi-queue/aliasing
surface. R3.1's formal plan review is complete and closed the pre-R3.2
decisions, so no further reference is required unless a future stage identifies
a concrete unresolved question.

## Non-goals for R3

- Replacing `DeferredRenderer` or `RenderSystem`.
- A renderer/plugin marketplace or arbitrary runtime pass registration.
- A new material, scene, ECS, or asset system.
- Vulkan/OpenGL objects in common Render contracts.
- Multi-queue scheduling, async compute, pass merging, or subpass synthesis.
- Memory aliasing before non-aliasing transient reuse is correct and measured.
- Ray-tracing pipelines, BLAS/TLAS implementation, or denoising.
- Solving issue-9.7 command-recording cost merely by changing scheduling.

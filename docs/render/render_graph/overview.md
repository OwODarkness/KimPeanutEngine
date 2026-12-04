# Render Graph Completion Overview

The goal is an agent-readable rendering framework whose pipeline can be
understood, verified and changed through explicit contracts. It should also
schedule eligible draw work and offer measurable optimization strategies.
Measurement follows graph structure and execution automatically, so new instances
become observable without maintaining a separate profiler pass list.
This overview describes the architecture; implementation steps belong in the
linked component plans.

**Status: RG1 foundation and RG2 current-consumer measurement/inspection implemented with scoped evidence, 2026-11-29.**
RG2 scope/limits: [review](.review/RG2.md). Full
acceptance is tracked in [RG1](.plan/RG1.md). Compiled graphs, typed
bindings, pass execution, pooled targets and profiling exist. External pipeline
declarations now own production composition under [RG3](.plan/RG3.md), with
scoped raster/hybrid/PT and source-only restart evidence. RG4 native transactions
and RG5 bounded opaque G-buffer instancing now have scoped evidence. CPU clustered
lighting under RG6 now has scoped evidence;
the agent strategy interface remains proposed. The [RG0 analysis](.review/RG0.md)
separates implemented behavior, reproduced gaps and unverified runtime paths.

RG3.5 separates feature-owned declarations from renderer-scoped roots;
[declarations](declarations.md) documents its syntax and startup selection.
Startup loads source snapshots; explicit RG4 transactions can activate validated
composition and parameter edits without restart. [Agent workflow](agent_workflow.md) implements
focused discovery, revision-aware CPU checks and immutable candidates. Automated recipe
capture and matched edit-latency acceptance remain open. [RG3.5](.plan/RG3.5.md) and [RG3.6](.plan/RG3.6.md) contain
the concrete plans; [RG4](.plan/RG4.md) supplies safe activation and restoration.

## Three completion goals

1. **Complete the main components.** Make resource versions, dependency
   compilation, execution, synchronization, physical binding and lifetime
   contracts agree, including failures. Preserve the renderer and close
   affected R5 acceptance gates.
2. **Make the pipeline easy to modify.** Move composition and typed parameters
   into versioned declarations outside C++. Agents can inspect, validate,
   compare and activate them without rebuilding the executable. Registered
   algorithms remain native implementations; shaders use their artifact pipeline.
3. **Let the framework schedule and optimize work.** Extend visibility and draw
   preparation with legal ordering, batching and instancing. Add clustered
   local-light assignment as a separate lighting optimization. Explain strategy
   applicability and verify results.

## Architecture and ownership

```mermaid
flowchart TD
    A[External pipeline declaration] --> B[Asset and Resource CPU artifact]
    B --> C[Render pass catalog and graph compiler]
    S[Immutable scene and frame inputs] --> D[Render work preparation]
    D --> E[Draw scheduling and light assignment]
    C --> F[Compiled graph and frame executor]
    E --> F
    F --> G[Common Graphics commands and resource owners]
    G --> H[Vulkan and OpenGL]
    F --> I[Immutable explanations and measurements]
    I --> J[Agent inspection and strategy experiments]
    J --> A
```

Asset owns identity/loading; Resource owns derived CPU artifacts. Render owns
semantic pipeline validation, pass policy, draw/light scheduling and strategy
decisions. Graphics owns physical GPU objects, native synchronization, commands
and retirement. Runtime's existing command registry carries copied observations
and queued requests. Editor is an optional consumer. No model inference or
backend-native object is required in the graph.

The graph orders passes and resource hazards. Draw scheduling operates inside
declared ordering domains and cannot bypass graph dependencies. Clustered
lighting reduces local lights evaluated per shading point; it need not reduce
draw-call count.

## Components and detailed plans

| Component | Responsibility | Concrete plan |
| --- | --- | --- |
| Graph foundation | Resource/version semantics, dependency reasons, execution, binding and lifetimes | [RG1](.plan/RG1.md) |
| Measurement and inspection | Automatic graph-derived metrics, consistent snapshots, diagnostics and explanations | [RG2](.plan/RG2.md) |
| Declarative pipeline | External schema, registered pass contracts and compiler lowering | [RG3](.plan/RG3.md) |
| Activation lifecycle | Candidate validation, publication, compatibility, recovery and retirement | [RG4](.plan/RG4.md) |
| Draw scheduling | Immutable work packets, legal ordering, batching and instancing | [RG5](.plan/RG5.md) |
| Clustered lighting | Conservative light lists, resource ABI, fallback and cost attribution | [RG6](.plan/RG6.md) |
| Optimization strategies | Applicability, experiments, evidence and rollback | [RG7](.plan/RG7.md) |
| Integrated acceptance | Backend/lifecycle evidence and completion boundary | [RG8](.plan/RG8.md) |

## Completion boundary

The first complete framework has trustworthy execution, inspectable data-driven
composition, an accepted automatic draw-batching consumer, clustered lighting
with a correct fallback, and evidence-backed strategy experiments. Memory
aliasing, async compute, pass fusion, indirect submission and GPU visibility
remain consumer/measurement-gated extensions in the component plans.

No-rebuild editing covers supported composition, descriptions and parameters.
A new native algorithm or Graphics operation still needs compiled code. Shader
edits can avoid C++ compilation while requiring shader compilation and safe GPU
pipeline publication.

## Reading map

- [Analysis and findings](.review/RG0.md): source and acceptance gaps.
- [Architecture](PLANS.md): durable contracts and foundation design.
- [Roadmap](TODO.md): component status and dependency ordering.
- [Program spec](../../../.spec/specs/render-graph-completion.md): scope and acceptance.
- [Planning journal](../../../.spec/journal/2026-11-28-render-graph-completion.md): factual work and validation.
- [Reference study](references.md): pinned source and adaptation decisions.
- [Agent guide](AGENTS.md), [parent plans](../PLANS.md) and [parent roadmap](../TODO.md).

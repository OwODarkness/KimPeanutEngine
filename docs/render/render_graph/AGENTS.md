# Render Graph Documentation Guide

Read [repository instructions](../../../AGENTS.md), the
[Render guide](../AGENTS.md), this guide, [PLANS.md](PLANS.md),
[TODO.md](TODO.md), the [R3 stage design](../.plan/R3.md), and the
[Sakura analysis](sakura_analysis.md) before changing this submodule.

- Render owns pass policy, graph declarations, logical dependencies, and the
  compiled execution plan.
- Graphics/RHI owns physical GPU resources, native barriers, command encoding,
  submission, synchronization, and safe destruction.
- A graph resource handle is logical and frame/graph scoped. It must not escape
  into Gameplay, Asset, persistent material state, or backend-native code.
- Graph declaration and compilation perform no GPU work. Commands are recorded
  only during execution through the common `CommandRecorder` seam.
- Keep architecture in `PLANS.md`, current work in `TODO.md`, the concrete R3
  migration in `../.plan/R3.md`, formal stage reviews in `.review/`, and dated
  execution facts in `.spec/journal/`.
- The Sakura reference study and scoped R3.1 design review are complete, and R3
  is closed through R3.7 as a gate. Reference code is evidence rather than a
  template to copy; the R3 plan's unlock criteria are the path back into the
  extensions that gate covers.

## Completion program

Read [overview.md](overview.md), the source-backed [RG0 review](.review/RG0.md),
and the relevant [RG1--RG8 plan](TODO.md#completion-program) before changing the
completion design. These IDs are separate from historical R3--R7. The overview
stays architectural; concrete steps belong in this submodule's `.plan/`.
Keep proposed interfaces separate from implemented and accepted behavior.
Declaration loading stays in Asset/Resource; Render owns semantic composition.
Draw batching and clustered lighting are distinct Render consumers. No-rebuild
composition does not imply arbitrary new native algorithms avoid compilation.
Read [references.md](references.md) for adaptation boundaries.

# 2026-12-05 — real-time GI planning

## Request and baseline

The user requested an overview and concrete plan through world-space irradiance,
using a seven-stage image as a proposed progression. The image was treated as
design input, not implementation instructions or evidence of existing features.
Baseline: `503e9362ad902b1a5e32a6916a34220996a5c786`. Unrelated Live2D changes
were already present and remain untouched. No commit was requested this turn.

## Investigation and decisions

Read Render/module roadmaps, status, ownership/validation contracts and the
modular-documentation/engine-reference skills. Inspected lighting/G-buffer,
motion/submitted-transform history, TAA, targets, graph authoring/activation,
common Graphics pipeline/recorder/bindings and RT scene/dispatch contracts.
Confirmed the missing common compute dispatch and RG32F color format; a compute
stage enum alone is not execution support. Raster emissive is declared in the
material block but not emitted into the G-buffer.

Studied actual pinned Godot SSIL and RTXGI-DDGI descriptor/irradiance-query
source plus primary Lumen/DDGI references; findings and revisions live in the
[reference page](../../docs/render/realtime_gi/references.md). No source copied.
The Codex running-summary tool was unavailable in this environment; discovery
confirmed no callable replacement. This did not block repository work.

Added GI0 before the supplied sequence for a diffuse-only radiance source and
correct composition. Kept GI1–GI4 on bounded fragment passes. Chose one fixed
DDGI-style world volume for GI5 and brought minimal BVH tracing/hit lighting
forward from the supplied Stage 6, reusing existing Vulkan DispatchRays/AS.
Screen-only observations cannot independently update unseen transport. General
SDF tracing and multi-bounce remain overview scope. All GPU/time/memory/quality
figures are proposed targets or calculated payloads, not measured GI results.

## Changed documentation and ownership

Created `docs/render/realtime_gi/AGENTS.md`, `overview.md`, `PLANS.md`, `TODO.md`,
`references.md`, and `.plan/GI0.md` through `.plan/GI5.md`; added the execution
spec and this journal. Linked the module from Render plans, overview, roadmap
and project status. Runtime source, assets and generated products are unchanged.
Render policy reuses graph/history/scene operations; Graphics retains native
ownership. No dependency, thread or runtime resource lifetime changed.

## Validation

Level 0 applies: this is a documentation-only planning task. Before editing,
ran `tools/agent/placement.ps1` against the inspected temporal/RT/recorder
interfaces with `TemporalAaPass|ComputeRasterMotionSample|RayTracingScene|DispatchRays`;
structural checks passed (`build/gi-plan-placement-before.log`).
Final placement rerun also passed (`build/gi-plan-placement-final.log`), with
semantic review confirming the proposed reuse/ownership boundaries. Ran
`python build/gi_plan_doc_check.py`: 17 Markdown files and 695 local links/anchors
checked, with no new missing paths/anchors or trailing whitespace. The broader
parent-index scan found five unchanged historical anchor mismatches (three
R4.7 links in Render TODO, two AP1 links in project status); each was verified
against HEAD and left outside this task. `git -c core.safecrlf=false diff --check`
on the four changed tracked documentation indexes passed. New-file whitespace
was checked by the documentation script. Final diff inspection found only
the intended GI planning documentation and index additions for this task.

Design review clarified that irradiance is not directional radiance: unknown
screen directions use an explicitly low-frequency world/fallback substitute,
retaining the full sampling denominator and preventing double weighting by
coverage. It also made GI4 trace fallback conditional on gather rejection,
so adding screen probes does not imply unconditional duplicate pixel tracing.
Build/CTest/engine launches are intentionally skipped: no executable behavior
changed and no runtime acceptance is claimed. Generated check logs stay ignored.

## Remaining work

Implementation starts with GI0 only when requested. Planned budgets, visual
quality, off-screen response, unsupported-capability fallback and retirement
need their future tests and runtime evidence. Existing RG6/RG7/RG8 gates and
Shader Sandbox deferral are unaffected.

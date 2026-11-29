# RG3.6 review — 2026-11-29

Scope: [plan](../.plan/RG3.6.md) over 3cedc7c.
Contract: [agent workflow](../agent_workflow.md).
Evidence: [journal](../../../../.spec/journal/2026-11-29-render-graph-rg3.6.md).

## Findings and resolution

| Finding | Resolution/evidence |
| --- | --- |
| Command declarations initially sat in the Runtime workflow directory | Generator rejected the ownership mismatch. Declarations/provider now live under Render; Runtime supplies the Asset-backed execution callback. Audit reports zero unresolved sites |
| Diagnostic FNV hashes cannot certify exact input identity | Source cache compares bytes; full cache compares exact signatures after hash lookup. SHA-256 identifies source/candidate revisions. Forced collision, extent/build changes and stale-base cases pass |
| Pending or superseded results could be mistaken for a usable candidate | Distinct ticket states, immutable inputs, bounded workers/queue and no publication route. Context/discard/historical tests pass; live accepted graph stayed unchanged |
| A single inspection page would omit tail passes from cold comparison | Comparison assembles all bounded pages; agent results return a compact source-tagged summary |
| Failed compilation could overstate completed later phases | Rejected results distinguish a full compile attempt from uncertified graph/hazard/liveness/export checks |
| A CPU-valid root could disable the recipe's subject | Recipe checks require matching root/mode/extent/features/scope and enabled/live native leaves in the selected component. Negative TAA and all five supported CPU recipe/API combinations pass |
| Recipe guard used a generic tone-map name | Native recipe integration caught the mismatch; export recipe now names the production `render.raster_tone_map` contract |
| Persist failure after future consumption could leave an invalid future retained | Retire the completed future before persistence; expose persistence errors in the in-memory terminal report |

## Accepted CPU boundary

Asset source capture/cache/discovery/storage, neutral immutable overlays, Render
impact/composition, bounded Runtime validation and shared CLI/native/MCP contracts
have scoped correctness evidence. The offline helper completes twenty edits
without rebuild/restart; contexts retain separate tickets. Full-result caching
is process-local and verified against exact input, not trusted persisted reports.
No GPU factory, owner preparation or renderer mutation occurs on parser workers.

The native workflow ran beside the accepted Debug Vulkan graph through MCP.
Its generation/definition stayed fixed while frames advanced, and an inspected
capture rendered the R7 fixture. That is accepted-graph continuity evidence,
not a GPU test of the CPU candidate.

## Open exit gates

RG4 must provide scoped publication, device/provider/extent epochs, owner
preflight, history/AS isolation, capture leases, retirement and restoration.
Only then can candidate-tagged GPU measurements, twenty warm GPU edits and the
Vulkan/OpenGL/PT lifecycle/capture acceptance close. CPU recipes explicitly
report this gate and cannot certify fixture assets or actual device capability.

Recording-only structure rebinding is not certified; required full compilation
still runs for changed inputs. Consumer discovery is bounded to the configured
root and reused indices label their snapshot freshness. Embedded Runtime build
identity is a contract compiler stamp; the offline CLI uses its executable hash.
Matched RelWithDebInfo latency/performance targets remain unmeasured.

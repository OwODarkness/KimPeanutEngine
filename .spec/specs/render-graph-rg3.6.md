# RG3.6 — Agent pipeline workflow

Status: implemented/verified CPU scope; joint RG4 GPU acceptance remains open.

Implement [RG3.6](../../docs/render/render_graph/.plan/RG3.6.md) over 3cedc7c.
Provide offline source/interface/consumer discovery, exact-input cache reuse,
impact classification, immutable revisioned instance/source candidates, bounded
asynchronous full graph checks, focused recipes and shared CLI/MCP results.

Asset owns source discovery, capture, parse reuse and persistent workspace files.
Resource retains immutable CPU artifact preparation. Render owns native impact
metadata, semantic composition and validation. Runtime's focused authoring bridge
coordinates these owners and command tickets; it owns no GPU objects. CLI and MCP
consume the same bridge, with no engine launch needed for CPU operations.

Acceptance: describe SSAO/TAA without traversing the full renderer; discover known
root consumers; change only needed inputs; reject stale bases and invalid aliases;
reuse exact matching evidence including under injected diagnostic-hash collisions;
compare cached/cold checks; keep pending/superseded results distinct; persist
revision-tagged discovery/candidates/recipes; generate module-owned commands and
expose equivalent MCP operations. No candidate can activate through CPU validity.

The plan explicitly depends on RG4 for GPU trial/publication/restoration. Expose
that capability gate truthfully; no pointer swap, renderer teardown/recreation or
history reset is accepted as a substitute for isolated reversible trials. The
twenty-edit no-restart GPU exit remains jointly gated by RG4.

Validation maps to Asset source snapshots/cache, composition overrides/native
ABI, workflow invalidation/tickets/index/recipes and command/MCP consumers. Run
targeted tests after previews, real CLI/offline MCP checks, and live read-only
recipe observations for the accepted graph where available. Do not repeat the
1,024-condition migration oracle for workflow-only edits without changed semantics.

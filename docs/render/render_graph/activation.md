# Live pipeline transactions

RG4 extends the [CPU workflow](agent_workflow.md). Native registration lives in
Render's command module; Asset/Resource still load immutable source closures.
The executable and shared source files remain unchanged during an overlay trial.

## Agent loop

Use `pipeline_runtime(operation, request)` through MCP, or the corresponding
`render.pipeline.*` command with `request_json`. Existing offline tools remain
GPU-free. A ticket belongs to the process that validated it; an offline helper's
ticket cannot authorize a live renderer transaction.

1. `status` with `{"runtime":true}` obtains `renderer_context`, `active_root`,
   `active_revision`, epoch and current extent. Wait for `output_accepted:true`;
   initialized targets without an accepted startup frame are not last-good output.
2. `describe` the selected root/component in a named CPU authoring context.
3. `validate` an immutable parameter/source overlay with its `expected_revision`.
   Poll CPU `status` with `runtime:false` until `graph_valid`. Pending, discarded,
   historical and superseded tickets cannot authorize GPU work.
   Use `new_ticket:true` to repeat a GPU experiment over unchanged inputs;
   it reuses matching full CPU evidence instead of forcing a cold compile.
4. `activate` or `test` the ticket with the exact live identities below.
5. Poll runtime `status` with the ticket. A queued request is not acceptance.
   Tests restore automatically; activation retains one rollback generation.

```json
{
  "ticket": "<live-process-validation-ticket>",
  "renderer_context": 1,
  "expected_root": "<active_root from status>",
  "expected_active_revision": "<active_revision from status>",
  "frame_budget": 3,
  "memory_budget_bytes": 1073741824
}
```

`test` requires `gpu:true` when called through `render.pipeline.test`; the MCP
runtime wrapper supplies it. The frame budget is 1–120 accepted candidate frames.
An optional recipe also checks the existing CPU fixture/mode/extent contract.
The experiment runs in the explicitly targeted current renderer context; it does
not load a different gameplay fixture. Query Runtime stats to record the fixture,
camera and effective mode. Captures requested during a trial wait for restoration
or acceptance; they are not labeled candidate captures. To inspect an accepted
candidate image, activate it, capture, then rollback with fresh live identities.

`rollback` needs the same expected identities and an optional unique ticket ID.
It restores the complete retained generation. A settings/catalog/extent/texture epoch
change invalidates the retained rollback bank rather than reusing stale history.
`inject_failure:true` rejects the next required native recording callback inside
the candidate, for recovery checks; it never modifies the accepted renderer.

## Ownership and acceptance

Each generation owns its DeferredRenderer, frame targets, callbacks, temporal
history, shadow caches and AS state. Immutable prepared assets and resolved mesh/
material data are shared through their existing owners. Candidate histories start
empty, including scalar TAA changes; matching pass names do not reuse history.
Prepared shader/catalog data is pinned. Pipeline fragments are CPU dependencies
and can change or select a different root. Changed external shader/dependency
declarations reject until the Asset preparation path provides a matching catalog.
This path does not compile arbitrary shader source or new native algorithms.

At a frame boundary, Render rechecks the expected active revision and environment,
reserves bounded duplicate memory and prepares native owners against the actual
device. Lazy pipeline/descriptor checks still must pass during required recording.
The editor reads the retained accepted images during trial recording. If the
candidate blocks its external terminal, a retained-image presentation callback
keeps the editor usable while the failed graph remains failed in observations.

Required recording plus backend submission acceptance promotes a candidate.
`submission_accepted` and `gpu_completed` are separate facts. `active_revision`
names the accepted definition; `recording_revision` names a pending trial.
`last_good_revision` names the accepted fallback; `rollback_revision` is the
previous retained generation after promotion. Observations and candidate reports
carry graph/frame/serial identity so delayed GPU timing remains attributable.

Old renderer owners release after their referencing submission completes.
The reference serial includes retained-image reads by every trial presentation.
Graphics may further quarantine native AS/descriptors through its existing serial
retirement. The normal reload path does not call WaitIdle for old-generation
destruction. Existing resize and full shutdown safety waits remain in their
owners. Frame-slot descriptor caches invalidate at generation switches and free
only when their slots are safe to recycle.

## Bounds and limitations

There is one pending request, one trial, one rollback bank, at most two retired
renderer owners, and 32 retained runtime reports. A newer queued request supersedes
the old request before GPU allocation. Extra memory is checked against the request
budget (default 1 GiB, maximum 2 GiB) and available OS budget when available; the
reservation includes target/history/transient headroom and observed AS storage.
Reservations are conservative estimates, not native allocation measurements.
Resource allocation/recording can still fail, and restoration handles that failure.
The memory budget limits the reservation estimate; it is not a hard allocator cap
on driver allocations. Texture replacement invalidates retained PT bindings as
well as active bindings and supersedes an in-progress trial through the epoch.

Full-generation isolation deliberately trades preparation time and duplicate
memory for recovery. It does not claim fine-grained owner reuse, background GPU
creation, device-loss recovery, or shader hot reload. Source watching is not
automatic: capture/validate/activate uses the same transaction for each explicit
reload. The CLI can prepare and validate candidates, but only Runtime can trial
or publish them. See [RG4](.plan/RG4.md) for the full acceptance ledger.

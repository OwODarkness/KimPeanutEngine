# Asset Module Design

Location: `engine/runtime/asset/`

Documentation map: [architecture and stage plans](PLANS.md),
[current roadmap](TODO.md), and [local agent rules](AGENTS.md). The proposed
load-progress work is specified in
[Asset Loading Progress](../../.spec/specs/asset-loading-progress.md); this page
continues to describe the landed Asset implementation until those stages ship.

The asset module is the engine's "get me this file as a typed resource" layer. It dedups loads by path, assigns stable IDs, tracks which assets depend on which, and hands out resource payloads to the rest of the engine (renderers, audio, editor).

## Build ownership

The module is split into explicit targets so runtime consumers do not acquire
offline-import state accidentally:

- `AssetProduct` owns database-free content hashes and canonical product paths.
- `AssetNative` owns native Model and Texture serialization shared by runtime
  and import.
- `AssetRuntime` owns `AssetManager` and read-only runtime loaders.
- `AssetArchive` owns the SQLite archive repository.
- `AssetImport` owns offline model/material/texture import and cooking and may
  run without the engine application or `AssetManager`.

`Database` is not exported through `Core`. Runtime Level parsing may use the
archive through its read-only resolver target; native product loading remains
database-free. Legacy foreign-format runtime loading is a migration-only
compatibility option controlled by `KPENGINE_ENABLE_FOREIGN_MODEL_COMPAT`; the
native `.model` and `.texture` paths do not call the importer or mutate the
archive database.

## Effective model import command

For the normal performance-oriented import, use the repository wrapper:

```bat
tools\asset-import.bat import model\sponza\main_sponza\NewSponza_Main_glTF_003.gltf
tools\asset-import.bat reimport model\sponza\main_sponza\NewSponza_Main_glTF_003.gltf
```

It invokes the RelWithDebInfo `KimPeanutAssetTool` with the accepted AT1.6
profile: BC `ReferenceV1`/`Balanced`, eight workers, a 1 GiB Texture memory
budget, and a completion queue depth of two. Repeated runs automatically use
the fast unchanged-source path. Use `--asset-root` or `--archive-root` only
when importing into an isolated asset/archive tree; the full AssetTool CLI
remains available for codec experiments and diagnostics.

## Key types

### `AssetType` and `AssetID` — [`common.h`](../../engine/runtime/asset/common.h)

```cpp
enum class AssetType : uint16_t {
    Undefined, KPAT_Model, KPAT_Texture, KPAT_Audio,
    KPAT_Shader, KPAT_ShaderProgram, KPAT_Mesh, KPAT_Material,
    KPAT_Level, KPAT_RenderPipeline,
};
```

`AssetID` = `{ uint32_t id; uint16_t generation; AssetType type; }`. It is the engine's stable reference to a loaded asset and packs to a `uint64_t` (`Pack()`/`Unpack()`) for logging and serialization:

```
[16-bit type][16-bit generation][32-bit slot id]
```

The existing built-in values are append-only. Values `0x1000..0xEFFF` are
reserved for stable module-owned custom types; values outside the exact
built-in set and that custom range are not registerable. A new common
`AssetType` belongs in the built-in set only when Asset core owns its identity,
native suffix, loader contract, and baseline runtime behavior.

`KPAT_RenderPipeline` is append-only value 9. Asset owns `.renderpipeline` loading,
identity and typed dependency requests; neutral Data DTOs contain no Render or
GPU objects. Resource prepares immutable artifacts and Render validates native
ports/parameters. Runtime passes an explicit selected pipeline through
RenderAssetPreparer; the scene3d application defaults to
`pipeline/scene3d.renderpipeline`. V2 fragments use typed pipeline dependency
requests. Asset captures and refreshes immutable, revision-pinned source closures;
Resource normalizes them and Render composes their public interfaces without
opening files. [Declaration usage](../render/render_graph/declarations.md) records
source boundaries and startup activation; live publication remains RG4 work.

**The generation is not decoration.** Slots are recycled, so `(slot, generation)` is what distinguishes "the mesh that used to be at slot 3" from "the texture that is now at slot 3." A stale `AssetID` must resolve to `nullptr`, never to a different asset.

### `Asset` vs `AssetPayload` — [`asset.h`](../../engine/runtime/asset/asset.h)

The module is **two-tier**:

- **`Asset`** — the metadata wrapper: `AssetID`, `name`, `abs_path`, the payload, and the dependency graph (`ref_assets` = who uses me, `dependencies` = what I use). Owned by the cache.
- **`AssetPayload`** — a `std::shared_ptr<IAssetPayload>` whose concrete
  payload is supplied by the defining asset module. It is ref-counted, borrowed
  by subsystems, and **may outlive its wrapper**. `Asset::GetResource<T>()`
  uses `std::dynamic_pointer_cast<T>` for typed access; closed `std::variant`
  values remain appropriate for format-local choices such as material
  parameters and level records. See [AX1](.plan/AX1.md).

`AssetRegisterInfo` is the struct loaders fill in: the payload, path, name, type, and declared dependencies.

### Registering an asset extension

Feature modules register runtime asset types through
`AssetManager::RegisterAssetType(AssetTypeDescriptor, diagnostic)` before the
first load. The descriptor is the public composition boundary:

```cpp
AssetTypeDescriptor descriptor{};
descriptor.type = module_type_from_custom_range;
descriptor.name = "ModuleAsset";
descriptor.extensions = {"module_asset"};
descriptor.loader = [](const std::string &path, AssetRegisterInfo &info)
{
    info.path = path;
    info.name = "ModuleAssetPayload";
    info.type = module_type_from_custom_range;
    info.resource = std::make_shared<ModulePayload>();
    return true;
};

std::string diagnostic;
AssetManager::GetInstance().RegisterAssetType(
    std::move(descriptor), diagnostic);
```

The module owns the concrete `IAssetPayload` and chooses a stable value in the
custom range `0x1000..0xEFFF`. The suffix is normalized and must not collide
with another descriptor. `info.type`, the payload's `GetAssetType()`, and the
descriptor type must match; otherwise the load fails before cache publication.
The callback only decodes/fills `AssetRegisterInfo`: it must not allocate
`AssetID`s, mutate Asset caches, publish offline products, or recursively call
`AssetManager`. Dependencies are declared in `dependency_requests` and are
resolved by the manager after the callback returns.

`AssetManager` registers all built-in descriptors during construction, so a
built-in asset does not need a module registration call. The registry seals on
the first load; late registration and replacement are rejected by design. This
is a registration phase boundary, not a dynamic plugin unload mechanism.

`LoadAsync` uses the same transaction on a worker thread. Concurrent requests
for one path converge on one `AssetID`, but the current shared loader lock
serializes callbacks because existing loader instances are not thread-safe.
AX1.4 therefore hardens correctness and deduplication; it does not claim
parallel decode throughput.

### `AssetCache` — [`asset_manager.h`](../../engine/runtime/asset/asset_manager.h)

One cache per `AssetType`, three fields with three distinct jobs:

| Field | Type | Job |
|---|---|---|
| `assets` | `vector<unique_ptr<Asset>>` | slot storage — **owner of record** |
| `handles` | `HandleSystem<AssetHandle>` | generation counters for slot validity |
| `path_index` | `unordered_map<string, AssetID>` | pure index, normalized path → id (dedup) |

`HandleSystem` lives in [`engine/runtime/core/base/handle.h`](../../engine/runtime/core/base/handle.h): a free-slot list plus a per-slot generation vector. `Create()` reuses a free slot and bumps its generation; `IsHandleValid(h)` compares the generation.

## Ownership model — the contract

1. **The cache owns the `Asset` wrapper** (`unique_ptr`). `GetAsset` returns a non-owning `Asset*`; callers must not hold it past `UnRegisterAsset`.
2. **The payload is shared** (`AssetPayload` points to an `IAssetPayload`).
   `GetResource<T>(id)` returns the payload's own typed `shared_ptr`, so a
   borrowed resource outlives its wrapper.
3. **`path_index` never owns anything** — no `weak_ptr`, no `shared_ptr`. It is a pure string → `AssetID` lookup.
4. **`GetAsset` must validate the generation** (slot recycled → old id → `nullptr`) **and null-check the slot** (freed-but-not-yet-reused slots still pass the generation check, because `HandleSystem::Destroy` doesn't bump the generation until reuse).

## Load / unload flow

### `LoadSync(path)` / `LoadAsync(path)` — the load entry points

`LoadSync` runs this pipeline on the calling thread; `LoadAsync(path) -> std::future<AssetID>` runs the *same* pipeline on a worker thread (`std::async`), so they behave identically except for which thread blocks:

1. Sniff the extension (`GetFileExtension` in `utility.h`) and resolve it
   through the sealed Asset type registry; bail on unknown.
2. Dedup: `key = Key(path)`, look up `path_index`. If the entry exists **and** still resolves via `GetAsset` (i.e. the id isn't stale), return the cached id.
3. Otherwise dispatch to the registered loader descriptor, which fills an
   `AssetRegisterInfo`.
4. Validate the descriptor type, `AssetRegisterInfo::type`, and
   `IAssetPayload::GetAssetType()`, then allocate a slot and record
   dependencies.
5. Index the loaded asset: `path_index[Key(asset->GetPath())] = id`.

Because the loaders are shared instances, concurrent loads serialize on `load_mutex_`; the dedup check runs again under the state lock after loading, so two concurrent requests for the same file can't double-register. Note: destroying a `LoadAsync` future without `get()`/`wait()` blocks until the load finishes (`std::async` semantics).

### Load observation (LO1)

`BeginLoadObservation()` creates an opt-in, copyable session handle. The
overloads `LoadSync(path, session)` and `LoadAsync(path, session)` publish
copied `AssetLoadSnapshot` values without changing the existing unobserved
load path. Each session-local operation has its own identity, parent
correlation, state, phase, timing, optional source/decoded byte costs, and
terminal diagnostic; it is distinct from `AssetID`.

The session owns exact aggregate counters and only bounded detail: up to 16
active operations and 16 recent terminal operations. Async roots reserve their
operation before dispatch, so sealing immediately after scheduling remains
safe; recursive children may finish under the shared session state. Observation
updates use a separate mutex and are published only after Asset/load locks are
released. Asset identity, payload ownership, dependency semantics, and the
`load_mutex_` → `state_mutex_` order remain unchanged.

### `RegisterAsset(info)`

Allocates a slot from `handles.Create()` (reusing a free slot if any, else appending), stores the wrapper at that slot, wires up the `AssetID`, and calls `AddReferences` so every listed dependency gains this asset in its `ref_assets`.

Loaders also call `RegisterAsset` directly for **sub-resources** — e.g. the assimp loader registers each `KPAT_Mesh` (see `LoadMesh`). Sub-resources bypass `path_index`, which is why a mesh and its parent model can share the same file path without colliding: they live in different per-type caches and only the top-level `LoadSync` call indexes anything.

### `UnRegisterAsset(id)`

The only eviction path. Must validate the id's generation, refuse while `CanDelete` is false (still referenced), remove this asset from its dependencies' `ref_assets`, erase its `path_index` entry, reset the slot, and destroy the handle.

### Reference tracking

`dependencies` is declared by the loader (`ref_assets` on the target), `ref_assets` is reverse-maintained by `AddReferences`/`RemoveReferences`. This is a *semantic* graph, distinct from `shared_ptr` refcounting — it answers "can I unload X while Y still uses it?"

## Threading model

The manager is thread-safe via two mutexes plus a registration phase boundary:

- **`state_mutex_`** (`std::recursive_mutex`) — guards `caches_` and `path_index`. Every public method (`LoadSync`, `RegisterAsset`, `GetAsset`, `UnRegisterAsset`, `AddReferences`, `RemoveReferences`) takes it. It is **recursive** because the public methods compose internally (`RegisterAsset` → `AddReferences`, `UnRegisterAsset` → `RemoveReferences` → `GetAsset`, `LoadSync` → `GetAsset`/`RegisterAsset`); a plain mutex would self-deadlock.
- **`load_mutex_`** (`std::mutex`) — serializes registered loader callbacks,
  because the Assimp and miniaudio loaders are single shared instances and are
  not thread-safe. Texture decoding calls the stateless ImageIO contract
  directly, but remains inside this serialized pipeline for consistent
  load/dedup behavior.
- **Registration phase** — built-in descriptors are installed during
  `AssetManager` construction. Feature modules call `RegisterAssetType` before
  the first load; the first load seals the registry, after which descriptors
  cannot be added or replaced.

Lock ordering is strictly **load → state** (never state → load), so there is no deadlock. The split exists so a `GetAsset` on the game thread only contends during the short dedup/register critical sections, not during another thread's disk I/O.

Consequence: loads are **serialized**, not parallelized — async loading wins on *not blocking the caller*, not on throughput. Parallel loading requires per-thread loader instances or a loader pool.

## Loaders and dispatch

The Asset module has two distinct paths. The offline import path is an
authoring tool/library that creates immutable native products and updates the
archive without constructing runtime Assets; it can run while the engine
application is closed. Runtime Level parsing has one additional read-only
archive lookup that maps a readable logical model key to a verified native
product. The dispatch below describes the resulting `AssetManager` path, which
reads products and foreign compatibility sources.

The sealed registry dispatches each normalized native suffix through an
`AssetTypeDescriptor`:

- `KPAT_Model` → `NativeModelLoader` for verified `.model` products; Level
  parsing resolves readable logical keys before this dispatch. It
  declares an inline CPU `KPAT_Mesh` child and ordered hashed `.material`
  dependencies. The loader has no AssetManager side effects: AssetManager
  resolves external dependencies, registers the inline Mesh, binds its ID into
  the Model, and commits the parent transactionally. On parent unload it
  retires the owned Mesh after removing the parent edges. Foreign OBJ, FBX,
  GLTF, and GLB sources continue through `Assimp_ModelLoader` only while the
  `KPENGINE_ENABLE_FOREIGN_MODEL_COMPAT` migration option is enabled. Each
  direct foreign request emits the stable diagnostic family
  `asset.runtime.foreign_model_compatibility.deprecated`; when disabled, the
  request fails with the corresponding `.disabled` diagnostic. STL is not a
  runtime model extension and remains offline-import-only.
- `KPAT_Texture` → `AssetManager` calls ImageIO directly, then creates
  Asset-owned texture data with the texture-format policy
- `KPAT_Audio` → `MiniAudio_AudioLoader`
- `KPAT_ShaderProgram` → `ShaderProgramLoader` (emits `KPAT_Shader` sub-resources)
- `KPAT_Material` → `MaterialLoader` (parses versioned CPU-side `*.material`
  authoring data without resolving render handles or child AssetIDs). Products
  under `.archive/materials` must use the canonical hash-named layout and pass
  a complete-byte SHA-256 check before JSON parsing; authored non-archive
  Materials remain exempt.

The MI1.5 offline converter emits Material V2 records with explicit alpha,
color-space, and packed-texture channel semantics. MI1.6 composes it with the
pure decoder and native Model serializer through `ModelImportService`: it
probes recorded dependencies before decoding, validates staged products,
publishes immutable hash-named files create-if-absent, and updates the source
row only after publication. Runtime MaterialLoader remains a read-only
consumer; publication belongs to the standalone importer, not AssetManager.

Each loader is an interface (`model_loader.h`, `image_loader.h`, `audio_loader.h`, `shader_program_loader.h`); the concrete implementations are swappable. The manager owns them as `unique_ptr` and currently hard-codes the concrete types in its constructor.

Native texture products follow a separate offline/import boundary. `TextureImporter`
decodes a source image through ImageIO, and `TextureCooker` applies the declared
semantic, dimension, mip, and portable-format policy before serializing a
content-addressed `.texture` product. `NativeTextureLoader` only verifies and
deserializes that product at runtime. Loose PNG/JPG/TGA/HDR loading remains a
transitional fallback for authored files that have not been cooked.

The native texture V2 product also supports deterministic GPU-native BC payloads:
BC3 sRGB for color/generic data, BC3 UNORM for packed linear data, BC5 UNORM for
normal maps, and BC4 UNORM for opacity masks. Each mip directory entry stores
the block-compressed byte count, and the common `TextureFormat` contract maps
the product directly to Vulkan/OpenGL sampled images. The cooker keeps
portable RGBA8/RGBA16F output available; the runtime does not expand an
unsupported BC product to RGBA8. Profile-specific variant publication and
selection are supported for Material V2: the material retains a portable path
and an optional BC path, Runtime selects one API-neutral texture profile before
Asset dependency resolution, and only that product is loaded. Package-level
variant maps for non-material streaming resources remain future work.

The Assimp model path is static-mesh oriented. It accumulates and bakes node
transforms, preserves section/material-slot topology, and retains source PBR
material metadata in `data::MeshMaterial`. The native model path is a
read-only product loader: it validates the canonical `.model` digest and chunk
table before creating an Asset registration, then lets AssetManager resolve
the declared Material products outside the shared loader mutex. Archive native
Models are accepted by the runtime Asset boundary only from
`.archive/models/<lowercase-sha256>.model`, with the filename verified against
the complete product bytes before native format parsing. A mismatch is a
terminal load failure and never falls through to the foreign compatibility
path or opens SQLite. Engine Render
materials remain explicit `.material` assets; source texture paths are
metadata for the import boundary and are not loaded as hidden GPU dependencies
by Assimp.

Native Model registration is intentionally split into declaration and commit.
`NativeModelLoader` can therefore be used by an offline/runtime-independent
caller without opening the AssetManager or creating cache entries. The manager
owns the short commit transaction: external dependency failures happen before
the inline Mesh is installed, and only manager-created inline children are
  rolled back. A previously cached Material or other external dependency is not
  unregistered as collateral.

The compatibility window is bounded. A missing or corrupt native `.model` or
dependency fails its owning load transaction and never invokes foreign loading
or import. The compatibility option may be removed only after tracked Levels
have no foreign references, native equivalents cover the characterized OBJ,
FBX, GLTF, and GLB cases, and packaging evidence proves the native product
closure is available without foreign sources. A missing or corrupt archive
database affects only offline import and the read-only logical Level-key
resolver; direct native Model loading remains database-free.

When a serialized native Level omits its authored fallback Material, LevelLoader
adds the engine-owned `material/error.material` product as an implicit Level
dependency. LevelInstance then selects dense per-slot overrides first, followed
by the native Model Material slot, the authored/implicit fallback, and finally
fails closed if the engine fallback is unavailable. Foreign model Levels retain
the required authored `material` field during the migration window.

## Bootstrap preload, HDR cost, and streaming policy

Bootstrap is a Runtime startup policy, not an Asset ownership mechanism. The
Runtime parses `config/bootstrap.json`, synchronously loads the selected level,
and prepares a typed Render asset catalog before `RenderSystem` initializes.
AssetManager still owns identity, decoding, CPU payload lifetime, and
dependency tracking; Render receives only the finalized catalog and performs
GPU-facing resolution.

The manifest should contain only the hard dependencies of the initial scene:
its models, materials, material textures, and environment data. It should not
become a catalogue of every asset that might be used later. Optional editor
content, alternate models, unused material sets, and future levels should be
requested after startup through the runtime loading/streaming path. The Asset
module still owns identity, deduplication, decoding, CPU payload lifetime, and
dependency tracking in both cases; Render/Graphics remain responsible for
resource processing, GPU upload, and GPU-safe retirement.

### Why an HDR environment can make bootstrap slow

The current bootstrap environment is `HDR_041_Path.hdr`, an 8192×4096
Radiance HDR file of approximately 111 MiB. The texture loader first decodes
RGBA32F pixels, which is approximately 512 MiB before allocator overhead. The
Asset-side HDR conversion clamps the imported width to 4096 and produces a
4096×2048 RGBA16F payload of approximately 64 MiB. This means the decode,
float-to-half conversion, temporary memory pressure, and later GPU upload are
all materially more expensive than an ordinary 8-bit PNG.

The environment request also causes Render/Resource to derive the low-resolution
irradiance map, prefiltered radiance levels, and BRDF LUT. Those derived images
are small compared with the panorama; the dominant HDR cost is normally file
I/O, full-resolution float decode, conversion, and upload. Large TGA textures
and Assimp OBJ/FBX parsing in the same manifest can still be significant, so
the HDR should not be assumed to account for all startup time without per-asset
measurements.

The current loader path is visible in
[`AssetManager::LoadSync`](../../engine/runtime/asset/asset_manager.cpp) and
the HDR conversion policy is kept beside it. The current bootstrap manifest is
[`config/bootstrap.json`](../../config/bootstrap.json). In a recent runtime
session, the 41-entry manifest took roughly eight seconds from Engine start to
successful initialization; this is an environment-specific observation, not a
stable performance budget.

### Bootstrap memory accounting

Compressed source size is not runtime residency. The current 41-entry
manifest contains approximately 406 MiB of unique source files, but the image
loaders expand them to tightly packed RGBA payloads and the render cache keeps
those payloads alive while their GPU bindings are in use. Based on the current
asset extents and one-mip-level texture policy:

| Category | Approximate raw payload | Lifetime / location |
|---|---:|---|
| Bootstrap LDR images: five 4096² TGA files plus twenty-one 2048² PNG files | 656 MiB | Asset-owned CPU payloads and approximately the same GPU texture storage |
| Imported HDR panorama after the 4096-width clamp: 4096×2048 RGBA16F | 64 MiB | Asset-owned CPU payload and approximately the same GPU texture storage |
| Irradiance, five prefiltered levels, and BRDF LUT | 116 KiB | Resource-derived CPU data during processing and small GPU textures |
| Point-shadow atlas | 6 MiB | Render-owned GPU depth target; not an Asset payload |

The steady-state decoded image payload is therefore roughly 720 MiB before
mesh vertex/index data, model metadata, allocator overhead, descriptor state,
render targets, and driver bookkeeping. This is a residency estimate, not a
process-RSS measurement.

HDR has a particularly high transient peak. `stbi_loadf` first allocates about
512 MiB for the 8192×4096 RGBA32F image; ImageIO then copies that data into its
own `std::vector` before releasing the decoder allocation. During that copy,
the HDR alone briefly has roughly 1 GiB of raw CPU image storage. Conversion
then allocates the 64 MiB RGBA16F output. Because the current manifest loads
the HDR after the other images and retains their payloads, a rough HDR-stage
CPU high-water estimate is about 1.6 GiB, before general overhead. Vulkan also
uses a temporary staging allocation approximately the size of each texture
during upload; this is released after the upload wait. OpenGL may add
driver-internal temporary storage that this module cannot report.

Async loading by itself does not reduce this steady-state memory: it only moves
work away from the caller. Memory falls when the bootstrap set is smaller,
large source payloads are released after a safe GPU upload, or optional assets
are streamed and evicted according to ownership and lifetime rules. Any such
release must preserve Asset dependency tracking and the Graphics/RHI rule that
GPU resources are destroyed only after submitted work is safe.

### Staged remedies

Apply these in order, measuring each change:

1. **Measure first.** Add per-request timing and decoded/uploaded byte counts
   around `LoadSync`, and report queue wait, disk/decode, CPU conversion, and
   GPU-bake time separately. Startup totals alone cannot identify whether HDR,
   model parsing, or large LDR textures dominate.
2. **Reduce the bootstrap set.** Keep only initial-scene hard dependencies in
   `bootstrap.json`; move optional content to demand-driven requests after the
   startup gate.
3. **Preprocess expensive environments.** Prefer a project import/cache step
   that stores a bounded panorama resolution and a render-ready half-float
   representation. Cache the derived environment artifacts when their source
   content and processing settings match, while retaining the HDR source as
   the authoritative Asset identity.
4. **Stream after startup.** Design a new Runtime-owned producer and ready,
   typed-payload transport only when a concrete streaming consumer exists;
   do not revive the removed path request queue at the Render boundary.
   Do not treat `LoadAsync` as parallel throughput: its shared loader instances
   still serialize under `load_mutex_`. Real parallel decoding requires
   per-thread loader instances or a loader pool, followed by render-thread GPU
   submission and explicit lifetime handoff.

The acceptance condition is a measured shorter startup without changing Asset
identity/dependency semantics, blocking the render frame with CPU decode, or
allowing a resource to become visible before its CPU payload and GPU artifact
are ready. The current startup path is the Runtime-owned immutable prepared
catalog described by [Render R1.4](../render/.plan/R1.4.md); the old async queue
document is retained only as a superseded historical proposal.

## Shader pipeline — identity vs. artifact

**The idea.** Shader *source* does not ship with a game — what ships is the baked artifact (SPIR-V for Vulkan, source for OpenGL). A caller (the graphics backend, once the API is chosen) tells the asset system to load a shader and compile it. `LoadSync`/`LoadAsync` must **not** auto-compile: the target API isn't known until the backend is created. The pipeline is two stages with a strict boundary.

**Stage 1 — identity (metadata, API-agnostic).** `ShaderProgramLoader` parses a `.shader` JSON into one `ShaderResource` per stage. A `ShaderResource` holds `ShaderStageDesc { file, stage, entry, defines }` + `format` (the *source* language: GLSL/HLSL), registered with status `Uncompiled` and no byte code. `ShaderProgramResource` binds `(stage, source_format) → AssetID`. This is "who the shader is", independent of any graphics API — the same `.shader` works on a Vulkan-only or OpenGL-only build.

**Stage 2 — artifact (baked result, API-specific).** [`ShaderProcessor::Process`](../../engine/runtime/core/resource/shader_processor.cpp) is the "caller that compiles": it reads the source, hashes it, consults `ShaderCache`, and on a miss compiles via `SPIRVCompiler` (shaderc). The result lands in `shader->data` — a `ShaderData { stage, api, byte_code, source, entry }` — and status flips to `Ready`.

**The boundary.** `ShaderData::api` (`GraphicsAPIType`) is a property of the **artifact, not the metadata**. One GLSL shader is one identity but N artifacts: SPIR-V for Vulkan, GLSL source for OpenGL. The metadata key stays `(stage, source_format)`; the artifact is self-describing via `api`. Consumers read `api` + `byte_code` and reject a mismatched API. (Keying the metadata by API was considered and rejected — that would fork one shader into two "identities" and leak engine API support into data files.)

**Disk cache.** `ShaderCache` is content-addressed, not path-based: key = hash of (source content + stage + entry + defines) (`GenerateShaderHash`), file = `<hex hash>.spv` under `asset/shader/cache/<api>/`. Because the artifact is API-specific, the cache must be keyed per API — today only `GRAPHICS_API_VULKAN` has an entry. A path-based key would serve stale SPIR-V after a source edit.

**Artifacts per API.**
- Vulkan → SPIR-V binary (shaderc).
- OpenGL → the shipped artifact is *source*: GL has no portable precompiled format. The compile pipeline still applies (validation, in-editor error checking), but the stored artifact for GL is version-normalized GLSL, not bytes.

**Design notes.**
- The natural compile unit is the **meta** (all stages of a material), not one shader.
- `ShaderStatus` is `Uncompiled/Compiling/Ready/CompileFailed` — `CompileFailed` exists but does not yet carry the compiler error text; add the error message so a broken shader isn't silently consumed or recompiled every frame.
- One identity → N artifacts raises a storage question: keep artifacts in the asset graph (e.g. a per-resource artifact map keyed by API) or in a render-side cache keyed by `(meta AssetID, api)`. Compiled bytes are *derived data*, so the latter is the cleaner fit.

**Legacy paths to reconcile.** `ShaderPool`/`RenderShader` still `glCompileShader` from source at runtime — they bypass the asset system and should eventually consume `ShaderResource.byte_code`/`source`. (The stale `opengl_shader_module`/`vulkan_shader_module` that referenced the wrong `ShaderData` fields were **deleted 2026-08-16**, TODO 1.2.)

## Invariants

- `path_index` lookup key == insert key == erase key, all via `Key()` of the same path string. If a loader rewrites `info.path`, dedup degrades to "reload every time" — never a wrong hit.
- `Key(path)` folds case and `\` → `/`. Case-folding is correct on Windows but would be wrong on a case-sensitive filesystem.
- A freed slot's `path_index` entry is erased before the slot is reused, so the index never points at a recycled id (belt: erase; suspenders: the generation check in `GetAsset`).
- Only `LoadSync` populates `path_index`.

## Refactor status

Complete. The migration from "shared_ptr everywhere + `weak_ptr` path map" to the ownership model above is done — `vector<unique_ptr<Asset>>` slots, `path_index` as `map<string, AssetID>`, generation-checked `GetAsset`, `CanDelete` as a hard gate, and the threading model above.

## Known smells / next steps

- The proposed [Gameplay Level Asset GP7](../../.spec/specs/gameplay-level-asset.md)
  will add a versioned CPU-only level payload and loader-declared dependency
  edges. Asset will own the level identity and authored data, while Runtime
  owns its live instance and `GameplayWorld` owns instantiated Actors. Do not
  add a separate world asset until multiple-level composition or streaming has
  a concrete consumer.
- `#define DEBUG` in `asset_manager.h` leaks a macro into every TU that includes it.
- `ref_assets`/`dependencies` are `vector<AssetID>` with linear `find`/erase — O(n²) on large scenes; a `set` on the packed `uint64` would scale.
- Loads are serialized on `load_mutex_` because the loaders are shared instances; per-thread loader instances or a loader pool would unlock parallel loading. `GetAsset` locks on every call — uncontended that's cheap, but an unlocked variant is the escape hatch if it ever becomes a hot path (do **not** revert to returning `shared_ptr`).
- Unloading today is manual in the backends (e.g. `vulkan_backend.cpp` unregisters a model *and* its sub-mesh by hand). Consider cascading eviction: when `UnRegisterAsset` empties a dependency's `ref_assets`, evict it too.
- `ModelResource` is already a container keyed by `ModelGeometryType` (a model = a set of geometry sub-assets) — the right shape for extending to point clouds — but "mesh" is hardcoded in the three places that would have to become geometry-aware:
  - `GetMesh()` ([`model.h`](../../engine/runtime/asset/model.h)) returns only the `KPMG_Mesh` slot; there is no generic `GetGeometry(type)` accessor.
  - `LoadByExtension` always calls the model loader with `ModelGeometryType::KPMG_Mesh`, so **no point cloud can be loaded at all** — `LoadSync`/`LoadAsync` take only a path and never a geometry type.
  - The top-level `AssetPayload` is polymorphic, and AX1.2 now routes runtime
    suffixes through the Asset-owned registry. New module payload classes and
    custom type values no longer require central Asset source edits. Offline
    importer/provider selection now belongs to the database-free
    `AssetImportRegistry`; product publication remains in AssetImport and
    runtime loading stays read-only. See [AX1](.plan/AX1.md).
  
  Before wiring this up, decide whether a file is *either* mesh or point cloud (geometry type becomes a load parameter, defaulting to `KPMG_Mesh`) or *can carry both* (the loader emits multiple geometry sub-assets and binds them all into one `ModelResource`). Keep `GetMesh()` as sugar on top of a generic accessor rather than the only way in.
- `CompileFailed` status exists but carries no error text; the render layer still compiles from source / loads prebuilt `.spv` bypassing the asset graph, and two stale shader-module files aren't in the build — see the **Shader pipeline** section above.

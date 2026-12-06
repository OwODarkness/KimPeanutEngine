#ifndef KPENGINE_RUNTIME_GRAPHICS_COMMAND_RECORDER_H
#define KPENGINE_RUNTIME_GRAPHICS_COMMAND_RECORDER_H

#include <array>
#include <cstdint>
#include <span>

#include "api.h"
#include "buffer_types.h"
#include "profile_counters.h"
#include "ray_tracing.h"
#include "render_target.h"
#include "resource_binding.h"
#include "descriptor_types.h"

namespace kpengine::graphics
{
    struct Viewport
    {
        float x = 0.0f;
        float y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
        float min_depth = 0.0f;
        float max_depth = 1.0f;
    };

    struct Scissor
    {
        int32_t x = 0;
        int32_t y = 0;
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // Portable state a render target's attachments are required to be in, named
    // as a purpose rather than a native layout, barrier, or pipeline stage. The
    // backend owns the current state and translates the difference; Render never
    // names a layout.
    enum class ResourceUsage : uint8_t
    {
        Undefined,
        Sampled,
        ColorAttachment,
        DepthAttachment,
        TransferSource,
        TransferDestination,
        AccelerationStructureBuildInput,
        AccelerationStructureBuildOutput,
        AccelerationStructureRead,
        StorageRead,
        StorageWrite,
        Present,
        IndirectArguments,
        VertexInput,
        IndexInput,
    };

    enum class ResourcePipelineStage : uint8_t
    {
        Automatic,
        FragmentShader,
        ComputeShader,
        RayTracingShader,
        Transfer,
        VertexShader,
        DrawIndirect,
        VertexInput,
    };

    // Commands are valid only while the owning RenderBackend is between
    // BeginFrame() and EndFrame(). Implementations translate these intents to
    // the native graphics API command stream.
    class CommandRecorder
    {
    public:
        virtual ~CommandRecorder() = default;
        // Begins an offscreen render pass. The target must be ended before
        // beginning another target or ending the frame.
        virtual bool BeginRenderTarget(RenderTargetHandle target) = 0;
        // Overrides the load operation uniformly for every color attachment.
        virtual bool BeginRenderTargetWithColorLoad(RenderTargetHandle, RenderTargetLoadOp)
        {
            return false;
        }
        // A null color preserves the backend's presentation default. A
        // supplied color is authored in display-space and is used for the
        // presentation attachment clear.
        virtual bool BeginPresentation(const std::array<float, 4> *clear_color = nullptr) = 0;
        virtual void EndRenderTarget() = 0;
        // Requires the target's attachments to be in the given state before any
        // later command reads them, so a pass that samples an earlier pass's
        // output declares that need instead of the backend guessing it from
        // execution order. A backend that orders implicitly treats it as a
        // no-op; one that models state elides the transition when the resource
        // is already where it is asked to be.
        virtual bool RequireRenderTargetUsage(RenderTargetHandle target, ResourceUsage usage,
                                              RenderTargetAttachmentScope scope = {}) = 0;
        // Requires a buffer to be visible for the declared portable operation.
        // Backends translate the requirement to their native synchronization
        // model; Render does not name stages or barriers.
        virtual bool RequireBufferUsage(BufferHandle buffer, ResourceUsage usage) = 0;
        virtual bool RequireRenderTargetUsage(RenderTargetHandle target, ResourceUsage usage,
                                              RenderTargetAttachmentScope scope,
                                              ResourcePipelineStage)
        {
            return RequireRenderTargetUsage(target, usage, scope);
        }
        virtual bool RequireBufferUsage(BufferHandle buffer, ResourceUsage usage,
                                        ResourcePipelineStage)
        {
            return RequireBufferUsage(buffer, usage);
        }
        // Requires a Graphics-owned acceleration structure to be visible for
        // the declared portable operation. Unsupported backends fail rather
        // than silently treating an AS hazard as a raster resource.
        virtual bool RequireAccelerationStructureUsage(AccelerationStructureHandle handle,
                                                       ResourceUsage usage)
        {
            (void)handle;
            (void)usage;
            return false;
        }
        virtual bool BindPipeline(PipelineHandle pipeline) = 0;
        virtual bool BindComputePipeline(PipelineHandle) { return false; }
        virtual bool DispatchCompute(const DispatchArguments &) { return false; }
        // The producer must clamp GPU-written group counts to effective device limits.
        virtual bool DispatchComputeIndirect(BufferHandle, size_t) { return false; }
        virtual bool DrawIndexedIndirect(BufferHandle, size_t, uint32_t,
                                          uint32_t = sizeof(IndexedIndirectArguments)) { return false; }
        virtual bool RequireAccelerationStructureUsage(AccelerationStructureHandle handle,
                                                       ResourceUsage usage,
                                                       ResourcePipelineStage)
        {
            return RequireAccelerationStructureUsage(handle, usage);
        }
        virtual void BindMesh(MeshHandle mesh) = 0;
        virtual bool BindGeometry(const GeometryView &geometry) = 0;
        virtual bool BindResourceBindings(PipelineHandle pipeline,
                                          DescriptorSetHandle bindings,
                                          const DynamicUniformOffsets &dynamic_offsets = {}) = 0;
        // Optional RT commands. Unsupported backends retain the explicit
        // fallback path until a complete owner and graph consumer exist.
        virtual bool BuildAccelerationStructures(
            std::span<const RayTracingBuildDesc> builds)
        {
            (void)builds;
            return false;
        }
        virtual bool BuildAccelerationStructures(
            std::span<const RayTracingBuildDesc> builds,
            const RayTracingBuildResources &resources)
        {
            (void)resources;
            return BuildAccelerationStructures(builds);
        }
        virtual bool BindRayTracingPipeline(RayTracingPipelineHandle pipeline)
        {
            (void)pipeline;
            return false;
        }
        virtual bool BindRayTracingResourceBindings(DescriptorSetHandle bindings)
        {
            (void)bindings;
            return false;
        }
        virtual bool DispatchRays(const RayTracingDispatchDesc &dispatch)
        {
            (void)dispatch;
            return false;
        }
        virtual void SetViewport(const Viewport &viewport) = 0;
        virtual void SetScissor(const Scissor &scissor) = 0;
        virtual void DrawIndexed(uint32_t index_count = 0,
                                 uint32_t instance_count = 1,
                                 // Offset in index elements within the bound
                                 // mesh. A zero index_count uses the first
                                 // section's recorded range.
                                 uint32_t first_index = 0,
                                 int32_t vertex_offset = 0,
                                 uint32_t first_instance = 0) = 0;

        virtual const ResourceBindingSetDesc *GetResourceBindings(DescriptorSetHandle) const { return nullptr; }
        virtual const std::vector<std::vector<DescriptorBindingDesc>> *GetPipelineBindings(PipelineHandle) const { return nullptr; }
        virtual const RayTracingResourceBindingSetDesc *GetRayTracingBindings(DescriptorSetHandle) const { return nullptr; }
        virtual bool HasRecordingFailure() const noexcept { return false; }
        virtual bool HasProfileCounters() const noexcept { return false; }
        virtual CommandRecorderProfileCounters GetProfileCounters() const { return {}; }
    };
}

#endif

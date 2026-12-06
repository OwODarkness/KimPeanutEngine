#include "vulkan_backend.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <mutex>
#include <type_traits>
#include <unordered_set>
#include <GLFW/glfw3.h>
#include "log/logger.h"
#include "vulkan_buffer_manager.h"
#include "vulkan_bindless_texture_table.h"
#include "vulkan_memory_manager.h"
#include "vulkan_swapchain.h"
#include "vulkan_frame_context.h"
#include "vulkan_command_recorder.h"
#include "vulkan_render_target_manager.h"
#include "vulkan_render_target_readback.h"
#include "vulkan_transient_target_pool.h"
#include "vulkan_editor_bridge.h"
#include "vulkan_upload_context.h"
#include "vulkan_pipeline_manager.h"
#include "vulkan_descriptor_set_manager.h"
#include "vulkan_image_memory_manager.h"
#include "vulkan_texture.h"
#include "common/texture_manager.h"
#include "common/sampler_manager.h"
#include "common/mesh_manager.h"
#include "common/pipeline_validation.h"
#include "vulkan_mesh.h"
#include "vulkan_acceleration_structure_owner.h"

namespace kpengine::graphics
{
    static_assert(!std::is_base_of_v<IRenderTargetReadback, VulkanBackend>);


#define KP_VULKAN_BACKEND_LOG_NAME "VulkanBackendLog"
    VulkanBackend::VulkanBackend() : pipeline_manager_(std::make_unique<VulkanPipelineManager>()),
                                     descriptor_set_manager_(std::make_unique<VulkanDescriptorSetManager>()),
                                     texture_manager_(std::make_unique<TextureManager>()),
                                     sampler_manager_(std::make_unique<SamplerManager>()),
                                     mesh_manager_(std::make_unique<MeshManager>())
    {
    }

    IRenderTargetReadback *VulkanBackend::GetRenderTargetReadback()
    {
        return render_target_readback_.get();
    }

    void VulkanBackend::Initialize(WindowHandle native_window)
    {
        InitializeGpuTelemetry();
        FinalizeGpuProfilePassConfiguration();
        profile_frames_.resize(VulkanFrameContext::MAX_FRAMES_IN_FLIGHT);
        // The native window (WindowHandle = void*) is cast back to GLFW here — the
        // Vulkan surface + swapchain need it; the common facade never sees GLFW.
        GLFWwindow *window = static_cast<GLFWwindow *>(native_window);

        device_ = std::make_unique<VulkanDevice>();
        device_->Initialize(window);
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(device_->GetPhysicalDevice(), &properties);
        profile_timestamp_period_ns_ = properties.limits.timestampPeriod;
        uint32_t family_count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(device_->GetPhysicalDevice(), &family_count, nullptr);
        std::vector<VkQueueFamilyProperties> families(family_count);
        vkGetPhysicalDeviceQueueFamilyProperties(device_->GetPhysicalDevice(), &family_count, families.data());
        const auto valid_bits = families[device_->GetGraphicsQueue().index].timestampValidBits;
        profile_timestamp_mask_ = valid_bits == 64 ? ~uint64_t{0} : (uint64_t{1} << valid_bits) - 1;
        memory_manager_ = std::make_unique<VulkanMemoryManager>(
            device_->GetPhysicalDevice(), device_->GetLogicalDevice());
        image_memory_manager_ = std::make_unique<VulkanImageMemoryManager>(*memory_manager_);
        buffer_manager_ = std::make_unique<VulkanBufferManager>(*memory_manager_);
        if (device_->SupportsRayTracing())
        {
            acceleration_structure_owner_ =
                std::make_unique<VulkanAccelerationStructureOwner>(
                    device_->GetPhysicalDevice(), device_->GetLogicalDevice(), *buffer_manager_,
                    *texture_manager_, *sampler_manager_);
        }

        swapchain_ = std::make_unique<VulkanSwapchain>();
        swapchain_->Initialize(device_.get(), window);
        msaa_sampe_count_ = swapchain_->GetMaxUsableSampleCount();

        frame_context_ = std::make_unique<VulkanFrameContext>();
        frame_context_->Initialize(device_.get(), static_cast<uint32_t>(swapchain_->GetImageCount()));
        descriptor_set_manager_->Initialize(VulkanFrameContext::MAX_FRAMES_IN_FLIGHT);
        if (device_->SupportsBindlessTextures())
        {
            auto candidate = std::make_unique<VulkanBindlessTextureTable>();
            if (candidate->Initialize(device_->GetLogicalDevice(),
                                      device_->GetBindlessTextureTableCapacity(),
                                      VulkanFrameContext::MAX_FRAMES_IN_FLIGHT))
            {
                bindless_texture_table_ = std::move(candidate);
            }
            else
            {
                KP_LOG(KP_VULKAN_BACKEND_LOG_NAME, LOG_LEVEL_WARNING,
                       "Vulkan descriptor indexing is available, but bindless table creation failed; using bound resources");
            }
        }
        if (acceleration_structure_owner_ && bindless_texture_table_)
        {
            acceleration_structure_owner_->SetBindlessTextureLayout(
                bindless_texture_table_->GetLayout());
        }
        InitializeCapabilities();
        const uint32_t queries_per_frame = ProfileQueriesPerFrame();
        if (queries_per_frame > 0 && profile_timestamp_mask_ != 0)
        {
            VkQueryPoolCreateInfo query_pool_info{};
            query_pool_info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
            query_pool_info.queryType = VK_QUERY_TYPE_TIMESTAMP;
            query_pool_info.queryCount = VulkanFrameContext::MAX_FRAMES_IN_FLIGHT *
                                         queries_per_frame;
            if (vkCreateQueryPool(device_->GetLogicalDevice(), &query_pool_info, nullptr,
                                  &profile_query_pool_) != VK_SUCCESS)
            {
                profile_query_pool_ = VK_NULL_HANDLE;
                KP_LOG(KP_VULKAN_BACKEND_LOG_NAME, LOG_LEVEL_WARNING,
                       "GPU pass timestamp query pool unavailable; CPU profile remains active");
            }
        }
        editor_bridge_ = std::make_unique<VulkanEditorBridge>(
            *device_, *swapchain_, *frame_context_, *this);
        upload_context_ = std::make_unique<VulkanUploadContext>();
        upload_context_->Initialize(device_.get(), frame_context_.get(), buffer_manager_.get());
        InitVulkanContext();
        render_target_manager_ = std::make_unique<VulkanRenderTargetManager>(
            device_->GetLogicalDevice(), CreateGraphicsContext(), *frame_context_, *texture_manager_);
        render_target_readback_ = std::make_unique<VulkanRenderTargetReadback>(
            device_->GetLogicalDevice(), *frame_context_, *buffer_manager_, *render_target_manager_);
        transient_target_pool_ = std::make_unique<VulkanTransientTargetPool>(
            *render_target_manager_, *frame_context_);
        const VkExtent2D extent = swapchain_->GetExtent();
        render_target_manager_->CreateSwapchainAttachments(extent.width, extent.height,
                                                           msaa_sampe_count_);
    }

    void VulkanBackend::BeginFrame()
    {
        // 1. wait for last frame to finish
        // 2. acquire the swapchain image and prepare the frame command buffer
        // 3. caller selects render targets and records draws, then EndFrame submits

        if (acceleration_structure_owner_)
        {
            acceleration_structure_owner_->ResetProfileCounters();
        }
        const double fence_wait_ms = frame_context_->WaitForInFlightFence();
        if (acceleration_structure_owner_)
        {
            acceleration_structure_owner_->CollectCompleted(
                frame_context_->GetCompletedSubmissionSerial());
        }
        if (transient_target_pool_)
        {
            // The fence wait above is what makes a retired target safe to hand
            // out again, so this runs immediately after it.
            transient_target_pool_->CollectCompleted(
                frame_context_->GetCompletedSubmissionSerial());
        }
        ResetCurrentFrameGeometryBuffers(frame_context_->GetCurrentFrameIndex());
        descriptor_set_manager_->BeginFrame(device_->GetLogicalDevice(),
                                             frame_context_->GetCurrentFrameIndex());
        CollectCompletedGpuProfileTimings();
        if (render_target_readback_)
        {
            render_target_readback_->CollectCompletedReadbacks();
        }
        if (bindless_texture_table_)
        {
            bindless_texture_table_->PrepareFrame(
                device_->GetLogicalDevice(), frame_context_->GetCurrentFrameIndex(),
                frame_context_->GetCompletedSubmissionSerial(), *texture_manager_, *sampler_manager_);
        }

        uint32_t image_index;
        const auto acquire_started = std::chrono::steady_clock::now();
        VkResult acquire_image_res = frame_context_->AcquireNextImage(swapchain_->GetSwapchain(), image_index);
        const double acquire_wait_ms = std::chrono::duration<double, std::milli>(
                                           std::chrono::steady_clock::now() - acquire_started)
                                           .count();

        if (acquire_image_res == VK_ERROR_OUT_OF_DATE_KHR)
        {
            RecreateSwapchain();
            descriptor_set_manager_->EndFrame();
            frame_active_ = false;
            return;
        }
        else if (acquire_image_res != VK_SUCCESS && acquire_image_res != VK_SUBOPTIMAL_KHR)
        {
            KP_LOG(KP_VULKAN_BACKEND_LOG_NAME, LOG_LEVEL_ERROR, "Failed to acquire image");
            throw std::runtime_error("Failed to acquire image");
        }

        frame_context_->ResetInFlightFence();
        frame_context_->ResetCurrentSceneCommandBuffer();
        VkCommandBufferBeginInfo command_buffer_begin_info{};
        command_buffer_begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        if (vkBeginCommandBuffer(frame_context_->GetCurrentSceneCommandBuffer(),
                                 &command_buffer_begin_info) != VK_SUCCESS)
        {
            KP_LOG(KP_VULKAN_BACKEND_LOG_NAME, LOG_LEVEL_ERROR, "Failed to begin command buffer");
            throw std::runtime_error("Failed to begin command buffer");
        }
        ResetBackendProfileCounters();
        profile_counters_.cpu_fence_wait_ms = fence_wait_ms;
        profile_counters_.cpu_acquire_wait_ms = acquire_wait_ms;
        if (profile_query_pool_ != VK_NULL_HANDLE)
        {
            const uint32_t base_query = frame_context_->GetCurrentFrameIndex() *
                                        ProfileQueriesPerFrame();
            vkCmdResetQueryPool(frame_context_->GetCurrentSceneCommandBuffer(),
                                profile_query_pool_, base_query, ProfileQueriesPerFrame());
        }

        current_image_index_ = image_index;
        editor_bridge_->BeginFrame(image_index);
        command_recorder_.reset();
        command_recorder_ = std::make_unique<VulkanCommandRecorder>();
        command_recorder_->Begin(frame_context_->GetCurrentSceneCommandBuffer(), *pipeline_manager_,
                                 *descriptor_set_manager_, *buffer_manager_, *mesh_manager_,
                                 *render_target_manager_, bindless_texture_table_.get(),
                                 frame_context_->GetCurrentFrameIndex(), editor_bridge_.get(),
                                 acceleration_structure_owner_.get());
        const uint32_t frame_index = frame_context_->GetCurrentFrameIndex();
        command_recorder_->SetCapabilities(capabilities_);
        command_recorder_->SetGeometryBufferResolvers(
            [this, frame_index](BufferHandle handle) {
                return GetGeometryBufferDesc(handle, frame_index);
            },
            [this, frame_index](BufferHandle handle) {
                return GetGeometryBufferHandle(handle, frame_index);
            });
        frame_active_ = true;
        if(acceleration_structure_owner_)
            acceleration_structure_owner_->SetStorageBufferResolver([this,frame_index](BufferHandle buffer) {
                const auto desc=GetGeometryBufferDesc(buffer,frame_index);
                if(!desc||!SupportsBufferUsage(*desc, BufferUsage::StorageRead))return BufferHandle{};
                return GetGeometryBufferHandle(buffer,frame_index);
            });
        if (!gpu_profile_pass_ids_.empty())
            PrepareGpuProfileFrame(GetLastSubmittedSerial() + 1, 0, gpu_profile_pass_ids_);
    }

    void VulkanBackend::EndFrame()
    {
        if (!frame_active_)
        {
            return;
        }

        command_recorder_->EndRenderTarget();
        AccumulateCommandRecorderProfileCounters(command_recorder_.get());
        AccumulateDescriptorProfileCounters(descriptor_set_manager_->GetProfileCounters());
        // Cleanup must not re-enter a frame whose recorder has been consumed.
        frame_active_ = false;
        command_recorder_.reset();
        VkCommandBuffer scene_command_buffer = frame_context_->GetCurrentSceneCommandBuffer();
        render_target_readback_->RecordPendingCopies(
            scene_command_buffer, frame_context_->GetCurrentPendingSubmissionSerial());
        FinishFrame(scene_command_buffer, current_image_index_);
        editor_bridge_->EndFrame();

        frame_context_->Submit(scene_command_buffer, current_image_index_);
        profile_frames_[frame_context_->GetCurrentFrameIndex()].submission_serial =
            frame_context_->GetLastSubmittedSerial();
        if (acceleration_structure_owner_)
        {
            acceleration_structure_owner_->RetireSubmitted(
                frame_context_->GetLastSubmittedSerial());
        }

        const auto present_started = std::chrono::steady_clock::now();
        VkResult present_res = frame_context_->Present(swapchain_->GetSwapchain(), current_image_index_);
        profile_counters_.cpu_queue_present_ms = std::chrono::duration<double, std::milli>(
                                                       std::chrono::steady_clock::now() - present_started)
                                                       .count();
        if (present_res == VK_ERROR_OUT_OF_DATE_KHR || present_res == VK_SUBOPTIMAL_KHR || swapchain_->HasResized())
        {
            RecreateSwapchain();
            swapchain_->ClearResized();
        }
        else if (present_res != VK_SUCCESS)
        {
            KP_LOG(KP_VULKAN_BACKEND_LOG_NAME, LOG_LEVEL_ERROR, "Failed to present");
            throw std::runtime_error("Failed to present");
        }

        frame_context_->AdvanceFrame();
        descriptor_set_manager_->EndFrame();
        frame_active_ = false;
    }

    CommandRecorder *VulkanBackend::GetCommandRecorder()
    {
        return frame_active_ ? command_recorder_.get() : nullptr;
    }

    BackendProfileCounters VulkanBackend::GetBackendProfileCounters() const
    {
        BackendProfileCounters counters = profile_counters_;
        if (acceleration_structure_owner_)
        {
            counters.ray_tracing = acceleration_structure_owner_->GetProfileCounters();
        }
        return counters;
    }

    RayTracingResourceOwner *VulkanBackend::GetRayTracingResourceOwner()
    {
        return acceleration_structure_owner_.get();
    }

    AccelerationStructureHandle VulkanBackend::GetActiveTopLevelAccelerationStructure() const
    {
        return acceleration_structure_owner_
                   ? acceleration_structure_owner_->GetActiveTopLevel()
                   : AccelerationStructureHandle{};
    }

    uint64_t VulkanBackend::GetLastSubmittedSerial() const noexcept
    {
        return frame_context_ ? frame_context_->GetLastSubmittedSerial() : 0;
    }

    uint64_t VulkanBackend::GetCompletedSubmissionSerial() const noexcept
    {
        return frame_context_ ? frame_context_->GetCompletedSubmissionSerial() : 0;
    }

    GpuProfilePreparation VulkanBackend::PrepareGpuProfileFrame(uint64_t cpu_frame, uint64_t generation,
                                               std::span<const uint32_t> ids)
    {
        if (!frame_active_) return GpuProfilePreparation::InactiveFrame;
        if (profile_query_pool_ == VK_NULL_HANDLE || profile_timestamp_period_ns_ <= 0) return GpuProfilePreparation::Unsupported;
        if (ids.size() > kMaxGpuProfilePasses) return GpuProfilePreparation::CapacityExceeded;
        auto &frame = profile_frames_[frame_context_->GetCurrentFrameIndex()];
        if (frame.active && frame.submission_serial == 0) return GpuProfilePreparation::AlreadyPrepared;
        frame = {std::vector<uint32_t>(ids.begin(), ids.end()),
                 std::vector<bool>(ids.size()), std::vector<bool>(ids.size()), cpu_frame, generation, 0, true};
        return GpuProfilePreparation::Ready;
    }

    void VulkanBackend::BeginGpuProfilePass(uint32_t pass_id)
    {
        if (!frame_active_ || profile_query_pool_ == VK_NULL_HANDLE) return;
        auto &frame = profile_frames_[frame_context_->GetCurrentFrameIndex()];
        auto found = std::find(frame.ids.begin(), frame.ids.end(), pass_id);
        if (!frame.active || found == frame.ids.end()) return;
        const auto slot = static_cast<uint32_t>(found - frame.ids.begin());
        if (frame.begun[slot]) return;
        frame.begun[slot] = true;
        vkCmdWriteTimestamp2(frame_context_->GetCurrentSceneCommandBuffer(),
            VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, profile_query_pool_,
            frame_context_->GetCurrentFrameIndex() * ProfileQueriesPerFrame() + slot * 2);
    }

    void VulkanBackend::EndGpuProfilePass(uint32_t pass_id)
    {
        if (!frame_active_ || profile_query_pool_ == VK_NULL_HANDLE) return;
        auto &frame = profile_frames_[frame_context_->GetCurrentFrameIndex()];
        auto found = std::find(frame.ids.begin(), frame.ids.end(), pass_id);
        if (!frame.active || found == frame.ids.end()) return;
        const auto slot = static_cast<uint32_t>(found - frame.ids.begin());
        if (!frame.begun[slot] || frame.ended[slot]) return;
        frame.ended[slot] = true;
        vkCmdWriteTimestamp2(frame_context_->GetCurrentSceneCommandBuffer(),
            VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, profile_query_pool_,
            frame_context_->GetCurrentFrameIndex() * ProfileQueriesPerFrame() + slot * 2 + 1);
    }

    std::vector<GpuProfileTiming> VulkanBackend::ConsumeCompletedGpuProfileTimings()
    {
        std::vector<GpuProfileTiming> result;
        result.swap(completed_gpu_profile_timings_);
        return result;
    }

    const char *VulkanBackend::GetPresentModeName() const
    {
        return swapchain_ ? swapchain_->GetPresentModeName() : "unknown";
    }

    void VulkanBackend::CollectCompletedGpuProfileTimings()
    {
        auto &frame = profile_frames_[frame_context_->GetCurrentFrameIndex()];
        if (!frame.active || frame.submission_serial == 0 ||
            frame.submission_serial > frame_context_->GetCompletedSubmissionSerial()) return;
        const uint32_t count = static_cast<uint32_t>(frame.ids.size() * 2);
        std::vector<uint64_t> results(static_cast<size_t>(count) * 2);
        const auto status = count == 0 ? VK_SUCCESS : vkGetQueryPoolResults(
            device_->GetLogicalDevice(), profile_query_pool_,
            frame_context_->GetCurrentFrameIndex() * ProfileQueriesPerFrame(), count,
            results.size() * sizeof(uint64_t), results.data(), sizeof(uint64_t) * 2,
            VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
        if (status == VK_SUCCESS || status == VK_NOT_READY)
            for (size_t i = 0; i < frame.ids.size(); ++i)
                if (frame.ended[i] && results[i * 4 + 1] && results[i * 4 + 3])
                    completed_gpu_profile_timings_.push_back({frame.ids[i], static_cast<uint64_t>(
                        double((results[i * 4 + 2] - results[i * 4]) & profile_timestamp_mask_) * profile_timestamp_period_ns_),
                        frame.cpu_frame, frame.generation, frame.submission_serial});
        completed_gpu_profile_timings_.push_back({0, 0, frame.cpu_frame, frame.generation,
                                                  frame.submission_serial, true});
        frame.active = false;
    }

    IEditorPresentationBridge *VulkanBackend::GetEditorPresentationBridge()
    {
        return editor_bridge_.get();
    }

    std::optional<std::string> VulkanBackend::GetValidationDiagnostic() const
    {
        return validation_diagnostic_.has_value()
                   ? validation_diagnostic_
                   : (device_ ? device_->GetValidationDiagnostic() : std::nullopt);
    }

    void VulkanBackend::Cleanup()
    {
        {
            std::lock_guard queue_lock(device_->GetQueueOperationMutex());
            vkDeviceWaitIdle(device_->GetLogicalDevice());
        }
        if (profile_query_pool_ != VK_NULL_HANDLE)
        {
            vkDestroyQueryPool(device_->GetLogicalDevice(), profile_query_pool_, nullptr);
            profile_query_pool_ = VK_NULL_HANDLE;
        }
        command_recorder_.reset();

        if (render_target_readback_)
        {
            render_target_readback_->DrainPendingReadbacks("Vulkan backend shutdown");
        }

        // The pool destroys through the manager, so it goes first. Work is
        // already idle here: the readbacks were drained above and WaitIdle ran
        // before this road.
        transient_target_pool_->DestroyAll();
        transient_target_pool_.reset();

        render_target_manager_->DestroyAll();

        CleanupSwapchain();

        // The demo scene owns its mesh/texture/UBO/descriptor handles and destroys
        // them before the backend; only backend-owned GPU state lives here now.
        descriptor_set_manager_->DestroyAll(device_->GetLogicalDevice());
        pipeline_manager_->DestroyAll(device_->GetLogicalDevice());
        if (acceleration_structure_owner_)
        {
            const auto counts = acceleration_structure_owner_->GetLifecycleCounts();
            KP_LOG(KP_VULKAN_BACKEND_LOG_NAME, LOG_LEVEL_INFO,
                   "R4.6 RT teardown snapshot: AS=%u (pending=%u), pipelines=%u, "
                   "binding sets=%u (pending=%u), address tables=%u, "
                   "temporary build batches=%u",
                   counts.acceleration_structures,
                   counts.pending_acceleration_structures, counts.pipelines,
                   counts.descriptor_sets, counts.pending_descriptor_sets,
                   counts.address_table_buffers,
                   counts.temporary_buffer_batches);
        }
        acceleration_structure_owner_.reset();
        if (bindless_texture_table_)
        {
            bindless_texture_table_->Destroy(device_->GetLogicalDevice());
            bindless_texture_table_.reset();
        }

        DestroyGeometryBuffers();
        buffer_manager_->DestroyAll(device_->GetLogicalDevice());
        image_memory_manager_.reset();
        memory_manager_->Destroy();

        frame_context_->Destroy();

        device_->Destroy();
        validation_diagnostic_ = device_->GetValidationDiagnostic();
    }

    BufferHandle VulkanBackend::CreateVertexBuffer(const std::span<const std::byte> data)
    {
        VkBufferUsageFlags usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
                                   VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                   VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if (device_ && device_->SupportsRayTracing())
        {
            usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR |
                     VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        }
        return CreateBuffer(data.data(), data.size(), usage);
    }

    BufferHandle VulkanBackend::CreateIndexBuffer(const std::span<const std::byte> data)
    {
        VkBufferUsageFlags usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                                   VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                   VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if (device_ && device_->SupportsRayTracing())
        {
            usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR |
                     VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        }
        return CreateBuffer(data.data(), data.size(), usage);
    }

    void VulkanBackend::FramebufferResizeCallback(const ResizeEvent &event)
    {
        RenderBackend::FramebufferResizeCallback(event);
        swapchain_->MarkResized();
    }

    void VulkanBackend::InitializeCapabilities()
    {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(device_->GetPhysicalDevice(), &properties);
        capabilities_.max_color_attachments = properties.limits.maxColorAttachments;
        capabilities_.fragment_primitive_id = device_->SupportsFragmentPrimitiveId();
        capabilities_.compute = device_->SupportsComputeQueue();
        capabilities_.indexed_multi_draw_indirect = device_->SupportsMultiDrawIndirect();
        capabilities_.indirect_first_instance = device_->SupportsIndirectFirstInstance();
        capabilities_.max_draw_indirect_count = capabilities_.indexed_multi_draw_indirect ? properties.limits.maxDrawIndirectCount : 0;
        for (size_t axis = 0; axis < 3; ++axis)
        {
            capabilities_.max_compute_group_count[axis] = properties.limits.maxComputeWorkGroupCount[axis];
            capabilities_.max_compute_group_size[axis] = properties.limits.maxComputeWorkGroupSize[axis];
        }
        capabilities_.max_compute_invocations = properties.limits.maxComputeWorkGroupInvocations;
        // Shared variables are not admitted by the initial reflected compute contract.
        capabilities_.max_compute_shared_bytes = 0;
        capabilities_.max_storage_buffers_per_stage = std::min(properties.limits.maxPerStageDescriptorStorageBuffers,
                                                               properties.limits.maxDescriptorSetStorageBuffers);
        capabilities_.max_readonly_storage_buffer_bytes =
            properties.limits.maxStorageBufferRange;
        capabilities_.storage_buffer_offset_alignment =
            properties.limits.minStorageBufferOffsetAlignment;
        capabilities_.max_sampled_textures_per_shader_stage =
            properties.limits.maxPerStageDescriptorSampledImages;

        capabilities_.bindless_textures = bindless_texture_table_ && bindless_texture_table_->IsReady();
        capabilities_.bindless_texture_table_capacity = capabilities_.bindless_textures
                                                             ? device_->GetBindlessTextureTableCapacity()
                                                             : 0;
        capabilities_.acceleration_structures = acceleration_structure_owner_ &&
                                                acceleration_structure_owner_->IsSupported();
        capabilities_.ray_tracing_contract = capabilities_.acceleration_structures &&
                                              device_->SupportsRayTracing();
        capabilities_.ray_query = capabilities_.ray_tracing_contract;
        capabilities_.ray_tracing_pipeline = capabilities_.ray_tracing_contract &&
                                              device_->SupportsRayTracingPipeline() &&
                                              acceleration_structure_owner_ != nullptr;
        capabilities_.ray_tracing_storage_image = capabilities_.ray_tracing_pipeline;

        const auto supports_sampled_format = [physical_device = device_->GetPhysicalDevice()](
                                                 VkFormat format)
        {
            VkFormatProperties format_properties{};
            vkGetPhysicalDeviceFormatProperties(physical_device, format, &format_properties);
            return (format_properties.optimalTilingFeatures &
                    VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0;
        };
        VkFormatProperties hiz_format{};
        vkGetPhysicalDeviceFormatProperties(device_->GetPhysicalDevice(), VK_FORMAT_R32G32_SFLOAT, &hiz_format);
        constexpr auto hiz_required = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        capabilities_.rg32f_render_targets = (hiz_format.optimalTilingFeatures & hiz_required) == hiz_required;
        capabilities_.bc4_unorm_textures =
            supports_sampled_format(VK_FORMAT_BC4_UNORM_BLOCK);
        capabilities_.bc5_unorm_textures =
            supports_sampled_format(VK_FORMAT_BC5_UNORM_BLOCK);
        capabilities_.bc3_unorm_textures =
            supports_sampled_format(VK_FORMAT_BC3_UNORM_BLOCK);
        capabilities_.bc3_srgb_textures =
            supports_sampled_format(VK_FORMAT_BC3_SRGB_BLOCK);
    }

    void VulkanBackend::InitVulkanContext()
    {
        context_.buffer_manager = buffer_manager_.get();
        context_.upload_context = upload_context_.get();
        context_.image_memory_manager = image_memory_manager_.get();
        context_.editor_bridge = editor_bridge_.get();
        context_.instance = device_->GetInstance();
        context_.physical_device = device_->GetPhysicalDevice();
        context_.logical_device = device_->GetLogicalDevice();
        context_.ray_tracing_supported = device_->SupportsRayTracing();
    }

    GraphicsContext VulkanBackend::CreateGraphicsContext() const
    {
        GraphicsContext context{};
        context.type = GraphicsAPIType::GRAPHICS_API_VULKAN;
        context.native = const_cast<VulkanContext *>(&context_);
        return context;
    }

    PipelineHandle VulkanBackend::CreatePipelineResource(const PipelineDesc &pipeline_desc)
    {
        // Pipelines render to offscreen targets by default. Presentation is a
        // separate ImGui pass, so a swapchain format must never leak into this
        // pipeline description. Attachment formats are stated explicitly at the
        // call site; missing color means a depth-only pipeline and UNKNOW depth
        // means no depth.
        if (!ValidatePipelineDesc(pipeline_desc, GraphicsAPIType::GRAPHICS_API_VULKAN))
        {
            KP_LOG(KP_VULKAN_BACKEND_LOG_NAME, LOG_LEVEL_ERROR,
                   "Rejected invalid Vulkan pipeline descriptor");
            return {};
        }
        if (bindless_texture_table_ &&
            pipeline_desc.descriptor_binding_descs.size() > BindlessTextureTableLayout::descriptor_set &&
            !pipeline_desc.descriptor_binding_descs[BindlessTextureTableLayout::descriptor_set].empty())
        {
            KP_LOG(KP_VULKAN_BACKEND_LOG_NAME, LOG_LEVEL_ERROR,
                   "Vulkan bindless ABI reserves descriptor set 1 for the sampled-texture table");
            return {};
        }
        return pipeline_manager_->CreatePipelineResource(
            device_->GetLogicalDevice(), pipeline_desc,
            bindless_texture_table_ ? bindless_texture_table_->GetLayout() : VK_NULL_HANDLE);
    }

    PipelineHandle VulkanBackend::CreateComputePipelineResource(const ComputePipelineDesc &desc)
    {
        std::string error;
        if (!ValidateComputePipelineDesc(desc, capabilities_, &error))
        {
            KP_LOG(KP_VULKAN_BACKEND_LOG_NAME, LOG_LEVEL_ERROR, "Rejected compute pipeline: %s", error.c_str());
            return {};
        }
        return pipeline_manager_->CreateComputePipelineResource(device_->GetLogicalDevice(), desc);
    }

    bool VulkanBackend::DestroyPipelineResource(PipelineHandle handle)
    {
        return pipeline_manager_->DestroyPipelineResource(device_->GetLogicalDevice(), handle);
    }

    MeshHandle VulkanBackend::CreateMesh(const data::MeshData &data)
    {
        return mesh_manager_->CreateMesh(CreateGraphicsContext(), data);
    }

    bool VulkanBackend::DestroyMesh(MeshHandle handle)
    {
        return mesh_manager_->DestroyMesh(CreateGraphicsContext(), handle);
    }

    std::vector<RayTracingGeometryDesc> VulkanBackend::GetRayTracingGeometry(
        MeshHandle mesh)
    {
        if (!device_ || !device_->SupportsRayTracing() || !mesh_manager_)
        {
            return {};
        }
        Mesh *const mesh_resource = mesh_manager_->GetMesh(mesh);
        if (mesh_resource == nullptr)
        {
            return {};
        }
        const MeshResource resource = mesh_resource->GetMeshHandle();
        const auto *const vulkan_resource =
            static_cast<const VulkanMeshResource *>(resource.native);
        if (vulkan_resource == nullptr || !vulkan_resource->vertex_handle.IsValid() ||
            !vulkan_resource->index_handle.IsValid() ||
            vulkan_resource->vertex_count < 3 || vulkan_resource->index_count < 3)
        {
            return {};
        }
        std::vector<RayTracingGeometryDesc> geometries;
        geometries.reserve(vulkan_resource->sections.size());
        for (const MeshSection &section : vulkan_resource->sections)
        {
            if (section.index_count < 3 || section.index_count % 3 != 0 ||
                section.index_start > vulkan_resource->index_count ||
                section.index_count > vulkan_resource->index_count - section.index_start)
                return {};
            geometries.push_back({vulkan_resource->vertex_handle, 0,
                                  static_cast<uint32_t>(sizeof(data::Vertex)),
                                  vulkan_resource->vertex_count, vulkan_resource->index_handle,
                                  static_cast<size_t>(section.index_start) * sizeof(uint32_t),
                                  section.index_count, RayTracingIndexType::UInt32});
        }
        if (geometries.empty())
            geometries.push_back({vulkan_resource->vertex_handle, 0,
                                  static_cast<uint32_t>(sizeof(data::Vertex)),
                                  vulkan_resource->vertex_count, vulkan_resource->index_handle,
                                  0, vulkan_resource->index_count, RayTracingIndexType::UInt32});
        return geometries;
    }

    TextureHandle VulkanBackend::CreateTexture(const data::TextureData &data,
                                               const TextureSettings &settings)
    {
        const TextureHandle handle = texture_manager_->CreateTexture(CreateGraphicsContext(), data, settings);
        if (handle.IsValid() && !data.pixels.empty())
        {
            UploadTexturePixels(handle, data);
        }
        return handle;
    }

    std::optional<uint64_t> VulkanBackend::GetTextureAllocationBytes(TextureHandle handle)
    {
        const Texture *texture = texture_manager_ ? texture_manager_->GetTexture(handle) : nullptr;
        return texture ? texture->GetAllocationBytes() : std::nullopt;
    }

    bool VulkanBackend::DestroyTexture(TextureHandle handle)
    {
        if (bindless_texture_table_ && bindless_texture_table_->ReferencesTexture(handle))
        {
            KP_LOG(KP_VULKAN_BACKEND_LOG_NAME, LOG_LEVEL_WARNING,
                   "Cannot destroy a texture referenced by the Vulkan bindless table");
            return false;
        }
        return texture_manager_->DestroyTexture(CreateGraphicsContext(), handle);
    }

    SamplerHandle VulkanBackend::CreateSampler(const SamplerSettings &settings)
    {
        SamplerSettings effective_settings = settings;
        if (effective_settings.enable_anisotropy)
        {
            VkPhysicalDeviceProperties properties{};
            vkGetPhysicalDeviceProperties(device_->GetPhysicalDevice(), &properties);
            effective_settings.max_anisotropy = std::min(effective_settings.max_anisotropy,
                                                         properties.limits.maxSamplerAnisotropy);
        }
        return sampler_manager_->CreateSampler(CreateGraphicsContext(), effective_settings);
    }

    bool VulkanBackend::DestroySampler(SamplerHandle handle)
    {
        if (bindless_texture_table_ && bindless_texture_table_->ReferencesSampler(handle))
        {
            KP_LOG(KP_VULKAN_BACKEND_LOG_NAME, LOG_LEVEL_WARNING,
                   "Cannot destroy a sampler referenced by the Vulkan bindless table");
            return false;
        }
        return sampler_manager_->DestroySampler(CreateGraphicsContext(), handle);
    }

    RenderTargetHandle VulkanBackend::CreateRenderTarget(const RenderTargetDesc &desc)
    {
        if (desc.color_attachments.size() > capabilities_.max_color_attachments) return {};
        return render_target_manager_->Create(desc);
    }

    bool VulkanBackend::DestroyRenderTarget(RenderTargetHandle handle)
    {
        render_target_readback_->CancelTarget(handle, "Render target was destroyed before readback completed");
        return render_target_manager_->Destroy(handle);
    }

    RenderTargetHandle VulkanBackend::AcquireTransientRenderTarget(const RenderTargetDesc &desc)
    {
        return transient_target_pool_ ? transient_target_pool_->Acquire(desc) : RenderTargetHandle{};
    }

    void VulkanBackend::ReleaseTransientRenderTarget(RenderTargetHandle handle)
    {
        if (transient_target_pool_)
        {
            transient_target_pool_->Release(handle);
        }
    }

    void VulkanBackend::DiscardTransientRenderTargets()
    {
        if (transient_target_pool_)
        {
            transient_target_pool_->DiscardReusable();
        }
    }

    TextureHandle VulkanBackend::GetRenderTargetColor(RenderTargetHandle handle)
    {
        return render_target_manager_->GetColor(handle);
    }

    TextureHandle VulkanBackend::GetRenderTargetColorAttachment(RenderTargetHandle handle,
                                                                uint32_t index)
    {
        return render_target_manager_->GetColorAttachment(handle, index);
    }

    TextureHandle VulkanBackend::GetRenderTargetDepthAttachment(RenderTargetHandle handle)
    {
        return render_target_manager_->GetDepthAttachment(handle);
    }

    TextureHandle VulkanBackend::GetRenderTargetSampledDepthAttachment(
        RenderTargetHandle handle)
    {
        return render_target_manager_->GetSampledDepthAttachment(handle);
    }

    RenderTargetView VulkanBackend::GetRenderTargetView(RenderTargetHandle handle)
    {
        return render_target_manager_->GetView(handle);
    }

    DescriptorSetHandle VulkanBackend::CreateResourceBindingSet(
        PipelineHandle pipeline, const ResourceBindingSetDesc &desc)
    {
        VulkanPipelineResource *pipeline_resource = pipeline_manager_->GetPipelineResource(pipeline);
        if (!pipeline_resource || desc.set >= pipeline_resource->binding_descriptions.size())
        {
            return {};
        }
        for (const auto &binding : desc.bindings)
        {
            if (const auto *storage = std::get_if<StorageBufferBinding>(&binding))
            {
                const auto &layout = pipeline_resource->binding_descriptions[desc.set];
                const auto found = std::find_if(layout.begin(), layout.end(), [&](const auto &item) { return item.binding == storage->binding; });
                if (found == layout.end() || found->descriptor_count != 1 ||
                    found->descriptor_type != DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER ||
                    found->storage_access != storage->access) return {};
                const auto buffer_desc = GetGeometryBufferDesc(storage->buffer, GetCurrentFrameIndex());
                if (!buffer_desc || storage->set != desc.set ||
                    (buffer_desc->update_mode != BufferUpdateMode::Immutable && (!frame_active_ || desc.persistent)) ||
                    !ValidateStorageBufferBinding(*storage, *buffer_desc,
                        capabilities_.storage_buffer_offset_alignment,
                        capabilities_.max_readonly_storage_buffer_bytes)) return {};
            }
        }
        if (pipeline_resource->compute)
        {
            const auto &layout = pipeline_resource->binding_descriptions[desc.set];
            if (desc.bindings.size() != layout.size()) return {};
            std::unordered_set<uint32_t> used;
            for (const auto &binding : desc.bindings)
            {
                const auto *storage = std::get_if<StorageBufferBinding>(&binding);
                if (!storage || !used.insert(storage->binding).second) return {};
            }
        }
        bool pool_created = false;
        const DescriptorSetHandle handle = descriptor_set_manager_->CreateResourceBindingSet(
            device_->GetLogicalDevice(), *pipeline_resource, desc, *buffer_manager_,
            *texture_manager_, *sampler_manager_, acceleration_structure_owner_.get(),
            &pool_created, [this](BufferHandle buffer) {
                return GetGeometryBufferHandle(buffer, GetCurrentFrameIndex());
            });
        if (handle.IsValid())
        {
            descriptor_set_manager_->SetPipeline(handle, pipeline);
            RecordDescriptorSetCreated(pool_created);
        }
        return handle;
    }

    bool VulkanBackend::DestroyResourceBindingSet(DescriptorSetHandle handle)
    {
        return descriptor_set_manager_->DestroyResourceBindingSet(device_->GetLogicalDevice(), handle);
    }

    BindlessTextureHandle VulkanBackend::AcquireBindlessTexture(TextureHandle texture,
                                                                 SamplerHandle sampler)
    {
        return bindless_texture_table_
                   ? bindless_texture_table_->Acquire(texture, sampler, *texture_manager_, *sampler_manager_)
                   : BindlessTextureHandle{};
    }

    bool VulkanBackend::ReleaseBindlessTexture(BindlessTextureHandle handle)
    {
        if (!bindless_texture_table_)
        {
            return false;
        }
        const BindlessSubmissionSerial retire_after = frame_active_
                                                          ? frame_context_->GetCurrentPendingSubmissionSerial()
                                                          : frame_context_->GetLastSubmittedSerial();
        return bindless_texture_table_->Release(handle, retire_after);
    }

    void VulkanBackend::BindResourceBindingSet(PipelineHandle pipeline, DescriptorSetHandle handle)
    {
        VulkanPipelineResource *pipeline_resource = pipeline_manager_->GetPipelineResource(pipeline);
        const VkDescriptorSet descriptor_set = descriptor_set_manager_->GetDescriptorSet(handle);
        if (!pipeline_resource || descriptor_set == VK_NULL_HANDLE)
        {
            return;
        }
        vkCmdBindDescriptorSets(frame_context_->GetCurrentSceneCommandBuffer(), VK_PIPELINE_BIND_POINT_GRAPHICS,
                                pipeline_resource->layout, 0, 1, &descriptor_set, 0, nullptr);
    }

    bool VulkanBackend::DestroyBufferResource(BufferHandle handle)
    {
        const auto geometry_it = geometry_buffers_.find(handle);
        if (geometry_it != geometry_buffers_.end())
        {
            for (const BufferHandle native : geometry_it->second->native_buffers)
            {
                buffer_manager_->DestroyBufferResource(device_->GetLogicalDevice(), native);
            }
            geometry_buffers_.erase(geometry_it);
            return geometry_buffer_handles_.Destroy({handle.id & 0x7fffffffu,
                                                     handle.generation});
        }
        if ((handle.id & 0x80000000u) != 0)
        {
            return false;
        }
        return buffer_manager_->DestroyBufferResource(device_->GetLogicalDevice(), handle);
    }

    BufferHandle VulkanBackend::CreateBuffer(const void *data, size_t size, VkBufferUsageFlags usage)
    {
        VkBufferCreateInfo dst_buffer_create_info{};
        dst_buffer_create_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        dst_buffer_create_info.size = size;
        dst_buffer_create_info.usage = usage;
        dst_buffer_create_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        BufferHandle dst_handle = buffer_manager_->CreateBufferResource(device_->GetLogicalDevice(), &dst_buffer_create_info, VulkanMemoryUsageType::MEMORY_USAGE_DEVICE);
        try
        {
            upload_context_->UploadBuffer(dst_handle, size, data);
        }
        catch (...)
        {
            DestroyBufferResource(dst_handle);
            throw;
        }
        return dst_handle;
    }

    BufferHandle VulkanBackend::CreateBuffer(
        const BufferDesc &desc, const std::span<const std::byte> initial_data)
    {
        if (!ValidateBufferDesc(desc, initial_data) ||
            (SupportsBufferUsage(desc, BufferUsage::StorageWrite) && !capabilities_.compute) ||
            (SupportsBufferUsage(desc, BufferUsage::Indirect) && !capabilities_.SupportsComputeIndirect()))
        {
            return {};
        }

        auto resource = std::make_unique<GeometryBufferResource>();
        resource->desc = desc;
        const uint32_t slot_count = desc.update_mode != BufferUpdateMode::Immutable
                                        ? GetFramesInFlight() : 1u;
        resource->written_slots.assign(slot_count,
                                       desc.update_mode != BufferUpdateMode::PerFrame);
        VkBufferUsageFlags usage = 0;
        if (SupportsBufferUsage(desc, BufferUsage::Vertex)) usage |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
        if (SupportsBufferUsage(desc, BufferUsage::Index)) usage |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        if (SupportsBufferUsage(desc, BufferUsage::StorageRead) || SupportsBufferUsage(desc, BufferUsage::StorageWrite)) usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        if (SupportsBufferUsage(desc, BufferUsage::Indirect)) usage |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
        const VkBufferUsageFlags ray_tracing_usage =
            device_ && device_->SupportsRayTracing()
                ? VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR |
                      VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT
                : 0;
        try
        {
            for (uint32_t slot = 0; slot < slot_count; ++slot)
            {
                VkBufferCreateInfo create_info{};
                create_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
                create_info.size = static_cast<VkDeviceSize>(desc.capacity_bytes);
                create_info.usage = usage | ray_tracing_usage;
                if (desc.update_mode == BufferUpdateMode::Immutable)
                {
                    create_info.usage |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
                }
                create_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
                const BufferHandle native = buffer_manager_->CreateBufferResource(
                    device_->GetLogicalDevice(), &create_info,
                    desc.update_mode == BufferUpdateMode::PerFrame
                        ? VulkanMemoryUsageType::MEMORY_USAGE_UNIFORM
                        : VulkanMemoryUsageType::MEMORY_USAGE_DEVICE);
                resource->native_buffers.push_back(native);
                if (desc.update_mode == BufferUpdateMode::Immutable && !initial_data.empty())
                {
                    upload_context_->UploadBuffer(native, initial_data.size(), initial_data.data());
                }
            }
        }
        catch (...)
        {
            for (const BufferHandle native : resource->native_buffers)
            {
                buffer_manager_->DestroyBufferResource(device_->GetLogicalDevice(), native);
            }
            throw;
        }

        const BufferHandle internal = geometry_buffer_handles_.Create();
        const BufferHandle public_handle{internal.id | 0x80000000u, internal.generation};
        geometry_buffers_.emplace(public_handle, std::move(resource));
        return public_handle;
    }

    bool VulkanBackend::WriteFrameBuffer(BufferHandle buffer, const size_t offset,
                                         const std::span<const std::byte> data)
    {
        const auto it = geometry_buffers_.find(buffer);
        if (!frame_active_ || it == geometry_buffers_.end() ||
            it->second->desc.update_mode != BufferUpdateMode::PerFrame ||
            data.empty() || offset > it->second->desc.capacity_bytes ||
            data.size() > it->second->desc.capacity_bytes - offset)
        {
            return false;
        }
        const uint32_t frame_index = GetCurrentFrameIndex();
        if (frame_index >= it->second->native_buffers.size())
        {
            return false;
        }
        const BufferHandle native = it->second->native_buffers[frame_index];
        try
        {
            if (!data.empty())
            {
                buffer_manager_->UploadData(native, static_cast<VkDeviceSize>(data.size()),
                                             data.data(),
                                             static_cast<VkDeviceSize>(offset));
                it->second->written_slots[frame_index] = true;
            }
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    std::optional<BufferDesc> VulkanBackend::GetGeometryBufferDesc(
        BufferHandle handle, const uint32_t frame_index) const
    {
        const auto it = geometry_buffers_.find(handle);
        if (it == geometry_buffers_.end())
        {
            return std::nullopt;
        }
        if (it->second->desc.update_mode == BufferUpdateMode::PerFrame &&
            (frame_index >= it->second->written_slots.size() ||
             !it->second->written_slots[frame_index]))
        {
            return std::nullopt;
        }
        return it->second->desc;
    }

    BufferHandle VulkanBackend::GetGeometryBufferHandle(BufferHandle handle,
                                                         const uint32_t frame_index) const
    {
        const auto it = geometry_buffers_.find(handle);
        if (it == geometry_buffers_.end() || it->second->native_buffers.empty())
        {
            return {};
        }
        const uint32_t slot = it->second->desc.update_mode != BufferUpdateMode::Immutable
                                  ? frame_index : 0u;
        if (slot >= it->second->native_buffers.size() ||
            (it->second->desc.update_mode == BufferUpdateMode::PerFrame &&
             (slot >= it->second->written_slots.size() ||
              !it->second->written_slots[slot])))
        {
            return {};
        }
        return it->second->native_buffers[slot];
    }

    void VulkanBackend::ResetCurrentFrameGeometryBuffers(const uint32_t frame_index) noexcept
    {
        for (const auto &[handle, resource] : geometry_buffers_)
        {
            (void)handle;
            if (resource && resource->desc.update_mode == BufferUpdateMode::PerFrame &&
                frame_index < resource->written_slots.size())
            {
                resource->written_slots[frame_index] = false;
            }
        }
    }

    void VulkanBackend::DestroyGeometryBuffers()
    {
        for (const auto &[handle, resource] : geometry_buffers_)
        {
            (void)handle;
            if (!resource)
            {
                continue;
            }
            for (const BufferHandle native : resource->native_buffers)
            {
                buffer_manager_->DestroyBufferResource(device_->GetLogicalDevice(), native);
            }
        }
        geometry_buffers_.clear();
    }

    uint32_t VulkanBackend::GetCurrentFrameIndex() const
    {
        return frame_context_->GetCurrentFrameIndex();
    }

    uint32_t VulkanBackend::GetFramesInFlight() const
    {
        return VulkanFrameContext::MAX_FRAMES_IN_FLIGHT;
    }

    size_t VulkanBackend::GetUniformBufferAlignment() const
    {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(device_->GetPhysicalDevice(), &properties);
        return static_cast<size_t>(properties.limits.minUniformBufferOffsetAlignment);
    }

    Extent2D VulkanBackend::GetRenderExtent() const
    {
        const VkExtent2D extent = swapchain_->GetExtent();
        return {extent.width, extent.height};
    }

    TextureFormat VulkanBackend::GetPresentationColorFormat() const
    {
        return ConvertFromVulkanTextureFormat(swapchain_->GetImageFormat());
    }

    void VulkanBackend::WaitIdle()
    {
        if (device_)
        {
            {
                std::lock_guard queue_lock(device_->GetQueueOperationMutex());
                vkDeviceWaitIdle(device_->GetLogicalDevice());
            }
            if (acceleration_structure_owner_ && frame_context_)
            {
                const uint64_t completed_serial =
                    frame_context_->GetLastSubmittedSerial();
                // Idle completes submitted work, never the frame still being recorded.
                if (!frame_active_)
                    acceleration_structure_owner_->RetireSubmitted(completed_serial);
                acceleration_structure_owner_->CollectCompleted(completed_serial);
            }
            if (transient_target_pool_)
            {
                // Nothing is executing, so every retired target is now safe.
                transient_target_pool_->CollectCompleted(
                    frame_context_->GetLastSubmittedSerial());
            }
            if (bindless_texture_table_)
            {
                bindless_texture_table_->CollectCompletedSubmissions(
                    frame_context_->GetLastSubmittedSerial());
            }
            if (render_target_readback_ && frame_context_)
            {
                render_target_readback_->CollectCompleted(frame_context_->GetLastSubmittedSerial());
            }
        }
    }

    BufferHandle VulkanBackend::CreateUniformBuffer(uint32_t size)
    {
        VkBufferCreateInfo buffer_create_info{};
        buffer_create_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        buffer_create_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        buffer_create_info.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        buffer_create_info.queueFamilyIndexCount = 0;
        buffer_create_info.pQueueFamilyIndices = nullptr;
        buffer_create_info.size = size;
        return buffer_manager_->CreateBufferResource(device_->GetLogicalDevice(), &buffer_create_info, VulkanMemoryUsageType::MEMORY_USAGE_UNIFORM);
    }

    void *VulkanBackend::MapUniformBuffer(BufferHandle handle, size_t size)
    {
        return buffer_manager_->GetMappedAddress(handle, size);
    }

    void VulkanBackend::UploadTexturePixels(TextureHandle texture, const data::TextureData &data)
    {
        Texture *texture_entity = texture_manager_->GetTexture(texture);
        if (!texture_entity)
        {
            KP_LOG(KP_VULKAN_BACKEND_LOG_NAME, LOG_LEVEL_ERROR, "UploadTexturePixels: invalid texture handle");
            return;
        }
        VkImage image = ConvertToVulkanTextureResource(texture_entity->GetTextueHandle()).image;

        upload_context_->UploadTexture(image, data);
    }

    void VulkanBackend::RecreateSwapchain()
    {
        while (height_ == 0 || width_ == 0)
        {
            glfwWaitEvents();
        }

        // Attachments can be referenced by the frame just submitted. Wait
        // before destroying their views; VulkanSwapchain::Recreate waits too,
        // but that is after these render-target attachments are released.
        {
            std::lock_guard queue_lock(device_->GetQueueOperationMutex());
            vkDeviceWaitIdle(device_->GetLogicalDevice());
        }
        render_target_manager_->DestroySwapchainAttachments();
        swapchain_->Recreate(width_, height_);
        editor_bridge_->OnSwapchainRecreated();
        frame_context_->OnSwapchainRecreated(static_cast<uint32_t>(swapchain_->GetImageCount()));
        const VkExtent2D extent = swapchain_->GetExtent();
        render_target_manager_->CreateSwapchainAttachments(extent.width, extent.height,
                                                           msaa_sampe_count_);
    }

    void VulkanBackend::CleanupSwapchain()
    {
        render_target_manager_->DestroySwapchainAttachments();
        swapchain_->Cleanup();
    }

    void VulkanBackend::FinishFrame(VkCommandBuffer commandbuffer, uint32_t image_index)
    {
        editor_bridge_->EnsurePresentLayout(commandbuffer, image_index);

        if (vkEndCommandBuffer(commandbuffer) != VK_SUCCESS)
        {
            KP_LOG(KP_VULKAN_BACKEND_LOG_NAME, LOG_LEVEL_ERROR, "Failed to end record command buffer");
            throw std::runtime_error("Failed to end record command buffer");
        }
    }

    VulkanBackend::~VulkanBackend() = default;
}

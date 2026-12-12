#include "opengl_backend.h"
#include <algorithm>
#include <chrono>
#include <type_traits>
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include "log/logger.h"
#include "common/mesh_manager.h"
#include "common/texture_manager.h"
#include "common/sampler_manager.h"
#include "opengl_pipeline.h"
#include "opengl_pipeline_manager.h"
#include "common/pipeline_types.h"
#include "common/pipeline_validation.h"
#include "common/render_target_validation.h"
#include "opengl_mesh.h"
#include "common/mesh.h"
#include "opengl_enum.h"
#include "opengl_texture.h"
#include "opengl_sampler.h"
#include "opengl_descriptorset.h"
#include "opengl_bindless_texture_table.h"
#include "opengl_render_target_readback.h"

namespace kpengine::graphics
{
    bool OpenglEditorBridge::ExecuteRhiFrame(const RhiFrameCallback &record_frame)
    {
        if (backend_ == nullptr || !record_frame)
        {
            return false;
        }
        CommandRecorder *const recorder = backend_->GetCommandRecorder();
        return recorder != nullptr && record_frame(*backend_, *recorder);
    }

    static_assert(!std::is_base_of_v<IRenderTargetReadback, OpenglBackend>);
    static_assert(!std::is_base_of_v<CommandRecorder, OpenglBackend>);

    OpenglBackend::OpenglBackend() : mesh_manager_(std::make_unique<MeshManager>()),
                                     texture_manager_(std::make_unique<TextureManager>()),
                                     sampler_manager_(std::make_unique<SamplerManager>()),
                                     pipeline_manager_(std::make_unique<OpenglPipelineManager>())
    {
        context_.backend = this;
        render_target_readback_ = std::make_unique<OpenglRenderTargetReadback>(
            [this](const RenderTargetReadbackRequest &request)
            { return GetRenderTargetReadbackSource(request); },
            [this]() { return GetCompletedSubmissionSerial(); });
    }

    OpenglBackend::~OpenglBackend() = default;

    IRenderTargetReadback *OpenglBackend::GetRenderTargetReadback()
    {
        return render_target_readback_.get();
    }

    void OpenglBackend::Initialize(WindowHandle native_window)
    {
        InitializeGpuTelemetry();
        editor_presentation_bridge_.BindBackend(*this);
        FinalizeGpuProfilePassConfiguration();
        if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress))
        {
            KP_LOG("OpenglBackendLog", LOG_LEVEL_ERROR, "Failed to load OpenGL Loader");
            throw std::runtime_error("Failed to load OpenGL Loader");
        }

        GLFWwindow *window = static_cast<GLFWwindow *>(native_window);
        glfwGetWindowSize(window, &width_, &height_);
        auto bindless_table = std::make_unique<OpenglBindlessTextureTable>();
        if (bindless_table->Initialize())
        {
            bindless_texture_table_ = std::move(bindless_table);
        }
        InitializeCapabilities();
        profile_gpu_timing_available_ = glad_glQueryCounter != nullptr &&
                                        glad_glGetQueryObjectui64v != nullptr;
        if (profile_gpu_timing_available_)
        {
            profile_query_ids_.resize(4 * kMaxGpuProfilePasses * 2);
            glGenQueries(static_cast<GLsizei>(profile_query_ids_.size()),
                         profile_query_ids_.data());

        }
    }

    void OpenglBackend::InitializeCapabilities()
    {
        capabilities_.fragment_primitive_id = true; // Core in the required GL context.
        GLint max_texture_units = 0;
        glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &max_texture_units);
        GLint64 storage_limit = 0;
        GLint storage_alignment = 1;
        glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &storage_limit);
        glGetIntegerv(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT, &storage_alignment);
        GLint color_attachments = 0, draw_buffers = 0;
        glGetIntegerv(GL_MAX_COLOR_ATTACHMENTS, &color_attachments);
        glGetIntegerv(GL_MAX_DRAW_BUFFERS, &draw_buffers);
        GLint hiz_supported = 0, hiz_renderable = 0;
        glGetInternalformativ(GL_TEXTURE_2D, GL_RG32F, GL_INTERNALFORMAT_SUPPORTED, 1, &hiz_supported);
        glGetInternalformativ(GL_TEXTURE_2D, GL_RG32F, GL_FRAMEBUFFER_RENDERABLE, 1, &hiz_renderable);
        capabilities_.rg32f_render_targets = hiz_supported != 0 && hiz_renderable != GL_NONE;
        capabilities_.max_color_attachments = static_cast<uint32_t>(std::max(0, std::min(color_attachments, draw_buffers)));
        capabilities_.max_readonly_storage_buffer_bytes = static_cast<uint64_t>(storage_limit);
        capabilities_.storage_buffer_offset_alignment = static_cast<uint64_t>(storage_alignment);
        capabilities_.max_sampled_textures_per_shader_stage =
            max_texture_units > 0 ? static_cast<uint32_t>(max_texture_units) : 0;

        capabilities_.bindless_textures = bindless_texture_table_ && bindless_texture_table_->IsReady();
        capabilities_.bindless_texture_table_capacity = capabilities_.bindless_textures
                                                             ? bindless_texture_table_->GetCapacity()
                                                             : 0;

        const auto supports_internal_format = [](GLenum format)
        {
            if (glGetInternalformativ == nullptr)
            {
                return false;
            }
            GLint supported = GL_FALSE;
            glGetInternalformativ(GL_TEXTURE_2D, format, GL_INTERNALFORMAT_SUPPORTED, 1,
                                  &supported);
            return supported == GL_TRUE;
        };
        capabilities_.bc4_unorm_textures =
            supports_internal_format(GL_COMPRESSED_RED_RGTC1);
        capabilities_.bc5_unorm_textures =
            supports_internal_format(GL_COMPRESSED_RG_RGTC2);
        capabilities_.bc3_unorm_textures =
            supports_internal_format(kCompressedRgbaS3tcDxt5);
        capabilities_.bc3_srgb_textures =
            supports_internal_format(kCompressedSrgbAlphaS3tcDxt5);
    }

    void OpenglBackend::BeginFrame()
    {
        while (!submission_fences_.empty())
        {
            const auto [serial, fence] = submission_fences_.front();
            const auto result = glClientWaitSync(fence, 0, 0);
            if (result != GL_ALREADY_SIGNALED && result != GL_CONDITION_SATISFIED) break;
            completed_submission_serial_ = serial;
            glDeleteSync(fence); submission_fences_.pop_front();
        }
        // Query availability retires observation slots without waiting for the GPU.
        CollectCompletedGpuProfileTimings();
        ResetBackendProfileCounters();
        if (render_target_readback_)
        {
            render_target_readback_->CollectCompletedReadbacks();
        }
        if (bindless_texture_table_)
        {
            bindless_texture_table_->BeginFrame(*texture_manager_, *sampler_manager_);
        }
        ResetCurrentFrameGeometryBuffers();
        command_recorder_ = std::make_unique<OpenglCommandRecorder>(
            OpenglCommandRecorder::Services{pipeline_manager_.get(), mesh_manager_.get(),
                                            bindless_texture_table_.get(), &render_targets_,
                                            &render_target_framebuffers_, &render_target_handles_,
                                            &resource_binding_sets_, &resource_binding_set_handles_,
                                            [this](BufferHandle handle) {
                                                const std::optional<BufferDesc> desc =
                                                    GetGeometryBufferDesc(handle);
                                                return desc;
                                            },
                                            [this](BufferHandle handle) {
                                                return GetGeometryBuffer(handle);
                                            },
                                            [this]() { UploadDirtyUniformBuffers(); },
                                            width_, height_});
        frame_active_ = true;
        profile_active_slot_ = profile_frames_.size();
        if (!gpu_profile_pass_ids_.empty())
            PrepareGpuProfileFrame(profile_submission_serial_ + 1, 0, gpu_profile_pass_ids_);
    }
    void OpenglBackend::EndFrame()
    {
        AccumulateCommandRecorderProfileCounters(command_recorder_.get());
        if (command_recorder_)
        {
            command_recorder_->EndRenderTarget();
            command_recorder_.reset();
        }
        // The editor's ImGui pass follows scene rendering on this context. It
        // supplies display-space colors, so scene sRGB write conversion must
        // never leak into the default framebuffer.
        glDisable(GL_FRAMEBUFFER_SRGB);
        if (bindless_texture_table_)
        {
            bindless_texture_table_->EndFrame();
        }
        ++profile_submission_serial_;
        render_target_readback_->SubmitNativeReadbacks(profile_submission_serial_);
        if (const auto fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0))
            submission_fences_.emplace_back(profile_submission_serial_, fence);
        if (profile_active_slot_ < profile_frames_.size())
            profile_frames_[profile_active_slot_].submission_serial = profile_submission_serial_;
        frame_active_ = false;
    }

    void OpenglBackend::WaitIdle()
    {
        glFinish();
        completed_submission_serial_ = profile_submission_serial_;
        for (const auto &[serial, fence] : submission_fences_) { (void)serial; glDeleteSync(fence); }
        submission_fences_.clear();
        if (render_target_readback_)
        {
            render_target_readback_->CollectCompletedReadbacks();
        }
        if (bindless_texture_table_)
        {
            bindless_texture_table_->WaitIdle();
        }
    }

    CommandRecorder *OpenglBackend::GetCommandRecorder()
    {
        return frame_active_ ? command_recorder_.get() : nullptr;
    }

    GpuProfilePreparation OpenglBackend::PrepareGpuProfileFrame(uint64_t cpu_frame, uint64_t generation,
                                               std::span<const uint32_t> ids)
    {
        if (!frame_active_) return GpuProfilePreparation::InactiveFrame;
        if (!profile_gpu_timing_available_) return GpuProfilePreparation::Unsupported;
        if (ids.size() > kMaxGpuProfilePasses) return GpuProfilePreparation::CapacityExceeded;
        if (profile_active_slot_ < profile_frames_.size()) return GpuProfilePreparation::AlreadyPrepared;
        for (size_t index = 0; index < profile_frames_.size(); ++index)
        {
            auto &frame = profile_frames_[index];
            if (frame.active) continue;
            frame = {std::vector<uint32_t>(ids.begin(), ids.end()),
                     std::vector<bool>(ids.size()), std::vector<bool>(ids.size()), cpu_frame, generation, 0, true};
            profile_active_slot_ = index;
            return GpuProfilePreparation::Ready;
        }
        return GpuProfilePreparation::RingBusy;
    }

    void OpenglBackend::BeginGpuProfilePass(uint32_t pass_id)
    {
        if (!frame_active_ || profile_active_slot_ >= profile_frames_.size()) return;
        auto &frame = profile_frames_[profile_active_slot_];
        auto found = std::find(frame.ids.begin(), frame.ids.end(), pass_id);
        if (found == frame.ids.end()) return;
        const size_t slot = static_cast<size_t>(found - frame.ids.begin());
        if (frame.begun[slot]) return;
        frame.begun[slot] = true;
        glQueryCounter(profile_query_ids_[(profile_active_slot_ * kMaxGpuProfilePasses + slot) * 2], GL_TIMESTAMP);
    }

    void OpenglBackend::EndGpuProfilePass(uint32_t pass_id)
    {
        if (!frame_active_ || profile_active_slot_ >= profile_frames_.size()) return;
        auto &frame = profile_frames_[profile_active_slot_];
        auto found = std::find(frame.ids.begin(), frame.ids.end(), pass_id);
        if (found == frame.ids.end()) return;
        const size_t slot = static_cast<size_t>(found - frame.ids.begin());
        if (!frame.begun[slot] || frame.ended[slot]) return;
        frame.ended[slot] = true;
        glQueryCounter(profile_query_ids_[(profile_active_slot_ * kMaxGpuProfilePasses + slot) * 2 + 1], GL_TIMESTAMP);
    }

    std::vector<GpuProfileTiming> OpenglBackend::ConsumeCompletedGpuProfileTimings()
    {
        std::vector<GpuProfileTiming> result;
        result.swap(completed_gpu_profile_timings_);
        return result;
    }

    void OpenglBackend::CollectCompletedGpuProfileTimings()
    {
        if (!profile_gpu_timing_available_) return;
        for (size_t index = 0; index < profile_frames_.size(); ++index)
        {
            auto &frame = profile_frames_[index];
            if (!frame.active || frame.submission_serial == 0) continue;
            bool ready = true;
            for (size_t i = 0; i < frame.ids.size(); ++i)
                if (frame.ended[i])
                {
                    GLint available = GL_FALSE;
                    glGetQueryObjectiv(profile_query_ids_[(index * kMaxGpuProfilePasses + i) * 2 + 1],
                                       GL_QUERY_RESULT_AVAILABLE, &available);
                    ready &= available == GL_TRUE;
                }
            if (!ready) continue;
            for (size_t i = 0; i < frame.ids.size(); ++i)
                if (frame.ended[i])
                {
                    GLuint64 begin = 0, end = 0;
                    glGetQueryObjectui64v(profile_query_ids_[(index * kMaxGpuProfilePasses + i) * 2], GL_QUERY_RESULT, &begin);
                    glGetQueryObjectui64v(profile_query_ids_[(index * kMaxGpuProfilePasses + i) * 2 + 1], GL_QUERY_RESULT, &end);
                    if (end >= begin)
                        completed_gpu_profile_timings_.push_back({frame.ids[i], end - begin,
                            frame.cpu_frame, frame.generation, frame.submission_serial});
                }
            completed_gpu_profile_timings_.push_back({0, 0, frame.cpu_frame, frame.generation,
                                                      frame.submission_serial, true});
            frame.active = false;
        }
    }

    BufferHandle OpenglBackend::CreateUniformBuffer(uint32_t size)
    {
        GLuint buffer = 0;
        glGenBuffers(1, &buffer);
        glBindBuffer(GL_UNIFORM_BUFFER, buffer);
        glBufferData(GL_UNIFORM_BUFFER, size, nullptr, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_UNIFORM_BUFFER, 0);
        mapped_uniform_buffers_[buffer] = {buffer, std::vector<uint8_t>(size)};
        return {buffer, 0};
    }

    void *OpenglBackend::MapUniformBuffer(BufferHandle handle, size_t size)
    {
        auto it = mapped_uniform_buffers_.find(handle.id);
        if (it == mapped_uniform_buffers_.end())
        {
            return nullptr;
        }
        it->second.data.resize(size);
        it->second.ClearDirtyRange();
        return it->second.data.data();
    }

    void OpenglBackend::MarkUniformBufferRangeWritten(BufferHandle handle, size_t offset,
                                                        size_t size)
    {
        const auto it = mapped_uniform_buffers_.find(handle.id);
        if (it != mapped_uniform_buffers_.end())
        {
            it->second.MarkDirtyRange(offset, size);
        }
    }

    void OpenglBackend::UploadDirtyUniformBuffers()
    {
        for (auto &[id, mapped] : mapped_uniform_buffers_)
        {
            (void)id;
            if (!mapped.HasDirtyRange())
            {
                continue;
            }
            const size_t offset = mapped.dirty_begin;
            const size_t size = mapped.dirty_end - mapped.dirty_begin;
            glBindBuffer(GL_UNIFORM_BUFFER, mapped.native);
            glBufferSubData(GL_UNIFORM_BUFFER, static_cast<GLintptr>(offset),
                            static_cast<GLsizeiptr>(size), mapped.data.data() + offset);
            mapped.ClearDirtyRange();
        }
    }

    size_t OpenglBackend::GetUniformBufferAlignment() const
    {
        GLint alignment = 1;
        glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &alignment);
        return alignment > 0 ? static_cast<size_t>(alignment) : 1;
    }

    Extent2D OpenglBackend::GetRenderExtent() const
    {
        return {static_cast<uint32_t>(width_), static_cast<uint32_t>(height_)};
    }

    TextureFormat OpenglBackend::GetPresentationColorFormat() const
    {
        GLint previous_draw_framebuffer = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previous_draw_framebuffer);
        if (previous_draw_framebuffer != 0)
        {
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        }
        GLint color_encoding = GL_LINEAR;
        glGetFramebufferAttachmentParameteriv(
            GL_DRAW_FRAMEBUFFER, GL_BACK_LEFT,
            GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING, &color_encoding);
        if (previous_draw_framebuffer != 0)
        {
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER,
                              static_cast<GLuint>(previous_draw_framebuffer));
        }
        const bool is_srgb = color_encoding == GL_SRGB;
        static bool encoding_reported = false;
        if (!encoding_reported)
        {
            KP_LOG("OpenglBackendLog", LOG_LEVEL_INFO,
                   "Default framebuffer color encoding is %s",
                   is_srgb ? "sRGB" : "linear");
            encoding_reported = true;
        }
        return is_srgb
                   ? TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB
                   : TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM;
    }

    void OpenglBackend::Cleanup()
    {
        if (command_recorder_)
        {
            command_recorder_->EndRenderTarget();
            command_recorder_.reset();
        }
        if (!profile_query_ids_.empty())
        {
            glDeleteQueries(static_cast<GLsizei>(profile_query_ids_.size()),
                            profile_query_ids_.data());
            profile_query_ids_.clear();
        }
        // Cancel pending readbacks before any referenced attachment is destroyed.
        if (render_target_readback_)
        {
            render_target_readback_->DrainPendingReadbacks("OpenGL backend shutdown");
        }
        for (size_t index = 0; index < render_targets_.size(); ++index)
        {
            RenderTargetResource &target = render_targets_[index];
            if (target.color_attachments.empty() && !target.depth.IsValid())
            {
                continue;
            }
            if (index < render_target_framebuffers_.size() && render_target_framebuffers_[index] != 0)
            {
                glDeleteFramebuffers(1, &render_target_framebuffers_[index]);
            }
            for (const TextureHandle &color : target.color_attachments)
            {
                DestroyTexture(color);
            }
            if (target.depth.IsValid())
            {
                DestroyTexture(target.depth);
            }
            target = {};
        }
        render_targets_.clear();
        render_target_framebuffers_.clear();
        pipeline_manager_->DestroyAll();
        resource_binding_sets_.clear();
        DestroyGeometryBuffers();
        if (bindless_texture_table_)
        {
            bindless_texture_table_->Destroy();
            bindless_texture_table_.reset();
        }
    }

    BufferHandle OpenglBackend::CreateVertexBuffer(const std::span<const std::byte> data)
    {
        GLuint vbo{};
        glGenBuffers(1, &vbo);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, data.size(), data.data(), GL_STATIC_DRAW);

        return {vbo, 0};
    }

    BufferHandle OpenglBackend::CreateIndexBuffer(const std::span<const std::byte> data)
    {
        GLuint ebo{};
        glGenBuffers(1, &ebo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, data.size(), data.data(), GL_STATIC_DRAW);

        return {ebo, 0};
    }

    bool OpenglBackend::DestroyBufferResource(BufferHandle handle)
    {
        const auto geometry_it = geometry_buffers_.find(handle);
        if (geometry_it != geometry_buffers_.end())
        {
            if (geometry_it->second->native != 0)
            {
                glDeleteBuffers(1, &geometry_it->second->native);
            }
            geometry_buffers_.erase(geometry_it);
            return geometry_buffer_handles_.Destroy({handle.id & 0x7fffffffu,
                                                     handle.generation});
        }
        if ((handle.id & 0x80000000u) != 0)
        {
            return false;
        }
        mapped_uniform_buffers_.erase(handle.id);
        glDeleteBuffers(1, &handle.id);
        return true;
    }

    BufferHandle OpenglBackend::CreateBuffer(
        const BufferDesc &desc, const std::span<const std::byte> initial_data)
    {
        if (!ValidateBufferDesc(desc, initial_data) || desc.update_mode == BufferUpdateMode::GpuOnly ||
            SupportsBufferUsage(desc, BufferUsage::StorageWrite) || SupportsBufferUsage(desc, BufferUsage::Indirect))
        {
            return {};
        }

        auto resource = std::make_unique<GeometryBufferResource>();
        resource->desc = desc;
        const GLenum target = desc.role == BufferRole::Storage ? GL_SHADER_STORAGE_BUFFER
            : desc.role == BufferRole::Index ? GL_ELEMENT_ARRAY_BUFFER : GL_ARRAY_BUFFER;
        glGenBuffers(1, &resource->native);
        if (resource->native == 0)
        {
            return {};
        }
        glBindBuffer(target, resource->native);
        const GLenum usage = desc.update_mode == BufferUpdateMode::PerFrame
                                 ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW;
        glBufferData(target, static_cast<GLsizeiptr>(desc.capacity_bytes), nullptr, usage);
        if (desc.role == BufferRole::Storage)
        {
            GLint64 allocated_bytes = 0;
            glGetNamedBufferParameteri64v(resource->native, GL_BUFFER_SIZE, &allocated_bytes);
            if (allocated_bytes <= 0 || static_cast<uint64_t>(allocated_bytes) != desc.capacity_bytes)
            {
                glDeleteBuffers(1, &resource->native);
                return {};
            }
        }
        if (!initial_data.empty())
        {
            glBufferSubData(target, 0, static_cast<GLsizeiptr>(initial_data.size()),
                            initial_data.data());
        }
        resource->written_slots.assign(1, desc.update_mode == BufferUpdateMode::Immutable);

        const BufferHandle internal = geometry_buffer_handles_.Create();
        const BufferHandle public_handle{internal.id | 0x80000000u, internal.generation};
        geometry_buffers_.emplace(public_handle, std::move(resource));
        return public_handle;
    }

    bool OpenglBackend::WriteFrameBuffer(BufferHandle buffer, const size_t offset,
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
        const GLenum target = it->second->desc.role == BufferRole::Storage ? GL_SHADER_STORAGE_BUFFER
            : it->second->desc.role == BufferRole::Index ? GL_ELEMENT_ARRAY_BUFFER : GL_ARRAY_BUFFER;
        glBindBuffer(target, it->second->native);
        if (!data.empty())
        {
            glBufferSubData(target, static_cast<GLintptr>(offset),
                            static_cast<GLsizeiptr>(data.size()), data.data());
            it->second->written_slots[0] = true;
        }
        return true;
    }

    std::optional<BufferDesc> OpenglBackend::GetGeometryBufferDesc(BufferHandle handle) const
    {
        const auto it = geometry_buffers_.find(handle);
        if (it == geometry_buffers_.end())
        {
            return std::nullopt;
        }
        if (it->second->desc.update_mode == BufferUpdateMode::PerFrame &&
            (!frame_active_ || it->second->written_slots.empty() ||
             !it->second->written_slots[0]))
        {
            return std::nullopt;
        }
        return it->second->desc;
    }

    GLuint OpenglBackend::GetGeometryBuffer(BufferHandle handle) const
    {
        const auto it = geometry_buffers_.find(handle);
        if (it == geometry_buffers_.end())
        {
            return 0u;
        }
        if (it->second->desc.update_mode == BufferUpdateMode::PerFrame &&
            (!frame_active_ || it->second->written_slots.empty() ||
             !it->second->written_slots[0]))
        {
            return 0u;
        }
        return it->second->native;
    }

    void OpenglBackend::ResetCurrentFrameGeometryBuffers() noexcept
    {
        for (const auto &[handle, resource] : geometry_buffers_)
        {
            (void)handle;
            if (resource && resource->desc.update_mode == BufferUpdateMode::PerFrame &&
                !resource->written_slots.empty())
            {
                resource->written_slots[0] = false;
            }
        }
    }

    void OpenglBackend::DestroyGeometryBuffers()
    {
        for (const auto &[handle, resource] : geometry_buffers_)
        {
            (void)handle;
            if (resource && resource->native != 0)
            {
                glDeleteBuffers(1, &resource->native);
            }
        }
        geometry_buffers_.clear();
    }

    PipelineHandle OpenglBackend::CreatePipelineResource(const PipelineDesc &pipeline_desc)
    {
        if (!ValidatePipelineDesc(pipeline_desc, GraphicsAPIType::GRAPHICS_API_OPENGL))
        {
            KP_LOG("OpenglBackendLog", LOG_LEVEL_ERROR,
                   "Rejected invalid OpenGL pipeline descriptor");
            return {};
        }
        return pipeline_manager_->CreatePipelineResource(pipeline_desc);
    }

    bool OpenglBackend::DestroyPipelineResource(PipelineHandle handle)
    {
        return pipeline_manager_->DestroyPipelineResource(handle);
    }

    MeshHandle OpenglBackend::CreateMesh(const data::MeshData &data)
    {
        return mesh_manager_->CreateMesh(CreateGraphicsContext(), data);
    }

    bool OpenglBackend::DestroyMesh(MeshHandle handle)
    {
        return mesh_manager_->DestroyMesh(CreateGraphicsContext(), handle);
    }

    TextureHandle OpenglBackend::CreateTexture(const data::TextureData &data,
                                               const TextureSettings &settings)
    {
        return texture_manager_->CreateTexture(CreateGraphicsContext(), data, settings);
    }

    bool OpenglBackend::DestroyTexture(TextureHandle handle)
    {
        if (bindless_texture_table_ && bindless_texture_table_->ReferencesTexture(handle))
        {
            KP_LOG("OpenglBackendLog", LOG_LEVEL_WARNING,
                   "Cannot destroy a texture referenced by the OpenGL bindless table");
            return false;
        }
        return texture_manager_->DestroyTexture(CreateGraphicsContext(), handle);
    }

    SamplerHandle OpenglBackend::CreateSampler(const SamplerSettings &settings)
    {
        return sampler_manager_->CreateSampler(CreateGraphicsContext(), settings);
    }

    bool OpenglBackend::DestroySampler(SamplerHandle handle)
    {
        if (bindless_texture_table_ && bindless_texture_table_->ReferencesSampler(handle))
        {
            KP_LOG("OpenglBackendLog", LOG_LEVEL_WARNING,
                   "Cannot destroy a sampler referenced by the OpenGL bindless table");
            return false;
        }
        return sampler_manager_->DestroySampler(CreateGraphicsContext(), handle);
    }

    RenderTargetHandle OpenglBackend::CreateRenderTarget(const RenderTargetDesc &desc)
    {
        if (!ValidateRenderTargetDesc(desc) || desc.color_attachments.size() > capabilities_.max_color_attachments)
        {
            return {};
        }
        for (const auto &attachment : desc.color_attachments)
            if (!capabilities_.SupportsTextureFormat(attachment.format)) return {};
        const RenderTargetHandle handle = render_target_handles_.Create();
        if (handle.id == render_targets_.size())
        {
            render_targets_.emplace_back();
            render_target_framebuffers_.emplace_back(0);
        }

        TextureData target_data{};
        target_data.width = desc.width;
        target_data.height = desc.height;
        RenderTargetResource target{};
        target.desc = desc;
        for (const RenderTargetColorAttachment &attachment : desc.color_attachments)
        {
            TextureSettings color_settings{};
            color_settings.sample_count = desc.sample_count;
            color_settings.format = attachment.format;
            color_settings.usage = TextureUsage::TEXTURE_USAGE_COLOR_ATTACHMENT |
                                   TextureUsage::TEXTURE_USAGE_SAMPLE;
            color_settings.aspect = ImageAspect::IMAGE_ASPECT_COLOR;
            target.color_attachments.push_back(CreateTexture(target_data, color_settings));
            if (!target.color_attachments.back().IsValid())
            {
                break;
            }
        }
        bool success = target.color_attachments.size() == desc.color_attachments.size();
        if (success && desc.depth.has_value())
        {
            TextureSettings depth_settings{};
            depth_settings.sample_count = desc.sample_count;
            depth_settings.format = desc.depth->format;
            depth_settings.usage = TextureUsage::TEXTURE_USAGE_DEPTHSTENCIL_ATTACHMENT;
            if (desc.depth->shader_readable)
            {
                depth_settings.usage = depth_settings.usage | TextureUsage::TEXTURE_USAGE_SAMPLE;
            }
            depth_settings.aspect = ImageAspect::IMAGE_ASPECT_DEPTH;
            target.depth = CreateTexture(target_data, depth_settings);
            success = target.depth.IsValid();
        }
        if (!success)
        {
            for (const TextureHandle &color : target.color_attachments)
            {
                if (color.IsValid()) DestroyTexture(color);
            }
            if (target.depth.IsValid()) DestroyTexture(target.depth);
            render_target_handles_.Destroy(handle);
            return {};
        }

        GLuint framebuffer = 0;
        glCreateFramebuffers(1, &framebuffer);
        for (uint32_t i = 0; i < target.color_attachments.size(); ++i)
        {
            Texture *color_texture = texture_manager_->GetTexture(target.color_attachments[i]);
            if (!color_texture)
            {
                glDeleteFramebuffers(1, &framebuffer);
                for (const TextureHandle &color : target.color_attachments)
                {
                    DestroyTexture(color);
                }
                if (target.depth.IsValid()) DestroyTexture(target.depth);
                render_target_handles_.Destroy(handle);
                return {};
            }
            const OpenglTextureResource color_resource =
                ConvertToOpenglTextureResource(color_texture->GetTextueHandle());
            glNamedFramebufferTexture(framebuffer, GL_COLOR_ATTACHMENT0 + i,
                                      color_resource.image, 0);
        }
        if (target.depth.IsValid())
        {
            Texture *depth_texture = texture_manager_->GetTexture(target.depth);
            if (depth_texture)
            {
                const OpenglTextureResource depth_resource =
                    ConvertToOpenglTextureResource(depth_texture->GetTextueHandle());
                glNamedFramebufferTexture(framebuffer, GL_DEPTH_ATTACHMENT,
                                          depth_resource.image, 0);
            }
        }
        // Configure draw/read buffers before completeness validation. A
        // depth-only FBO is incomplete while its default read/draw buffer still
        // names the unattached COLOR_ATTACHMENT0.
        if (target.color_attachments.empty())
        {
            glNamedFramebufferDrawBuffer(framebuffer, GL_NONE);
            glNamedFramebufferReadBuffer(framebuffer, GL_NONE);
        }
        else
        {
            std::vector<GLenum> draw_buffers(target.color_attachments.size());
            for (uint32_t i = 0; i < draw_buffers.size(); ++i)
            {
                draw_buffers[i] = GL_COLOR_ATTACHMENT0 + i;
            }
            glNamedFramebufferDrawBuffers(framebuffer,
                                          static_cast<GLsizei>(draw_buffers.size()),
                                          draw_buffers.data());
            glNamedFramebufferReadBuffer(framebuffer, GL_COLOR_ATTACHMENT0);
        }
        if (glCheckNamedFramebufferStatus(framebuffer, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            glDeleteFramebuffers(1, &framebuffer);
            for (const TextureHandle &color : target.color_attachments)
            {
                DestroyTexture(color);
            }
            if (target.depth.IsValid()) DestroyTexture(target.depth);
            render_target_handles_.Destroy(handle);
            return {};
        }
        render_targets_[handle.id] = target;
        render_target_framebuffers_[handle.id] = framebuffer;
        return handle;
    }

    RenderTargetHandle OpenglBackend::AcquireTransientRenderTarget(const RenderTargetDesc &desc)
    {
        // OpenGL orders commands implicitly and already reuses one set of
        // targets frame after frame, so a released target is immediately
        // reusable rather than quarantined by submission serial.
        for (auto it = transient_reusable_.begin(); it != transient_reusable_.end(); ++it)
        {
            if (RenderTargetDescsShareStorage(it->desc, desc))
            {
                const RenderTargetHandle handle = it->handle;
                const uint32_t index = render_target_handles_.Get(handle);
                if (index >= render_targets_.size())
                {
                    return {};
                }
                // Reused storage must take this lease's clear and load/store policy.
                render_targets_[index].desc = desc;
                transient_reusable_.erase(it);
                return handle;
            }
        }
        return CreateRenderTarget(desc);
    }

    void OpenglBackend::ReleaseTransientRenderTarget(RenderTargetHandle handle)
    {
        for (const TransientTargetEntry &entry : transient_reusable_)
        {
            if (entry.handle == handle)
            {
                return; // already released
            }
        }
        const uint32_t index = render_target_handles_.Get(handle);
        if (index >= render_targets_.size())
        {
            return;
        }
        transient_reusable_.push_back({handle, render_targets_[index].desc});
    }

    void OpenglBackend::DiscardTransientRenderTargets()
    {
        // OpenGL keeps no serial-stamped quarantine, so a reusable target is
        // simply destroyed here.
        for (const TransientTargetEntry &entry : transient_reusable_)
        {
            DestroyRenderTarget(entry.handle);
        }
        transient_reusable_.clear();
    }

    bool OpenglBackend::DestroyRenderTarget(RenderTargetHandle handle)
    {
        if (render_target_readback_)
        {
            render_target_readback_->CancelTarget(
                handle, "Render target was destroyed before readback completed");
        }
        const uint32_t index = render_target_handles_.Get(handle);
        if (index >= render_targets_.size()) return false;
        RenderTargetResource &target = render_targets_[index];
        if (target.color_attachments.empty() && !target.depth.IsValid()) return false;
        if (index < render_target_framebuffers_.size() && render_target_framebuffers_[index] != 0)
        {
            glDeleteFramebuffers(1, &render_target_framebuffers_[index]);
            render_target_framebuffers_[index] = 0;
        }
        for (const TextureHandle &color : target.color_attachments)
        {
            DestroyTexture(color);
        }
        if (target.depth.IsValid())
        {
            DestroyTexture(target.depth);
        }
        target = {};
        return render_target_handles_.Destroy(handle);
    }

    TextureHandle OpenglBackend::GetRenderTargetColor(RenderTargetHandle handle)
    {
        return GetRenderTargetColorAttachment(handle, 0);
    }

    TextureHandle OpenglBackend::GetRenderTargetColorAttachment(RenderTargetHandle handle,
                                                                uint32_t index)
    {
        const uint32_t slot = render_target_handles_.Get(handle);
        if (slot >= render_targets_.size() || index >= render_targets_[slot].color_attachments.size())
        {
            return {};
        }
        return render_targets_[slot].color_attachments[index];
    }

    TextureHandle OpenglBackend::GetRenderTargetDepthAttachment(RenderTargetHandle handle)
    {
        const uint32_t slot = render_target_handles_.Get(handle);
        return slot < render_targets_.size() ? render_targets_[slot].depth : TextureHandle{};
    }

    TextureHandle OpenglBackend::GetRenderTargetSampledDepthAttachment(
        RenderTargetHandle handle)
    {
        const uint32_t slot = render_target_handles_.Get(handle);
        if (slot >= render_targets_.size() || !render_targets_[slot].desc.depth.has_value() ||
            !render_targets_[slot].desc.depth->shader_readable)
        {
            return {};
        }
        return render_targets_[slot].depth;
    }

    RenderTargetView OpenglBackend::GetRenderTargetView(RenderTargetHandle handle)
    {
        const uint32_t index = render_target_handles_.Get(handle);
        if (index >= render_targets_.size() || render_targets_[index].color_attachments.empty())
        {
            return {};
        }
        const RenderTargetResource &target = render_targets_[index];
        Texture *color_texture = texture_manager_->GetTexture(target.color_attachments[0]);
        if (!color_texture)
        {
            return {};
        }
        const OpenglTextureResource resource =
            ConvertToOpenglTextureResource(color_texture->GetTextueHandle());
        return {target.desc.width, target.desc.height, resource.image, resource.image,
                target.color_attachments[0],
                target.desc.color_attachments[0].format,
                TextureOrigin::BottomLeft};
    }

    DescriptorSetHandle OpenglBackend::CreateResourceBindingSet(
        PipelineHandle pipeline, const ResourceBindingSetDesc &desc)
    {
        OpenglPipeline *const pipeline_resource = pipeline_manager_->GetPipelineResource(pipeline);
        if (!pipeline_resource || desc.set >= pipeline_resource->descriptor_binding_descs_.size())
        {
            return {};
        }
        const auto get_descriptor_type = [pipeline_resource, set_index = desc.set](uint32_t binding)
        {
            const auto &declared = pipeline_resource->descriptor_binding_descs_[set_index];
            const auto it = std::find_if(
                declared.begin(), declared.end(),
                [binding](const DescriptorBindingDesc &candidate)
                {
                    return candidate.binding == binding;
                });
            return it == declared.end() ? DescriptorType::DESCRIPTOR_TYPE_UNIFORM
                                         : it->descriptor_type;
        };
        const auto allocation_started = std::chrono::steady_clock::now();
        const DescriptorSetHandle handle = resource_binding_set_handles_.Create();
        if (handle.id == resource_binding_sets_.size())
        {
            resource_binding_sets_.emplace_back();
        }

        auto set = std::make_unique<OpenglDescriptorSet>();
        set->description = desc;
        bool valid = true;
        for (const ResourceBinding &binding : desc.bindings)
        {
            std::visit([&](const auto &value) {
                using Binding = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<Binding, UniformBufferBinding>)
                {
                    if (!value.buffer.IsValid() || value.range == 0)
                    {
                        valid = false;
                        return;
                    }
                    set->SetUniformBuffer(value.binding, value.buffer.id,
                                          value.offset, value.range,
                                          get_descriptor_type(value.binding));
                }
                else if constexpr (std::is_same_v<Binding, StorageBufferBinding>)
                {
                    const auto buffer_desc = GetGeometryBufferDesc(value.buffer);
                    if (value.access != StorageBindingAccess::ReadOnly || value.set != desc.set ||
                        get_descriptor_type(value.binding) != DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER ||
                        !buffer_desc || !ValidateStorageBufferBinding(value, *buffer_desc,
                            capabilities_.storage_buffer_offset_alignment,
                            capabilities_.max_readonly_storage_buffer_bytes))
                    {
                        valid = false;
                        return;
                    }
                    set->SetUniformBuffer(value.binding, GetGeometryBuffer(value.buffer),
                        value.offset, value.range, DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER);
                }
                else if constexpr (std::is_same_v<Binding, SampledTextureBinding>)
                {
                    Texture *texture = texture_manager_->GetTexture(value.texture);
                    Sampler *sampler = sampler_manager_->GetSampler(value.sampler);
                    const bool sampleable =
                        texture && (static_cast<uint32_t>(texture->settings_.usage) &
                                    static_cast<uint32_t>(TextureUsage::TEXTURE_USAGE_SAMPLE)) != 0;
                    if (!sampleable || !sampler)
                    {
                        valid = false;
                        return;
                    }
                    const OpenglTextureResource texture_resource =
                        ConvertToOpenglTextureResource(texture->GetTextueHandle());
                    const OpenglSamplerResource sampler_resource =
                        ConvertToOpenglSamplerResource(sampler->GetSampleHandle());
                    set->SetCombinedImageSampler(value.binding, texture_resource.image,
                                                 sampler_resource.sampler);
                }
                else
                {
                    valid = false;
                }
            }, binding);
        }
        if (!valid)
        {
            resource_binding_set_handles_.Destroy(handle);
            return {};
        }
        resource_binding_sets_[handle.id] = std::move(set);
        RecordDescriptorSetCreated(false);
        ++profile_counters_.descriptor_allocations;
        ++profile_counters_.descriptor_updates;
        const double create_ms =
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - allocation_started)
                .count();
        profile_counters_.descriptor_allocation_cpu_ms += create_ms;
        profile_counters_.descriptor_update_cpu_ms += create_ms;
        return handle;
    }

    bool OpenglBackend::DestroyResourceBindingSet(DescriptorSetHandle handle)
    {
        const uint32_t index = resource_binding_set_handles_.Get(handle);
        if (index >= resource_binding_sets_.size() || !resource_binding_sets_[index])
        {
            return false;
        }
        resource_binding_sets_[index].reset();
        return resource_binding_set_handles_.Destroy(handle);
    }

    BindlessTextureHandle OpenglBackend::AcquireBindlessTexture(TextureHandle texture,
                                                                 SamplerHandle sampler)
    {
        return bindless_texture_table_
                   ? bindless_texture_table_->Acquire(texture, sampler, *texture_manager_, *sampler_manager_)
                   : BindlessTextureHandle{};
    }

    bool OpenglBackend::ReleaseBindlessTexture(BindlessTextureHandle handle)
    {
        if (!bindless_texture_table_)
        {
            return false;
        }
        const BindlessSubmissionSerial retire_after = frame_active_
                                                          ? bindless_texture_table_->GetPendingSubmissionSerial()
                                                          : bindless_texture_table_->GetLastSubmittedSerial();
        return bindless_texture_table_->Release(handle, retire_after);
    }

    void OpenglBackend::BindResourceBindingSet(PipelineHandle pipeline, DescriptorSetHandle handle)
    {
        (void)pipeline;
        const uint32_t index = resource_binding_set_handles_.Get(handle);
        if (index < resource_binding_sets_.size() && resource_binding_sets_[index])
        {
            UploadDirtyUniformBuffers();
            resource_binding_sets_[index]->Bind({});
        }
    }

    GraphicsContext OpenglBackend::CreateGraphicsContext()
    {
        GraphicsContext context;
        context.native = &context_;
        context.type = GraphicsAPIType::GRAPHICS_API_OPENGL;
        return context;
    }

    OpenglRenderTargetReadbackSource OpenglBackend::GetRenderTargetReadbackSource(
        const RenderTargetReadbackRequest &request) const
    {
        OpenglRenderTargetReadbackSource source{};
        const uint32_t index = render_target_handles_.Get(request.target);
        if (index >= render_targets_.size())
        {
            return source;
        }
        const RenderTargetResource &target = render_targets_[index];
        if (!request.Matches(target.desc)) return source;
        const TextureHandle attachment = request.plane == ReadbackPlane::Depth32F
            ? target.depth : target.color_attachments[request.color_attachment];
        Texture *const texture = texture_manager_->GetTexture(attachment);
        if (!texture)
        {
            return source;
        }
        const OpenglTextureResource resource =
            ConvertToOpenglTextureResource(texture->GetTextueHandle());
        source.image = resource.image;
        source.width = target.desc.width;
        source.height = target.desc.height;
        return source;
    }

}

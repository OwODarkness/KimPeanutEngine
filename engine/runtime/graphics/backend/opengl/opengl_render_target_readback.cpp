#include "opengl_render_target_readback.h"
#include "log/logger.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <utility>

namespace kpengine::graphics
{
    namespace
    {
        void ReportPriorErrors()
        {
            // The context's error flags survive earlier draws and span frame boundaries.
            for (unsigned i = 0; i < 8; ++i)
            {
                const auto error = glGetError();
                if (error == GL_NO_ERROR) return;
                KP_LOG("OpenglBackendLog", LOG_LEVEL_WARNING,
                       "OpenGL error 0x%04x predates render-target readback", error);
            }
        }

        GLuint StagePlane(const OpenglRenderTargetReadbackSource &source, ReadbackPlane plane)
        {
            const size_t bytes = ReadbackByteCount(source.width, source.height, plane);
            if (!source.IsValid() || !bytes || bytes > kMaxNativeReadbackBytes) return 0;
            GLenum format = GL_RGBA;
            GLenum type = GL_HALF_FLOAT;
            switch (plane)
            {
            case ReadbackPlane::Rgba16F: break;
            case ReadbackPlane::R8: format = GL_RED; type = GL_UNSIGNED_BYTE; break;
            case ReadbackPlane::Depth32F: format = GL_DEPTH_COMPONENT; type = GL_FLOAT; break;
            default: return 0;
            }

            ReportPriorErrors();
            GLuint buffer = 0;
            glCreateBuffers(1, &buffer);
            if (!buffer) return 0;
            glNamedBufferData(buffer, static_cast<GLsizeiptr>(bytes), nullptr, GL_STREAM_READ);
            // Even direct-state texture reads use the current pixel pack state.
            GLint previous_buffer = 0;
            glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &previous_buffer);
            constexpr std::array<GLenum, 5> states{
                GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_PIXELS, GL_PACK_SKIP_ROWS, GL_PACK_SWAP_BYTES};
            std::array<GLint, states.size()> previous{};
            for (size_t i = 0; i < states.size(); ++i)
            {
                glGetIntegerv(states[i], &previous[i]);
                glPixelStorei(states[i], states[i] == GL_PACK_ALIGNMENT ? 1 : 0);
            }
            glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
            glGetTextureSubImage(source.image, 0, 0, 0, 0, static_cast<GLsizei>(source.width),
                                 static_cast<GLsizei>(source.height), 1, format, type,
                                 static_cast<GLsizei>(bytes), nullptr);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(previous_buffer));
            for (size_t i = 0; i < states.size(); ++i)
                glPixelStorei(states[i], previous[i]);
            const auto error = glGetError();
            if (error == GL_NO_ERROR) return buffer;
            KP_LOG("OpenglBackendLog", LOG_LEVEL_ERROR,
                   "OpenGL error 0x%04x staging plane %u", error, static_cast<unsigned>(plane));
            glDeleteBuffers(1, &buffer);
            return 0;
        }
    }

    OpenglRenderTargetReadback::OpenglRenderTargetReadback(
        std::function<OpenglRenderTargetReadbackSource(const RenderTargetReadbackRequest &)> resolve_source,
        std::function<uint64_t()> completed_serial)
        : resolve_source_(std::move(resolve_source)), completed_serial_(std::move(completed_serial))
    {
    }

    bool OpenglRenderTargetReadback::EnqueueRenderTargetReadback(
        RenderTargetReadbackRequest request, RenderTargetReadbackCallback on_completed)
    {
        if (!on_completed)
        {
            return false;
        }
        if (!request.IsValid() || !resolve_source_(request).IsValid())
        {
            on_completed({RenderTargetReadbackStatus::InvalidTarget, {},
                          "OpenGL render-target readback source is invalid"});
            return true;
        }
        std::scoped_lock lock(mutex_);
        if (request.plane != ReadbackPlane::Rgba8 && queued_.size() >= kMaxPendingNativeReadbacks)
            return false;
        queued_.push_back({request, std::move(on_completed)});
        return true;
    }

    void OpenglRenderTargetReadback::SubmitNativeReadbacks(uint64_t submission_serial)
    {
        std::scoped_lock lock(mutex_);
        for (auto &entry : queued_)
        {
            if (entry.request.plane == ReadbackPlane::Rgba8 || entry.submission_serial != 0) continue;
            const auto source = resolve_source_(entry.request);
            entry.staging = StagePlane(source, entry.request.plane);
            entry.submission_serial = submission_serial;
            entry.width = source.width;
            entry.height = source.height;
        }
    }

    void OpenglRenderTargetReadback::CollectCompletedReadbacks()
    {
        std::vector<PendingReadback> pending;
        {
            std::scoped_lock lock(mutex_);
            const auto completed = completed_serial_();
            std::erase_if(queued_, [&](PendingReadback &entry) {
                if (entry.request.plane != ReadbackPlane::Rgba8 &&
                    (!entry.submission_serial || entry.submission_serial > completed)) return false;
                pending.push_back(std::move(entry));
                return true;
            });
        }

        for (PendingReadback &entry : pending)
        {
            if (entry.request.plane != ReadbackPlane::Rgba8)
            {
                CapturedImage image{};
                image.width = entry.width;
                image.height = entry.height;
                image.plane = entry.request.plane;
                image.frame_number = entry.request.frame_number;
                image.submission_serial = entry.submission_serial;
                if (entry.staging)
                {
                    image.native_pixels.resize(image.ExpectedByteCount());
                    ReportPriorErrors();
                    glGetNamedBufferSubData(entry.staging, 0, static_cast<GLsizeiptr>(image.native_pixels.size()),
                                            image.native_pixels.data());
                    glDeleteBuffers(1, &entry.staging);
                }
                if (entry.staging && glGetError() == GL_NO_ERROR)
                    entry.on_completed({RenderTargetReadbackStatus::Captured, std::move(image), {}});
                else
                    entry.on_completed({RenderTargetReadbackStatus::Failed, {},
                        entry.staging ? "OpenGL native plane collection failed" : "OpenGL native plane staging failed"});
                continue;
            }
            const auto source = resolve_source_(entry.request);
            const auto byte_count = ReadbackByteCount(source.width, source.height, entry.request.plane);
            if (!source.IsValid() || !byte_count || byte_count > std::numeric_limits<GLsizei>::max())
            {
                entry.on_completed({RenderTargetReadbackStatus::Failed, {},
                                    "OpenGL readback source was invalid at collection time"});
                continue;
            }

            CapturedImage image{};
            image.width = source.width;
            image.height = source.height;
            image.frame_number = entry.request.frame_number;
            image.rgba8_pixels.resize(byte_count);
            glGetError();
            glGetTextureSubImage(source.image, 0, 0, 0, 0,
                                 static_cast<GLsizei>(source.width),
                                 static_cast<GLsizei>(source.height), 1,
                                 GL_RGBA, GL_UNSIGNED_BYTE,
                                 static_cast<GLsizei>(byte_count), image.rgba8_pixels.data());
            if (glGetError() != GL_NO_ERROR)
            {
                entry.on_completed({RenderTargetReadbackStatus::Failed, {},
                                    "OpenGL texture readback failed"});
                continue;
            }
            // OpenGL returns texture rows from its lower-left origin. CapturedImage
            // uses the same top-left row order as Vulkan and the image codecs.
            const size_t row_byte_count = byte_count / source.height;
            for (size_t row = 0; row < source.height / 2; ++row)
            {
                auto top = image.rgba8_pixels.begin() + row * row_byte_count;
                auto bottom = image.rgba8_pixels.begin() +
                              (static_cast<size_t>(source.height) - 1 - row) * row_byte_count;
                std::swap_ranges(top, top + row_byte_count, bottom);
            }
            entry.on_completed({RenderTargetReadbackStatus::Captured, std::move(image), {}});
        }
    }

    void OpenglRenderTargetReadback::CancelTarget(RenderTargetHandle target, std::string diagnostic)
    {
        std::vector<PendingReadback> cancelled;
        {
            std::scoped_lock lock(mutex_);
            auto first_remaining = queued_.begin();
            for (auto current = queued_.begin(); current != queued_.end(); ++current)
            {
                if (current->request.target == target)
                {
                    cancelled.push_back(std::move(*current));
                }
                else
                {
                    if (first_remaining != current) *first_remaining = std::move(*current);
                    ++first_remaining;
                }
            }
            queued_.erase(first_remaining, queued_.end());
        }
        CompleteCancelled(std::move(cancelled), diagnostic);
    }

    void OpenglRenderTargetReadback::DrainPendingReadbacks(std::string diagnostic)
    {
        std::vector<PendingReadback> cancelled;
        {
            std::scoped_lock lock(mutex_);
            cancelled.swap(queued_);
        }
        CompleteCancelled(std::move(cancelled), diagnostic);
    }

    void OpenglRenderTargetReadback::CompleteCancelled(std::vector<PendingReadback> pending,
                                                        const std::string &diagnostic)
    {
        for (PendingReadback &entry : pending)
        {
            if (entry.staging) glDeleteBuffers(1, &entry.staging);
            entry.on_completed({RenderTargetReadbackStatus::Cancelled, {}, diagnostic});
        }
    }
}

#ifndef KPENGINE_RUNTIME_GRAPHICS_RENDER_TARGET_READBACK_H
#define KPENGINE_RUNTIME_GRAPHICS_RENDER_TARGET_READBACK_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include "render_target.h"

namespace kpengine::graphics
{
    enum class ReadbackPlane : uint8_t { Rgba8, Rgba16F, R8, Depth32F };

    inline constexpr size_t kMaxNativeReadbackBytes = 128u * 1024u * 1024u;
    inline constexpr size_t kMaxPendingNativeReadbacks = 8;

    constexpr size_t ReadbackByteCount(uint32_t width, uint32_t height, ReadbackPlane plane) noexcept
    {
        size_t stride = 0;
        switch (plane)
        {
        case ReadbackPlane::Rgba8:
        case ReadbackPlane::Depth32F: stride = 4; break;
        case ReadbackPlane::Rgba16F: stride = 8; break;
        case ReadbackPlane::R8: stride = 1; break;
        default: return 0;
        }
        if (height == 0 || width > std::numeric_limits<size_t>::max() / stride / height)
            return 0;
        return static_cast<size_t>(width) * height * stride;
    }

    // RGBA8 screenshots are top-left. Raw planes retain native texel row order
    // for same-backend replay. Both payloads are tightly packed and CPU-owned.
    struct CapturedImage
    {
        uint32_t width = 0;
        uint32_t height = 0;
        uint64_t frame_number = 0;
        uint64_t submission_serial = 0;
        std::vector<uint8_t> rgba8_pixels;
        ReadbackPlane plane = ReadbackPlane::Rgba8;
        std::vector<uint8_t> native_pixels;

        size_t ExpectedByteCount() const
        {
            return ReadbackByteCount(width, height, plane);
        }

        bool IsValid() const
        {
            const size_t expected_byte_count = ExpectedByteCount();
            if (!expected_byte_count) return false;
            if (plane == ReadbackPlane::Rgba8)
                return native_pixels.empty() && rgba8_pixels.size() == expected_byte_count;
            return rgba8_pixels.empty() && native_pixels.size() == expected_byte_count;
        }
    };

    struct RenderTargetReadbackRequest
    {
        RenderTargetHandle target;
        uint64_t frame_number = 0;
        ReadbackPlane plane = ReadbackPlane::Rgba8;
        uint32_t color_attachment = 0;

        bool IsValid() const
        {
            return target.IsValid() && (plane != ReadbackPlane::Depth32F || color_attachment == 0);
        }

        bool Matches(const RenderTargetDesc &desc) const
        {
            const size_t bytes = ReadbackByteCount(desc.width, desc.height, plane);
            if (!IsValid() || desc.sample_count != 1 || !bytes ||
                (plane != ReadbackPlane::Rgba8 && bytes > kMaxNativeReadbackBytes))
                return false;
            if (plane == ReadbackPlane::Depth32F)
                return desc.depth && desc.depth->shader_readable &&
                       desc.depth->store_op == RenderTargetStoreOp::Store &&
                       desc.depth->format == TextureFormat::TEXTURE_FORMAT_D32;
            if (color_attachment >= desc.color_attachments.size()) return false;
            const auto &color = desc.color_attachments[color_attachment];
            if (color.store_op != RenderTargetStoreOp::Store) return false;
            return (plane == ReadbackPlane::Rgba8 && IsRgba8TextureFormat(color.format)) ||
                   (plane == ReadbackPlane::Rgba16F && color.format == TextureFormat::TEXTURE_FORMAT_RGBA16F) ||
                   (plane == ReadbackPlane::R8 && color.format == TextureFormat::TEXTURE_FORMAT_R8_UNORM);
        }
    };

    enum class RenderTargetReadbackStatus : uint8_t
    {
        Captured,
        InvalidTarget,
        Cancelled,
        Failed,
    };

    struct RenderTargetReadbackResult
    {
        RenderTargetReadbackStatus status = RenderTargetReadbackStatus::Failed;
        CapturedImage image;
        std::string diagnostic;

        bool IsSuccess() const
        {
            return status == RenderTargetReadbackStatus::Captured && image.IsValid();
        }
    };

    using RenderTargetReadbackCallback = std::function<void(RenderTargetReadbackResult)>;

    // Legal transitions for a backend-private staging/readback record. C3
    // supplies the native fence/PBO state; this contract supplies only the
    // portable lifetime vocabulary.
    enum class RenderTargetReadbackState : uint8_t
    {
        Queued,
        Submitted,
        Completed,
        Failed,
        Cancelled,
    };

    constexpr bool IsRenderTargetReadbackTransitionValid(RenderTargetReadbackState from,
                                                          RenderTargetReadbackState to)
    {
        return (from == RenderTargetReadbackState::Queued &&
                (to == RenderTargetReadbackState::Submitted ||
                 to == RenderTargetReadbackState::Failed ||
                 to == RenderTargetReadbackState::Cancelled)) ||
               (from == RenderTargetReadbackState::Submitted &&
                (to == RenderTargetReadbackState::Completed ||
                 to == RenderTargetReadbackState::Failed ||
                 to == RenderTargetReadbackState::Cancelled));
    }

    // C2 contract only. C3 attaches this internal interface to each backend;
    // callers never see native texture/image or staging-buffer objects.
    class IRenderTargetReadback
    {
    public:
        virtual ~IRenderTargetReadback() = default;

        virtual bool EnqueueRenderTargetReadback(RenderTargetReadbackRequest request,
                                                 RenderTargetReadbackCallback on_completed) = 0;
        // Called after backend fence/query progress so completed callbacks can
        // receive CPU-owned pixels.
        virtual void CollectCompletedReadbacks() = 0;
        // Called before resize replacement or backend shutdown destroys a
        // referenced attachment; every pending request must become Cancelled.
        virtual void DrainPendingReadbacks(std::string diagnostic) = 0;
    };
}

#endif

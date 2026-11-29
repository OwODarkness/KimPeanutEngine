#include "render_target.h"
#include "data/texture_mipmap.h"

#include "graphics/backend/common/command_recorder.h"
#include "graphics/backend/common/render_backend.h"

namespace kpengine::render
{
    struct RenderTarget::Impl
    {
        graphics::RenderBackend *backend = nullptr;
        graphics::RenderTargetHandle handle;
        graphics::RenderTargetDesc desc{};
        uint32_t width = 0;
        uint32_t height = 0;
        // False when the handle came from a pool, which owns its lifetime.
        bool owns_handle = true;
    };

    RenderTarget::RenderTarget() : impl_(std::make_unique<Impl>()) {}
    RenderTarget::~RenderTarget() = default;

    bool RenderTarget::IsValid() const
    {
        return impl_ && impl_->handle.IsValid();
    }

    uint32_t RenderTarget::GetWidth() const { return impl_ ? impl_->width : 0; }
    uint32_t RenderTarget::GetHeight() const { return impl_ ? impl_->height : 0; }
    graphics::RenderTargetHandle RenderTarget::GetHandle() const
    {
        return impl_ ? impl_->handle : graphics::RenderTargetHandle{};
    }

    graphics::RenderTargetView RenderTarget::GetView() const
    {
        if (!IsValid() || !impl_->backend)
        {
            return {};
        }
        return impl_->backend->GetRenderTargetView(impl_->handle);
    }

    void RenderTarget::Initialize(graphics::RenderBackend &backend,
                                  const graphics::RenderTargetDesc &desc)
    {
        Cleanup();
        if (desc.width == 0 || desc.height == 0)
        {
            return;
        }
        impl_->backend = &backend;
        impl_->desc = desc;
        impl_->handle = backend.CreateRenderTarget(desc);
        impl_->owns_handle = true;
        if (impl_->handle.IsValid())
        {
            impl_->width = desc.width;
            impl_->height = desc.height;
        }
        else
        {
            impl_->backend = nullptr;
            impl_->desc = {};
        }
    }

    uint32_t RenderTarget::GetColorAttachmentCount() const
    {
        return impl_ ? static_cast<uint32_t>(impl_->desc.color_attachments.size()) : 0;
    }

    const graphics::RenderTargetDesc &RenderTarget::GetDescription() const noexcept
    {
        return impl_->desc;
    }

    graphics::TextureHandle RenderTarget::GetColorAttachmentTexture(uint32_t index) const
    {
        if (!IsValid() || !impl_->backend)
        {
            return {};
        }
        return impl_->backend->GetRenderTargetColorAttachment(impl_->handle, index);
    }

    TextureFootprint RenderTarget::GetColorAttachmentFootprint(uint32_t index) const
    {
        if (!IsValid() || !impl_->backend || index >= impl_->desc.color_attachments.size())
            return {0, std::nullopt};
        return {data::GetTextureMipByteCount(impl_->width, impl_->height,
                    impl_->desc.color_attachments[index].format) * impl_->desc.sample_count,
                impl_->backend->GetTextureAllocationBytes(GetColorAttachmentTexture(index))};
    }

    TextureFootprint RenderTarget::GetColorFootprint() const
    {
        TextureFootprint footprint;
        for (uint32_t index = 0; index < GetColorAttachmentCount(); ++index)
            footprint += GetColorAttachmentFootprint(index);
        return footprint;
    }

    TextureFootprint RenderTarget::GetFootprint() const
    {
        if (!IsValid() || !impl_->backend) return {0, std::nullopt};
        auto footprint = GetColorFootprint();
        if (impl_->desc.depth)
            // Both validated depth formats have a four-byte payload per sample.
            footprint += {uint64_t(impl_->width) * impl_->height * 4U * impl_->desc.sample_count,
                          impl_->backend->GetTextureAllocationBytes(GetDepthTexture())};
        return footprint;
    }

    graphics::TextureHandle RenderTarget::GetDepthTexture() const
    {
        if (!IsValid() || !impl_->backend)
        {
            return {};
        }
        return impl_->backend->GetRenderTargetDepthAttachment(impl_->handle);
    }

    graphics::TextureHandle RenderTarget::GetSampledDepthTexture() const
    {
        if (!IsValid() || !impl_->backend)
        {
            return {};
        }
        return impl_->backend->GetRenderTargetSampledDepthAttachment(impl_->handle);
    }

    void RenderTarget::Adopt(graphics::RenderBackend &backend,
                             graphics::RenderTargetHandle handle,
                             const graphics::RenderTargetDesc &desc)
    {
        Cleanup();
        impl_->backend = &backend;
        impl_->desc = desc;
        impl_->handle = handle;
        // Another owner allocated this target and is responsible for releasing
        // it; dropping the reference must not destroy it.
        impl_->owns_handle = false;
        if (handle.IsValid())
        {
            impl_->width = desc.width;
            impl_->height = desc.height;
        }
    }

    void RenderTarget::Cleanup()
    {
        if (impl_ && impl_->backend && impl_->handle.IsValid() && impl_->owns_handle)
        {
            impl_->backend->DestroyRenderTarget(impl_->handle);
        }
        if (impl_)
        {
            impl_->backend = nullptr;
            impl_->handle = {};
            impl_->desc = {};
            impl_->width = 0;
            impl_->height = 0;
        }
    }

    bool RenderTarget::BeginRecording(
        graphics::CommandRecorder &recorder,
        std::optional<graphics::RenderTargetLoadOp> color_load) const
    {
        if (!IsValid())
        {
            return false;
        }
        return color_load ? recorder.BeginRenderTargetWithColorLoad(impl_->handle, *color_load)
                          : recorder.BeginRenderTarget(impl_->handle);
    }

    void RenderTarget::EndRecording(graphics::CommandRecorder &recorder) const
    {
        if (IsValid())
        {
            recorder.EndRenderTarget();
        }
    }
}

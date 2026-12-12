#include "webgl2_backend.h"
#include "common/render_target_validation.h"
#include <algorithm>

namespace kpengine::graphics
{
    BufferHandle WebGL2Backend::CreateVertexBuffer(std::span<const std::byte> bytes)
    {
        return CreateBuffer({BufferRole::Vertex, BufferUpdateMode::Immutable, bytes.size()}, bytes);
    }

    BufferHandle WebGL2Backend::CreateIndexBuffer(std::span<const std::byte> bytes)
    {
        return CreateBuffer({BufferRole::Index, BufferUpdateMode::Immutable, bytes.size()}, bytes);
    }

    BufferHandle WebGL2Backend::CreateBuffer(const BufferDesc &d, std::span<const std::byte> bytes)
    {
        if (!ready_ || !ValidateBufferDesc(d, bytes) || d.capacity_bytes > INT32_MAX ||
            d.role == BufferRole::Storage || d.update_mode == BufferUpdateMode::GpuOnly ||
            (d.usages != BufferUsage::None && d.usages !=
                (d.role == BufferRole::Index ? BufferUsage::Index : BufferUsage::Vertex)))
            return {};
        Buffer b{};
        b.desc = d;
        glGenBuffers(1, &b.name);
        // Element bindings belong to the VAO. Never mutate a cached VAO on upload.
        glBindVertexArray(0);
        const GLenum target = d.role == BufferRole::Index ? GL_ELEMENT_ARRAY_BUFFER : GL_ARRAY_BUFFER;
        glBindBuffer(target, b.name);
        glBufferData(target, d.capacity_bytes, nullptr,
                     d.update_mode == BufferUpdateMode::Immutable ? GL_STATIC_DRAW : GL_DYNAMIC_DRAW);
        if (!bytes.empty()) glBufferSubData(target, 0, bytes.size(), bytes.data());
        glBindBuffer(target, 0);
        if (auto *p = programs_.Get(pipeline_); p && geometry_bound_) glBindVertexArray(p->vao);
        return buffers_.Add(std::move(b));
    }

    bool WebGL2Backend::WriteFrameBuffer(BufferHandle h, size_t offset, std::span<const std::byte> bytes)
    {
        auto *b = buffers_.Get(h);
        if (!b || fence_ || b->desc.update_mode != BufferUpdateMode::PerFrame ||
            offset > b->desc.capacity_bytes || bytes.size() > b->desc.capacity_bytes - offset) return false;
        glBindBuffer(GL_COPY_WRITE_BUFFER, b->name);
        glBufferSubData(GL_COPY_WRITE_BUFFER, offset, bytes.size(), bytes.data());
        glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
        return true;
    }

    BufferHandle WebGL2Backend::CreateUniformBuffer(uint32_t size)
    {
        if (!ready_ || !size || size > INT32_MAX) return {};
        Buffer b{};
        b.staging.resize(size);
        glGenBuffers(1, &b.name);
        glBindBuffer(GL_UNIFORM_BUFFER, b.name);
        glBufferData(GL_UNIFORM_BUFFER, size, nullptr, GL_DYNAMIC_DRAW);
        return buffers_.Add(std::move(b));
    }

    void *WebGL2Backend::MapUniformBuffer(BufferHandle h, size_t size)
    {
        auto *b = buffers_.Get(h);
        return b && size && size <= b->staging.size() ? b->staging.data() : nullptr;
    }

    void WebGL2Backend::MarkUniformBufferRangeWritten(BufferHandle h, size_t offset, size_t size)
    {
        auto *b = buffers_.Get(h);
        if (!b || offset > b->staging.size() || size > b->staging.size() - offset)
        {
            Fail("Invalid uniform write");
            return;
        }
        b->first = std::min(offset, b->first);
        b->end = std::max(offset + size, b->end);
    }

    bool WebGL2Backend::DestroyBufferResource(BufferHandle h)
    {
        auto *b = buffers_.Get(h);
        if (!b) return false;
        if (b->staging.empty()) InvalidateGeometry();
        Retire(Kind::Buffer, b->name);
        return buffers_.Drop(h);
    }

    MeshHandle WebGL2Backend::CreateMesh(const MeshData &mesh)
    {
        auto v = CreateVertexBuffer(std::as_bytes(std::span(mesh.vertices)));
        auto i = CreateIndexBuffer(std::as_bytes(std::span(mesh.indices)));
        if (!v.IsValid() || !i.IsValid())
        {
            DestroyBufferResource(v);
            DestroyBufferResource(i);
            return {};
        }
        Geometry g{};
        g.view.vertices.push_back({0, v, 0});
        g.view.indices.buffer = i;
        g.first = mesh.sections.empty() ? 0 : mesh.sections.front().index_start;
        g.count = mesh.sections.empty() ? mesh.indices.size() : mesh.sections.front().index_count;
        return meshes_.Add(std::move(g));
    }

    bool WebGL2Backend::DestroyMesh(MeshHandle h)
    {
        auto *mesh = meshes_.Get(h);
        if (!mesh) return false;
        DestroyBufferResource(mesh->view.indices.buffer);
        DestroyBufferResource(mesh->view.vertices.front().buffer);
        return meshes_.Drop(h);
    }

    TextureHandle WebGL2Backend::MakeImage(uint32_t w, uint32_t h, bool depth, const void *pixels)
    {
        if (!ready_ || !w || !h || w > max_texture_ || h > max_texture_) return {};
        GLuint name{};
        glGenTextures(1, &name);
        glBindTexture(GL_TEXTURE_2D, name);
        glTexStorage2D(GL_TEXTURE_2D, 1, depth ? GL_DEPTH24_STENCIL8 : GL_RGBA8, w, h);
        if (pixels)
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        glBindTexture(GL_TEXTURE_2D, 0);
        return images_.Add({name, !pixels, depth});
    }

    TextureHandle WebGL2Backend::CreateTexture(const TextureData &d, const TextureSettings &s)
    {
        if (pass_ || s.type != TextureType::TEXTURE_TYPE_2D || s.mip_levels != 1 ||
            s.sample_count != 1 || s.mutable_format || s.usage != TextureUsage::TEXTURE_USAGE_SAMPLE ||
            s.aspect != ImageAspect::IMAGE_ASPECT_COLOR || s.format != TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM ||
            s.format != d.format || d.array_layers != 1 || d.depth != 1 || d.GetMipLevelCount() != 1 ||
            d.width > max_texture_ || d.height > max_texture_ ||
            uint64_t(d.width) * d.height * 4 != d.pixels.size()) return {};
        return MakeImage(d.width, d.height, false, d.pixels.data());
    }

    bool WebGL2Backend::DestroyTexture(TextureHandle h)
    {
        auto *image = images_.Get(h);
        if (!image || image->attachment) return false;
        Retire(Kind::Texture, image->name);
        return images_.Drop(h);
    }

    SamplerHandle WebGL2Backend::CreateSampler(const SamplerSettings &s)
    {
        auto wrap = [](SamplerAddressMode mode) {
            switch (mode)
            {
            case SamplerAddressMode::SAMPLER_ADDRESS_MODE_REPEAT: return GL_REPEAT;
            case SamplerAddressMode::SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE: return GL_CLAMP_TO_EDGE;
            case SamplerAddressMode::SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT: return GL_MIRRORED_REPEAT;
            default: return 0;
            }
        };
        if (!ready_ || !wrap(s.address_mode_u) || !wrap(s.address_mode_v) ||
            (s.enable_anisotropy && s.max_anisotropy > 1) || s.mip_lod_bias != 0) return {};
        GLuint name{};
        glGenSamplers(1, &name);
        constexpr auto nearest = SamplerFilterType::SAMPLER_FILTER_NEAREST;
        glSamplerParameteri(name, GL_TEXTURE_MIN_FILTER, s.min_filter == nearest ? GL_NEAREST : GL_LINEAR);
        glSamplerParameteri(name, GL_TEXTURE_MAG_FILTER, s.mag_filter == nearest ? GL_NEAREST : GL_LINEAR);
        glSamplerParameteri(name, GL_TEXTURE_WRAP_S, wrap(s.address_mode_u));
        glSamplerParameteri(name, GL_TEXTURE_WRAP_T, wrap(s.address_mode_v));
        return samplers_.Add(name);
    }

    bool WebGL2Backend::DestroySampler(SamplerHandle h)
    {
        auto *name = samplers_.Get(h);
        if (!name) return false;
        Retire(Kind::Sampler, *name);
        return samplers_.Drop(h);
    }

    RenderTargetHandle WebGL2Backend::CreateRenderTarget(const RenderTargetDesc &d)
    {
        if (!ready_ || pass_ || !ValidateRenderTargetDesc(d) || d.color_attachments.size() != 1 ||
            d.color_attachments[0].format != TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM ||
            (d.depth && (d.depth->format != TextureFormat::TEXTURE_FORMAT_D24S8 || d.depth->shader_readable)))
            return {};
        Target t{0, d, MakeImage(d.width, d.height, false, nullptr), {}};
        if (!t.color.IsValid()) return {};
        glGenFramebuffers(1, &t.fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, images_.Get(t.color)->name, 0);
        if (d.depth)
        {
            t.depth = MakeImage(d.width, d.height, true, nullptr);
            if (auto *depth = images_.Get(t.depth))
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, depth->name, 0);
        }
        const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE &&
                              (!d.depth || t.depth.IsValid());
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        auto h = targets_.Add(std::move(t));
        if (complete) return h;
        DestroyRenderTarget(h);
        return {};
    }

    bool WebGL2Backend::DestroyRenderTarget(RenderTargetHandle h)
    {
        auto *t = targets_.Get(h);
        if (!t || (pass_ && target_ == h)) return false;
        Retire(Kind::Target, t->fbo);
        for (auto image : {t->color, t->depth})
            if (auto *entry = images_.Get(image))
            {
                Retire(Kind::Texture, entry->name);
                images_.Drop(image);
            }
        return targets_.Drop(h);
    }

    TextureHandle WebGL2Backend::GetRenderTargetColorAttachment(RenderTargetHandle h, uint32_t index)
    {
        auto *t = targets_.Get(h);
        return t && !index ? t->color : TextureHandle{};
    }

    TextureHandle WebGL2Backend::GetRenderTargetDepthAttachment(RenderTargetHandle h)
    {
        auto *t = targets_.Get(h);
        return t ? t->depth : TextureHandle{};
    }

    RenderTargetView WebGL2Backend::GetRenderTargetView(RenderTargetHandle h)
    {
        auto *t = targets_.Get(h);
        if (!t) return {};
        const auto name = images_.Get(t->color)->name;
        return {t->desc.width, t->desc.height, name, name, t->color,
                t->desc.color_attachments[0].format, TextureOrigin::BottomLeft};
    }
}

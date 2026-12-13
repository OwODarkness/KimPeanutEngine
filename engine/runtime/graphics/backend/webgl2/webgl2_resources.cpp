#include "webgl2_backend.h"
#include "common/render_target_validation.h"
#include <algorithm>
#include <bit>
#include <cstring>

namespace kpengine::graphics
{
    namespace
    {
        struct ImageFormat
        {
            TextureFormat format;
            GLenum internal, layout, type, attachment;
            uint32_t bytes;
            bool float_color = false;
        };

        constexpr ImageFormat formats[] = {
            {TextureFormat::TEXTURE_FORMAT_R8_UNORM, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_COLOR_ATTACHMENT0, 1},
            {TextureFormat::TEXTURE_FORMAT_RG8_UNORM, GL_RG8, GL_RG, GL_UNSIGNED_BYTE, GL_COLOR_ATTACHMENT0, 2},
            {TextureFormat::TEXTURE_FORMAT_RGB8_UNORM, GL_RGB8, GL_RGB, GL_UNSIGNED_BYTE, 0, 3},
            {TextureFormat::TEXTURE_FORMAT_RGB8_SRGB, GL_SRGB8, GL_RGB, GL_UNSIGNED_BYTE, 0, 3},
            {TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_COLOR_ATTACHMENT0, 4},
            {TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB, GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_COLOR_ATTACHMENT0, 4},
            {TextureFormat::TEXTURE_FORMAT_RGBA16F, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, GL_COLOR_ATTACHMENT0, 8, true},
            {TextureFormat::TEXTURE_FORMAT_D24S8, GL_DEPTH24_STENCIL8, 0, 0, GL_DEPTH_STENCIL_ATTACHMENT, 0},
            {TextureFormat::TEXTURE_FORMAT_D32, GL_DEPTH_COMPONENT32F, 0, 0, GL_DEPTH_ATTACHMENT, 0},
        };

        const ImageFormat *FindImageFormat(TextureFormat format)
        {
            const auto found = std::ranges::find(formats, format, &ImageFormat::format);
            return found == std::end(formats) ? nullptr : found;
        }

        constexpr size_t storage_texel_bytes = sizeof(uint32_t) * 4;
    }

    void WebGL2Backend::ConfigureTextureFormats(bool color_buffer_float)
    {
        capabilities_.sampled_format_mask = 0;
        capabilities_.render_target_format_mask = 0;
        for (const auto &format : formats)
        {
            const auto bit = GraphicsCapabilities::TextureFormatBit(format.format);
            capabilities_.sampled_format_mask |= bit;
            if (format.attachment && (!format.float_color || color_buffer_float))
                capabilities_.render_target_format_mask |= bit;
        }
    }

    bool WebGL2Backend::SupportsColorAttachment(TextureFormat format) const noexcept
    {
        const auto *rule = FindImageFormat(format);
        return rule && rule->attachment == GL_COLOR_ATTACHMENT0 &&
               capabilities_.SupportsRenderTargetFormat(format);
    }

    bool WebGL2Backend::SupportsDepthAttachment(TextureFormat format) const noexcept
    {
        const auto *rule = FindImageFormat(format);
        return rule && (rule->attachment == GL_DEPTH_ATTACHMENT || rule->attachment == GL_DEPTH_STENCIL_ATTACHMENT) &&
               capabilities_.SupportsRenderTargetFormat(format);
    }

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
            d.update_mode == BufferUpdateMode::GpuOnly) return {};
        if (d.role == BufferRole::Storage) return CreateReadOnlyStorage(d, bytes);
        if (d.usages != BufferUsage::None && d.usages !=
            (d.role == BufferRole::Index ? BufferUsage::Index : BufferUsage::Vertex))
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
        if (vertex_array_) glBindVertexArray(vertex_array_);
        return buffers_.Add(std::move(b));
    }

    BufferHandle WebGL2Backend::CreateReadOnlyStorage(const BufferDesc &desc, std::span<const std::byte> initial)
    {
        if (desc.capacity_bytes > capabilities_.max_readonly_storage_buffer_bytes ||
            (desc.usages != BufferUsage::None && desc.usages != BufferUsage::StorageRead)) return {};

        Buffer buffer{};
        buffer.desc = desc;
        const size_t texels = (desc.capacity_bytes + storage_texel_bytes - 1) / storage_texel_bytes;
        buffer.storage_width = std::min<size_t>(1024, std::min<size_t>(max_texture_, texels));
        const size_t height = (texels + buffer.storage_width - 1) / buffer.storage_width;
        buffer.staging.resize(texels * storage_texel_bytes);
        if (!initial.empty())
        {
            std::memcpy(buffer.staging.data(), initial.data(), initial.size());
            buffer.first = 0;
            buffer.end = initial.size();
        }

        // Allocation can happen inside a pass. Restore the active unit's binding.
        GLint previous{};
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
        glGenTextures(1, &buffer.storage_texture);
        if (!buffer.storage_texture) return {};
        glBindTexture(GL_TEXTURE_2D, buffer.storage_texture);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32UI, buffer.storage_width, height);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindTexture(GL_TEXTURE_2D, previous);
        return buffers_.Add(std::move(buffer));
    }

    void WebGL2Backend::FlushReadOnlyStorage(Buffer &buffer)
    {
        if (buffer.end <= buffer.first) return;
        const size_t width = buffer.storage_width;
        const size_t end = (buffer.end + storage_texel_bytes - 1) / storage_texel_bytes;
        for (size_t texel = buffer.first / storage_texel_bytes; texel < end;)
        {
            const size_t x = texel % width, remaining = end - texel;
            const size_t rows = x == 0 && remaining >= width ? remaining / width : 1;
            const size_t columns = std::min(width - x, remaining);
            glTexSubImage2D(GL_TEXTURE_2D, 0, x, texel / width, columns, rows,
                            GL_RGBA_INTEGER, GL_UNSIGNED_INT, buffer.staging.data() + texel * storage_texel_bytes);
            texel += columns * rows;
        }
        buffer.first = SIZE_MAX;
        buffer.end = 0;
    }

    bool WebGL2Backend::WriteFrameBuffer(BufferHandle h, size_t offset, std::span<const std::byte> bytes)
    {
        auto *b = buffers_.Get(h);
        if (!b || (!recording_ && submitted_ != completed_) || b->desc.update_mode != BufferUpdateMode::PerFrame ||
            offset > b->desc.capacity_bytes || bytes.size() > b->desc.capacity_bytes - offset) return false;
        if (bytes.empty()) return true;
        if (b->storage_texture)
        {
            std::memcpy(b->staging.data() + offset, bytes.data(), bytes.size());
            b->first = std::min(b->first, offset);
            b->end = std::max(b->end, offset + bytes.size());
            return true;
        }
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
        return b && !b->storage_texture && size && size <= b->staging.size() ? b->staging.data() : nullptr;
    }

    void WebGL2Backend::MarkUniformBufferRangeWritten(BufferHandle h, size_t offset, size_t size)
    {
        auto *b = buffers_.Get(h);
        if (!b || b->storage_texture || offset > b->staging.size() || size > b->staging.size() - offset)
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
        if (b->staging.empty())
            for (auto &[pipeline, program] : programs_.live) RetireVertexArrays(program, h);
        Retire(Kind::Buffer, b->name);
        Retire(Kind::Texture, b->storage_texture);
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

    TextureHandle WebGL2Backend::MakeImage(uint32_t w, uint32_t h, GLenum internal_format,
                                         uint32_t levels, bool attachment, bool sampleable)
    {
        if (!ready_ || !w || !h || w > max_texture_ || h > max_texture_) return {};
        GLuint name{};
        glGenTextures(1, &name);
        if (!name) return {};
        GLint previous{};
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
        glBindTexture(GL_TEXTURE_2D, name);
        glTexStorage2D(GL_TEXTURE_2D, levels, internal_format, w, h);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels - 1);
        glBindTexture(GL_TEXTURE_2D, previous);
        return images_.Add({name, attachment, sampleable,
                            internal_format == GL_DEPTH_COMPONENT32F || internal_format == GL_DEPTH24_STENCIL8});
    }

    TextureHandle WebGL2Backend::CreateTexture(const TextureData &d, const TextureSettings &s)
    {
        const auto *format = FindImageFormat(s.format);
        const bool compatible = s.format == d.format || (IsRgba8TextureFormat(s.format) && IsRgba8TextureFormat(d.format));
        constexpr auto sampled = TextureUsage::TEXTURE_USAGE_SAMPLE;
        const auto sampled_upload = sampled | TextureUsage::TEXTURE_USAGE_TRANSFER_DST;
        const auto levels = std::max(s.mip_levels, d.GetMipLevelCount());
        if (!format || !format->bytes || !compatible ||
            s.type != TextureType::TEXTURE_TYPE_2D || !s.mip_levels ||
            levels > std::bit_width(std::max(d.width, d.height)) ||
            s.sample_count != 1 || s.mutable_format || (s.usage != sampled && s.usage != sampled_upload) ||
            s.aspect != ImageAspect::IMAGE_ASPECT_COLOR || d.array_layers != 1 || d.depth != 1 ||
            (d.GetMipLevelCount() != 1 && d.GetMipLevelCount() != levels) ||
            d.width > max_texture_ || d.height > max_texture_ ||
            uint64_t(d.width) * d.height * format->bytes != d.pixels.size()) return {};
        const bool generate = d.GetMipLevelCount() == 1 && levels > 1;
        if (generate && format->float_color && !capabilities_.SupportsRenderTargetFormat(s.format)) return {};
        uint32_t width = d.width, height = d.height;
        for (const auto &mip : d.mip_subresources)
        {
            width = std::max(1u, width / 2);
            height = std::max(1u, height / 2);
            if (mip.width != width || mip.height != height ||
                uint64_t(width) * height * format->bytes != mip.pixels.size()) return {};
        }
        const auto handle = MakeImage(d.width, d.height, format->internal, levels, false, true);
        const auto *image = images_.Get(handle);
        if (!image) return {};
        GLint previous{};
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
        glBindTexture(GL_TEXTURE_2D, image->name);
        GLint alignment{};
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        auto upload = [&](uint32_t level, uint32_t w, uint32_t h, const void *pixels)
        {
            glTexSubImage2D(GL_TEXTURE_2D, level, 0, 0, w, h, format->layout, format->type, pixels);
        };
        upload(0, d.width, d.height, d.pixels.data());
        uint32_t level = 1;
        for (const auto &mip : d.mip_subresources)
            upload(level++, mip.width, mip.height, mip.pixels.data());
        if (generate) glGenerateMipmap(GL_TEXTURE_2D);
        glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
        glBindTexture(GL_TEXTURE_2D, previous);
        return handle;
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
        if (!ready_ || !wrap(s.address_mode_u) || !wrap(s.address_mode_v) || s.mip_lod_bias != 0) return {};
        constexpr auto nearest = SamplerFilterType::SAMPLER_FILTER_NEAREST;
        const bool point = s.min_filter == nearest;
        GLint min_filter = point ? GL_NEAREST : GL_LINEAR;
        if (s.mipmap_mode == SamplerMipmapMode::SAMPLER_MIPMAP_MODE_LINEAR)
            min_filter = point ? GL_NEAREST_MIPMAP_LINEAR : GL_LINEAR_MIPMAP_LINEAR;
        else if (s.mipmap_mode == SamplerMipmapMode::SAMPLER_MIPMAP_MODE_NEAREST)
            min_filter = point ? GL_NEAREST_MIPMAP_NEAREST : GL_LINEAR_MIPMAP_NEAREST;
        const GLint mag_filter = s.mag_filter == nearest ? GL_NEAREST : GL_LINEAR;
        auto create = [&](GLint min, GLint mag)
        {
            GLuint name{};
            glGenSamplers(1, &name);
            if (!name) return GLuint{0};
            glSamplerParameteri(name, GL_TEXTURE_MIN_FILTER, min);
            glSamplerParameterf(name, GL_TEXTURE_MIN_LOD, s.min_lod);
            glSamplerParameterf(name, GL_TEXTURE_MAX_LOD, s.max_lod);
            glSamplerParameteri(name, GL_TEXTURE_MAG_FILTER, mag);
            glSamplerParameteri(name, GL_TEXTURE_WRAP_S, wrap(s.address_mode_u));
            glSamplerParameteri(name, GL_TEXTURE_WRAP_T, wrap(s.address_mode_v));
            return name;
        };
        const GLuint regular = create(min_filter, mag_filter);
        if (!regular) return {};
        // Raw depth needs point filtering for a complete WebGL texture.
        const GLuint depth = min_filter == GL_NEAREST && mag_filter == GL_NEAREST
            ? regular : create(GL_NEAREST, GL_NEAREST);
        if (depth) return samplers_.Add({regular, depth});
        Retire(Kind::Sampler, regular);
        return {};
    }

    void WebGL2Backend::RetireSampler(const SamplerNames &names)
    {
        Retire(Kind::Sampler, names.regular);
        if (names.depth != names.regular) Retire(Kind::Sampler, names.depth);
    }

    bool WebGL2Backend::DestroySampler(SamplerHandle h)
    {
        const auto *names = samplers_.Get(h);
        if (!names) return false;
        RetireSampler(*names);
        return samplers_.Drop(h);
    }

    RenderTargetHandle WebGL2Backend::CreateRenderTarget(const RenderTargetDesc &d)
    {
        if (!ready_ || pass_ || !ValidateRenderTargetDesc(d) ||
            d.color_attachments.size() > capabilities_.max_color_attachments ||
            std::ranges::any_of(d.color_attachments, [this](const auto &a) {
                return !SupportsColorAttachment(a.format);
            }) ||
            (d.depth && !SupportsDepthAttachment(d.depth->format)))
            return {};
        Target t{};
        t.desc = d;
        glGenFramebuffers(1, &t.fbo);
        if (!t.fbo) return {};
        glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
        std::array<GLenum, max_colors> buffers{};
        for (uint32_t i = 0; i < d.color_attachments.size(); ++i)
        {
            const auto &format = *FindImageFormat(d.color_attachments[i].format);
            const auto image = MakeImage(d.width, d.height, format.internal, 1, true, true);
            if (!image.IsValid()) break;
            t.colors.push_back(image);
            buffers[i] = GL_COLOR_ATTACHMENT0 + i;
            glFramebufferTexture2D(GL_FRAMEBUFFER, buffers[i], GL_TEXTURE_2D, images_.Get(image)->name, 0);
        }
        if (d.color_attachments.empty())
        {
            constexpr GLenum none = GL_NONE;
            glDrawBuffers(1, &none);
            glReadBuffer(GL_NONE);
        }
        else glDrawBuffers(static_cast<GLsizei>(t.colors.size()), buffers.data());
        if (d.depth)
        {
            const auto &format = *FindImageFormat(d.depth->format);
            t.depth = MakeImage(d.width, d.height, format.internal, 1, true, d.depth->shader_readable);
            if (auto *depth = images_.Get(t.depth))
                glFramebufferTexture2D(GL_FRAMEBUFFER, format.attachment, GL_TEXTURE_2D, depth->name, 0);
        }
        const bool complete = t.colors.size() == d.color_attachments.size() &&
                              glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE &&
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
        const auto release = [this](TextureHandle image)
        {
            if (auto *entry = images_.Get(image))
            {
                Retire(Kind::Texture, entry->name);
                images_.Drop(image);
            }
        };
        for (auto image : t->colors) release(image);
        release(t->depth);
        return targets_.Drop(h);
    }

    TextureHandle WebGL2Backend::GetRenderTargetColorAttachment(RenderTargetHandle h, uint32_t index)
    {
        auto *t = targets_.Get(h);
        return t && index < t->colors.size() ? t->colors[index] : TextureHandle{};
    }

    TextureHandle WebGL2Backend::GetRenderTargetDepthAttachment(RenderTargetHandle h)
    {
        auto *t = targets_.Get(h);
        return t ? t->depth : TextureHandle{};
    }

    TextureHandle WebGL2Backend::GetRenderTargetSampledDepthAttachment(RenderTargetHandle h)
    {
        const auto *t = targets_.Get(h);
        return t && t->desc.depth && t->desc.depth->shader_readable ? t->depth : TextureHandle{};
    }

    RenderTargetView WebGL2Backend::GetRenderTargetView(RenderTargetHandle h)
    {
        auto *t = targets_.Get(h);
        if (!t || t->colors.empty()) return {};
        const auto name = images_.Get(t->colors.front())->name;
        return {t->desc.width, t->desc.height, name, name, t->colors.front(),
                t->desc.color_attachments[0].format, TextureOrigin::BottomLeft};
    }
}

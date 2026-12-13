#include "webgl2_backend.h"
#include "common/render_target_validation.h"
#include <algorithm>

namespace kpengine::graphics
{
    namespace
    {
        std::optional<GLenum> BlendFactorValue(BlendFactor value)
        {
            static constexpr GLenum modes[]{GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR,
                GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA,
                GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_CONSTANT_COLOR, GL_ONE_MINUS_CONSTANT_COLOR,
                GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA};
            const auto index = static_cast<uint32_t>(value);
            return index < std::size(modes) ? std::optional<GLenum>(modes[index]) : std::nullopt;
        }

        std::optional<GLenum> BlendOpValue(BlendOp value)
        {
            static constexpr GLenum modes[]{GL_FUNC_ADD, GL_FUNC_SUBTRACT, GL_FUNC_REVERSE_SUBTRACT, GL_MIN, GL_MAX};
            const auto index = static_cast<uint32_t>(value);
            return index < std::size(modes) ? std::optional<GLenum>(modes[index]) : std::nullopt;
        }
    }

    bool WebGL2Backend::BeginPass(RenderTargetHandle h, const RenderTargetDesc &d,
                                  std::optional<RenderTargetLoadOp> color_load)
    {
        if (!recording_ || pass_ || error_) return Fail("Cannot begin render pass");
        target_ = h;
        pass_ = true;
        active_desc_ = d;
        std::ranges::fill(texture_units_, TextureUnit{});
        glBindFramebuffer(GL_FRAMEBUFFER, h.IsValid() ? targets_.Get(h)->fbo : 0);
        glViewport(0, 0, d.width, d.height);
        glDepthRangef(0, 1);
        glDisable(GL_SCISSOR_TEST);
        glColorMask(true, true, true, true);
        glDepthMask(true);
        for (size_t i = 0; i < d.color_attachments.size(); ++i)
        {
            const auto &color = d.color_attachments[i];
            if (color_load.value_or(color.load_op) == RenderTargetLoadOp::Clear)
                glClearBufferfv(GL_COLOR, static_cast<GLint>(i), color.clear_color.data());
        }
        if (d.depth && d.depth->load_op == RenderTargetLoadOp::Clear)
        {
            if (d.depth->format == TextureFormat::TEXTURE_FORMAT_D24S8)
                glClearBufferfi(GL_DEPTH_STENCIL, 0, d.depth->clear_depth, d.depth->clear_stencil);
            else glClearBufferfv(GL_DEPTH, 0, &d.depth->clear_depth);
        }
        return true;
    }

    bool WebGL2Backend::BeginRenderTarget(RenderTargetHandle h)
    {
        auto *t = targets_.Get(h);
        return t ? BeginPass(h, t->desc) : Fail("Stale render target");
    }

    bool WebGL2Backend::BeginRenderTargetWithColorLoad(RenderTargetHandle h, RenderTargetLoadOp load)
    {
        auto *t = targets_.Get(h);
        return t ? BeginPass(h, t->desc, load) : Fail("Stale render target");
    }

    bool WebGL2Backend::BeginPresentation(const std::array<float, 4> *clear)
    {
        RenderTargetDesc d{uint32_t(width_), uint32_t(height_)};
        d.color_attachments.push_back({GetPresentationColorFormat()});
        if (clear) d.color_attachments.front().clear_color = *clear;
        d.depth = RenderTargetDepthAttachment{TextureFormat::TEXTURE_FORMAT_D24S8};
        return BeginPass({}, d);
    }

    void WebGL2Backend::EndRenderTarget()
    {
        if (!pass_)
        {
            Fail("No active pass");
            return;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glBindVertexArray(0);
        glUseProgram(0);
        pass_ = false;
        vertex_array_ = 0;
        pipeline_ = {};
        target_ = {};
        bound_.clear();
    }

    bool WebGL2Backend::RequireRenderTargetUsage(RenderTargetHandle h, ResourceUsage usage,
                                                  RenderTargetAttachmentScope scope)
    {
        auto *t = targets_.Get(h);
        if (!t) return false;
        const uint32_t mask = (1u << t->colors.size()) - 1;
        if (!scope.all && ((scope.color_mask & ~mask) || (scope.depth && !t->depth.IsValid()) ||
                           (!scope.color_mask && !scope.depth)))
            return false;
        switch (usage)
        {
        case ResourceUsage::Sampled:
            return h != target_ && (!(scope.depth || (scope.all && t->depth.IsValid())) ||
                                    (t->desc.depth && t->desc.depth->shader_readable));
        case ResourceUsage::ColorAttachment: return !t->colors.empty() && (scope.all || scope.color_mask != 0);
        case ResourceUsage::DepthAttachment: return t->depth.IsValid() && (scope.all || scope.depth);
        default: return false;
        }
    }

    bool WebGL2Backend::RequireBufferUsage(BufferHandle h, ResourceUsage usage)
    {
        auto *b = buffers_.Get(h);
        if (usage == ResourceUsage::StorageRead) return b && b->storage_texture;
        return b && b->staging.empty() &&
               ((usage == ResourceUsage::VertexInput && b->desc.role == BufferRole::Vertex) ||
                (usage == ResourceUsage::IndexInput && b->desc.role == BufferRole::Index));
    }

    bool WebGL2Backend::BindPipeline(PipelineHandle h)
    {
        auto *p = programs_.Get(h);
        if (!pass_ || !p) return Fail("No graphics pipeline for the active pass");
        if (pipeline_ == h) return true;
        if (!ValidateRenderTargetPipelineCompatibility(active_desc_, p->desc))
            return Fail("Pipeline incompatible with target");
        pipeline_ = h;
        vertex_array_ = 0;
        bound_.assign(p->slots.size(), {});
        glUseProgram(p->name);
        const auto &r = p->desc.raster_state;
        glFrontFace(r.front_face == FrontFace::FRONT_FACE_CLOCKWISE ? GL_CW : GL_CCW);
        if (r.depth_bias_enabled)
        {
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(r.depth_bias_slope, r.depth_bias_constant);
        }
        else glDisable(GL_POLYGON_OFFSET_FILL);
        if (r.cull_mode == CullMode::CULL_MODE_NONE) glDisable(GL_CULL_FACE);
        else
        {
            glEnable(GL_CULL_FACE);
            glCullFace(r.cull_mode == CullMode::CULL_MODE_FRONT ? GL_FRONT :
                       r.cull_mode == CullMode::CULL_MODE_BACK ? GL_BACK : GL_FRONT_AND_BACK);
        }
        if (p->desc.depth_attachment_format == TextureFormat::TEXTURE_FORMAT_UNKNOW)
            glDisable(GL_DEPTH_TEST);
        else
        {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
        }
        const auto &blend = p->desc.blend_attachment_state;
        if (blend.blend_enabled)
        {
            const auto color_op = BlendOpValue(blend.color_blend_op);
            const auto alpha_op = BlendOpValue(blend.alpha_blend_op);
            const auto src_color = BlendFactorValue(blend.src_color_blend_factor);
            const auto dst_color = BlendFactorValue(blend.dst_color_blend_factor);
            const auto src_alpha = BlendFactorValue(blend.src_alpha_blend_factor);
            const auto dst_alpha = BlendFactorValue(blend.dst_alpha_blend_factor);
            if (!color_op || !alpha_op || !src_color || !dst_color || !src_alpha || !dst_alpha)
                return Fail("Invalid blend state");
            glEnable(GL_BLEND);
            glBlendEquationSeparate(*color_op, *alpha_op);
            glBlendFuncSeparate(*src_color, *dst_color, *src_alpha, *dst_alpha);
        }
        else glDisable(GL_BLEND);
        const auto mask = blend.color_write_mask;
        glColorMask(mask & 1, mask & 2, mask & 4, mask & 8);
        return true;
    }

    void WebGL2Backend::RetireVertexArrays(Program &program, BufferHandle buffer)
    {
        std::erase_if(program.vertex_arrays, [&](const auto &entry)
        {
            const auto &[index, array] = entry;
            if (buffer.IsValid() && buffer != index &&
                std::ranges::find(array.view.vertices, buffer, &VertexBufferView::buffer) == array.view.vertices.end())
                return false;
            if (vertex_array_ == array.name) vertex_array_ = 0;
            Retire(Kind::Vao, array.name);
            return true;
        });
    }

    void WebGL2Backend::BindMesh(MeshHandle h)
    {
        auto *mesh = meshes_.Get(h);
        if (!mesh || !BindGeometry(mesh->view))
        {
            Fail("Invalid mesh");
            return;
        }
        first_index_ = mesh->first;
        index_count_ = mesh->count;
    }

    bool WebGL2Backend::BindGeometry(const GeometryView &view)
    {
        auto *p = programs_.Get(pipeline_);
        if (!pass_ || !p) return Fail("No pipeline bound");
        const auto entry = p->vertex_arrays.find(view.indices.buffer);
        const auto matches = [&](const GeometryView &cached) {
            return view.indices.type == cached.indices.type && view.indices.offset == cached.indices.offset &&
                std::ranges::equal(view.vertices, cached.vertices, [](const auto &a, const auto &b) {
                    return a.binding == b.binding && a.buffer == b.buffer && a.offset == b.offset;
                });
        };
        index_view_ = view.indices;
        first_index_ = index_count_ = 0;
        if (entry != p->vertex_arrays.end() && matches(entry->second.view))
        {
            if (vertex_array_ != entry->second.name) glBindVertexArray(entry->second.name);
            vertex_array_ = entry->second.name;
            return true;
        }
        auto lookup = [&](BufferHandle h) -> std::optional<BufferDesc> {
            auto *b = buffers_.Get(h);
            if (!b || !b->staging.empty()) return {};
            return b->desc;
        };
        if (!ValidateGeometryView(view, p->desc.binding_descs, lookup))
            return Fail("Invalid geometry streams");
        vertex_array_ = 0;
        GLuint name{};
        glGenVertexArrays(1, &name);
        if (!name) return Fail("Could not allocate vertex array");
        glBindVertexArray(name);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers_.Get(view.indices.buffer)->name);
        for (const auto &v : view.vertices)
        {
            auto *b = buffers_.Get(v.buffer);
            const auto &layout = *std::ranges::find(p->desc.binding_descs, v.binding, &VertexBindingDesc::binding);
            if (v.offset % 4 || layout.stride > b->desc.capacity_bytes - v.offset)
            {
                Retire(Kind::Vao, name);
                return Fail("Unaligned or empty vertex stream");
            }
            glBindBuffer(GL_ARRAY_BUFFER, b->name);
            for (const auto &a : p->desc.attri_descs)
            {
                if (v.binding != a.binding) continue;
                glEnableVertexAttribArray(a.location);
                glVertexAttribPointer(a.location, int(a.format) + 1, GL_FLOAT, false, layout.stride,
                                      reinterpret_cast<const void *>(v.offset + a.offset));
                glVertexAttribDivisor(a.location, layout.per_instance ? 1 : 0);
            }
        }
        if (entry != p->vertex_arrays.end()) Retire(Kind::Vao, entry->second.name);
        p->vertex_arrays.insert_or_assign(view.indices.buffer, VertexArray{name, view});
        vertex_array_ = name;
        return true;
    }

    void WebGL2Backend::SetViewport(const Viewport &v)
    {
        if (!pass_ || v.width < 0 || v.height < 0) { Fail("Invalid viewport"); return; }
        glViewport(v.x, v.y, v.width, v.height);
        glDepthRangef(v.min_depth, v.max_depth);
    }

    void WebGL2Backend::SetScissor(const Scissor &s)
    {
        if (!pass_ || s.width > INT32_MAX || s.height > INT32_MAX) { Fail("Invalid scissor"); return; }
        glEnable(GL_SCISSOR_TEST);
        glScissor(s.x, s.y, s.width, s.height);
    }

    void WebGL2Backend::DrawIndexed(uint32_t count, uint32_t instances, uint32_t first,
                                     int32_t vertex_offset, uint32_t first_instance)
    {
        if (!pass_ || !vertex_array_ || error_ || vertex_offset || first_instance ||
            !BoundResourcesLive() || instances > INT32_MAX)
        {
            Fail("Invalid indexed draw or unsupported base offset");
            return;
        }
        if (!count)
        {
            first = first_index_;
            count = index_count_;
        }
        const auto &index = index_view_;
        const auto *b = buffers_.Get(index.buffer);
        const size_t step = index.type == IndexElementType::UInt16 ? 2 : 4;
        if (!b || !count || uint64_t(first) + count > (b->desc.capacity_bytes - index.offset) / step)
        {
            Fail("Index range exceeds the bound buffer");
            return;
        }
        const auto offset = reinterpret_cast<const void *>(index.offset + first * step);
        glDrawElementsInstanced(GL_TRIANGLES, count, step == 2 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT, offset, instances);
    }
}

#include "webgl2_backend.h"
#include "common/render_target_validation.h"
#include <algorithm>

namespace kpengine::graphics
{
    bool WebGL2Backend::BeginPass(RenderTargetHandle h, const RenderTargetDesc &d)
    {
        if (!recording_ || pass_ || error_) return Fail("Cannot begin render pass");
        target_ = h;
        pass_ = true;
        active_desc_ = d;
        glBindFramebuffer(GL_FRAMEBUFFER, h.IsValid() ? targets_.Get(h)->fbo : 0);
        glViewport(0, 0, d.width, d.height);
        glDepthRangef(0, 1);
        glDisable(GL_SCISSOR_TEST);
        glColorMask(true, true, true, true);
        glDepthMask(true);
        const auto &color = d.color_attachments.front();
        if (color.load_op == RenderTargetLoadOp::Clear)
            glClearBufferfv(GL_COLOR, 0, color.clear_color.data());
        if (d.depth && d.depth->load_op == RenderTargetLoadOp::Clear)
            glClearBufferfi(GL_DEPTH_STENCIL, 0, d.depth->clear_depth, d.depth->clear_stencil);
        return true;
    }

    bool WebGL2Backend::BeginRenderTarget(RenderTargetHandle h)
    {
        auto *t = targets_.Get(h);
        return t ? BeginPass(h, t->desc) : Fail("Stale render target");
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
        pass_ = geometry_bound_ = false;
        pipeline_ = {};
        target_ = {};
        bound_.clear();
    }

    bool WebGL2Backend::RequireRenderTargetUsage(RenderTargetHandle h, ResourceUsage usage,
                                                  RenderTargetAttachmentScope scope)
    {
        auto *t = targets_.Get(h);
        if (!t || (!scope.all && ((scope.color_mask & ~1u) || (scope.depth && !t->depth.IsValid()))))
            return false;
        switch (usage)
        {
        case ResourceUsage::Sampled: return h != target_ && !scope.depth && !(scope.all && t->depth.IsValid());
        case ResourceUsage::ColorAttachment: return scope.all || scope.color_mask == 1;
        case ResourceUsage::DepthAttachment: return t->depth.IsValid() && (scope.all || scope.depth);
        default: return false;
        }
    }

    bool WebGL2Backend::RequireBufferUsage(BufferHandle h, ResourceUsage usage)
    {
        auto *b = buffers_.Get(h);
        return b && b->staging.empty() &&
               ((usage == ResourceUsage::VertexInput && b->desc.role == BufferRole::Vertex) ||
                (usage == ResourceUsage::IndexInput && b->desc.role == BufferRole::Index));
    }

    bool WebGL2Backend::BindPipeline(PipelineHandle h)
    {
        auto *p = programs_.Get(h);
        if (!pass_ || !p || !ValidateRenderTargetPipelineCompatibility(active_desc_, p->desc))
            return Fail("Pipeline incompatible with target");
        pipeline_ = h;
        geometry_bound_ = false;
        bound_.assign(p->slots.size(), {});
        glUseProgram(p->name);
        const auto &r = p->desc.raster_state;
        glFrontFace(r.front_face == FrontFace::FRONT_FACE_CLOCKWISE ? GL_CW : GL_CCW);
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
        const auto mask = p->desc.blend_attachment_state.color_write_mask;
        glColorMask(mask & 1, mask & 2, mask & 4, mask & 8);
        return true;
    }

    void WebGL2Backend::InvalidateGeometry()
    {
        for (auto &[h, p] : programs_.live)
        {
            Retire(Kind::Vao, p.vao);
            p.vao = 0;
            p.geometry = {};
        }
        geometry_bound_ = false;
    }

    void WebGL2Backend::BindMesh(MeshHandle h)
    {
        auto *mesh = meshes_.Get(h);
        if (!mesh || !BindGeometry(mesh->view))
        {
            Fail("Invalid mesh");
            return;
        }
        auto &geometry = programs_.Get(pipeline_)->geometry;
        geometry.first = mesh->first;
        geometry.count = mesh->count;
    }

    bool WebGL2Backend::BindGeometry(const GeometryView &view)
    {
        auto *p = programs_.Get(pipeline_);
        if (!pass_ || !p) return Fail("No pipeline bound");
        const auto &cached = p->geometry.view;
        if (p->vao && view.indices.buffer == cached.indices.buffer &&
            view.indices.type == cached.indices.type && view.indices.offset == cached.indices.offset &&
            std::ranges::equal(view.vertices, cached.vertices, [](const auto &a, const auto &b) {
                return a.binding == b.binding && a.buffer == b.buffer && a.offset == b.offset;
            }))
        {
            glBindVertexArray(p->vao);
            p->geometry.first = p->geometry.count = 0;
            geometry_bound_ = true;
            return true;
        }
        auto lookup = [&](BufferHandle h) -> std::optional<BufferDesc> {
            auto *b = buffers_.Get(h);
            if (!b || !b->staging.empty()) return {};
            return b->desc;
        };
        if (!ValidateGeometryView(view, p->desc.binding_descs, lookup))
            return Fail("Invalid geometry streams");
        Retire(Kind::Vao, p->vao);
        p->geometry = {};
        geometry_bound_ = false;
        glGenVertexArrays(1, &p->vao);
        glBindVertexArray(p->vao);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers_.Get(view.indices.buffer)->name);
        for (const auto &v : view.vertices)
        {
            auto *b = buffers_.Get(v.buffer);
            const auto &layout = *std::ranges::find(p->desc.binding_descs, v.binding, &VertexBindingDesc::binding);
            if (v.offset % 4 || layout.stride > b->desc.capacity_bytes - v.offset)
                return Fail("Unaligned or empty vertex stream");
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
        p->geometry.view = view;
        geometry_bound_ = true;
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
        if (!pass_ || !geometry_bound_ || error_ || vertex_offset || first_instance ||
            !BoundResourcesLive() || instances > INT32_MAX)
        {
            Fail("Invalid indexed draw or unsupported base offset");
            return;
        }
        const auto &geometry = programs_.Get(pipeline_)->geometry;
        if (!count)
        {
            first = geometry.first;
            count = geometry.count;
        }
        const auto &index = geometry.view.indices;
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

#include "webgl2_backend.h"
#include "common/pipeline_validation.h"
#include "data/shader.h"
#include <algorithm>

namespace kpengine::graphics
{
    PipelineHandle WebGL2Backend::CreatePipelineResource(const PipelineDesc &d)
    {
        std::string why;
        const auto &r = d.raster_state;
        if (!ready_ || !ValidatePipelineDesc(d, GetGraphicsAPI(), &why) ||
            d.primitive_topology_type != PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST ||
            r.polygon_mode != PolygonMode::POLYGON_MODE_FILL || r.depth_clamp_enabled ||
            r.rasterizer_discard_enabled ||
            d.multisample_state.rasterization_samples != 1 || d.multisample_state.sample_shading_enabled ||
            d.multisample_state.alpha_to_coverage_enable || d.multisample_state.alpha_to_one_enable ||
            d.color_attachment_formats.size() > capabilities_.max_color_attachments ||
            std::ranges::any_of(d.color_attachment_formats, [this](auto format) {
                return !SupportsColorAttachment(format);
            }) ||
            (d.depth_attachment_format != TextureFormat::TEXTURE_FORMAT_UNKNOW &&
             !SupportsDepthAttachment(d.depth_attachment_format)))
        {
            Fail(why.empty() ? "Unsupported WebGL 2 pipeline" : why);
            return {};
        }
        for (const auto &attr : d.attri_descs)
        {
            const auto binding = std::ranges::find(d.binding_descs, attr.binding, &VertexBindingDesc::binding);
            const uint32_t components = static_cast<uint32_t>(attr.format) + 1;
            if (binding == d.binding_descs.end() || !components || components > 4 ||
                attr.location >= max_attributes_ || attr.offset % 4 || binding->stride % 4 ||
                binding->stride > 255 || attr.offset > binding->stride ||
                components * 4 > binding->stride - attr.offset)
                return {};
        }

        Program program{glCreateProgram(), d, {}};
        program.desc.vert_shader = program.desc.frag_shader = program.desc.geom_shader = nullptr;
        auto attach = [&](GLenum stage, const std::string &source) {
            GLuint shader = glCreateShader(stage);
            const char *text = source.c_str();
            glShaderSource(shader, 1, &text, nullptr);
            glCompileShader(shader);
            GLint compiled{};
            glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
            if (compiled) glAttachShader(program.name, shader);
            else
            {
                char log[2048]{};
                glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
                Fail(std::string(stage == GL_VERTEX_SHADER ? "Vertex shader: " : "Fragment shader: ") + log);
            }
            glDeleteShader(shader);
            return compiled != 0;
        };
        GLint linked{};
        if (attach(GL_VERTEX_SHADER, d.vert_shader->source) && attach(GL_FRAGMENT_SHADER, d.frag_shader->source))
        {
            glLinkProgram(program.name);
            glGetProgramiv(program.name, GL_LINK_STATUS, &linked);
            if (!linked)
            {
                char log[2048]{};
                glGetProgramInfoLog(program.name, sizeof(log), nullptr, log);
                Fail(std::string("Program link: ") + log);
            }
        }
        bool configured = false;
        if (linked)
        {
            GLint previous{};
            glGetIntegerv(GL_CURRENT_PROGRAM, &previous);
            glUseProgram(program.name);
            configured = ConfigureBindings(program);
            glUseProgram(previous);
        }
        if (!configured)
        {
            glDeleteProgram(program.name);
            return {};
        }
        return programs_.Add(std::move(program));
    }

    bool WebGL2Backend::ConfigureBindings(Program &p)
    {
        GLuint block = 0, unit = 0;
        p.slots.resize(p.desc.descriptor_binding_descs.size());
        for (size_t i = 0; i < p.slots.size(); ++i)
        {
            auto &bindings = p.desc.descriptor_binding_descs[i];
            std::ranges::sort(bindings, {}, &DescriptorBindingDesc::binding);
            for (const auto &d : bindings)
            {
                if (d.descriptor_count != 1 ||
                    (d.stage_flag != ShaderStage::SHADER_STAGE_VERTEX &&
                     d.stage_flag != ShaderStage::SHADER_STAGE_FRAGMENT &&
                     d.stage_flag != ShaderStage::SHADER_STAGE_VERTEX_FRAGMENT))
                    return Fail("Unsupported descriptor stage or array");
                const auto suffix = std::to_string(i) + "_" + std::to_string(d.binding);
                const bool storage = d.descriptor_type == DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER;
                if (d.descriptor_type == DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER || storage)
                {
                    const auto prefix = storage ? "kp_storage_" : "kp_texture_";
                    const auto location = glGetUniformLocation(p.name, (prefix + suffix).c_str());
                    if (location < 0 && !storage)
                    {
                        // Shared layouts can include textures unused by a linked variant.
                        p.slots[i][d.binding] = {d.descriptor_type, GL_INVALID_INDEX, 0, -1};
                        continue;
                    }
                    if (location < 0 || unit >= max_units_) return Fail("Invalid sampler binding " + suffix);
                    const auto range = storage ? glGetUniformLocation(p.name, ("kp_storage_range_" + suffix).c_str()) : -1;
                    if (storage && range < 0) return Fail("Missing storage word range " + suffix);
                    glUniform1i(location, unit);
                    p.slots[i][d.binding] = {d.descriptor_type, unit++, 0, range};
                }
                else if (d.descriptor_type == DescriptorType::DESCRIPTOR_TYPE_UNIFORM ||
                         d.descriptor_type == DescriptorType::DESCRIPTOR_TYPE_UNIFORM_DYNAMIC)
                {
                    const auto index = glGetUniformBlockIndex(p.name, ("kp_block_" + suffix).c_str());
                    if (index == GL_INVALID_INDEX || block >= max_blocks_) return Fail("Invalid block " + suffix);
                    GLint bytes{};
                    glGetActiveUniformBlockiv(p.name, index, GL_UNIFORM_BLOCK_DATA_SIZE, &bytes);
                    glUniformBlockBinding(p.name, index, block);
                    p.slots[i][d.binding] = {d.descriptor_type, block++, size_t(bytes)};
                }
                else return Fail("Unsupported WebGL 2 descriptor");
            }
        }
        GLint active{};
        glGetProgramiv(p.name, GL_ACTIVE_UNIFORM_BLOCKS, &active);
        if (active != block) return Fail("Undeclared uniform block");
        glGetProgramiv(p.name, GL_ACTIVE_UNIFORMS, &active);
        GLuint active_samplers = 0;
        for (GLint i = 0; i < active; ++i)
        {
            char name[1]{};
            GLint size{};
            GLenum type{};
            glGetActiveUniform(p.name, i, sizeof(name), nullptr, &size, &type, name);
            if (type == GL_SAMPLER_2D || type == GL_UNSIGNED_INT_SAMPLER_2D)
            {
                if (size != 1) return Fail("Unsupported sampler array");
                ++active_samplers;
            }
        }
        if (active_samplers != unit) return Fail("Undeclared texture or storage sampler");
        return true;
    }

    bool WebGL2Backend::DestroyPipelineResource(PipelineHandle h)
    {
        auto *p = programs_.Get(h);
        if (!p) return false;
        RetireVertexArrays(*p);
        Retire(Kind::Program, p->name);
        return programs_.Drop(h);
    }

    DescriptorSetHandle WebGL2Backend::CreateResourceBindingSet(PipelineHandle h, const ResourceBindingSetDesc &desc)
    {
        auto *p = programs_.Get(h);
        if (!p || desc.set >= p->slots.size() || desc.bindings.size() != p->slots[desc.set].size()) return {};
        Set set{h, desc};
        auto index = [](const ResourceBinding &b) { return std::visit([](auto &x) { return x.binding; }, b); };
        std::ranges::sort(set.desc.bindings, {}, index);
        for (size_t i = 0; i < desc.bindings.size(); ++i)
        {
            const auto &binding = set.desc.bindings[i];
            if (index(binding) != p->desc.descriptor_binding_descs[desc.set][i].binding ||
                std::visit([](auto &x) { return x.set; }, binding) != desc.set) return {};
        }
        if (!CheckBindings(set, {}, false)) return {};
        const auto handle = sets_.Add(std::move(set));
        if (!desc.persistent) transient_sets_.emplace_back(submitted_ + 1, handle);
        return handle;
    }

    bool WebGL2Backend::DestroyResourceBindingSet(DescriptorSetHandle h)
    {
        return sets_.Drop(h);
    }

    void WebGL2Backend::BindTextureUnit(GLuint unit, GLuint texture, GLuint sampler, bool upload)
    {
        auto &bound = texture_units_[unit];
        if (bound.texture != texture || upload) glActiveTexture(GL_TEXTURE0 + unit);
        if (bound.texture != texture) glBindTexture(GL_TEXTURE_2D, texture);
        if (bound.sampler != sampler || !bound.texture) glBindSampler(unit, sampler);
        bound = {texture, sampler};
    }

    bool WebGL2Backend::CheckBindings(const Set &set, const DynamicUniformOffsets &offsets, bool apply)
    {
        auto *p = programs_.Get(set.pipeline);
        if (!p) return false;
        const auto &slots = p->slots[set.desc.set];
        size_t dynamic = 0;
        for (const auto &value : set.desc.bindings)
        {
            if (auto *u = std::get_if<UniformBufferBinding>(&value))
            {
                auto &slot = slots.at(u->binding);
                auto *b = buffers_.Get(u->buffer);
                if (!slot.bytes || !b || b->storage_texture ||
                    u->range < slot.bytes || u->offset > b->staging.size()) return false;
                size_t start = u->offset;
                if (slot.type == DescriptorType::DESCRIPTOR_TYPE_UNIFORM_DYNAMIC && !offsets.empty())
                {
                    if (dynamic >= offsets.size() || offsets[dynamic] > b->staging.size() - start) return false;
                    start += offsets[dynamic++];
                }
                if (start % alignment_ || u->range > b->staging.size() - start) return false;
                if (!apply) continue;
                if (b->end > b->first)
                {
                    glBindBuffer(GL_UNIFORM_BUFFER, b->name);
                    glBufferSubData(GL_UNIFORM_BUFFER, b->first, b->end - b->first, b->staging.data() + b->first);
                    b->first = SIZE_MAX;
                    b->end = 0;
                }
                glBindBufferRange(GL_UNIFORM_BUFFER, slot.unit, b->name, start, u->range);
            }
            else if (auto *s = std::get_if<SampledTextureBinding>(&value))
            {
                auto &slot = slots.at(s->binding);
                auto *image = images_.Get(s->texture);
                auto *sampler = samplers_.Get(s->sampler);
                if (slot.type != DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER ||
                    !image || !sampler || !image->sampleable) return false;
                if (!apply || slot.unit == GL_INVALID_INDEX) continue;
                if (auto *target = targets_.Get(target_); image->attachment && target &&
                    (target->depth == s->texture ||
                     std::ranges::find(target->colors, s->texture) != target->colors.end()))
                    return false;
                BindTextureUnit(slot.unit, image->name, image->depth ? sampler->depth : sampler->regular);
            }
            else if (auto *storage = std::get_if<StorageBufferBinding>(&value))
            {
                const auto &slot = slots.at(storage->binding);
                auto *buffer = buffers_.Get(storage->buffer);
                constexpr auto word = sizeof(uint32_t);
                if (slot.type != DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER || !buffer ||
                    !buffer->storage_texture || storage->access != StorageBindingAccess::ReadOnly ||
                    storage->range % word ||
                    !ValidateStorageBufferBinding(*storage, buffer->desc,
                        capabilities_.storage_buffer_offset_alignment,
                        capabilities_.max_readonly_storage_buffer_bytes)) return false;
                if (!apply) continue;
                BindTextureUnit(slot.unit, buffer->storage_texture, 0, buffer->end > buffer->first);
                FlushReadOnlyStorage(*buffer);
                glUniform2ui(slot.storage_range, storage->offset / word, storage->range / word);
            }
            else return false;
        }
        return dynamic == offsets.size();
    }

    bool WebGL2Backend::BindResourceBindings(PipelineHandle p, DescriptorSetHandle h,
                                              const DynamicUniformOffsets &offsets)
    {
        auto *set = sets_.Get(h);
        if (!pass_ || p != pipeline_ || !set || set->pipeline != p || !CheckBindings(*set, offsets, true))
            return Fail("Invalid bindings, dynamic offset or attachment feedback");
        bound_[set->desc.set] = h;
        return true;
    }

    bool WebGL2Backend::BoundResourcesLive()
    {
        auto *p = programs_.Get(pipeline_);
        if (!p) return false;
        for (size_t i = 0; i < bound_.size(); ++i)
        {
            if (p->slots[i].empty()) continue;
            auto *set = sets_.Get(bound_[i]);
            if (!set) return false;
            for (auto &v : set->desc.bindings)
            {
                if (auto *u = std::get_if<UniformBufferBinding>(&v))
                {
                    if (!buffers_.Get(u->buffer)) return false;
                }
                else if (auto *s = std::get_if<SampledTextureBinding>(&v))
                {
                    if (!images_.Get(s->texture) || !samplers_.Get(s->sampler)) return false;
                }
                else if (auto *storage = std::get_if<StorageBufferBinding>(&v))
                {
                    if (!buffers_.Get(storage->buffer)) return false;
                }
            }
        }
        return true;
    }
}

#include "shader_lab_capture.h"
#include "render/render_graph/pipeline_compiler.h"
#include "render/render_graph/render_graph_executor.h"
#include "render/render_target.h"

namespace kpengine::render
{
    std::string ShaderLabCapture::Selection(const RenderGraphObservationFrame *frame, bool gi, bool recording)
    {
        if (!frame || !frame->catalog || (!recording && !frame->frame_succeeded)) return {};
        for (const auto &pass : frame->catalog->passes)
        {
            if (pass.instance_id != (gi ? compose_id : filter_id) || !pass.live || !pass.enabled ||
                pass.type_id != (gi ? "render.ssgi_compose" : "render.ssao_filter") || pass.type_version != 1)
                continue;
            return std::to_string(pass.renderer_context_id) + "/" + std::to_string(frame->catalog->generation) +
                "/" + frame->catalog->definition_hash + "/" + pass.instance_id;
        }
        return {};
    }

    bool ShaderLabCapture::Resolve(const CompiledPipeline &pipeline, const RenderGraphBindings &bindings,
                                  const RenderGraphExecutor &executor, bool gi, std::string &error)
    {
        using Plane = graphics::ReadbackPlane;
        error = "The selected pass must have executed on this frame";
        if (!pipeline.compilation.graph) return false;
        const auto &plan = *pipeline.compilation.graph;
        for (const auto &pass : plan.Passes())
        {
            if (!pass.user_key) continue;
            const auto &instance = pipeline.instances.at(*pass.user_key);
            const auto &ports = instance.bindings;
            if (ports.id != (gi ? compose_id : filter_id) ||
                executor.GetOutcome(*pass.user_key) != RenderGraphPassOutcome::Executed)
                continue;
            const auto frame = executor.GetObservation().cpu_frame;
            const auto add = [&](const auto &table, const char *name, Plane plane, uint32_t attachment = 0)
            {
                const auto entry = table.find(name);
                const auto *input = entry == table.end() ? nullptr : std::get_if<GraphTextureHandle>(&entry->second);
                error = std::string("Missing or incompatible plane: ") + name;
                if (!input) return false;
                // A frame-end copy is valid only if the exact version still occupies the target.
                for (const auto &other : plan.Passes())
                    for (const auto &use : other.uses)
                        if (const auto *write = std::get_if<GraphTextureHandle>(&use.handle);
                            write && use.access == RenderGraphAccess::Write &&
                            input->resource == write->resource && write->version > input->version)
                        {
                            error = std::string("A later graph version overwrites ") + name;
                            return false;
                        }
                const auto *target = bindings.ResolveTexture(*input);
                if (!target) return false;
                if (!count)
                {
                    width = target->GetWidth();
                    height = target->GetHeight();
                    const auto pixels = uint64_t(width) * height;
                    if (!pixels || pixels > 4096ULL * 2160 ||
                        pixels * (gi ? 16 : 14) > graphics::kMaxNativeReadbackBytes)
                    {
                        error = "Invalid extent or native readback budget exceeded";
                        return false;
                    }
                }
                if (width != target->GetWidth() || height != target->GetHeight()) return false;
                reads[count++] = {target->GetHandle(), frame, plane, attachment};
                return true;
            };
            if (gi)
                return add(ports.inputs, "lighting", Plane::Rgba16F, 1) &&
                       add(ports.inputs, "irradiance", Plane::Rgba16F);
            return add(ports.inputs, "raw", Plane::R8) &&
                   add(ports.inputs, "gbuffer", Plane::Depth32F) &&
                   add(ports.inputs, "gbuffer", Plane::Rgba16F, 1) &&
                   add(ports.outputs, "ao", Plane::R8);
        }
        return false;
    }
}

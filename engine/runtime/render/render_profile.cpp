#include "render/render_graph/render_graph_observation.h"
#include "render/render_profile.h"
#include "render/render_profile_legacy.h"

#include <algorithm>


namespace
{
    double Percentile(std::vector<double> values, const double fraction)
    {
        if (values.empty())
        {
            return 0.0;
        }
        std::sort(values.begin(), values.end());
        const double position = fraction * static_cast<double>(values.size() - 1);
        const size_t lower = static_cast<size_t>(position);
        const size_t upper = std::min(lower + 1, values.size() - 1);
        const double interpolation = position - static_cast<double>(lower);
        return values[lower] + (values[upper] - values[lower]) * interpolation;
    }
}

namespace kpengine::render
{
    const char *LegacyRenderProfilePassName(const RenderProfilePass pass) noexcept
    {
        switch (pass)
        {
        case RenderProfilePass::DirectionalShadow:
            return "directional_shadow";
        case RenderProfilePass::SpotShadow:
            return "spot_shadow";
        case RenderProfilePass::PointShadow:
            return "point_shadow";
        case RenderProfilePass::GBuffer:
            return "g_buffer";
        case RenderProfilePass::ScreenSpaceAoEstimate:
            return "ssao_estimate";
        case RenderProfilePass::ScreenSpaceAoFilter:
            return "ssao_filter";
        case RenderProfilePass::DeferredLighting:
            return "deferred_lighting";
        case RenderProfilePass::HeightFog:
            return "height_fog";
        case RenderProfilePass::TemporalAaResolve:
            return "temporal_aa_resolve";
        case RenderProfilePass::ToneMap:
            return "tone_map";
        case RenderProfilePass::RayTracingToneMap:
            return "ray_tracing_tone_map";
        case RenderProfilePass::CaptureView:
            return "capture_view";
        case RenderProfilePass::DebugView:
            return "debug_view";
        case RenderProfilePass::RayTracingPathTrace:
            return "ray_tracing_path_trace";
        case RenderProfilePass::RayTracingBlasBuild:
            return "ray_tracing_blas_build";
        case RenderProfilePass::RayTracingTlasBuild:
            return "ray_tracing_tlas_build";
        case RenderProfilePass::EditorComposite:
            return "editor_composite";
        case RenderProfilePass::Count:
        default:
            return "unknown";
        }
    }

    size_t LegacyRenderProfilePassIndex(std::string_view instance_id) noexcept
    {
        const auto slash = instance_id.rfind('/');
        if (slash != std::string_view::npos) instance_id.remove_prefix(slash + 1);
        for (size_t i = 0; i < static_cast<size_t>(RenderProfilePass::Count); ++i)
            if (instance_id == LegacyRenderProfilePassName(static_cast<RenderProfilePass>(i))) return i;
        return static_cast<size_t>(RenderProfilePass::Count);
    }


    void RecordRasterTextureFootprints(RenderProfileSnapshot &profile,
                                      TextureFootprint guides, TextureFootprint history,
                                      TextureFootprint ao)
    {
        profile.screen_space_ao_active_texture_allocation_bytes = ao.allocation_bytes;
        guides += history;
        guides += ao;
        profile.r7_active_texture_payload_bytes = guides.payload_bytes;
        profile.r7_active_texture_allocation_bytes = guides.allocation_bytes;
    }

    static_assert(static_cast<size_t>(RenderProfileCpuSubphase::Count) == 9);

    RenderProfileWindow::RenderProfileWindow(const uint32_t warmup_frames,
                                             const uint32_t sample_frames)
        : warmup_frames_(warmup_frames), sample_frames_(sample_frames)
    {
        cpu_total_samples_.reserve(sample_frames_);
        cpu_present_samples_.reserve(sample_frames_);
        cpu_fence_wait_samples_.reserve(sample_frames_);
        cpu_acquire_wait_samples_.reserve(sample_frames_);
        cpu_queue_present_samples_.reserve(sample_frames_);
        gpu_total_samples_.reserve(sample_frames_);
        for (auto &samples : cpu_subphase_samples_)
        {
            samples.reserve(sample_frames_);
        }
        for (auto &samples : gpu_samples_)
        {
            samples.reserve(sample_frames_);
        }
    }

    void RenderProfileWindow::Observe(const RenderProfileSnapshot &snapshot)
    {
        if (snapshot.graph && snapshot.graph->catalog)
        {
            const auto &graph = *snapshot.graph;
            const auto key = graph.catalog->definition_hash + "|" + graph.graphics_api + "|" + graph.mode + "|" +
                std::to_string(graph.viewport_width) + "x" + std::to_string(graph.viewport_height);
            if (graph_definition_hash_ != key)
            {
                Reset();
                graph_definition_hash_ = key;
                for (const auto &pass : graph.catalog->passes) graph_gpu_samples_.try_emplace(pass.instance_id);
            }
        }
        if (frames_observed_ < warmup_frames_)
        {
            ++frames_observed_;
            summary_dirty_ = true;
            return;
        }
        if (sample_frames_ == 0 || cpu_total_samples_.size() >= sample_frames_)
        {
            return;
        }
        cpu_total_samples_.push_back(snapshot.cpu_total_ms);
        cpu_present_samples_.push_back(snapshot.cpu_present_ms);
        cpu_fence_wait_samples_.push_back(snapshot.cpu_fence_wait_ms);
        cpu_acquire_wait_samples_.push_back(snapshot.cpu_acquire_wait_ms);
        cpu_queue_present_samples_.push_back(snapshot.cpu_queue_present_ms);
        const std::array<double, static_cast<size_t>(RenderProfileCpuSubphase::Count)>
            cpu_subphases = {
                snapshot.cpu_section_packet_build_ms,
                snapshot.cpu_shadow_stamp_fit_ms,
                snapshot.cpu_material_resolution_ms,
                snapshot.cpu_uniform_write_ms,
                snapshot.descriptor_search_cpu_ms,
                snapshot.descriptor_allocation_cpu_ms,
                snapshot.descriptor_update_cpu_ms,
                snapshot.pipeline_validation_cpu_ms,
                snapshot.cpu_graph_execute_ms};
        for (size_t index = 0; index < cpu_subphase_samples_.size(); ++index)
        {
            cpu_subphase_samples_[index].push_back(cpu_subphases[index]);
        }
        if (snapshot.graph)
        {
            const auto &graph = *snapshot.graph;
            const bool has_gpu_sample = std::any_of(graph.passes.begin(), graph.passes.end(),
                [](const auto &pass) { return pass.gpu_time_ms.has_value(); });
            if (graph.gpu_complete && has_gpu_sample && (!last_graph_gpu_frame_ || graph.cpu_frame > *last_graph_gpu_frame_))
            {
                last_graph_gpu_frame_ = graph.cpu_frame;
                ++graph_gpu_frames_;
                if (graph.gpu_scope_sum_ms) gpu_total_samples_.push_back(*graph.gpu_scope_sum_ms);
                for (size_t i = 0; i < graph.passes.size(); ++i)
                    if (graph.passes[i].gpu_time_ms)
                        graph_gpu_samples_[graph.catalog->passes[i].instance_id].push_back(*graph.passes[i].gpu_time_ms);
            }
        }
        else
        {
        double gpu_total_ms = 0.0;
        bool has_gpu_total = false;
        for (size_t index = 0; index < gpu_samples_.size(); ++index)
        {
            if (snapshot.passes[index].gpu_time_ms.has_value())
            {
                gpu_samples_[index].push_back(*snapshot.passes[index].gpu_time_ms);
                gpu_total_ms += *snapshot.passes[index].gpu_time_ms;
                has_gpu_total = true;
            }
        }
        if (snapshot.gpu_timing_samples > 0 && has_gpu_total)
        {
            gpu_total_samples_.push_back(gpu_total_ms);
        }
        }
        ++frames_observed_;
        summary_dirty_ = true;
    }

    RenderProfileSummary RenderProfileWindow::GetSummary() const
    {
        if (!summary_dirty_)
        {
            return cached_summary_;
        }

        RenderProfileSummary summary{};
        summary.graph_definition_hash = graph_definition_hash_.substr(0, graph_definition_hash_.find('|'));
        summary.graph_gpu_frames = graph_gpu_frames_;
        for (const auto &[id, samples] : graph_gpu_samples_)
        {
            RenderGraphPassSummary pass; pass.instance_id = id; pass.gpu_samples = static_cast<uint32_t>(samples.size());
            if (!samples.empty()) { pass.gpu_p50_ms = Percentile(samples, 0.5); pass.gpu_p95_ms = Percentile(samples, 0.95); }
            summary.graph_passes.push_back(std::move(pass));
        }
        summary.warmup_frames_completed = std::min(frames_observed_, warmup_frames_);
        summary.samples_collected = static_cast<uint32_t>(cpu_total_samples_.size());
        summary.complete = summary.samples_collected >= sample_frames_ && sample_frames_ != 0;
        summary.cpu_total_p50_ms = Percentile(cpu_total_samples_, 0.50);
        summary.cpu_total_p95_ms = Percentile(cpu_total_samples_, 0.95);
        summary.cpu_present_p50_ms = Percentile(cpu_present_samples_, 0.50);
        summary.cpu_present_p95_ms = Percentile(cpu_present_samples_, 0.95);
        summary.cpu_fence_wait_p50_ms = Percentile(cpu_fence_wait_samples_, 0.50);
        summary.cpu_fence_wait_p95_ms = Percentile(cpu_fence_wait_samples_, 0.95);
        summary.cpu_acquire_wait_p50_ms = Percentile(cpu_acquire_wait_samples_, 0.50);
        summary.cpu_acquire_wait_p95_ms = Percentile(cpu_acquire_wait_samples_, 0.95);
        summary.cpu_queue_present_p50_ms = Percentile(cpu_queue_present_samples_, 0.50);
        summary.cpu_queue_present_p95_ms = Percentile(cpu_queue_present_samples_, 0.95);
        if (!gpu_total_samples_.empty())
        {
            summary.gpu_total_p50_ms = Percentile(gpu_total_samples_, 0.50);
            summary.gpu_total_p95_ms = Percentile(gpu_total_samples_, 0.95);
        }
        for (size_t index = 0; index < gpu_samples_.size(); ++index)
        {
            if (!gpu_samples_[index].empty())
            {
                summary.passes[index].gpu_p50_ms = Percentile(gpu_samples_[index], 0.50);
                summary.passes[index].gpu_p95_ms = Percentile(gpu_samples_[index], 0.95);
            }
        }
        for (size_t index = 0; index < cpu_subphase_samples_.size(); ++index)
        {
            if (!cpu_subphase_samples_[index].empty())
            {
                summary.cpu_subphases[index].cpu_p50_ms =
                    Percentile(cpu_subphase_samples_[index], 0.50);
                summary.cpu_subphases[index].cpu_p95_ms =
                    Percentile(cpu_subphase_samples_[index], 0.95);
            }
        }
        cached_summary_ = summary;
        summary_dirty_ = false;
        return cached_summary_;
    }

    void RenderProfileWindow::Reset()
    {
        frames_observed_ = 0;
        graph_gpu_samples_.clear(); graph_definition_hash_.clear(); last_graph_gpu_frame_.reset(); graph_gpu_frames_ = 0;
        cpu_total_samples_.clear();
        cpu_present_samples_.clear();
        cpu_fence_wait_samples_.clear();
        cpu_acquire_wait_samples_.clear();
        cpu_queue_present_samples_.clear();
        gpu_total_samples_.clear();
        for (auto &samples : gpu_samples_)
        {
            samples.clear();
        }
        for (auto &samples : cpu_subphase_samples_)
        {
            samples.clear();
        }
        cached_summary_ = {};
        summary_dirty_ = true;
    }
}

#include "shader_lab_metrics.h"
#include "data/texture_mipmap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace kpengine::render
{
    namespace
    {
        using Json = nlohmann::json;

        // Same interpolation as RenderProfileWindow, also usable with a code histogram.
        double Quantile(size_t count, double fraction, const auto &at)
        {
            const double position = fraction * static_cast<double>(count - 1);
            const auto lower = static_cast<size_t>(position);
            return std::lerp(double(at(lower)), double(at(std::min(lower + 1, count - 1))),
                             position - double(lower));
        }

        struct CodeErrors
        {
            std::array<size_t, 256> bins{};
            size_t count = 0;
            uint64_t sum = 0;
            int maximum = 0;

            void Add(int error)
            {
                ++bins[error];
                ++count;
                sum += error;
                maximum = std::max(maximum, error);
            }

            void Write(Json &report, const std::string &prefix) const
            {
                const auto at = [&](size_t rank)
                {
                    for (size_t code = 0; code < bins.size(); ++code)
                    {
                        if (rank < bins[code]) return code;
                        rank -= bins[code];
                    }
                    return bins.size() - 1;
                };
                report[prefix + "pixels"] = count;
                report[prefix + "changed"] = count - bins[0];
                report[prefix + "mean_code"] = count ? Json(double(sum) / double(count)) : Json(nullptr);
                report[prefix + "p95_code"] = count ? Json(Quantile(count, .95, at)) : Json(nullptr);
                report[prefix + "max_code"] = count ? Json(maximum) : Json(nullptr);
            }
        };

        struct Gradients
        {
            size_t pairs = 0;
            int64_t energy = 0, projection = 0, squared_error = 0;

            void Add(int reference, int candidate)
            {
                ++pairs;
                energy += reference * reference;
                projection += reference * candidate;
                const int delta = candidate - reference;
                squared_error += delta * delta;
            }

            void Write(Json &report) const
            {
                report["gradient_pairs"] = pairs;
                report["reference_edge_gain"] = energy ? Json(double(projection) / double(energy)) : Json(nullptr);
                report["gradient_rms_code"] = pairs ? Json(std::sqrt(double(squared_error) / double(pairs))) : Json(nullptr);
            }
        };

        bool WriteTiming(Json &report, const std::string &source,
                         std::span<const double> values, uint32_t expected)
        {
            const auto valid = std::count_if(values.begin(), values.end(),
                                            [](double value) { return std::isfinite(value) && value >= 0; });
            report[source + "_samples"] = values.size();
            report[source + "_valid_samples"] = valid;
            if (!expected || values.size() != expected || size_t(valid) != expected)
            {
                report[source + "_p50_ms"] = nullptr;
                report[source + "_p95_ms"] = nullptr;
                report[source + "_reason"] = !expected ? "empty_window" :
                    values.size() != expected ? "sample_count_mismatch" : "invalid_duration";
                return false;
            }
            std::vector<double> sorted(values.begin(), values.end());
            std::sort(sorted.begin(), sorted.end());
            const auto at = [&](size_t index) { return sorted[index]; };
            report[source + "_p50_ms"] = Quantile(sorted.size(), .5, at);
            report[source + "_p95_ms"] = Quantile(sorted.size(), .95, at);
            return true;
        }
    }

    nlohmann::json MeasureShaderLabGi(std::span<const uint8_t> rgba16f, uint32_t width, uint32_t height,
                                     const std::array<uint32_t, 4> &roi, bool bottom_up)
    {
        constexpr size_t stride = 4 * sizeof(uint16_t);
        const auto [left, top, w, h] = roi;
        const uint64_t pixels = uint64_t(w) * h;
        if (!pixels || pixels > 1'000'000 || uint64_t(left) + w > width || uint64_t(top) + h > height ||
            rgba16f.size() % stride || rgba16f.size() / stride != uint64_t(width) * height)
            return nullptr;

        std::vector<double> luminance;
        luminance.reserve(static_cast<size_t>(pixels));
        double sum = 0, peak = -1;
        std::array<uint32_t, 2> worst{};
        for (uint32_t y = top; y < top + h; ++y)
        {
            const size_t row = bottom_up ? height - 1 - y : y;
            for (uint32_t x = left; x < left + w; ++x)
            {
                uint16_t rgb[3];
                std::memcpy(rgb, rgba16f.data() + (row * width + x) * stride, sizeof(rgb));
                const auto r = data::HalfToFloat(rgb[0]), g = data::HalfToFloat(rgb[1]), b = data::HalfToFloat(rgb[2]);
                if (!std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b) || r < 0 || g < 0 || b < 0)
                    return nullptr;
                const double value = 0.2126 * r + 0.7152 * g + 0.0722 * b;
                luminance.push_back(value);
                sum += value;
                if (value > peak)
                {
                    peak = value;
                    worst = {x, y};
                }
            }
        }
        // Select only the two ranks used by the interpolated percentile.
        const double p95 = Quantile(luminance.size(), .95, [&](size_t rank)
        {
            std::nth_element(luminance.begin(), luminance.begin() + rank, luminance.end());
            return luminance[rank];
        });
        return {{"mean", sum / double(pixels)}, {"p95", p95}, {"max", peak}, {"worst_xy", worst},
                {"pixels", pixels}, {"extent", {width, height}}};
    }

    nlohmann::json CompareShaderLabAo(std::span<const uint8_t> reference,
                                      std::span<const uint8_t> candidate,
                                      std::span<const float> depth,
                                      uint32_t width, uint32_t height)
    {
        const uint64_t count = uint64_t(width) * height;
        Json report{{"valid", false}, {"pixels", count}, {"changed", nullptr}, {"max_code", nullptr},
                    {"edge_pixels", nullptr}, {"edge_changed", nullptr}, {"worst", nullptr},
                    {"worst_detail", nullptr}};
        if (!count || reference.size() != count || candidate.size() != count || depth.size() != count)
        {
            report["reason"] = "extent_mismatch";
            return report;
        }

        CodeErrors all, edges, foreground;
        Gradients detail;
        size_t worst = 0;
        int64_t worst_loss = 0;
        const auto surface = [&](size_t i) { return depth[i] < 0.999999f; };
        // Bound memory while retaining a local signal for small disappearing features.
        constexpr size_t tile = 16;
        for (size_t top = 0; top < height; top += tile)
        {
            const size_t bottom = std::min(top + tile, size_t(height));
            for (size_t left = 0; left < width; left += tile)
            {
                const size_t right = std::min(left + tile, size_t(width));
                Gradients local;
                for (size_t y = top; y < bottom; ++y)
                {
                    for (size_t x = left; x < right; ++x)
                    {
                        const size_t i = y * width + x;
                        if (!(depth[i] >= 0 && depth[i] <= 1))
                        {
                            report["reason"] = "invalid_depth";
                            return report;
                        }
                        const int error = std::abs(int(candidate[i]) - reference[i]);
                        if (error > all.maximum || (error == all.maximum && i < worst)) worst = i;
                        all.Add(error);
                        const bool visible = surface(i);
                        if ((x && surface(i - 1) != visible) || (x + 1 < width && surface(i + 1) != visible) ||
                            (y && surface(i - width) != visible) || (y + 1 < height && surface(i + width) != visible))
                            edges.Add(error);
                        if (!visible) continue;
                        foreground.Add(error);
                        // Each foreground pair belongs to its left or upper pixel, including tile seams.
                        if (x + 1 < width && surface(i + 1))
                            local.Add(reference[i + 1] - reference[i], candidate[i + 1] - candidate[i]);
                        if (y + 1 < height && surface(i + width))
                            local.Add(reference[i + width] - reference[i], candidate[i + width] - candidate[i]);
                    }
                }
                detail.pairs += local.pairs;
                detail.energy += local.energy;
                detail.projection += local.projection;
                detail.squared_error += local.squared_error;
                const int64_t loss = local.energy - local.projection;
                if (loss > worst_loss)
                {
                    worst_loss = loss;
                    auto &region = report["worst_detail"];
                    region = {{"x", left}, {"y", top}, {"width", right - left}, {"height", bottom - top}};
                    local.Write(region);
                }
            }
        }
        report["valid"] = true;
        all.Write(report, "");
        edges.Write(report, "edge_");
        foreground.Write(report, "foreground_");
        detail.Write(report);
        if (all.maximum)
            report["worst"] = {{"x", worst % width}, {"y", worst / width},
                               {"reference", reference[worst]}, {"candidate", candidate[worst]}};
        return report;
    }

    nlohmann::json ShaderLabTiming(std::span<const double> cpu_ms,
                                   std::span<const double> gpu_ms, uint32_t expected)
    {
        Json report{{"expected", expected}};
        const bool cpu = WriteTiming(report, "cpu", cpu_ms, expected);
        const bool gpu = WriteTiming(report, "gpu", gpu_ms, expected);
        report["complete"] = cpu && gpu;
        return report;
    }

    void FinalizeShaderLabComparison(Json &report, std::optional<double> control_floor_ms)
    {
        const bool control = report.at("candidate") == "production";
        const bool benchmark = report.at("policy") == "benchmark";
        const auto &a = report.at("a"), &b = report.at("b");
        const auto &windows = report.at("windows");
        const auto &error = report.at("error");
        const bool exact = error.at("max_code") == 0;
        report["quality"] = exact ? "exact" : "review_required";
        report["quality_improvement"] = "unverified";
        report["final_color"] = "pending";
        report["motion"] = "pending";
        report["passed"] = false;
        report["performance"] = "inconclusive";
        report["verdict"] = "inconclusive";
        report["aa_max_delta_ms"] = nullptr;
        auto &reasons = report["reasons"] = Json::array();
        if (report.at("identity").at("max_code") != 0 || (control && !exact))
        {
            report["verdict"] = "invalid_experiment";
            reasons.push_back("identity_mismatch");
            return;
        }
        if (!exact)
        {
            reasons.push_back("preservation_failed");
            if (error.at("edge_changed") != 0) reasons.push_back("edge_error");
            if (!error.at("worst_detail").is_null()) reasons.push_back("local_detail_loss");
        }
        if (!control) reasons.push_back("quality_tradeoff_requires_live_review");

        constexpr std::array order{"a", "b", "b", "a", "a", "b"};
        bool complete = a.at("complete") == true && b.at("complete") == true &&
                        windows.size() == (benchmark ? order.size() : 2);
        for (size_t i = 0; complete && i < windows.size(); ++i)
            complete = windows[i].at("complete") == true && windows[i].at("arm") == order[i] &&
                       windows[i].at("expected") == (benchmark ? 120 : 8);
        if (!complete)
        {
            reasons.push_back("incomplete_or_unmatched_windows");
            return;
        }

        for (const std::string source : {"cpu", "gpu"})
        {
            const auto baseline = a.at(source + "_p50_ms").get<double>();
            const auto delta = b.at(source + "_p50_ms").get<double>() - baseline;
            report[source + "_delta_ms"] = delta;
            report[source + "_delta_percent"] = baseline > 0 ? Json(100 * delta / baseline) : Json(nullptr);
            report[source + "_p95_delta_ms"] = b.at(source + "_p95_ms").get<double>() -
                                                a.at(source + "_p95_ms").get<double>();
        }
        if (control)
        {
            report["passed"] = true;
            report["verdict"] = "control";
        }
        if (!benchmark || report.value("build_configuration", "") != "RelWithDebInfo")
        {
            report["performance"] = "diagnostic_only";
            reasons.push_back(!benchmark ? "quick_window" : "requires_relwithdebinfo");
            return;
        }

        // Keep the sign B minus A even when the candidate ran first.
        double max_spread = 0;
        bool all_beyond_control = true;
        auto &paired = report["gpu_paired_delta_ms"] = Json::array();
        for (size_t i = 0; i < windows.size(); i += 2)
        {
            const auto first = windows[i].at("gpu_p50_ms").get<double>();
            const auto second = windows[i + 1].at("gpu_p50_ms").get<double>();
            const auto delta = windows[i].at("arm") == "b" ? first - second : second - first;
            paired.push_back(delta);
            max_spread = std::max(max_spread, std::abs(delta));
            if (!control_floor_ms || -delta <= *control_floor_ms) all_beyond_control = false;
        }
        if (control)
        {
            report["aa_max_delta_ms"] = max_spread;
            report["performance"] = "control";
        }
        else if (!control_floor_ms)
            reasons.push_back("missing_aa_benchmark");
        else
        {
            report["aa_max_delta_ms"] = *control_floor_ms;
            report["performance"] = all_beyond_control ? "all_pairs_beyond_aa_noise" : "inconclusive";
            if (!all_beyond_control) reasons.push_back("no_consistent_saving_above_noise");
            else report["verdict"] = "quality_tradeoff_requires_live_review";
        }
    }
}

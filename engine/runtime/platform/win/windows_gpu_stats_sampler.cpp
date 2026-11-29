#define NOMINMAX
#include <windows.h>
#include <dxgi1_4.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <wrl/client.h>

#include "platform/gpu_stats_sampler.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace kpengine
{
    namespace
    {
        using Microsoft::WRL::ComPtr;
        struct CounterQuery
        {
            PDH_HQUERY handle = nullptr;
            ~CounterQuery() { if (handle) PdhCloseQuery(handle); }
        };

        std::optional<float> ReadUsage(PDH_HCOUNTER counter)
        {
            if (!counter) return {};
            DWORD bytes = 0, count = 0;
            auto status = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, nullptr);
            std::vector<std::max_align_t> buffer;
            for (unsigned attempt = 0; status == PDH_MORE_DATA && attempt < 3; ++attempt)
            {
                if (!bytes || bytes > 8 * 1024 * 1024) return {};
                buffer.resize((bytes + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
                status = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count,
                    reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W *>(buffer.data()));
            }
            if (status != ERROR_SUCCESS) return {};
            std::optional<float> busiest;
            const auto *items = reinterpret_cast<const PDH_FMT_COUNTERVALUE_ITEM_W *>(buffer.data());
            for (DWORD index = 0; index < count; ++index)
            {
                const auto &value = items[index].FmtValue;
                if ((value.CStatus == PDH_CSTATUS_VALID_DATA || value.CStatus == PDH_CSTATUS_NEW_DATA) &&
                    std::isfinite(value.doubleValue) && value.doubleValue >= 0)
                    busiest = std::max(busiest.value_or(0.0F), static_cast<float>(std::min(100.0, value.doubleValue)));
            }
            return busiest;
        }

        std::vector<ComPtr<IDXGIAdapter3>> Adapters()
        {
            ComPtr<IDXGIFactory1> factory;
            if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return {};
            std::vector<ComPtr<IDXGIAdapter3>> adapters;
            for (UINT index = 0; index < 32; ++index)
            {
                ComPtr<IDXGIAdapter1> adapter;
                if (factory->EnumAdapters1(index, &adapter) == DXGI_ERROR_NOT_FOUND) break;
                if (!adapter) continue;
                DXGI_ADAPTER_DESC1 description{};
                if (FAILED(adapter->GetDesc1(&description)) || (description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
                ComPtr<IDXGIAdapter3> measured;
                if (SUCCEEDED(adapter.As(&measured))) adapters.push_back(std::move(measured));
            }
            return adapters;
        }

        class WindowsGpuStatsSampler final : public GpuStatsSampler
        {
        public:
            WindowsGpuStatsSampler() : worker_([this] { Run(); }) {}
            ~WindowsGpuStatsSampler() override
            {
                { std::lock_guard lock(mutex_); stopping_ = true; }
                wake_.notify_all(); worker_.join();
            }
            GpuStats Sample() const override { std::lock_guard lock(mutex_); return snapshot_; }
        private:
            void Run() noexcept
            {
                try
                {
                    CounterQuery query;
                    PDH_HCOUNTER usage = nullptr;
                    if (PdhOpenQueryW(nullptr, 0, &query.handle) == ERROR_SUCCESS)
                    {
                        const auto path = L"\\GPU Engine(pid_" + std::to_wstring(GetCurrentProcessId()) + L"_*)\\Utilization Percentage";
                        if (PdhAddEnglishCounterW(query.handle, path.c_str(), 0, &usage) != ERROR_SUCCESS) usage = nullptr;
                    }
                    const auto adapters = Adapters();
                    uint64_t sequence = 0;
                    for (;;)
                    {
                        GpuStats sample;
                        if (usage && PdhCollectQueryData(query.handle) == ERROR_SUCCESS) sample.usage_percent = ReadUsage(usage);
                        for (const auto &adapter : adapters)
                        {
                            DXGI_QUERY_VIDEO_MEMORY_INFO memory{};
                            if (SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &memory)))
                            {
                                sample.local_usage_bytes = sample.local_usage_bytes.value_or(0) + memory.CurrentUsage;
                                sample.local_budget_bytes = sample.local_budget_bytes.value_or(0) + memory.Budget;
                            }
                        }
                        sample.sample_sequence = ++sequence;
                        std::unique_lock lock(mutex_);
                        if (stopping_) return;
                        snapshot_ = sample;
                        if (wake_.wait_for(lock, std::chrono::milliseconds(500), [this] { return stopping_; })) return;
                    }
                }
                catch (...) { std::lock_guard lock(mutex_); snapshot_ = {}; }
            }
            mutable std::mutex mutex_;
            std::condition_variable wake_;
            GpuStats snapshot_;
            bool stopping_ = false;
            std::thread worker_;
        };
    }
    std::unique_ptr<GpuStatsSampler> CreateWindowsGpuStatsSampler()
    { return std::make_unique<WindowsGpuStatsSampler>(); }
}

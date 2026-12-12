#ifndef KPENGINE_RUNTIME_SCREENSHOT_SERVICE_H
#define KPENGINE_RUNTIME_SCREENSHOT_SERVICE_H

#include <cstdint>
#include <functional>
#include <string>

#include "render/render_capture_service.h"

namespace kpengine::runtime
{
    struct ScreenshotRequest
    {
        render::CaptureRequest capture;
        // Empty selects a UTC-named output under save/screenshots/. Explicit
        // paths are restricted to save/screenshots/validation/.
        std::string output_path;
        // Downsamples only the exported image; zero preserves capture size.
        uint32_t max_dimension = 0;
    };

    enum class ScreenshotResultStatus : uint8_t
    {
        Exported,
        InvalidOutputPath,
        InvalidDimensions,
        CaptureRejected,
        CaptureUnavailable,
        CaptureCancelled,
        CaptureFailed,
        WriteFailed,
    };

    struct ScreenshotResult
    {
        ScreenshotResultStatus status = ScreenshotResultStatus::WriteFailed;
        std::string output_path;
        std::string diagnostic;
        uint64_t frame_number = 0;
        uint64_t submission_serial = 0;

        bool IsSuccess() const { return status == ScreenshotResultStatus::Exported; }
    };

    using ScreenshotCallback = std::function<void(ScreenshotResult)>;

    // Runtime owns output-path policy and export completion. The Render service
    // remains responsible only for producing an owned CPU image.
    class RuntimeScreenshotService
    {
    public:
        using CaptureServiceResolver =
            std::function<render::IRenderCaptureService *()>;

        explicit RuntimeScreenshotService(CaptureServiceResolver capture_service_resolver);
        explicit RuntimeScreenshotService(render::IRenderCaptureService &capture_service);

        // A non-empty callback receives exactly one final result. This returns
        // false only for an empty callback; a Render rejection is reported by
        // that callback as CaptureRejected.
        bool RequestScreenshot(ScreenshotRequest request, ScreenshotCallback on_completed);

    private:
        CaptureServiceResolver capture_service_resolver_;
    };
}

#endif

#include "screenshot/screenshot_command_provider.h"

#include <string>
#include <utility>

#include "screenshot/runtime_screenshot_service.h"

namespace kpengine::runtime
{

    namespace
    {
        const char *ToString(const ScreenshotResultStatus status)
        {
            switch (status)
            {
            case ScreenshotResultStatus::Exported:
                return "exported";
            case ScreenshotResultStatus::InvalidOutputPath:
                return "invalid_output_path";
            case ScreenshotResultStatus::InvalidDimensions:
                return "invalid_dimensions";
            case ScreenshotResultStatus::CaptureRejected:
                return "capture_rejected";
            case ScreenshotResultStatus::CaptureUnavailable:
                return "capture_unavailable";
            case ScreenshotResultStatus::CaptureCancelled:
                return "capture_cancelled";
            case ScreenshotResultStatus::CaptureFailed:
                return "capture_failed";
            case ScreenshotResultStatus::WriteFailed:
                return "write_failed";
            }
            return "unknown";
        }

        command::CommandStatus ToCommandStatus(const ScreenshotResultStatus status)
        {
            if (status == ScreenshotResultStatus::Exported)
            {
                return command::CommandStatus::Success;
            }
            if (status == ScreenshotResultStatus::InvalidOutputPath ||
                status == ScreenshotResultStatus::InvalidDimensions)
            {
                return command::CommandStatus::InvalidArguments;
            }
            return command::CommandStatus::Failed;
        }

        command::CommandResult MakeResult(ScreenshotResult result, const uint64_t request_id)
        {
            const std::string status = ToString(result.status);
            command::CommandResult command_result{
                ToCommandStatus(result.status),
                result.IsSuccess() ? "Screenshot exported" : result.diagnostic,
                request_id,
                {{"status", status},
                 {"success", result.IsSuccess()},
                 {"output_path", result.output_path},
                 {"render_frame_number", result.frame_number},
                 {"submission_serial", result.submission_serial},
                 {"diagnostic", result.diagnostic}}};
            return command_result;
        }

        command::CommandResult SubmitScreenshot(
            render::CaptureView view, const command::CommandCall &call,
            const command::CommandContext &context, const ScreenshotServiceResolver &resolve)
        {
            if (!context.complete)
                return {command::CommandStatus::Failed,
                        "Screenshot command requires deferred completion", context.request_id, {}};
            ScreenshotRequest request{};
            request.capture.view = view;
            if (const auto delay = call.arguments.find("delay_frames"); delay != call.arguments.end())
            {
                const uint64_t value = std::get<uint64_t>(delay->second);
                if (value > 120)
                    return {command::CommandStatus::InvalidArguments,
                            "delay_frames must be at most 120", context.request_id, {}};
                request.capture.delay_frames = static_cast<uint32_t>(value);
            }
            if (const auto path = call.arguments.find("path"); path != call.arguments.end())
                request.output_path = std::get<std::string>(path->second);
            if (const auto size = call.arguments.find("max_dimension"); size != call.arguments.end())
            {
                const uint64_t value = std::get<uint64_t>(size->second);
                if (value == 0 || value > 8192)
                    return {command::CommandStatus::InvalidArguments,
                            "max_dimension must be between 1 and 8192", context.request_id, {}};
                request.max_dimension = static_cast<uint32_t>(value);
            }
            RuntimeScreenshotService *service = resolve();
            if (service == nullptr)
                return {command::CommandStatus::Failed,
                        "Screenshot service is not initialized", context.request_id, {}};
            const bool accepted = service->RequestScreenshot(
                std::move(request),
                [complete = context.complete, request_id = context.request_id](ScreenshotResult result)
                {
                    complete(MakeResult(std::move(result), request_id));
                });
            if (!accepted)
                return {command::CommandStatus::Failed,
                        "Screenshot service rejected the request callback", context.request_id, {}};
            return {command::CommandStatus::Pending, "Screenshot capture submitted",
                    context.request_id, {{"status", std::string{"pending"}}, {"success", false}}};
        }
    }

    render::RenderScreenshotSubmit MakeRenderScreenshotSubmit(
        ScreenshotServiceResolver resolve)
    {
        if (!resolve) return {};
        return [resolve = std::move(resolve)](render::CaptureView view,
            const command::CommandCall &call, const command::CommandContext &context)
        {
            return SubmitScreenshot(view, call, context, resolve);
        };
    }

    render::RenderScreenshotSubmit MakeRenderScreenshotSubmit(
        std::shared_ptr<RuntimeScreenshotService> service)
    {
        if (!service) return {};
        return MakeRenderScreenshotSubmit([service = std::move(service)] { return service.get(); });
    }

    command::CommandHandler MakeWindowScreenshotSubmit(ScreenshotServiceResolver resolve)
    {
        if (!resolve) return {};
        return [resolve = std::move(resolve)](const command::CommandCall &call,
                                             const command::CommandContext &context)
        {
            return SubmitScreenshot(render::CaptureView::EngineWindow, call, context, resolve);
        };
    }
}

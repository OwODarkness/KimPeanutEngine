#include "signal_lab_host.h"

#include "signal_lab_editor.h"
#include "signal_scope_session.h"
#include "signal_lab_commands.commands.h"
#include "runtime/asset/asset_manager.h"
#include "runtime/asset/level.h"
#include "runtime/core/config/path.h"
#include "runtime/engine.h"
#include "runtime/runtime_global_context.h"

#include <numbers>
#include <utility>

namespace kpengine::signal
{
    namespace command_specs = runtime::command::generated::engine_module_signal_tools_signal_lab_commands_commands;
    SignalLabHost::SignalLabHost() = default;

    SignalLabHost::~SignalLabHost()
    {
        Shutdown();
    }

    bool SignalLabHost::Initialize(runtime::Engine &engine, std::string &diagnostic)
    {
        diagnostic.clear();
        if (engine.GetApplicationMode() != "signal-lab")
        {
            diagnostic = "SignalLabHost can only initialize in signal-lab mode";
            return false;
        }
        scope_session_ = std::make_shared<SignalScopeSession>();
        runtime::global_runtime_context.InitializeSceneServices();
        const asset::AssetID error_material = asset::AssetManager::GetInstance().LoadSync(
            GetAssetDirectory() + asset::kEngineErrorMaterialAssetPath);
        if (!error_material.IsValid())
        {
            diagnostic = "Signal Lab could not load the Runtime error material root";
            return false;
        }
        render_asset_roots_ = {error_material};
        initialized_ = true;
        return true;
    }

    bool SignalLabHost::InitializePresentation(runtime::Engine &engine,
                                              std::string &diagnostic)
    {
        if (!initialized_)
        {
            diagnostic = "Signal Lab host is not initialized";
            return false;
        }
        editor_ = std::make_unique<SignalLabEditor>();
        if (!editor_->Initialize(engine, scope_session_, diagnostic))
        {
            editor_.reset();
            return false;
        }
        return true;
    }

    bool SignalLabHost::Tick(const float delta_time, std::string &diagnostic)
    {
        diagnostic.clear();
        if (!initialized_)
        {
            diagnostic = "Signal Lab host is not initialized";
            return false;
        }
        return scope_session_ != nullptr && scope_session_->Tick(delta_time, diagnostic);
    }

    bool SignalLabHost::RecordFrame(std::string &diagnostic)
    {
        diagnostic.clear();
        return initialized_;
    }

    bool SignalLabHost::RenderPresentation(std::string &diagnostic)
    {
        if (editor_ == nullptr)
        {
            diagnostic = "Signal Lab presentation is unavailable";
            return false;
        }
        return editor_->Render(diagnostic);
    }

    bool SignalLabHost::RegisterHostCommands(runtime::command::CommandRegistry &registry,
                                             std::string &diagnostic)
    {
        using namespace runtime::command;
        diagnostic.clear();
        if (scope_session_ == nullptr)
        {
            diagnostic = "Signal Lab acquisition session is unavailable";
            return false;
        }
        const auto install = [this, &diagnostic, &registry](CommandDesc descriptor)
        {
            auto result = registry.Register(std::move(descriptor));
            if (!result.IsSuccess())
            {
                diagnostic = result.diagnostic;
                return false;
            }
            command_registrations_.push_back(std::move(result.registration));
            return true;
        };
        const auto register_action = [&](CommandDesc descriptor,
            std::function<bool(std::string &)> operation)
        {
            descriptor.handler = [operation](const CommandCall &, const CommandContext &context)
                {
                    std::string message;
                    const bool succeeded = operation(message);
                    return CommandResult{succeeded ? CommandStatus::Success
                                                   : CommandStatus::Failed,
                        succeeded ? "Signal command completed" : message,
                        context.request_id, {}};
                };
            return install(std::move(descriptor));
        };
        if (!register_action(command_specs::Bind_SignalRun({}),
                [this](std::string &)
                { scope_session_->Run(); return true; }) ||
            !register_action(command_specs::Bind_SignalPause({}),
                [this](std::string &)
                { scope_session_->Pause(); return true; }) ||
            !register_action(command_specs::Bind_SignalReset({}),
                [this](std::string &message)
                { return scope_session_->Reset(message); }) ||
            !register_action(command_specs::Bind_SignalStep({}),
                [this](std::string &message)
                { return scope_session_->Step(message); }) ||
            !register_action(command_specs::Bind_SignalArm({}),
                [this](std::string &message)
                { return scope_session_->Arm(message); }))
        {
            return false;
        }

        CommandDesc configure = command_specs::Bind_SignalConfigure(
            [this](const CommandCall &call, const CommandContext &context)
        {
            SignalGeneratorConfig source;
            const std::string &waveform = std::get<std::string>(call.arguments.at("waveform"));
            source.kind = waveform == "cosine" ? SignalKind::Cosine
                : waveform == "square" ? SignalKind::Square
                : waveform == "constant" ? SignalKind::Constant : SignalKind::Sine;
            source.sample_rate_hz = std::get<double>(call.arguments.at("sample_rate_hz"));
            source.frequency_hz = std::get<double>(call.arguments.at("frequency_hz"));
            source.amplitude = std::get<double>(call.arguments.at("amplitude"));
            source.phase_radians = std::get<double>(call.arguments.at("phase_degrees")) *
                                   (std::numbers::pi_v<double> / 180.0);
            source.offset = std::get<double>(call.arguments.at("offset"));
            if (const auto harmonic = call.arguments.find("harmonic_distortion");
                harmonic != call.arguments.end())
            {
                source.harmonic_distortion = std::get<double>(harmonic->second);
            }
            if (const auto noise = call.arguments.find("noise_rms");
                noise != call.arguments.end())
            {
                source.noise_rms = std::get<double>(noise->second);
            }
            if (const auto seed = call.arguments.find("seed"); seed != call.arguments.end())
            {
                source.seed = std::get<std::uint64_t>(seed->second);
            }
            if (source.kind == SignalKind::Constant)
            {
                source.constant_value = source.offset + source.amplitude;
                source.offset = 0.0;
            }
            source.unit = SampleUnit::Volt;
            std::string message;
            const bool succeeded = scope_session_->SetSource(source, message);
            if (succeeded)
            {
                scope_session_->Run();
            }
            return CommandResult{succeeded ? CommandStatus::Success : CommandStatus::Failed,
                succeeded ? "Signal source configured" : message,
                context.request_id, {}};
        });
        if (!install(std::move(configure)))
        {
            return false;
        }

        CommandDesc status = command_specs::Bind_SignalStatus(
            [this](const CommandCall &, const CommandContext &context)
        {
            const auto snapshot = scope_session_->Snapshot();
            if (snapshot == nullptr)
            {
                return CommandResult{CommandStatus::Failed, "Signal snapshot is unavailable",
                                     context.request_id, {}};
            }
            const std::string transport = snapshot->transport == ScopeTransport::Running
                ? "running" : snapshot->transport == ScopeTransport::Paused ? "paused" : "stopped";
            return CommandResult{CommandStatus::Success, snapshot->state_label,
                context.request_id,
                {{"transport", transport},
                 {"sample_position", snapshot->sample_position},
                 {"epoch", snapshot->epoch},
                 {"capture_id", snapshot->capture_id},
                 {"has_capture", snapshot->capture != nullptr},
                 {"stale", snapshot->stale},
                 {"triggered", snapshot->trigger_sample.has_value()},
                 {"trigger_sample", snapshot->trigger_sample.value_or(0)},
                 {"sample_rate_hz", snapshot->source.sample_rate_hz},
                 {"harmonic_distortion", snapshot->source.harmonic_distortion},
                 {"noise_rms", snapshot->source.noise_rms},
                 {"timebase_ms", snapshot->timebase_ms},
                 {"capture_size", static_cast<std::uint64_t>(snapshot->capture_size)},
                 {"peak_to_peak", snapshot->measurements.peak_to_peak},
                 {"rms", snapshot->measurements.rms},
                 {"frequency_available", snapshot->frequency_available},
                 {"frequency_hz", snapshot->measured_frequency_hz},
                 {"frequency_uncertainty_hz",
                  snapshot->measured_frequency_uncertainty_hz},
                 {"holdoff_samples", snapshot->holdoff_samples}}};
        });
        if (!install(std::move(status)))
        {
            return false;
        }
        diagnostic.clear();
        return true;
    }

    void SignalLabHost::ShutdownRenderThread() noexcept
    {
        if (editor_ != nullptr)
        {
            editor_->Shutdown();
            editor_.reset();
        }
    }

    void SignalLabHost::Shutdown() noexcept
    {
        ShutdownRenderThread();
        command_registrations_.clear();
        render_asset_roots_.clear();
        scope_session_.reset();
        initialized_ = false;
    }
}

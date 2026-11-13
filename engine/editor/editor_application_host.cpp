#include "editor_application_host.h"

#include <stdexcept>
#include <utility>

namespace kpengine::editor
{
    SceneEditorApplicationHost::SceneEditorApplicationHost(
        std::unique_ptr<runtime::IApplicationHost> application_host)
        : application_host_(std::move(application_host))
    {
        if (application_host_ == nullptr)
            throw std::invalid_argument("SceneEditor host adapter requires an application host");
    }

    const char *SceneEditorApplicationHost::Name() const noexcept
    {
        return application_host_->Name();
    }

    bool SceneEditorApplicationHost::Initialize(
        runtime::Engine &engine, std::string &diagnostic)
    {
        return application_host_->Initialize(engine, diagnostic);
    }

    bool SceneEditorApplicationHost::InitializePresentationServices(
        runtime::Engine &engine, std::string &diagnostic)
    {
        if (!application_host_->InitializePresentationServices(engine, diagnostic))
            return false;
        editor_.Initialize(&engine);
        editor_services_initialized_ = true;
        return true;
    }

    bool SceneEditorApplicationHost::ActivatePresentation(std::string &diagnostic)
    {
        if (!application_host_->ActivatePresentation(diagnostic))
            return false;
        editor_.ActivateWorkspace();
        return true;
    }

    bool SceneEditorApplicationHost::PromotePresentation(std::string &diagnostic)
    {
        if (!application_host_->PromotePresentation(diagnostic))
            return false;
        editor_.PromoteEditorWorkspace();
        return true;
    }

    void SceneEditorApplicationHost::BeginPresentationClosing() noexcept
    {
        application_host_->BeginPresentationClosing();
        if (editor_services_initialized_)
        {
            try
            {
                editor_.BeginClosing();
            }
            catch (...)
            {
            }
        }
    }

    bool SceneEditorApplicationHost::InitializePresentation(
        runtime::Engine &engine, std::string &diagnostic)
    {
        if (!application_host_->InitializePresentation(engine, diagnostic))
            return false;
        if (!editor_services_initialized_)
        {
            diagnostic = "SceneEditor presentation services were not initialized";
            return false;
        }
        editor_.InitEditorUI();
        editor_ui_initialized_ = true;
        return true;
    }

    bool SceneEditorApplicationHost::Tick(
        const float delta_time, std::string &diagnostic)
    {
        return application_host_->Tick(delta_time, diagnostic);
    }

    bool SceneEditorApplicationHost::RecordFrame(std::string &diagnostic)
    {
        return application_host_->RecordFrame(diagnostic);
    }

    bool SceneEditorApplicationHost::RenderPresentation(std::string &diagnostic)
    {
        if (!application_host_->RenderPresentation(diagnostic))
            return false;
        if (editor_ui_initialized_)
            editor_.TickPresentation();
        return true;
    }

    bool SceneEditorApplicationHost::ShouldClose() const noexcept
    {
        return application_host_->ShouldClose();
    }

    WindowSystem *SceneEditorApplicationHost::GetHostWindow() noexcept
    {
        return application_host_->GetHostWindow();
    }

    bool SceneEditorApplicationHost::RegisterHostCommands(
        runtime::command::CommandRegistry &registry, std::string &diagnostic)
    {
        return application_host_->RegisterHostCommands(registry, diagnostic);
    }

    std::vector<asset::AssetID> SceneEditorApplicationHost::GetRenderAssetRoots() const
    {
        return application_host_->GetRenderAssetRoots();
    }

    std::optional<render::EnvironmentSourceDesc>
    SceneEditorApplicationHost::GetRenderEnvironmentSource() const
    {
        return application_host_->GetRenderEnvironmentSource();
    }

    void SceneEditorApplicationHost::ShutdownRenderThread() noexcept
    {
        if (editor_ui_initialized_)
        {
            try
            {
                editor_.CloseUI();
            }
            catch (...)
            {
            }
            editor_ui_initialized_ = false;
        }
        application_host_->ShutdownRenderThread();
    }

    void SceneEditorApplicationHost::Shutdown() noexcept
    {
        if (editor_services_initialized_)
        {
            try
            {
                editor_.Clear();
            }
            catch (...)
            {
            }
            editor_services_initialized_ = false;
            editor_ui_initialized_ = false;
        }
        application_host_->Shutdown();
    }
}

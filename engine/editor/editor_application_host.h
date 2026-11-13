#ifndef KPENGINE_EDITOR_APPLICATION_HOST_H
#define KPENGINE_EDITOR_APPLICATION_HOST_H

#include <memory>
#include <string>
#include <vector>

#include "editor/editor.h"
#include "runtime/host/application_host.h"

namespace kpengine::editor
{
    // Executable composition adapter: Runtime drives the neutral application
    // host lifecycle while this owner connects it to SceneEditor presentation.
    class SceneEditorApplicationHost final : public runtime::IApplicationHost
    {
    public:
        explicit SceneEditorApplicationHost(
            std::unique_ptr<runtime::IApplicationHost> application_host);

        const char *Name() const noexcept override;
        bool Initialize(runtime::Engine &engine, std::string &diagnostic) override;
        bool InitializePresentationServices(runtime::Engine &engine,
                                             std::string &diagnostic) override;
        bool ActivatePresentation(std::string &diagnostic) override;
        bool PromotePresentation(std::string &diagnostic) override;
        void BeginPresentationClosing() noexcept override;
        bool InitializePresentation(runtime::Engine &engine,
                                   std::string &diagnostic) override;
        bool Tick(float delta_time, std::string &diagnostic) override;
        bool RecordFrame(std::string &diagnostic) override;
        bool RenderPresentation(std::string &diagnostic) override;
        bool ShouldClose() const noexcept override;
        WindowSystem *GetHostWindow() noexcept override;
        bool RegisterHostCommands(runtime::command::CommandRegistry &registry,
                                  std::string &diagnostic) override;
        std::vector<asset::AssetID> GetRenderAssetRoots() const override;
        std::optional<render::EnvironmentSourceDesc>
        GetRenderEnvironmentSource() const override;
        void ShutdownRenderThread() noexcept override;
        void Shutdown() noexcept override;

    private:
        std::unique_ptr<runtime::IApplicationHost> application_host_;
        Editor editor_;
        bool editor_services_initialized_ = false;
        bool editor_ui_initialized_ = false;
    };
}

#endif // KPENGINE_EDITOR_APPLICATION_HOST_H

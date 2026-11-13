#include <memory>
#include <string>

#include <gtest/gtest.h>

#include "editor/editor_application_host.h"
#include "runtime/engine.h"

namespace
{
    class HostProbe final : public kpengine::runtime::IApplicationHost
    {
    public:
        const char *Name() const noexcept override { return "probe"; }
        bool Initialize(kpengine::runtime::Engine &, std::string &diagnostic) override
        {
            diagnostic.clear();
            initialized = true;
            return true;
        }
        bool Tick(float, std::string &diagnostic) override
        {
            diagnostic.clear();
            return initialized;
        }
        bool RecordFrame(std::string &diagnostic) override
        {
            diagnostic.clear();
            return initialized;
        }
        void Shutdown() noexcept override { shutdown = true; }

        bool initialized = false;
        bool shutdown = false;
    };
}

TEST(SceneEditorApplicationHost, OwnsEditorAndPreservesWrappedHostLifecycle)
{
    auto host_probe = std::make_unique<HostProbe>();
    HostProbe *const host = host_probe.get();
    kpengine::editor::SceneEditorApplicationHost composed{std::move(host_probe)};
    kpengine::runtime::Engine engine;
    std::string diagnostic;

    ASSERT_STREQ(composed.Name(), "probe");
    ASSERT_TRUE(composed.Initialize(engine, diagnostic)) << diagnostic;
    ASSERT_TRUE(composed.InitializePresentationServices(engine, diagnostic)) << diagnostic;
    EXPECT_TRUE(composed.Tick(1.0f / 60.0f, diagnostic)) << diagnostic;
    EXPECT_TRUE(composed.RecordFrame(diagnostic)) << diagnostic;

    composed.Shutdown();
    EXPECT_TRUE(host->shutdown);
}

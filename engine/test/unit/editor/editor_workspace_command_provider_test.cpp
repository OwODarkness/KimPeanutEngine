#include "editor/ui/editor_workspace_command_provider.h"

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
    using namespace kpengine::editor;
    using namespace kpengine::runtime::command;

    struct Queue final
    {
        bool accepting = true;
        std::vector<EditorWorkspaceCommandRequest> requests;

        bool Enqueue(EditorWorkspaceCommandRequest request)
        {
            if (!accepting) return false;
            requests.push_back(std::move(request));
            return true;
        }
    };
}

TEST(EditorWorkspaceCommandProviderTest, RegistersCommandsAndReleasesThemWithTheOwner)
{
    CommandRegistry registry;
    Queue queue;
    {
        auto registration = RegisterEditorWorkspaceCommands(registry,
            [&queue](EditorWorkspaceCommandRequest request)
            { return queue.Enqueue(std::move(request)); });
        ASSERT_TRUE(registration.succeeded) << registration.diagnostic;
        EXPECT_TRUE(registry.Find("editor.workspace.query").has_value());
        EXPECT_TRUE(registry.Find("editor.workspace.split.set").has_value());
        EXPECT_TRUE(registry.Find("editor.workspace.lock.set").has_value());
        EXPECT_TRUE(registry.Find("editor.workspace.panel.move").has_value());
        EXPECT_TRUE(registry.Find("editor.workspace.reset").has_value());
        EXPECT_TRUE(registry.Find("editor.viewport.fullscreen").has_value());
    }
    EXPECT_FALSE(registry.Find("editor.workspace.query").has_value());
    EXPECT_FALSE(registry.Find("editor.viewport.fullscreen").has_value());
}

TEST(EditorWorkspaceCommandProviderTest, FullscreenQueuesExplicitEnableAndRestore)
{
    CommandRegistry registry;
    Queue queue;
    auto registration = RegisterEditorWorkspaceCommands(registry,
        [&queue](EditorWorkspaceCommandRequest request)
        { return queue.Enqueue(std::move(request)); });
    ASSERT_TRUE(registration.succeeded) << registration.diagnostic;

    for (const bool enabled : {true, false})
    {
        const CommandResult pending = registry.Execute(
            CommandCall{"editor.viewport.fullscreen", {{"enabled", enabled}}},
            CommandContext{CommandOrigin::Agent, CommandThread::Immediate,
                           CommandCapability::Mutating});
        ASSERT_EQ(pending.status, CommandStatus::Pending);
        ASSERT_EQ(registry.PumpGameThread(), 1u);
        ASSERT_EQ(queue.requests.size(), 1u);
        const auto &request = queue.requests.front();
        EXPECT_EQ(request.kind, EditorWorkspaceCommandKind::SetFullscreen);
        EXPECT_EQ(request.fullscreen, enabled);
        ASSERT_TRUE(request.completion);
        request.completion({CommandStatus::Success, "Viewport updated", 0, {}});
        const auto completed = registry.TakeCompletion(pending.request_id);
        ASSERT_TRUE(completed.has_value());
        EXPECT_EQ(completed->status, CommandStatus::Success);
        queue.requests.clear();
    }
}

TEST(EditorWorkspaceCommandProviderTest, FullscreenRequiresBooleanAndMutationPermission)
{
    CommandRegistry registry;
    Queue queue;
    auto registration = RegisterEditorWorkspaceCommands(registry,
        [&queue](EditorWorkspaceCommandRequest request)
        { return queue.Enqueue(std::move(request)); });
    ASSERT_TRUE(registration.succeeded) << registration.diagnostic;

    const CommandContext context{CommandOrigin::Agent, CommandThread::Immediate,
                                 CommandCapability::Mutating};
    EXPECT_EQ(registry.Execute(CommandCall{"editor.viewport.fullscreen", {}}, context).status,
              CommandStatus::InvalidArguments);
    EXPECT_EQ(registry.Execute(CommandCall{"editor.viewport.fullscreen",
                  {{"enabled", std::string{"true"}}}}, context).status,
              CommandStatus::InvalidArguments);
    EXPECT_EQ(registry.Execute(CommandCall{"editor.viewport.fullscreen", {{"enabled", true}}},
                  CommandContext{CommandOrigin::Agent, CommandThread::Immediate,
                                 CommandCapability::None}).status,
              CommandStatus::Denied);
    EXPECT_EQ(registry.PumpGameThread(), 0u);
    EXPECT_TRUE(queue.requests.empty());
}

TEST(EditorWorkspaceCommandProviderTest, DeferredCommandQueuesAndCompletesOnce)
{
    CommandRegistry registry;
    Queue queue;
    auto registration = RegisterEditorWorkspaceCommands(registry,
        [&queue](EditorWorkspaceCommandRequest request)
        { return queue.Enqueue(std::move(request)); });
    ASSERT_TRUE(registration.succeeded);

    const CommandResult pending = registry.Execute(
        CommandCall{"editor.workspace.split.set",
            {{"id", std::string{"workspace.root"}}, {"fraction", 0.6}}},
        CommandContext{CommandOrigin::Agent, CommandThread::Immediate,
                       CommandCapability::Mutating});
    ASSERT_EQ(pending.status, CommandStatus::Pending);
    ASSERT_NE(pending.request_id, 0u);
    EXPECT_EQ(registry.PumpGameThread(), 1u);
    ASSERT_EQ(queue.requests.size(), 1u);
    EXPECT_EQ(queue.requests.front().kind, EditorWorkspaceCommandKind::SetSplit);
    EXPECT_EQ(queue.requests.front().id, "workspace.root");
    EXPECT_DOUBLE_EQ(queue.requests.front().fraction, 0.6);

    queue.requests.front().completion(
        {CommandStatus::Success, "Workspace split saved", 0, {}});
    const std::optional<CommandResult> completed = registry.TakeCompletion(pending.request_id);
    ASSERT_TRUE(completed.has_value());
    EXPECT_EQ(completed->status, CommandStatus::Success);
    EXPECT_FALSE(registry.TakeCompletion(pending.request_id).has_value());
}

TEST(EditorWorkspaceCommandProviderTest, RejectsWorkWhenTheOwnerQueueIsClosing)
{
    CommandRegistry registry;
    Queue queue;
    auto registration = RegisterEditorWorkspaceCommands(registry,
        [&queue](EditorWorkspaceCommandRequest request)
        { return queue.Enqueue(std::move(request)); });
    ASSERT_TRUE(registration.succeeded);
    queue.accepting = false;

    const CommandResult pending = registry.Execute(
        CommandCall{"editor.workspace.save", {}},
        CommandContext{CommandOrigin::Agent, CommandThread::Immediate,
                       CommandCapability::Mutating});
    ASSERT_EQ(pending.status, CommandStatus::Pending);
    ASSERT_EQ(registry.PumpGameThread(), 1u);
    const std::optional<CommandResult> result = registry.TakeCompletion(pending.request_id);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->status, CommandStatus::Failed);
    EXPECT_TRUE(queue.requests.empty());
}

TEST(EditorWorkspaceCommandProviderTest, InvalidSplitDoesNotReachTheWorkspaceQueue)
{
    CommandRegistry registry;
    Queue queue;
    auto registration = RegisterEditorWorkspaceCommands(registry,
        [&queue](EditorWorkspaceCommandRequest request)
        { return queue.Enqueue(std::move(request)); });
    ASSERT_TRUE(registration.succeeded);

    const CommandResult pending = registry.Execute(
        CommandCall{"editor.workspace.split.set",
            {{"id", std::string{"workspace.root"}}, {"fraction", 1.5}}},
        CommandContext{CommandOrigin::Agent, CommandThread::Immediate,
                       CommandCapability::Mutating});
    ASSERT_EQ(pending.status, CommandStatus::Pending);
    ASSERT_EQ(registry.PumpGameThread(), 1u);
    const std::optional<CommandResult> result = registry.TakeCompletion(pending.request_id);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->status, CommandStatus::InvalidArguments);
    EXPECT_TRUE(queue.requests.empty());
}

TEST(EditorWorkspaceCommandProviderTest, MovePanelAcceptsFeatureOwnedRegionIds)
{
    CommandRegistry registry;
    Queue queue;
    auto registration = RegisterEditorWorkspaceCommands(registry,
        [&queue](EditorWorkspaceCommandRequest request)
        { return queue.Enqueue(std::move(request)); });
    ASSERT_TRUE(registration.succeeded);

    const CommandResult pending = registry.Execute(
        CommandCall{"editor.workspace.panel.move",
            {{"id", std::string{"audio.waveform"}},
             {"location", std::string{"audio.preview"}}}},
        CommandContext{CommandOrigin::Agent, CommandThread::Immediate,
                       CommandCapability::Mutating});
    ASSERT_EQ(pending.status, CommandStatus::Pending);
    ASSERT_EQ(registry.PumpGameThread(), 1u);
    ASSERT_EQ(queue.requests.size(), 1U);
    EXPECT_EQ(queue.requests.front().kind, EditorWorkspaceCommandKind::MovePanel);
    EXPECT_EQ(queue.requests.front().id, "audio.waveform");
    EXPECT_EQ(queue.requests.front().location, "audio.preview");
}

TEST(EditorWorkspaceCommandProviderTest, SetLockAcceptsFeatureOwnedRegionIds)
{
    CommandRegistry registry;
    Queue queue;
    auto registration = RegisterEditorWorkspaceCommands(registry,
        [&queue](EditorWorkspaceCommandRequest request)
        { return queue.Enqueue(std::move(request)); });
    ASSERT_TRUE(registration.succeeded);

    const CommandResult pending = registry.Execute(
        CommandCall{"editor.workspace.lock.set",
            {{"id", std::string{"audio.preview"}}, {"locked", true}}},
        CommandContext{CommandOrigin::Agent, CommandThread::Immediate,
                       CommandCapability::Mutating});
    ASSERT_EQ(pending.status, CommandStatus::Pending);
    ASSERT_EQ(registry.PumpGameThread(), 1u);
    ASSERT_EQ(queue.requests.size(), 1U);
    EXPECT_EQ(queue.requests.front().kind, EditorWorkspaceCommandKind::SetLock);
    EXPECT_EQ(queue.requests.front().id, "audio.preview");
    EXPECT_TRUE(queue.requests.front().locked);
}

TEST(EditorWorkspaceCommandProviderTest, InvalidLockRequestDoesNotReachTheWorkspaceQueue)
{
    CommandRegistry registry;
    Queue queue;
    auto registration = RegisterEditorWorkspaceCommands(registry,
        [&queue](EditorWorkspaceCommandRequest request)
        { return queue.Enqueue(std::move(request)); });
    ASSERT_TRUE(registration.succeeded);

    const CommandResult result = registry.Execute(
        CommandCall{"editor.workspace.lock.set",
            {{"id", std::string{"audio.preview"}}, {"locked", std::string{"true"}}}},
        CommandContext{CommandOrigin::Agent, CommandThread::Immediate,
                       CommandCapability::Mutating});
    EXPECT_EQ(result.status, CommandStatus::InvalidArguments);
    EXPECT_TRUE(queue.requests.empty());
}

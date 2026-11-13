#include "editor/scene/scene_editor_workspace.h"
#include "editor/scene/scene_editor_diagnostics.h"
#include "editor/workspace/editor_workspace.h"

#include <gtest/gtest.h>

using kpengine::editor::EditorWorkspaceModel;
using kpengine::editor::WorkspaceAxis;
using kpengine::editor::WorkspaceRect;
using kpengine::editor::EditorWorkspace;
using kpengine::editor::scene::SceneEditorDiagnostics;
using kpengine::editor::scene::MakeSceneEditorWorkspacePreset;

TEST(SceneEditorWorkspacePresetTest, PreservesStableRegionsAndSplitterKeys)
{
    EditorWorkspaceModel model{MakeSceneEditorWorkspacePreset()};

    ASSERT_EQ(model.Preset().regions.size(), 7u);
    ASSERT_EQ(model.Preset().splits.size(), 6u);
    EXPECT_EQ(model.Preset().splits[0].id, "right_column");
    EXPECT_EQ(model.Preset().splits[1].id, "tool_row");
    EXPECT_EQ(model.Preset().splits[2].id, "left_column");
    EXPECT_EQ(model.Preset().splits[3].id, "outliner");
    EXPECT_EQ(model.Preset().splits[4].id, "camera");
    EXPECT_EQ(model.Preset().splits[5].id, "debug");
}

TEST(SceneEditorWorkspacePresetTest, ResolvesTheSceneEditorTreeWithoutTheProfileFooter)
{
    EditorWorkspaceModel model{MakeSceneEditorWorkspacePreset()};
    model.Resolve({0.0f, 0.0f, 1280.0f, 720.0f});

    const WorkspaceRect *const viewport = model.RegionBounds("viewport");
    const WorkspaceRect *const tools = model.RegionBounds("tool_row");
    const WorkspaceRect *const camera = model.RegionBounds("camera_settings");
    const WorkspaceRect *const profiler = model.RegionBounds("gpu_profiler");
    ASSERT_NE(viewport, nullptr);
    ASSERT_NE(tools, nullptr);
    ASSERT_NE(camera, nullptr);
    ASSERT_NE(profiler, nullptr);
    EXPECT_FLOAT_EQ(viewport->x, 1280.0f * 0.80f * (0.22f / 0.80f));
    EXPECT_EQ(tools->y + tools->height, 720.0f);
    EXPECT_EQ(camera->x + camera->width, 1280.0f);
    EXPECT_EQ(profiler->x, camera->x);
    EXPECT_EQ(profiler->y + profiler->height, 720.0f);
    EXPECT_EQ(model.Preset().splits[0].axis, WorkspaceAxis::Horizontal);
}

TEST(SceneEditorWorkspacePresetTest, SceneOwnerRegistersRenderDiagnosticsWithVisibilityUpdates)
{
    EditorWorkspace workspace{MakeSceneEditorWorkspacePreset(), "scene_editor"};
    SceneEditorDiagnostics diagnostics{nullptr};

    ASSERT_TRUE(diagnostics.RegisterPanels(workspace, {}, {}));
    const auto *const debug = workspace.Model().FindPanel("debug_viewer");
    const auto *const profiler = workspace.Model().FindPanel("gpu_profiler");
    ASSERT_NE(debug, nullptr);
    ASSERT_NE(profiler, nullptr);
    EXPECT_EQ(debug->region, "debug_viewer");
    EXPECT_EQ(profiler->region, "gpu_profiler");
    EXPECT_TRUE(debug->open);
    EXPECT_TRUE(profiler->open);
}

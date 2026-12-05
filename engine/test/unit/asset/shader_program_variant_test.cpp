#include <filesystem>
#include <algorithm>
#include <fstream>

#include <gtest/gtest.h>

#include "asset/asset_manager.h"
#include "asset/shader_program.h"

TEST(ShaderProgramVariantTest, GathersOnlyTheRequestedVariant)
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "kpengine_shader_variants.shader";
    std::ofstream file(path);
    ASSERT_TRUE(file.is_open());
    file << R"({
        "version": 1,
        "variants": [
            {"name": "bound", "defines": ["KP_USE_BINDLESS 0"]},
            {"name": "bindless", "defines": ["KP_USE_BINDLESS 1"]},
            {"name": "instanced", "defines": ["KP_SCENE_INSTANCING 1"]},
            {"name": "diffuse_inputs", "defines": ["KP_GI_INPUTS 1"]},
            {"name": "ssgi_filter", "defines": ["KP_SSGI_TRACE 0"]}
        ],
        "shaders": [
            {"stage": "vertex", "format": "glsl", "file": "test.vert", "entry": "main"},
            {"stage": "fragment", "format": "glsl", "file": "test.frag", "entry": "main"}
        ]
    })";
    file.close();

    auto &assets = kpengine::asset::AssetManager::GetInstance();
    const kpengine::asset::AssetID id = assets.LoadSync(path.string());
    const auto program = assets.GetResource<kpengine::asset::ShaderProgramResource>(id);

    ASSERT_NE(program, nullptr);
    const auto bound = program->GatherShaders(kpengine::asset::ShaderProgramVariant::Bound);
    const auto filter = program->GatherShaders(kpengine::asset::ShaderProgramVariant::SsgiFilter);
    ASSERT_EQ(filter.size(), 2u);
    for (const auto &shader : filter)
        EXPECT_EQ(shader->variant, kpengine::asset::ShaderProgramVariant::SsgiFilter);
    const auto bindless = program->GatherShaders(kpengine::asset::ShaderProgramVariant::Bindless);
    ASSERT_EQ(bound.size(), 2u);
    ASSERT_EQ(bindless.size(), 2u);
    const auto instanced = program->GatherShaders(kpengine::asset::ShaderProgramVariant::Instanced);
    ASSERT_EQ(instanced.size(), 2u);
    for (const auto &shader : instanced)
    {
        ASSERT_NE(shader, nullptr);
        EXPECT_EQ(shader->variant, kpengine::asset::ShaderProgramVariant::Instanced);
        EXPECT_NE(shader.get(), bound.front().get());
        EXPECT_NE(std::find(shader->desc.defines.begin(), shader->desc.defines.end(),
                            "KP_SCENE_INSTANCING 1"), shader->desc.defines.end());
    }
    const auto diffuse = program->GatherShaders(kpengine::asset::ShaderProgramVariant::DiffuseInputs);
    ASSERT_EQ(diffuse.size(), 2u);
    for (const auto &shader : diffuse)
    {
        ASSERT_NE(shader, nullptr);
        EXPECT_EQ(shader->variant, kpengine::asset::ShaderProgramVariant::DiffuseInputs);
        EXPECT_NE(shader.get(), bound.front().get());
        EXPECT_NE(std::find(shader->desc.defines.begin(), shader->desc.defines.end(),
                            "KP_GI_INPUTS 1"), shader->desc.defines.end());
    }
    for (const auto &shader : bound)
    {
        ASSERT_NE(shader, nullptr);
        EXPECT_EQ(shader->variant, kpengine::asset::ShaderProgramVariant::Bound);
    }
    for (const auto &shader : bindless)
    {
        ASSERT_NE(shader, nullptr);
        EXPECT_EQ(shader->variant, kpengine::asset::ShaderProgramVariant::Bindless);
    }

    std::error_code error;
    std::filesystem::remove(path, error);
}

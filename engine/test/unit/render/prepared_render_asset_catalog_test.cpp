#include "../../support/production_pipeline_fixture.h"
#include <gtest/gtest.h>

#include <memory>
#include <type_traits>

#include "asset/shader.h"
#include "asset/shader_program.h"
#include "asset/texture.h"
#include "render/prepared_render_asset_catalog.h"
#include "resource/pipeline_processor.h"
#include "resource/shader_defines.h"

namespace
{
    using namespace kpengine;

    render::PreparedRenderAssetCatalogBuild MakeBuild(bool duplicate_record = false,
                                                       bool broken_dependency = false)
    {
        render::PreparedRenderAssetCatalogBuild build;
        build.graphics_api = GraphicsAPIType::GRAPHICS_API_VULKAN;
        const asset::AssetID vertex_id{1, 1, asset::AssetType::KPAT_Shader};
        const asset::AssetID fragment_id{2, 1, asset::AssetType::KPAT_Shader};
        const asset::AssetID program_id{3, 1, asset::AssetType::KPAT_ShaderProgram};
        const asset::AssetID white_id{4, 1, asset::AssetType::KPAT_Texture};
        const asset::AssetID normal_id{5, 1, asset::AssetType::KPAT_Texture};

        auto shader = [](ShaderStage stage)
        {
            auto value = std::make_shared<asset::ShaderResource>();
            value->status = asset::ShaderStatus::Ready;
            value->data = std::make_shared<data::ShaderData>();
            value->data->stage = stage;
            value->data->api = GraphicsAPIType::GRAPHICS_API_VULKAN;
            value->data->byte_code = {1};
            value->desc.stage = stage;
            value->format = ShaderFormat::SHADER_FORMAT_GLSL;
            return value;
        };
        build.records.push_back({vertex_id, shader(ShaderStage::SHADER_STAGE_VERTEX), {}});
        build.records.push_back({fragment_id, shader(ShaderStage::SHADER_STAGE_FRAGMENT), {}});
        auto program = std::make_shared<asset::ShaderProgramResource>();
        program->BindData(ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL,
                          vertex_id);
        program->BindData(ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL,
                          fragment_id);
        build.records.push_back({program_id, program,
                                 {broken_dependency
                                      ? asset::AssetID{99, 1, asset::AssetType::KPAT_Shader}
                                      : vertex_id,
                                  fragment_id}});
        auto texture = []
        {
            auto value = std::make_shared<asset::TextureResource>();
            value->data->width = 1;
            value->data->height = 1;
            value->data->pixels.resize(4, 0);
            return value;
        };
        build.records.push_back({white_id, texture(), {}});
        build.records.push_back({normal_id, texture(), {}});
        for (const auto &requirement : render::GetBuiltInRenderAssetRequirements())
        {
            build.built_ins[static_cast<size_t>(requirement.role)] =
                requirement.expected_type == asset::AssetType::KPAT_Texture
                    ? (requirement.role == render::BuiltInRenderAsset::DefaultWhiteTexture
                           ? white_id
                           : normal_id)
                    : program_id;
        }
        test::AddProductionPipeline(build);
        if (duplicate_record)
        {
            build.records.push_back(build.records.front());
        }
        return build;
    }
}

TEST(PreparedRenderAssetCatalogTest, ValidatesRolesDependenciesAndPinsPayloads)
{
    std::string diagnostic;
    auto catalog = render::PreparedRenderAssetCatalog::Create(MakeBuild(), diagnostic);
    ASSERT_TRUE(catalog.has_value()) << diagnostic;
    const asset::AssetID program_id{3, 1, asset::AssetType::KPAT_ShaderProgram};
    EXPECT_NE(catalog->Get<asset::ShaderProgramResource>(program_id), nullptr);
    EXPECT_EQ(catalog->ResolveDependency(program_id, 0, asset::AssetType::KPAT_Shader).id, 1u);
    EXPECT_EQ(catalog->GetBuiltIn(render::BuiltInRenderAsset::ToneMapProgram), program_id);
}

TEST(PreparedRenderAssetCatalogTest, AcceptsPreparedComputeAndRejectsMixedStagePrograms)
{
    auto build = MakeBuild();
    const asset::AssetID shader_id{6,1,asset::AssetType::KPAT_Shader};
    const asset::AssetID program_id{7,1,asset::AssetType::KPAT_ShaderProgram};
    auto shader = std::make_shared<asset::ShaderResource>();
    shader->desc.stage = ShaderStage::SHADER_STAGE_COMPUTE;
    shader->format = ShaderFormat::SHADER_FORMAT_GLSL;
    shader->status = asset::ShaderStatus::Ready;
    shader->data = std::make_shared<data::ShaderData>();
    shader->data->stage = ShaderStage::SHADER_STAGE_COMPUTE;
    shader->data->api = GraphicsAPIType::GRAPHICS_API_VULKAN;
    shader->data->byte_code = {1};
    auto program = std::make_shared<asset::ShaderProgramResource>();
    program->BindData(ShaderStage::SHADER_STAGE_COMPUTE, ShaderFormat::SHADER_FORMAT_GLSL, shader_id);
    build.records.push_back({shader_id, shader, {}});
    build.records.push_back({program_id, program, {shader_id}});
    std::string diagnostic;
    EXPECT_TRUE(render::PreparedRenderAssetCatalog::Create(build, diagnostic)) << diagnostic;
    for (const auto stage : {ShaderStage::SHADER_STAGE_VERTEX, ShaderStage::SHADER_STAGE_FRAGMENT,
        ShaderStage::SHADER_STAGE_GEOMETRY, ShaderStage::SHADER_STAGE_RAYGEN, ShaderStage::SHADER_STAGE_MISS,
        ShaderStage::SHADER_STAGE_VISIBILITY_MISS, ShaderStage::SHADER_STAGE_CLOSEST_HIT})
    {
        auto mixed = std::make_shared<asset::ShaderProgramResource>();
        mixed->BindData(ShaderStage::SHADER_STAGE_COMPUTE, ShaderFormat::SHADER_FORMAT_GLSL, shader_id);
        mixed->BindData(stage, ShaderFormat::SHADER_FORMAT_GLSL, {1,1,asset::AssetType::KPAT_Shader});
        build.records.back().payload = mixed;
        EXPECT_FALSE(render::PreparedRenderAssetCatalog::Create(build, diagnostic));
    }
}

TEST(PreparedRenderAssetCatalogTest, RejectsDuplicateRecordsAndBrokenDependencies)
{
    std::string diagnostic;
    EXPECT_FALSE(render::PreparedRenderAssetCatalog::Create(
                     MakeBuild(true), diagnostic));
    EXPECT_FALSE(render::PreparedRenderAssetCatalog::Create(
                     MakeBuild(false, true), diagnostic));
}

TEST(PreparedRenderAssetCatalogTest, PreservesEsVersionAndInsertsTargetDefines)
{
    const std::array<std::string, 3> macros{"KP_GRAPHICS_API_WEBGL2", "SLOT=3", "COUNT 4"};
    std::string source = "#version 300 es\r\nvoid main() {}";
    ASSERT_TRUE(resource::PrepareWebGL2Source(source, macros));
    EXPECT_EQ(source, "#version 300 es\r\n#define KP_GRAPHICS_API_WEBGL2 1\n#define SLOT 3\n#define COUNT 4\nvoid main() {}");
    source = "#version 450\nvoid main() {}";
    EXPECT_FALSE(resource::PrepareWebGL2Source(source, macros));
    source = "#version 460\r\n// kp: webgl2\r\nvoid main() {}";
    ASSERT_TRUE(resource::PrepareWebGL2Source(source, macros));
    EXPECT_TRUE(source.starts_with("#version 300 es\r\n#define KP_GRAPHICS_API_WEBGL2 1\n"));
    EXPECT_NE(source.find("kp_load_storage_vec4"), std::string::npos);
    EXPECT_TRUE(source.ends_with("// kp: webgl2\r\nvoid main() {}"));
}

TEST(PreparedRenderAssetCatalogTest, WebGL2RequiresMatchingEsArtifacts)
{
    std::string diagnostic;
    auto build = MakeBuild();
    build.graphics_api = GraphicsAPIType::GRAPHICS_API_WEBGL2;
    EXPECT_FALSE(render::PreparedRenderAssetCatalog::Create(build, diagnostic));
    for (size_t i = 0; i < 2; ++i)
    {
        auto &shader = *std::get<asset::ShaderPtr>(build.records[i].payload)->data;
        shader.api = build.graphics_api;
        shader.byte_code.clear();
        shader.source = "#version 300 es\nvoid main() {}";
    }
    EXPECT_TRUE(render::PreparedRenderAssetCatalog::Create(build, diagnostic)) << diagnostic;
    std::get<asset::ShaderPtr>(build.records[1].payload)->data->source = "#version 450\nvoid main() {}";
    EXPECT_FALSE(render::PreparedRenderAssetCatalog::Create(build, diagnostic));
}

TEST(PreparedRenderAssetCatalogTest, RejectsUnreadyOrMismatchedShaderPrograms)
{
    const auto expect_invalid = [](render::PreparedRenderAssetCatalogBuild build)
    {
        std::string diagnostic;
        EXPECT_FALSE(render::PreparedRenderAssetCatalog::Create(std::move(build), diagnostic));
        EXPECT_FALSE(diagnostic.empty());
    };

    auto wrong_api = MakeBuild();
    wrong_api.graphics_api = GraphicsAPIType::GRAPHICS_API_OPENGL;
    expect_invalid(std::move(wrong_api));

    auto empty_artifact = MakeBuild();
    std::get<asset::ShaderPtr>(empty_artifact.records[0].payload)->data->byte_code.clear();
    expect_invalid(std::move(empty_artifact));

    auto missing_stage = MakeBuild();
    auto incomplete_program = std::make_shared<asset::ShaderProgramResource>();
    incomplete_program->BindData(ShaderStage::SHADER_STAGE_VERTEX,
                                 ShaderFormat::SHADER_FORMAT_GLSL,
                                 asset::AssetID{1, 1, asset::AssetType::KPAT_Shader});
    missing_stage.records[2].payload = incomplete_program;
    expect_invalid(std::move(missing_stage));

    auto mismatched_binding = MakeBuild();
    auto mismatched_program = std::make_shared<asset::ShaderProgramResource>();
    mismatched_program->BindData(ShaderStage::SHADER_STAGE_VERTEX,
                                 ShaderFormat::SHADER_FORMAT_GLSL,
                                 asset::AssetID{2, 1, asset::AssetType::KPAT_Shader});
    mismatched_program->BindData(ShaderStage::SHADER_STAGE_FRAGMENT,
                                 ShaderFormat::SHADER_FORMAT_GLSL,
                                 asset::AssetID{2, 1, asset::AssetType::KPAT_Shader});
    mismatched_binding.records[2].payload = mismatched_program;
    expect_invalid(std::move(mismatched_binding));
}

TEST(PreparedRenderAssetCatalogTest, ConstCatalogLookupCannotRecoverMutablePayload)
{
    std::string diagnostic;
    const auto catalog = render::PreparedRenderAssetCatalog::Create(MakeBuild(), diagnostic);
    ASSERT_TRUE(catalog.has_value()) << diagnostic;
    const auto &const_catalog = *catalog;
    using LookupType = decltype(const_catalog.Get<asset::ShaderResource>(
        asset::AssetID{1, 1, asset::AssetType::KPAT_Shader}));
    static_assert(std::is_same_v<LookupType, std::shared_ptr<const asset::ShaderResource>>);
    EXPECT_NE(const_catalog.Get<asset::ShaderResource>(
                  asset::AssetID{1, 1, asset::AssetType::KPAT_Shader}),
              nullptr);
}

TEST(PreparedRenderAssetCatalogTest, BuiltInRequirementRolesMatchTheirOrdinals)
{
    const auto &requirements = render::GetBuiltInRenderAssetRequirements();
    for (size_t index = 0; index < requirements.size(); ++index)
    {
        EXPECT_EQ(requirements[index].role,
                  static_cast<render::BuiltInRenderAsset>(index));
    }
}

TEST(PreparedRenderAssetCatalogTest, PinsPipelineArtifactsAndRejectsUnpreparedDependencies)
{
    const auto parsed = data::ParsePipelineDocument(R"({"schema_version":1,"id":"pipeline",
      "imports":{"color":{"kind":"texture","provider":"frame.color"}},
      "passes":[{"id":"pass","type":"test.pass","type_version":1}],"exports":{"color":"$imports.color"},
      "dependencies":{"program":{"type":"shader_program","path":"test.shader"}}})", "test.renderpipeline");
    ASSERT_TRUE(parsed);
    const asset::AssetID pipeline_id{8, 1, asset::AssetType::KPAT_RenderPipeline};
    const asset::AssetID program_id{3, 1, asset::AssetType::KPAT_ShaderProgram};
    const auto prepared = resource::PreparePipelineArtifact(parsed.document, {{"program", program_id.Pack(), {}}});
    ASSERT_TRUE(prepared);
    auto build = MakeBuild(); build.pipelines.push_back({pipeline_id, prepared.artifact, {program_id}});
    std::string error;
    const auto catalog = render::PreparedRenderAssetCatalog::Create(build, error);
    ASSERT_TRUE(catalog) << error;
    EXPECT_EQ(catalog->GetPipeline(pipeline_id), prepared.artifact);
    EXPECT_EQ(catalog->GetPipelineProgram(*prepared.artifact, "program"), catalog->Get<asset::ShaderProgramResource>(program_id));
    EXPECT_EQ(catalog->GetPipelineProgram(*prepared.artifact, "missing"), nullptr);
    build.pipelines.push_back(build.pipelines.front());
    EXPECT_FALSE(render::PreparedRenderAssetCatalog::Create(build, error));
    build.pipelines.pop_back();
    build.pipelines.back().dependencies[0] = {99, 1, asset::AssetType::KPAT_ShaderProgram};
    EXPECT_FALSE(render::PreparedRenderAssetCatalog::Create(std::move(build), error));
}

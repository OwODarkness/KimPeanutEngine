#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <string>

#include "render/render_graph/render_graph.h"

namespace
{
    using kpengine::render::GraphTextureHandle;
    using kpengine::render::RenderGraphBuilder;
    using kpengine::render::RenderGraphDiagnosticCode;
    using kpengine::render::RenderGraphPassCondition;
    using kpengine::render::RenderGraphPassDesc;
    using kpengine::render::RenderGraphPassOwner;

    bool HasDiagnostic(const kpengine::render::RenderGraphCompileResult &result,
                       RenderGraphDiagnosticCode code)
    {
        return std::any_of(result.diagnostics.begin(), result.diagnostics.end(),
                           [code](const auto &diagnostic) { return diagnostic.code == code; });
    }

}

TEST(RenderGraphTest, OrdersDependenciesAndUsesDeclarationOrderForIndependentPasses)
{
    RenderGraphBuilder builder;
    const GraphTextureHandle initial = builder.CreateTexture("SceneColor");
    const auto consumer = builder.AddPass({"Consumer", RenderGraphPassCondition::Always, true, true});
    const auto producer = builder.AddPass({"Producer", RenderGraphPassCondition::Always, true, false});
    const auto produced = builder.WriteTexture(producer, initial);
    ASSERT_TRUE(produced.has_value());
    ASSERT_TRUE(builder.ReadTexture(consumer, *produced));
    ASSERT_TRUE(builder.ExportTexture(*produced, "SceneColorExport"));

    const auto result = builder.Compile();
    ASSERT_TRUE(result.Succeeded());
    ASSERT_EQ(result.graph->Passes().size(), 2U);
    EXPECT_EQ(result.graph->Passes()[0].name, "Producer");
    EXPECT_EQ(result.graph->Passes()[1].name, "Consumer");

    RenderGraphBuilder independent_builder;
    const auto first = independent_builder.AddPass({"First", RenderGraphPassCondition::Always,
                                                     true, true});
    const auto second = independent_builder.AddPass({"Second", RenderGraphPassCondition::Always,
                                                      true, true});
    ASSERT_TRUE(independent_builder.AddDependency(second, first));
    const auto independent_result = independent_builder.Compile();
    ASSERT_TRUE(independent_result.Succeeded());
    EXPECT_EQ(independent_result.graph->Passes()[0].id, first);
    EXPECT_EQ(independent_result.graph->Passes()[1].id, second);
}

TEST(RenderGraphTest, CullsUnreachablePassesAndTracksVersionLifetime)
{
    RenderGraphBuilder builder;
    const GraphTextureHandle imported = builder.ImportTexture("CameraColor");
    const GraphTextureHandle dead = builder.CreateTexture("DeadTexture");
    const auto dead_pass = builder.AddPass({"Dead", RenderGraphPassCondition::Always, true, false});
    ASSERT_TRUE(builder.WriteTexture(dead_pass, dead).has_value());

    const auto producer = builder.AddPass({"Producer", RenderGraphPassCondition::Always, true, false});
    ASSERT_TRUE(builder.ReadTexture(producer, imported));
    const auto produced = builder.WriteTexture(producer, imported);
    ASSERT_TRUE(produced.has_value());
    const auto consumer = builder.AddPass({"Consumer", RenderGraphPassCondition::Always, true, true});
    ASSERT_TRUE(builder.ReadTexture(consumer, *produced));

    const auto result = builder.Compile();
    ASSERT_TRUE(result.Succeeded());
    ASSERT_EQ(result.graph->Passes().size(), 2U);
    EXPECT_EQ(result.graph->Passes()[0].name, "Producer");
    EXPECT_EQ(result.graph->Passes()[1].name, "Consumer");
    EXPECT_EQ(result.graph->FindPass(dead_pass), nullptr);

    const auto lifetime = std::find_if(
        result.graph->Lifetimes().begin(), result.graph->Lifetimes().end(),
        [&produced](const auto &interval) {
            return std::holds_alternative<GraphTextureHandle>(interval.handle) &&
                   std::get<GraphTextureHandle>(interval.handle) == *produced;
        });
    ASSERT_NE(lifetime, result.graph->Lifetimes().end());
    EXPECT_EQ(lifetime->first_use, 0U);
    EXPECT_EQ(lifetime->last_use, 1U);
}

TEST(RenderGraphTest, CompilesTypedBufferVersions)
{
    RenderGraphBuilder builder;
    const auto input = builder.ImportBuffer("LightData");
    const auto writer = builder.AddPass({"BufferWriter", RenderGraphPassCondition::Always, true, false});
    ASSERT_TRUE(builder.ReadBuffer(writer, input));
    const auto output = builder.WriteBuffer(writer, input);
    ASSERT_TRUE(output.has_value());
    const auto reader = builder.AddPass({"BufferReader", RenderGraphPassCondition::Always, true, true});
    ASSERT_TRUE(builder.ReadBuffer(reader, *output));

    const auto result = builder.Compile();
    ASSERT_TRUE(result.Succeeded());
    ASSERT_EQ(result.graph->Passes().size(), 2U);
    EXPECT_EQ(result.graph->Passes()[0].name, "BufferWriter");
    EXPECT_EQ(result.graph->Passes()[1].name, "BufferReader");
    EXPECT_TRUE(std::any_of(result.graph->Lifetimes().begin(), result.graph->Lifetimes().end(),
                            [](const auto &interval) {
                                return std::holds_alternative<kpengine::render::GraphBufferHandle>(
                                    interval.handle);
                            }));
}

TEST(RenderGraphTest, RejectsLoadingAnUnproducedAttachment)
{
    using kpengine::render::RenderGraphAttachmentOp;
    using kpengine::render::RenderGraphUsage;
    RenderGraphBuilder graph;
    const auto color = graph.CreateTexture("Color");
    graph.AddPass({"Load", RenderGraphPassCondition::Always, true, true})
        .Write(color, RenderGraphUsage::ColorAttachment, RenderGraphAttachmentOp::Load);
    EXPECT_TRUE(HasDiagnostic(graph.Compile(), RenderGraphDiagnosticCode::MissingProducer));
}

TEST(RenderGraphTest, RejectsMissingProducersCyclesAndConditionalDependencies)
{
    RenderGraphBuilder missing_builder;
    const auto missing_texture = missing_builder.CreateTexture("Missing");
    const auto missing_pass = missing_builder.AddPass({"MissingReader",
                                                       RenderGraphPassCondition::Always, true, true});
    ASSERT_TRUE(missing_builder.ReadTexture(missing_pass, missing_texture));
    const auto first_missing_result = missing_builder.Compile();
    const auto second_missing_result = missing_builder.Compile();
    ASSERT_TRUE(HasDiagnostic(first_missing_result, RenderGraphDiagnosticCode::MissingProducer));
    ASSERT_EQ(first_missing_result.diagnostics.size(), second_missing_result.diagnostics.size());
    for (std::size_t index = 0; index < first_missing_result.diagnostics.size(); ++index)
    {
        EXPECT_EQ(first_missing_result.diagnostics[index].code,
                  second_missing_result.diagnostics[index].code);
        EXPECT_EQ(first_missing_result.diagnostics[index].message,
                  second_missing_result.diagnostics[index].message);
    }

    RenderGraphBuilder cycle_builder;
    const auto first = cycle_builder.AddPass({"First", RenderGraphPassCondition::Always, true, true});
    const auto second = cycle_builder.AddPass({"Second", RenderGraphPassCondition::Always, true, true});
    ASSERT_TRUE(cycle_builder.AddDependency(first, second));
    ASSERT_TRUE(cycle_builder.AddDependency(second, first));
    EXPECT_TRUE(HasDiagnostic(cycle_builder.Compile(), RenderGraphDiagnosticCode::Cycle));

    RenderGraphBuilder conditional_builder;
    const auto texture = conditional_builder.CreateTexture("Conditional");
    const auto optional = conditional_builder.AddPass(
        {"Optional", RenderGraphPassCondition::Optional, false, false});
    const auto conditional_output = conditional_builder.WriteTexture(optional, texture);
    ASSERT_TRUE(conditional_output.has_value());
    const auto required = conditional_builder.AddPass(
        {"Required", RenderGraphPassCondition::Always, true, true});
    ASSERT_TRUE(conditional_builder.ReadTexture(required, *conditional_output));
    EXPECT_TRUE(HasDiagnostic(conditional_builder.Compile(),
                              RenderGraphDiagnosticCode::ConditionalDependency));
}

TEST(RenderGraphTest, PreservesEveryUsageRequirementForThePhysicalStateOwner)
{
    using kpengine::render::GraphTextureHandle;
    using kpengine::render::RenderGraphUsage;

    RenderGraphBuilder builder;
    const auto color = builder.CreateTexture("Color");
    // Every use reaches the physical state owner, including repeated reads.
    builder.AddPass({"Writer", RenderGraphPassCondition::Always, true, true})
        .Write(color, RenderGraphUsage::ColorAttachment);
    builder.AddPass({"Reader", RenderGraphPassCondition::Always, true, true})
        .Read(color, RenderGraphUsage::Sampled);
    builder.AddPass({"ReaderAgain", RenderGraphPassCondition::Always, true, true})
        .Read(color, RenderGraphUsage::Sampled);
    builder.ExportTexture(builder.CurrentVersion(color), "Color");

    const auto result = builder.Compile();
    ASSERT_TRUE(result.Succeeded());
    ASSERT_EQ(result.graph->Transitions().size(), 3U);
    EXPECT_EQ(result.graph->Transitions()[0].usage, RenderGraphUsage::ColorAttachment);
    EXPECT_EQ(result.graph->Transitions()[0].pass_index, 0U);
    EXPECT_EQ(result.graph->Transitions()[1].usage, RenderGraphUsage::Sampled);
    EXPECT_EQ(result.graph->Transitions()[1].pass_index, 1U);
    EXPECT_EQ(result.graph->Transitions()[1].resource_name, "Color");

    // A use with no declared requirement contributes no intent.
    RenderGraphBuilder untyped;
    const auto plain = untyped.CreateTexture("Plain");
    untyped.AddPass({"Writer", RenderGraphPassCondition::Always, true, true}).Write(plain);
    untyped.AddPass({"Reader", RenderGraphPassCondition::Always, true, true}).Read(plain);
    untyped.ExportTexture(untyped.CurrentVersion(plain), "Plain");
    const auto untyped_result = untyped.Compile();
    ASSERT_TRUE(untyped_result.Succeeded());
    EXPECT_TRUE(untyped_result.graph->Transitions().empty());
}

TEST(RenderGraphTest, RejectsUsageThatContradictsAccessOrIsNotAnAttachment)
{
    using kpengine::render::RenderGraphAttachmentOp;
    using kpengine::render::RenderGraphUsage;

    // An attachment usage is written, so declaring it on a read is rejected.
    RenderGraphBuilder read_attachment;
    const auto color = read_attachment.CreateTexture("Color");
    read_attachment.AddPass({"Writer", RenderGraphPassCondition::Always, true, true})
        .Write(color, RenderGraphUsage::ColorAttachment);
    read_attachment.AddPass({"BadReader", RenderGraphPassCondition::Always, true, true})
        .Read(color, RenderGraphUsage::ColorAttachment);
    read_attachment.ExportTexture(read_attachment.CurrentVersion(color), "Color");
    EXPECT_TRUE(HasDiagnostic(read_attachment.Compile(),
                              RenderGraphDiagnosticCode::InvalidUsage));

    // A sampled usage is read, so declaring it on a write is rejected.
    RenderGraphBuilder write_sampled;
    const auto other = write_sampled.CreateTexture("Other");
    write_sampled.AddPass({"BadWriter", RenderGraphPassCondition::Always, true, true})
        .Write(other, RenderGraphUsage::Sampled);
    write_sampled.ExportTexture(write_sampled.CurrentVersion(other), "Other");
    EXPECT_TRUE(HasDiagnostic(write_sampled.Compile(),
                              RenderGraphDiagnosticCode::InvalidUsage));

    // An attachment operation needs an attachment usage to apply to.
    RenderGraphBuilder op_without_attachment;
    const auto third = op_without_attachment.CreateTexture("Third");
    op_without_attachment.AddPass({"Writer", RenderGraphPassCondition::Always, true, true})
        .Write(third, RenderGraphUsage::Sampled, RenderGraphAttachmentOp::Clear);
    op_without_attachment.ExportTexture(op_without_attachment.CurrentVersion(third), "Third");
    EXPECT_TRUE(HasDiagnostic(op_without_attachment.Compile(),
                              RenderGraphDiagnosticCode::InvalidUsage));

    // The well-formed pair compiles.
    RenderGraphBuilder valid;
    const auto fourth = valid.CreateTexture("Fourth");
    valid.AddPass({"Writer", RenderGraphPassCondition::Always, true, true})
        .Write(fourth, RenderGraphUsage::ColorAttachment, RenderGraphAttachmentOp::Clear);
    valid.ExportTexture(valid.CurrentVersion(fourth), "Fourth");
    EXPECT_TRUE(valid.Compile().Succeeded());
}

TEST(RenderGraphTest, PlansDeclaredTransientsWithTheWindowTheyAreNeededFor)
{
    RenderGraphBuilder builder;
    const auto pooled = builder.CreateTexture("Pooled", 42u);
    const auto owned = builder.CreateTexture("Owned");
    builder.AddPass({"Writer", RenderGraphPassCondition::Always, true, true})
        .Write(pooled)
        .Write(owned);
    builder.AddPass({"Reader", RenderGraphPassCondition::Always, true, true}).Read(pooled);
    builder.AddPass({"Tail", RenderGraphPassCondition::Always, true, true}).Read(owned);
    builder.ExportTexture(builder.CurrentVersion(owned), "Owned");

    const auto result = builder.Compile();
    ASSERT_TRUE(result.Succeeded());

    // Only the keyed resource is one the caller must supply a physical object
    // for, and its window spans every live pass that touches it.
    ASSERT_EQ(result.graph->Transients().size(), 1U);
    EXPECT_EQ(result.graph->Transients()[0].key, 42U);
    EXPECT_EQ(result.graph->Transients()[0].name, "Pooled");
    EXPECT_EQ(result.graph->Transients()[0].first_use, 0U);
    EXPECT_EQ(result.graph->Transients()[0].last_use, 1U);

    // A keyed resource nothing reachable uses is not planned, so it asks for no
    // physical object.
    RenderGraphBuilder culled;
    culled.CreateTexture("Unused", 7u);
    culled.AddPass({"Only", RenderGraphPassCondition::Always, true, true});
    const auto culled_result = culled.Compile();
    ASSERT_TRUE(culled_result.Succeeded());
    EXPECT_TRUE(culled_result.graph->Transients().empty());
}

TEST(RenderGraphTest, ChainedDeclarationCompilesToTheSameGraphAsTheExplicitOne)
{
    RenderGraphBuilder explicit_builder;
    const auto explicit_camera = explicit_builder.ImportTexture("CameraColor");
    const auto explicit_color = explicit_builder.CreateTexture("Color");
    const auto explicit_first =
        explicit_builder.AddPass({"First", RenderGraphPassCondition::Always, true, false});
    explicit_builder.ReadTexture(explicit_first, explicit_camera);
    const auto explicit_color_v1 = explicit_builder.WriteTexture(explicit_first, explicit_color);
    ASSERT_TRUE(explicit_color_v1.has_value());
    const auto explicit_second =
        explicit_builder.AddPass({"Second", RenderGraphPassCondition::Always, true, false});
    explicit_builder.ReadTexture(explicit_second, *explicit_color_v1);
    explicit_builder.ExportTexture(*explicit_color_v1, "Color");
    const auto explicit_result = explicit_builder.Compile();
    ASSERT_TRUE(explicit_result.Succeeded());

    // The same declaration expressed as a chain. Reads and writes act on the
    // resource's current version, so no handle is threaded by hand.
    RenderGraphBuilder chained_builder;
    const auto chained_camera = chained_builder.ImportTexture("CameraColor");
    const auto chained_color = chained_builder.CreateTexture("Color");
    chained_builder.AddPass({"First", RenderGraphPassCondition::Always, true, false})
        .Read(chained_camera)
        .Write(chained_color);
    chained_builder.AddPass({"Second", RenderGraphPassCondition::Always, true, false})
        .Read(chained_color);
    chained_builder.ExportTexture(chained_builder.CurrentVersion(chained_color), "Color");
    const auto chained_result = chained_builder.Compile();
    ASSERT_TRUE(chained_result.Succeeded());

    ASSERT_EQ(chained_result.graph->Passes().size(), explicit_result.graph->Passes().size());
    for (std::size_t pass_index = 0; pass_index < chained_result.graph->Passes().size(); ++pass_index)
    {
        const auto &chained_pass = chained_result.graph->Passes()[pass_index];
        const auto &explicit_pass = explicit_result.graph->Passes()[pass_index];
        EXPECT_EQ(chained_pass.name, explicit_pass.name);
        ASSERT_EQ(chained_pass.uses.size(), explicit_pass.uses.size());
        for (std::size_t use_index = 0; use_index < chained_pass.uses.size(); ++use_index)
        {
            const auto *chained_texture =
                std::get_if<GraphTextureHandle>(&chained_pass.uses[use_index].handle);
            const auto *explicit_texture =
                std::get_if<GraphTextureHandle>(&explicit_pass.uses[use_index].handle);
            ASSERT_NE(chained_texture, nullptr);
            ASSERT_NE(explicit_texture, nullptr);
            EXPECT_EQ(chained_texture->resource, explicit_texture->resource);
            EXPECT_EQ(chained_texture->version, explicit_texture->version);
            EXPECT_EQ(chained_pass.uses[use_index].access, explicit_pass.uses[use_index].access);
        }
    }
}

TEST(RenderGraphTest, ChainedWriteExtendsTheVersionLaterPassesRead)
{
    RenderGraphBuilder builder;
    const auto color = builder.CreateTexture("Color");
    builder.AddPass({"Writer", RenderGraphPassCondition::Always, true, true}).Write(color);
    builder.AddPass({"Reader", RenderGraphPassCondition::Always, true, true}).Read(color);
    builder.ExportTexture(builder.CurrentVersion(color), "Color");

    const auto result = builder.Compile();
    ASSERT_TRUE(result.Succeeded());
    ASSERT_EQ(result.graph->Passes().size(), 2U);
    EXPECT_EQ(result.graph->Passes()[0].name, "Writer");
    EXPECT_EQ(result.graph->Passes()[1].name, "Reader");
    const auto *written =
        std::get_if<GraphTextureHandle>(&result.graph->Passes()[0].uses[0].handle);
    const auto *read = std::get_if<GraphTextureHandle>(&result.graph->Passes()[1].uses[0].handle);
    ASSERT_NE(written, nullptr);
    ASSERT_NE(read, nullptr);
    // The reader sees the version the writer produced, not the created one.
    EXPECT_EQ(written->version, read->version);
    EXPECT_GT(read->version, 0U);
}

TEST(RenderGraphTest, CompilesImportedAccelerationStructureAtRayTracingStage)
{
    using kpengine::render::GraphAccelerationStructureHandle;
    using kpengine::render::RenderGraphStage;
    using kpengine::render::RenderGraphUsage;

    RenderGraphBuilder builder;
    const GraphAccelerationStructureHandle tlas =
        builder.ImportAccelerationStructure("SceneTLAS");
    const auto visibility = builder.CreateTexture("RayQueryVisibility");
    const auto pass = builder.AddPass({"RayQueryShadows", RenderGraphPassCondition::Always,
                                       true, true});
    ASSERT_TRUE(builder.ReadAccelerationStructure(
        pass, tlas, RenderGraphUsage::AccelerationStructureRead,
        RenderGraphStage::RayTracingShader));
    builder.WriteTexture(pass, visibility, RenderGraphUsage::StorageWrite);
    const auto reader = builder.AddPass({"RayQueryConsumer", RenderGraphPassCondition::Always,
                                         true, true});
    ASSERT_TRUE(builder.ReadTexture(reader, builder.CurrentVersion(visibility),
                                    RenderGraphUsage::StorageRead));
    builder.ExportTexture(builder.CurrentVersion(visibility), "RayQueryVisibility");

    const auto result = builder.Compile();
    ASSERT_TRUE(result.Succeeded());
    ASSERT_EQ(result.graph->Passes().size(), 2U);
    ASSERT_EQ(result.graph->Transitions().size(), 3U);
    EXPECT_TRUE(std::holds_alternative<GraphAccelerationStructureHandle>(
        result.graph->Transitions()[0].handle));
    EXPECT_EQ(result.graph->Transitions()[0].usage,
              RenderGraphUsage::AccelerationStructureRead);
    EXPECT_EQ(result.graph->Transitions()[0].stage, RenderGraphStage::RayTracingShader);
    EXPECT_EQ(result.graph->Transitions()[1].usage, RenderGraphUsage::StorageWrite);
    EXPECT_EQ(result.graph->Transitions()[2].usage, RenderGraphUsage::StorageRead);
}

TEST(RenderGraphTest, PreservingWriteDependsOnThePreviousVersionProducer)
{
    using kpengine::render::RenderGraphAttachmentOp;
    using kpengine::render::RenderGraphUsage;

    RenderGraphBuilder builder;
    const auto color = builder.CreateTexture("Color");
    builder.AddPass({"Initial", RenderGraphPassCondition::Always, true, false})
        .Write(color, RenderGraphUsage::ColorAttachment, RenderGraphAttachmentOp::Clear);
    builder.AddPass({"Update", RenderGraphPassCondition::Always, true, true})
        .Write(color, RenderGraphUsage::ColorAttachment);
    builder.ExportTexture(builder.CurrentVersion(color), "Color");

    const auto result = builder.Compile();
    ASSERT_TRUE(result.Succeeded());
    ASSERT_EQ(result.graph->Passes().size(), 2U);
    EXPECT_EQ(result.graph->Passes()[0].name, "Initial");
    EXPECT_EQ(result.graph->Passes()[1].name, "Update");
}

TEST(RenderGraphTest, ClearWriteExplicitlyDiscardsThePreviousVersionDependency)
{
    using kpengine::render::RenderGraphAttachmentOp;
    using kpengine::render::RenderGraphUsage;

    RenderGraphBuilder builder;
    const auto color = builder.CreateTexture("Color");
    builder.AddPass({"OldContents", RenderGraphPassCondition::Always, true, false})
        .Write(color, RenderGraphUsage::ColorAttachment, RenderGraphAttachmentOp::Clear);
    builder.AddPass({"DiscardAndClear", RenderGraphPassCondition::Always, true, true})
        .Write(color, RenderGraphUsage::ColorAttachment, RenderGraphAttachmentOp::Clear);
    builder.ExportTexture(builder.CurrentVersion(color), "Color");

    const auto result = builder.Compile();
    ASSERT_TRUE(result.Succeeded());
    ASSERT_EQ(result.graph->Passes().size(), 1U);
    EXPECT_EQ(result.graph->Passes()[0].name, "DiscardAndClear");
}

TEST(RenderGraphTest, ReadModifyWriteKeepsThePreviousBufferProducerLive)
{
    using kpengine::render::RenderGraphUsage;

    RenderGraphBuilder builder;
    const auto buffer = builder.CreateBuffer("LightData");
    builder.AddPass({"Upload", RenderGraphPassCondition::Always, true, false})
        .Write(buffer, RenderGraphUsage::TransferDestination);
    builder.AddPass({"Update", RenderGraphPassCondition::Always, true, true})
        .Read(buffer, RenderGraphUsage::TransferSource)
        .Write(buffer, RenderGraphUsage::TransferDestination);
    builder.ExportBuffer(builder.CurrentVersion(buffer), "LightData");

    const auto result = builder.Compile();
    ASSERT_TRUE(result.Succeeded());
    ASSERT_EQ(result.graph->Passes().size(), 2U);
    EXPECT_EQ(result.graph->Passes()[0].name, "Upload");
    EXPECT_EQ(result.graph->Passes()[1].name, "Update");
    ASSERT_EQ(result.graph->Transitions().size(), 3U);
    EXPECT_TRUE(std::holds_alternative<kpengine::render::GraphBufferHandle>(
        result.graph->Transitions()[0].handle));
}

TEST(RenderGraphTest, ComputeIndirectVersionsRetainEveryProducerAndConsumerStage)
{
    using namespace kpengine::render;
    RenderGraphBuilder builder;
    const auto arguments = builder.CreateBuffer("Arguments");
    const auto data = builder.CreateBuffer("Data");
    auto reset = builder.AddPass({"Reset"});
    reset.Write(arguments, RenderGraphUsage::StorageWrite, {}, RenderGraphStage::ComputeShader)
         .Write(data, RenderGraphUsage::StorageWrite, {}, RenderGraphStage::ComputeShader);
    builder.AddPass({"Setup"}).Write(arguments, RenderGraphUsage::StorageWrite, {}, RenderGraphStage::ComputeShader);
    builder.AddPass({"Traversal"}).Read(arguments, RenderGraphUsage::IndirectArguments, RenderGraphStage::DrawIndirect)
        .Read(data, RenderGraphUsage::StorageRead, RenderGraphStage::ComputeShader)
        .Write(data, RenderGraphUsage::StorageWrite, {}, RenderGraphStage::ComputeShader);
    builder.AddPass({"Finalize"}).Read(data, RenderGraphUsage::StorageRead, RenderGraphStage::ComputeShader)
        .Write(arguments, RenderGraphUsage::StorageWrite, {}, RenderGraphStage::ComputeShader);
    builder.AddPass({"Raster", RenderGraphPassCondition::Always, true, true})
        .Read(arguments, RenderGraphUsage::IndirectArguments, RenderGraphStage::DrawIndirect)
        .Read(data, RenderGraphUsage::StorageRead, RenderGraphStage::VertexShader);
    const auto result = builder.Compile();
    ASSERT_TRUE(result.Succeeded());
    ASSERT_EQ(result.graph->Passes().size(), 5);
    EXPECT_EQ(result.graph->Passes()[0].name, "Reset");
    EXPECT_EQ(result.graph->Passes()[4].name, "Raster");
    EXPECT_EQ(result.graph->Transitions().back().stage, RenderGraphStage::VertexShader);
    EXPECT_EQ(result.graph->Transitions()[3].usage, RenderGraphUsage::IndirectArguments);
}

TEST(RenderGraphTest, RejectsIndirectTexturesAndIncompatibleInputStages)
{
    using namespace kpengine::render;
    for (bool texture : {false, true})
    {
        RenderGraphBuilder builder;
        auto pass = builder.AddPass({"Invalid", RenderGraphPassCondition::Always, true, true});
        if (texture) pass.Read(builder.ImportTexture("Texture"), RenderGraphUsage::IndirectArguments, {}, RenderGraphStage::DrawIndirect);
        else pass.Read(builder.ImportBuffer("Buffer"), RenderGraphUsage::IndexInput, RenderGraphStage::ComputeShader);
        EXPECT_FALSE(builder.Compile().Succeeded());
    }
}

TEST(RenderGraphTest, RejectsDuplicateEnabledPassKeysButAllowsDisabledReuse)
{
    RenderGraphBuilder builder;
    builder.AddPass({"First", RenderGraphPassCondition::Always, true, false,
                     RenderGraphPassOwner::Renderer, false, 7U});
    builder.AddPass({"Second", RenderGraphPassCondition::Always, true, false,
                     RenderGraphPassOwner::Renderer, false, 7U});
    const auto result = builder.Compile();
    EXPECT_TRUE(HasDiagnostic(result, RenderGraphDiagnosticCode::DuplicatePassKey));
    EXPECT_FALSE(result.Succeeded());

    // A disabled pass never reaches an executor, so it cannot collide.
    RenderGraphBuilder disabled_builder;
    disabled_builder.AddPass({"Enabled", RenderGraphPassCondition::Always, true, false,
                              RenderGraphPassOwner::Renderer, false, 7U});
    disabled_builder.AddPass({"Disabled", RenderGraphPassCondition::Optional, false, false,
                              RenderGraphPassOwner::Renderer, false, 7U});
    EXPECT_TRUE(disabled_builder.Compile().Succeeded());
}

TEST(RenderGraphTest, RejectsCrossGraphHandlesAndAmbiguousWrites)
{
    RenderGraphBuilder first_builder;
    const auto first_texture = first_builder.CreateTexture("Texture");
    const auto first_pass = first_builder.AddPass({"Writer", RenderGraphPassCondition::Always, true, true});
    const auto first_output = first_builder.WriteTexture(first_pass, first_texture);
    ASSERT_TRUE(first_output.has_value());

    RenderGraphBuilder second_builder;
    const auto second_pass = second_builder.AddPass({"Reader", RenderGraphPassCondition::Always, true, true});
    EXPECT_FALSE(second_builder.ReadTexture(second_pass, *first_output));
    EXPECT_FALSE(second_builder.Compile().Succeeded());

    EXPECT_FALSE(first_builder.WriteTexture(first_pass, *first_output).has_value());
    EXPECT_FALSE(first_builder.Compile().Succeeded());
}

TEST(RenderGraphTest, RejectsShaderAccessAtTransferStage)
{
    using namespace kpengine::render;
    RenderGraphBuilder builder;
    const auto image = builder.ImportTexture("Image");
    builder.AddPass({"InvalidStage", RenderGraphPassCondition::Always, true, true})
        .Read(image, RenderGraphUsage::Sampled, {}, RenderGraphStage::Transfer);
    const auto plan = builder.Compile();
    EXPECT_FALSE(plan.Succeeded());
    ASSERT_FALSE(plan.diagnostics.empty());
    EXPECT_EQ(plan.diagnostics[0].source_field, "uses.stage");
}

TEST(RenderGraphTest, RetainsTextureAndBufferStagesForEveryRequirement)
{
    using namespace kpengine::render;
    RenderGraphBuilder builder;
    const auto image = builder.ImportTexture("Image");
    const auto buffer = builder.ImportBuffer("Buffer");
    builder.AddPass({"Fragment", RenderGraphPassCondition::Always, true, true})
        .Read(image, RenderGraphUsage::Sampled, {}, RenderGraphStage::FragmentShader)
        .Read(buffer, RenderGraphUsage::StorageRead, RenderGraphStage::FragmentShader);
    builder.AddPass({"Compute", RenderGraphPassCondition::Always, true, true})
        .Write(image, RenderGraphUsage::StorageWrite, RenderGraphAttachmentOp::None, {}, RenderGraphStage::ComputeShader)
        .Write(buffer, RenderGraphUsage::StorageWrite, RenderGraphAttachmentOp::None, RenderGraphStage::ComputeShader);
    const auto plan = builder.Compile();
    ASSERT_TRUE(plan.Succeeded());
    ASSERT_EQ(plan.graph->Transitions().size(), 4u);
    EXPECT_EQ(plan.graph->Transitions()[0].stage, RenderGraphStage::FragmentShader);
    EXPECT_EQ(plan.graph->Transitions()[1].stage, RenderGraphStage::FragmentShader);
    EXPECT_EQ(plan.graph->Transitions()[2].stage, RenderGraphStage::ComputeShader);
    EXPECT_EQ(plan.graph->Transitions()[3].stage, RenderGraphStage::ComputeShader);
}

TEST(RenderGraphTest, RetainsContentPreservingAndExplicitDependencyReasons)
{
    using namespace kpengine::render;
    RenderGraphBuilder builder;
    const auto texture = builder.CreateTexture("Color");
    const auto producer = builder.AddPass({"Producer"});
    const auto first = builder.WriteTexture(producer, texture, RenderGraphUsage::ColorAttachment,
                                            RenderGraphAttachmentOp::Clear);
    ASSERT_TRUE(first);
    const auto update = builder.AddPass({"Update"});
    const auto second = builder.WriteTexture(update, *first, RenderGraphUsage::ColorAttachment,
                                             RenderGraphAttachmentOp::Load);
    ASSERT_TRUE(second);
    const auto reader = builder.AddPass({"Reader", RenderGraphPassCondition::Always, true, true});
    ASSERT_TRUE(builder.ReadTexture(reader, *second, RenderGraphUsage::Sampled));
    ASSERT_TRUE(builder.AddDependency(reader, producer));
    const auto result = builder.Compile();
    ASSERT_TRUE(result.Succeeded());
    const auto *updated = result.graph->FindPass(update);
    ASSERT_NE(updated, nullptr);
    EXPECT_TRUE(std::any_of(updated->dependencies.begin(), updated->dependencies.end(),
        [](const auto &edge) { return edge.kind == RenderGraphDependencyKind::PreservingWrite &&
                                     edge.resource.has_value() && edge.producer_index == 0; }));
    const auto *read = result.graph->FindPass(reader);
    ASSERT_NE(read, nullptr);
    EXPECT_TRUE(std::any_of(read->dependencies.begin(), read->dependencies.end(),
        [](const auto &edge) { return edge.kind == RenderGraphDependencyKind::SuccessPrerequisite; }));
}

TEST(RenderGraphTest, OrdersOldVersionReadersBeforePhysicalOverwrite)
{
    using namespace kpengine::render;
    RenderGraphBuilder builder;
    const auto color = builder.CreateTexture("Color");
    const auto producer = builder.AddPass({"Produce"});
    const auto v1 = builder.WriteTexture(producer, color);
    ASSERT_TRUE(v1);
    const auto overwrite = builder.AddPass({"Overwrite"});
    const auto v2 = builder.WriteTexture(overwrite, *v1);
    ASSERT_TRUE(v2);
    const auto reader = builder.AddPass({"ReadOld", RenderGraphPassCondition::Always, true, true});
    ASSERT_TRUE(builder.ReadTexture(reader, *v1));
    ASSERT_TRUE(builder.ExportTexture(*v2, "Output"));
    const auto result = builder.Compile();
    ASSERT_TRUE(result.Succeeded());
    ASSERT_EQ(result.graph->Passes().size(), 3u);
    EXPECT_EQ(result.graph->Passes()[1].id, reader);
    EXPECT_EQ(result.graph->Passes()[2].id, overwrite);
}

TEST(RenderGraphTest, RejectsImpossibleOldVersionOrderingWithAStorageWitness)
{
    using namespace kpengine::render;
    RenderGraphBuilder builder;
    const auto color = builder.ImportTexture("Color");
    const auto overwrite = builder.AddPass({"Overwrite"});
    const auto output = builder.WriteTexture(overwrite, color);
    ASSERT_TRUE(output);
    const auto reader = builder.AddPass({"ReadOld", RenderGraphPassCondition::Always, true, true});
    ASSERT_TRUE(builder.ReadTexture(reader, color));
    ASSERT_TRUE(builder.AddDependency(reader, overwrite));
    const auto result = builder.Compile();
    EXPECT_TRUE(HasDiagnostic(result, RenderGraphDiagnosticCode::Cycle));
    EXPECT_TRUE(std::any_of(result.diagnostics.begin(), result.diagnostics.end(),
        [](const auto &d) { return d.source_field == "storage" && d.pass.has_value(); }));
}

TEST(RenderGraphTest, RejectsUnproducedTextureAndBufferExports)
{
    RenderGraphBuilder builder;
    ASSERT_TRUE(builder.ExportTexture(builder.CreateTexture("Color"), "ColorOutput"));
    ASSERT_TRUE(builder.ExportBuffer(builder.CreateBuffer("Buffer"), "BufferOutput"));
    const auto result = builder.Compile();
    EXPECT_FALSE(result.Succeeded());
    EXPECT_EQ(std::count_if(result.diagnostics.begin(), result.diagnostics.end(),
        [](const auto &d) { return d.code == RenderGraphDiagnosticCode::MissingProducer &&
                                  d.source_field == "exports" && !d.resource_name.empty(); }), 2);
}

TEST(RenderGraphTest, RetainsRequirementsAfterOverlappingScopeAndStageChanges)
{
    using namespace kpengine::render;
    RenderGraphBuilder builder;
    const auto color = builder.ImportTexture("Color");
    builder.AddPass({"Sample", RenderGraphPassCondition::Always, true, true})
        .Read(color, RenderGraphUsage::Sampled, RenderGraphAttachmentScope::Colors(1));
    builder.AddPass({"Transfer", RenderGraphPassCondition::Always, true, true})
        .Read(color, RenderGraphUsage::TransferSource);
    builder.AddPass({"SampleAgain", RenderGraphPassCondition::Always, true, true})
        .Read(color, RenderGraphUsage::Sampled, RenderGraphAttachmentScope::Colors(1));
    const auto structure = builder.ImportAccelerationStructure("AS");
    builder.AddPass({"Fragment", RenderGraphPassCondition::Always, true, true})
        .Read(structure, RenderGraphUsage::AccelerationStructureRead, RenderGraphStage::FragmentShader);
    builder.AddPass({"Ray", RenderGraphPassCondition::Always, true, true})
        .Read(structure, RenderGraphUsage::AccelerationStructureRead, RenderGraphStage::RayTracingShader);
    const auto result = builder.Compile();
    ASSERT_TRUE(result.Succeeded());
    ASSERT_EQ(result.graph->Transitions().size(), 5u);
    EXPECT_EQ(result.graph->Transitions().back().stage, RenderGraphStage::RayTracingShader);
}

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numeric>
#include <stdexcept>

#include <gtest/gtest.h>

#include "module/animation/asset/animation_import.h"

namespace kpengine::animation
{
    namespace
    {
        TEST(AnimationPose, PreservesUnweightedParentsAndUsesShortestJointArc)
        {
            Model model;
            model.nodes.push_back({"Root", -1, Matrix4f::MakeTranslationMatrix({1, 0, 0})});
            model.nodes.push_back({"Pivot", 0, Matrix4f::MakeTranslationMatrix({0, 2, 0}), {0, 2, 0}});
            model.nodes.push_back({"Tip", 1, Matrix4f::MakeTranslationMatrix({0, 1, 0})});
            model.bones.push_back({2, Matrix4f::MakeTranslationMatrix({-1, -3, 0})});
            const float half = std::sqrt(0.5f);
            Track track;
            track.node = 1;
            track.rotations = {{0, {1, 0, 0, 0}}, {2, {-half, 0, 0, -half}}};
            model.clips.push_back({"Bend", 2, {track}});

            Pose reference, animated;
            EvaluatePose(model, -1, 0, reference);
            EvaluatePose(model, 0, 1, animated);
            const Vector4f vertex{1, 3, 0, 1};
            const auto halfway = animated.skin.at(0) * vertex;
            EXPECT_NEAR(halfway.x_, 1 - half, 1e-5f);
            EXPECT_NEAR(halfway.y_, 2 + half, 1e-5f);
            EXPECT_NEAR(animated.globals.at(2)[0][3], halfway.x_, 1e-5f);
            EvaluatePose(model, 0, 20, animated);
            const auto end = animated.skin.at(0) * vertex;
            EXPECT_NEAR(end.x_, 0, 1e-5f);
            EXPECT_NEAR(end.y_, 2, 1e-5f);
            EXPECT_EQ(reference.skin.at(0), Matrix4f::Identity());
            EvaluatePose(model, -1, 0, animated);
            EXPECT_EQ(animated.skin, reference.skin);
        }

        TEST(AnimationPose, SamplesIndependentTrsKeysAndRejectsInvalidPlayback)
        {
            Model model;
            model.nodes.emplace_back();
            Track track;
            track.translations = {{0, {0, 0, 0}}, {2, {4, 8, 0}}};
            track.scales = {{0, {1, 1, 1}, true}, {1, {3, 3, 3}}};
            model.clips.push_back({"Move", 2, {track}});
            Pose pose;
            EvaluatePose(model, 0, 0.5f, pose);
            const Vector4f vertex{1, 0, 0, 1};
            EXPECT_EQ(pose.globals.at(0) * vertex, Vector4f(2, 2, 0, 1));
            EvaluatePose(model, 0, 1, pose);
            EXPECT_EQ(pose.globals.at(0) * vertex, Vector4f(5, 4, 0, 1));
            EvaluatePose(model, 0, -1, pose);
            EXPECT_EQ(pose.globals.at(0), Matrix4f::Identity());
            EXPECT_THROW(EvaluatePose(model, 1, 0, pose), std::invalid_argument);
            EXPECT_THROW(EvaluatePose(model, -2, 0, pose), std::invalid_argument);
            EXPECT_THROW(EvaluatePose(model, 0, std::numeric_limits<float>::quiet_NaN(), pose),
                         std::invalid_argument);
        }

        TEST(AnimationImport, RetainsSkinnedGeometryAndPlayableRig)
        {
            const Model model = ImportModel(KP_ANIMATION_FIXTURE);
            ASSERT_EQ(model.bones.size(), 13u);
            ASSERT_FALSE(model.vertices.empty());
            ASSERT_EQ(model.vertices.size(), model.influences.size());
            ASSERT_FALSE(model.sections.empty());
            const Material &material = model.materials.at(model.sections[0].material);
            EXPECT_TRUE(material.texture.IsValid());
            EXPECT_EQ(material.texture.format, image_io::ImagePixelFormat::Rgba8);
            ASSERT_EQ(model.clips.size(), 2u);
            EXPECT_EQ(model.clips[0].name, "Wave");
            EXPECT_NEAR(model.clips[0].duration, 2.4f, 1e-5f);
            EXPECT_EQ(model.clips[1].name, "Idle");
            EXPECT_NEAR(model.clips[1].duration, 4.0f, 1e-5f);
            EXPECT_TRUE(model.bounds.IsValid());
            for (std::size_t i = 0; i < model.nodes.size(); ++i)
            {
                EXPECT_LT(model.nodes[i].parent, static_cast<int>(i));
            }
            for (const auto &section : model.sections)
            {
                EXPECT_LT(section.material, model.materials.size());
                EXPECT_LE(section.first_index + section.index_count, model.indices.size());
            }
            for (auto index : model.indices)
            {
                EXPECT_LT(index, model.vertices.size());
            }
            for (const auto &vertex : model.influences)
            {
                EXPECT_EQ(std::accumulate(vertex.weights.begin(), vertex.weights.end(), 0u), 65535u);
                for (auto joint : vertex.joints)
                {
                    EXPECT_LT(joint, model.bones.size());
                }
            }
            Pose start, swing;
            EvaluatePose(model, 0, 0, start);
            EvaluatePose(model, 0, model.clips[0].duration * 0.25f, swing);
            EXPECT_NE(start.skin, swing.skin);
            const auto elbow = std::find_if(model.nodes.begin(), model.nodes.end(),
                [](const Node &node) { return node.name == "Forearm.L"; });
            ASSERT_NE(elbow, model.nodes.end());
            const auto index = static_cast<std::size_t>(elbow - model.nodes.begin());
            EXPECT_NEAR(start.locals.at(index)[1][0], std::sin(math::DegreeToRadian(-25.0f)), 1e-5f);
            EXPECT_NEAR(swing.locals.at(index)[1][0], std::sin(math::DegreeToRadian(6.0f)), 1e-5f);
        }

        TEST(AnimationImport, AppliesFbxMeshBindOnceUnderTranslatedParent)
        {
            const auto rig = std::filesystem::path(KP_ANIMATION_FIXTURE);
            const auto root = rig.parent_path().parent_path().parent_path();
            const Model model = ImportModel(root / "engine/test/unit/animation/fixtures/scaled_skin.fbx");
            ASSERT_EQ(model.bones.size(), 1u);
            ASSERT_EQ(model.indices.size(), 3u);
            Pose pose;
            EvaluatePose(model, -1, 0, pose);
            // Parent adds 3 in X. The mesh adds (2,4,0) and doubles the unit triangle.
            EXPECT_EQ(model.bounds.min_, Vector3f(5, 4, 0));
            EXPECT_EQ(model.bounds.max_, Vector3f(7, 6, 0));
            const auto corner = pose.skin.at(0) * Vector4f{1, 0, 0, 1};
            EXPECT_EQ(corner, Vector4f(7, 4, 0, 1));
            EXPECT_EQ(corner, pose.globals.at(model.bones[0].node) * Vector4f(0, 0, 0, 1));
        }

        TEST(AnimationImport, RejectsMissingStaticAndMalformedSources)
        {
            const auto rig = std::filesystem::path(KP_ANIMATION_FIXTURE);
            const auto fixtures = rig.parent_path().parent_path().parent_path() / "engine/test/unit/asset/fixtures/mi1_1";
            ASSERT_TRUE(std::filesystem::is_regular_file(fixtures / "gltf/transform.gltf"));
            EXPECT_THROW(ImportModel(fixtures / "gltf/transform.gltf"), std::runtime_error);
            EXPECT_THROW(ImportModel(fixtures / "failure/malformed.gltf"), std::runtime_error);
            EXPECT_THROW(ImportModel(rig.parent_path() / "missing.glb"), std::runtime_error);
            EXPECT_THROW(ImportModel(rig.parent_path() / "unsupported.obj"), std::runtime_error);
        }

        TEST(AnimationImport, DistinguishesMeshSpecificBindsAndRigidAttachmentsInGlb)
        {
            // Two skins share joints but have different bind offsets. A third triangle is rigid.
            std::string json = R"({
                "asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],
                "nodes":[
                    {"name":"Root","translation":[10,0,0],"children":[1,3,4,5]},
                    {"name":"Base","translation":[0,1,0],"children":[2]},
                    {"name":"Tip","translation":[0,1,0]},
                    {"mesh":0,"skin":0},{"mesh":1,"skin":1},{"mesh":2,"translation":[4,0,0]}
                ],
                "meshes":[
                    {"primitives":[{"attributes":{"POSITION":0,"JOINTS_0":1,"WEIGHTS_0":2,"TEXCOORD_0":5},"material":0}]},
                    {"primitives":[{"attributes":{"POSITION":0,"JOINTS_0":1,"WEIGHTS_0":2}}]},
                    {"primitives":[{"attributes":{"POSITION":0}}]}
                ],
                "images":[{"uri":"paint.png"}],"textures":[{"source":0}],
                "materials":[{"pbrMetallicRoughness":{"baseColorTexture":{"index":0}}}],
                "skins":[{"joints":[1,2],"inverseBindMatrices":3},{"joints":[1,2],"inverseBindMatrices":4}],
                "buffers":[{"byteLength":376}],
                "bufferViews":[
                    {"buffer":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":12},
                    {"buffer":0,"byteOffset":48,"byteLength":48},{"buffer":0,"byteOffset":96,"byteLength":256},
                    {"buffer":0,"byteOffset":352,"byteLength":24}
                ],
                "accessors":[
                    {"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]},
                    {"bufferView":1,"componentType":5121,"count":3,"type":"VEC4"},
                    {"bufferView":2,"componentType":5126,"count":3,"type":"VEC4"},
                    {"bufferView":3,"componentType":5126,"count":2,"type":"MAT4"},
                    {"bufferView":3,"componentType":5126,"byteOffset":128,"count":2,"type":"MAT4"},
                    {"bufferView":4,"componentType":5126,"count":3,"type":"VEC2"}
                ]
            })";
            while (json.size() % 4 != 0)
            {
                json.push_back(' ');
            }
            struct RigDirectory
            {
                std::filesystem::path path;
                ~RigDirectory()
                {
                    std::error_code ignored;
                    std::filesystem::remove(path / "rig.glb", ignored);
                    std::filesystem::remove(path / "paint.png", ignored);
                    std::filesystem::remove(path, ignored);
                }
            };
            auto folder = std::filesystem::temp_directory_path() / u8"kp_\u9aa8\u9abc_";
            folder += std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
            ASSERT_TRUE(std::filesystem::create_directory(folder));
            const RigDirectory temp{folder};
            const auto png = image_io::EncodePngMemory({1, 1, image_io::ImagePixelFormat::Rgba8, {2, 3, 4, 255}});
            ASSERT_TRUE(png.result.success);
            std::ofstream image(temp.path / "paint.png", std::ios::binary);
            image.write(reinterpret_cast<const char *>(png.bytes.data()), static_cast<std::streamsize>(png.bytes.size()));
            image.close();
            ASSERT_TRUE(image.good());
            std::ofstream out(temp.path / "rig.glb", std::ios::binary);
            const auto write = [&](const auto &bytes)
            {
                out.write(reinterpret_cast<const char *>(bytes.data()), sizeof(bytes));
            };
            const auto size = static_cast<std::uint32_t>(json.size());
            write(std::array<std::uint32_t, 5>{0x46546c67, 2, 28 + size + 376, size, 0x4e4f534a});
            out << json;
            write(std::array<std::uint32_t, 2>{376, 0x004e4942});
            write(std::array<float, 9>{0, 0, 0, 1, 0, 0, 0, 1, 0});
            write(std::array<std::uint8_t, 12>{0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0});
            write(std::array<float, 12>{1, 0, 0, 0, 1, 0, 0, 0, 0.75f, 0.25f, 0, 0});
            for (float x : {0.0f, 2.0f})
            {
                for (float y : {-1.0f, -2.0f})
                {
                    write(std::array<float, 16>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, 0, 1});
                }
            }
            write(std::array<float, 6>{0, 0, 1, 0, 0, 1});
            out.close();
            ASSERT_TRUE(out.good());

            const Model model = ImportModel(temp.path / "rig.glb");
            EXPECT_TRUE(std::any_of(model.materials.begin(), model.materials.end(),
                [](const auto &material) { return material.texture.IsValid(); }));
            EXPECT_TRUE(model.clips.empty());
            ASSERT_EQ(model.sections.size(), 3u);
            ASSERT_EQ(model.influences.size(), 9u);
            EXPECT_EQ(model.bones.size(), 5u);
            Pose pose;
            EvaluatePose(model, -1, 0, pose);
            std::vector<float> translations;
            for (const auto &section : model.sections)
            {
                const auto vertex = model.indices.at(section.first_index);
                const auto joint = model.influences.at(vertex).joints[0];
                translations.push_back(pose.skin.at(joint)[0][3]);
            }
            std::sort(translations.begin(), translations.end());
            EXPECT_EQ(translations, (std::vector<float>{10, 12, 14}));
            EXPECT_NEAR(model.bounds.min_.x_, 10, 1e-5f);
            EXPECT_NEAR(model.bounds.max_.x_, 15, 1e-5f);
            EXPECT_EQ(std::count_if(model.influences.begin(), model.influences.end(),
                          [](const auto &skin) { return skin.weights[1] == 16384; }), 2);
        }
    }
}

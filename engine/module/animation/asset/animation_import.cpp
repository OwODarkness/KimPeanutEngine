#include "animation_import.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>

#include <assimp/Importer.hpp>
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <assimp/version.h>

namespace kpengine::animation
{
    namespace
    {
        void Require(bool valid, const char *message)
        {
            if (!valid)
            {
                throw std::runtime_error(message);
            }
        }

        float Checked(float value)
        {
            Require(std::isfinite(value), "Non-finite skeletal data");
            return value;
        }

        Vector3f Convert(const aiVector3D &v)
        {
            return {Checked(v.x), Checked(v.y), Checked(v.z)};
        }

        Quanternionf Convert(const aiQuaternion &q)
        {
            const float length2 = Checked(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
            Require(length2 > 0, "Zero-length joint rotation");
            return Quanternionf{q.w, q.x, q.y, q.z}.GetNormalizedQuat();
        }

        Matrix4f Convert(const aiMatrix4x4 &m)
        {
            Matrix4f result;
            for (unsigned int row = 0; row < 4; ++row)
            {
                for (unsigned int column = 0; column < 4; ++column)
                {
                    result[row][column] = Checked(m[row][column]);
                }
            }
            return result;
        }

        // Assimp channels use node names. Duplicate names are harmless until referenced.
        using NodeNames = std::unordered_map<std::string, int>;

        std::uint32_t Resolve(const NodeNames &names, const aiString &name)
        {
            const auto it = names.find(name.C_Str());
            if (it == names.end() || it->second < 0)
            {
                throw std::runtime_error(std::string("Missing or ambiguous rig node: ") + name.C_Str());
            }
            return static_cast<std::uint32_t>(it->second);
        }

        std::vector<const aiNode *> ReadHierarchy(Model &model, const aiNode &root, NodeNames &names)
        {
            std::vector<const aiNode *> sources;
            // Iterative preorder keeps each subtree contiguous for the inspector.
            std::vector<std::pair<const aiNode *, int>> pending{{&root, -1}};
            while (!pending.empty())
            {
                const auto [source, parent] = pending.back();
                pending.pop_back();
                const auto &src = *source;
                Node &node = model.nodes.emplace_back();
                node.name = src.mName.C_Str();
                node.parent = parent;
                node.local_bind = Convert(src.mTransformation);
                aiVector3D translation, scale;
                aiQuaternion rotation;
                src.mTransformation.Decompose(scale, rotation, translation);
                node.translation = Convert(translation);
                node.rotation = Convert(rotation);
                node.scale = Convert(scale);
                const int index = static_cast<int>(sources.size());
                const auto [it, inserted] = names.emplace(node.name, index);
                if (!inserted)
                {
                    it->second = -1;
                }
                sources.push_back(source);
                for (unsigned int j = src.mNumChildren; j > 0; --j)
                {
                    pending.emplace_back(src.mChildren[j - 1], index);
                }
            }
            return sources;
        }

        template <typename T, typename Source>
        void ReadKeys(std::vector<Key<T>> &dest, const Source *keys, unsigned int count,
                      double ticks_per_second, float &duration)
        {
            dest.reserve(count);
            for (unsigned int i = 0; i < count; ++i)
            {
                const auto &key = keys[i];
                const float time = Checked(static_cast<float>(key.mTime / ticks_per_second));
                Require(dest.empty() || time >= dest.back().time, "Unordered animation keys");
                Require(key.mInterpolation != aiAnimInterpolation_Cubic_Spline,
                        "Cubic spline tracks require a baked linear export");
                dest.push_back({time, Convert(key.mValue), key.mInterpolation == aiAnimInterpolation_Step});
                duration = std::max(duration, time);
            }
        }

        void ReadClips(Model &model, const aiScene &scene, const NodeNames &names)
        {
            for (unsigned int i = 0; i < scene.mNumAnimations; ++i)
            {
                const aiAnimation &src = *scene.mAnimations[i];
                if (src.mNumChannels == 0)
                {
                    continue;
                }
                Clip &clip = model.clips.emplace_back();
                clip.name = src.mName.length ? src.mName.C_Str() : "Clip " + std::to_string(i + 1);
                const double rate = src.mTicksPerSecond > 0 ? src.mTicksPerSecond : 25.0;
                clip.duration = std::max(0.0f, Checked(static_cast<float>(src.mDuration / rate)));
                for (unsigned int j = 0; j < src.mNumChannels; ++j)
                {
                    const aiNodeAnim &channel = *src.mChannels[j];
                    Track &track = clip.tracks.emplace_back();
                    track.node = Resolve(names, channel.mNodeName);
                    ReadKeys(track.translations, channel.mPositionKeys, channel.mNumPositionKeys, rate, clip.duration);
                    ReadKeys(track.rotations, channel.mRotationKeys, channel.mNumRotationKeys, rate, clip.duration);
                    ReadKeys(track.scales, channel.mScalingKeys, channel.mNumScalingKeys, rate, clip.duration);
                }
            }
        }

        image_io::ImageBuffer ReadTexture(const aiScene &scene, const std::filesystem::path &folder,
                                          const char *reference)
        {
            image_io::ImageDecodeResult decoded;
            if (const aiTexture *image = scene.GetEmbeddedTexture(reference))
            {
                Require(image->pcData != nullptr, "Empty embedded base color texture");
                if (image->mHeight != 0)
                {
                    image_io::ImageBuffer result;
                    result.width = image->mWidth;
                    result.height = image->mHeight;
                    result.pixels.reserve(result.ExpectedByteCount());
                    for (std::size_t y = result.height; y > 0; --y)
                    {
                        for (std::size_t x = 0; x < result.width; ++x)
                        {
                            const auto &p = image->pcData[(y - 1) * result.width + x];
                            result.pixels.insert(result.pixels.end(), {p.r, p.g, p.b, p.a});
                        }
                    }
                    return result;
                }
                decoded = image_io::DecodeImageMemory(
                    {reinterpret_cast<const std::byte *>(image->pcData), image->mWidth});
            }
            else
            {
                // Keep the native wide path on Windows. The codec's file API uses narrow fopen.
                const std::u8string_view relative{reinterpret_cast<const char8_t *>(reference)};
                const auto path = folder / std::filesystem::path(relative);
                std::ifstream input(path.lexically_normal(), std::ios::binary | std::ios::ate);
                const std::streamoff size = input.tellg();
                if (size <= 0 || size > std::numeric_limits<int>::max())
                {
                    return {};
                }
                std::vector<std::byte> bytes(static_cast<std::size_t>(size));
                if (!input.seekg(0).read(reinterpret_cast<char *>(bytes.data()), size))
                {
                    return {};
                }
                decoded = image_io::DecodeImageMemory(bytes);
            }
            // Missing or unsupported textures still allow a material color preview.
            if (!decoded.result.success || decoded.image.format != image_io::ImagePixelFormat::Rgba8)
            {
                return {};
            }
            return std::move(decoded.image);
        }

        void ReadMaterials(Model &model, const aiScene &scene, const std::filesystem::path &folder)
        {
            for (unsigned int i = 0; i < scene.mNumMaterials; ++i)
            {
                const aiMaterial &src = *scene.mMaterials[i];
                Material &material = model.materials.emplace_back();
                aiColor4D color{1, 1, 1, 1};
                if (src.Get(AI_MATKEY_BASE_COLOR, color) != AI_SUCCESS)
                {
                    (void)src.Get(AI_MATKEY_COLOR_DIFFUSE, color);
                }
                material.base_color = {Checked(color.r), Checked(color.g), Checked(color.b), Checked(color.a)};
                aiString texture;
                if (src.GetTexture(aiTextureType_BASE_COLOR, 0, &texture) == AI_SUCCESS ||
                    src.GetTexture(aiTextureType_DIFFUSE, 0, &texture) == AI_SUCCESS)
                {
                    material.texture = ReadTexture(scene, folder, texture.C_Str());
                }
            }
        }

        std::uint16_t PaletteIndex(Model &model, std::uint32_t node, const Matrix4f &offset)
        {
            for (std::size_t i = 0; i < model.bones.size(); ++i)
            {
                if (model.bones[i].node == node && model.bones[i].inverse_bind == offset)
                {
                    return static_cast<std::uint16_t>(i);
                }
            }
            Require(model.bones.size() <= std::numeric_limits<std::uint16_t>::max(), "Too many joint bindings");
            model.bones.push_back({node, offset});
            return static_cast<std::uint16_t>(model.bones.size() - 1);
        }

        struct VertexWeights
        {
            std::array<float, 4> values{};
            std::array<std::uint16_t, 4> joints{};

            void Insert(std::uint16_t joint, float weight)
            {
                for (std::size_t i = 0; i < values.size(); ++i)
                {
                    if (weight > values[i])
                    {
                        std::swap(weight, values[i]);
                        std::swap(joint, joints[i]);
                    }
                }
            }

            Influence Pack() const
            {
                const double sum = static_cast<double>(values[0]) + values[1] + values[2] + values[3];
                Influence result{joints, {}};
                // Give the largest weight the rounding residue, preserving a unit sum.
                unsigned int remainder = 65535;
                for (std::size_t i = 1; i < values.size(); ++i)
                {
                    result.weights[i] = static_cast<std::uint16_t>(std::round(values[i] / sum * 65535));
                    remainder -= result.weights[i];
                }
                result.weights[0] = static_cast<std::uint16_t>(remainder);
                return result;
            }
        };

        Matrix4f FbxMeshBindCorrection(const Model &model, std::uint32_t owner)
        {
            // Assimp 5.4.3 FBXConverter::ConvertNodes passes the source parent's
            // local transform to ConvertCluster in place of the mesh's global bind.
            const auto &nodes = model.nodes;
            int parent = nodes[owner].parent;
            const auto pivot_prefix = nodes[owner].name + "_$AssimpFbx$_";
            while (parent >= 0 && nodes[parent].name.starts_with(pivot_prefix))
                parent = nodes[parent].parent;

            Matrix4f mesh_bind = nodes[owner].local_bind;
            for (int i = nodes[owner].parent; i >= 0; i = nodes[i].parent)
                mesh_bind = nodes[i].local_bind * mesh_bind;
            return parent < 0 ? mesh_bind : nodes[parent].local_bind.Inverse() * mesh_bind;
        }

        bool ReadMesh(Model &model, const aiMesh &src, std::uint32_t owner, const NodeNames &names,
                      const Matrix4f *bind_correction)
        {
            Require(src.HasPositions() && src.HasNormals(), "Mesh has no positions or normals");
            Require(src.mMaterialIndex < model.materials.size(), "Invalid skinned material index");
            constexpr auto max_index = std::numeric_limits<std::uint32_t>::max();
            Require(src.mNumVertices <= max_index - model.vertices.size() &&
                    src.mNumFaces <= (max_index - model.indices.size()) / 3, "Skinned mesh exceeds index range");

            std::vector<VertexWeights> weights(src.mNumVertices);
            for (unsigned int i = 0; i < src.mNumBones; ++i)
            {
                const aiBone &bone = *src.mBones[i];
                Matrix4f offset = Convert(bone.mOffsetMatrix);
                if (bind_correction)
                    offset = offset * *bind_correction;
                const auto joint = PaletteIndex(model, Resolve(names, bone.mName), offset);
                for (unsigned int j = 0; j < bone.mNumWeights; ++j)
                {
                    const auto &w = bone.mWeights[j];
                    Require(w.mVertexId < weights.size() && Checked(w.mWeight) >= 0, "Invalid joint weight");
                    weights[w.mVertexId].Insert(joint, w.mWeight);
                }
            }

            const auto base = static_cast<std::uint32_t>(model.vertices.size());
            bool weighted = false;
            std::optional<std::uint16_t> rigid;
            for (unsigned int i = 0; i < src.mNumVertices; ++i)
            {
                if (weights[i].values[0] == 0)
                {
                    // A rigid accessory follows its mesh node.
                    if (!rigid)
                    {
                        rigid = PaletteIndex(model, owner, Matrix4f::Identity());
                    }
                    weights[i].Insert(*rigid, 1);
                }
                else
                {
                    weighted = true;
                }
                model.influences.push_back(weights[i].Pack());
                const auto uv = src.HasTextureCoords(0) ? src.mTextureCoords[0][i] : aiVector3D{};
                model.vertices.push_back({Convert(src.mVertices[i]), Convert(src.mNormals[i]),
                                          {Checked(uv.x), Checked(uv.y)}});
            }

            Section section{static_cast<std::uint32_t>(model.indices.size()), 0, src.mMaterialIndex};
            for (unsigned int i = 0; i < src.mNumFaces; ++i)
            {
                const aiFace &face = src.mFaces[i];
                Require(face.mNumIndices == 3, "Expected triangulated skin geometry");
                for (unsigned int j = 0; j < 3; ++j)
                {
                    Require(face.mIndices[j] < src.mNumVertices, "Invalid triangle index");
                    model.indices.push_back(base + face.mIndices[j]);
                }
            }
            section.index_count = static_cast<std::uint32_t>(model.indices.size()) - section.first_index;
            model.sections.push_back(section);
            return weighted;
        }

        spatial::AABB ReferenceBounds(const Model &model)
        {
            Pose pose;
            EvaluatePose(model, -1, 0, pose);
            spatial::AABB bounds;
            for (std::size_t i = 0; i < model.vertices.size(); ++i)
            {
                const Influence &skin = model.influences[i];
                const Vector4f vertex{model.vertices[i].position, 1};
                Vector4f position{};
                for (std::size_t k = 0; k < skin.weights.size() && skin.weights[k] != 0; ++k)
                {
                    position += (pose.skin[skin.joints[k]] * vertex) * (skin.weights[k] / 65535.0f);
                }
                const Vector3f p{Checked(position.x_), Checked(position.y_), Checked(position.z_)};
                if (i == 0)
                {
                    bounds = {p, p};
                }
                bounds.ExpandToInclude(p);
            }
            return bounds;
        }
    }

    Model ImportModel(const std::filesystem::path &path)
    {
        auto ext = path.extension().u8string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](char8_t c) { return static_cast<char8_t>(std::tolower(c)); });
        Require(ext == u8".glb" || ext == u8".gltf" || ext == u8".fbx", "Select a rigged GLB, glTF or FBX model");
        Assimp::Importer importer;
        const auto source = path.u8string();
        const aiScene *scene = importer.ReadFile(reinterpret_cast<const char *>(source.c_str()),
                                                aiProcess_Triangulate | aiProcess_GenSmoothNormals |
                                                aiProcess_SortByPType | aiProcess_ValidateDataStructure);
        if (!scene || !scene->mRootNode || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) != 0)
        {
            throw std::runtime_error(std::string("Could not import rig: ") + importer.GetErrorString());
        }

        Model model;
        NodeNames names;
        const auto sources = ReadHierarchy(model, *scene->mRootNode, names);
        ReadClips(model, *scene, names);
        ReadMaterials(model, *scene, path.parent_path());
        const bool correct_fbx_bind = ext == u8".fbx" && aiGetVersionMajor() == 5 &&
                                      aiGetVersionMinor() == 4 && aiGetVersionPatch() == 3;
        bool has_skin = false;
        for (std::uint32_t i = 0; i < sources.size(); ++i)
        {
            const aiNode &node = *sources[i];
            std::optional<Matrix4f> bind_correction;
            for (unsigned int j = 0; j < node.mNumMeshes; ++j)
            {
                const auto &mesh = *scene->mMeshes[node.mMeshes[j]];
                if ((mesh.mPrimitiveTypes & aiPrimitiveType_TRIANGLE) != 0)
                {
                    if (correct_fbx_bind && mesh.HasBones() && !bind_correction)
                        bind_correction = FbxMeshBindCorrection(model, i);
                    has_skin |= ReadMesh(model, mesh, i, names, bind_correction ? &*bind_correction : nullptr);
                }
            }
        }
        Require(has_skin && !model.indices.empty(), "No skinned triangle mesh found in the selected model");
        model.bounds = ReferenceBounds(model);
        return model;
    }
}

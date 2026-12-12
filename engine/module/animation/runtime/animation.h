#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "image_io/image_io.h"
#include "math/math_header.h"
#include "spatial/aabb.h"

namespace kpengine::animation
{
    struct Node
    {
        std::string name;
        int parent = -1;
        Matrix4f local_bind = Matrix4f::Identity();
        Vector3f translation{};
        Quanternionf rotation{1, 0, 0, 0};
        Vector3f scale{1, 1, 1};
    };

    // Bind offsets belong to the mesh, so several entries may reference one node.
    struct Bone
    {
        std::uint32_t node = 0;
        Matrix4f inverse_bind = Matrix4f::Identity();
    };

    struct Vertex
    {
        Vector3f position;
        Vector3f normal;
        Vector2f uv;
    };

    struct Influence
    {
        std::array<std::uint16_t, 4> joints{};
        std::array<std::uint16_t, 4> weights{}; // UNORM, sum = 65535
    };

    struct Section
    {
        std::uint32_t first_index = 0;
        std::uint32_t index_count = 0;
        std::uint32_t material = 0;
    };

    struct Material
    {
        Vector4f base_color{1, 1, 1, 1};
        image_io::ImageBuffer texture;
    };

    template <typename T>
    struct Key
    {
        float time;
        T value;
        bool step = false;
    };

    struct Track
    {
        std::uint32_t node = 0;
        std::vector<Key<Vector3f>> translations;
        std::vector<Key<Quanternionf>> rotations;
        std::vector<Key<Vector3f>> scales;
    };

    struct Clip
    {
        std::string name;
        float duration = 0.0f;
        std::vector<Track> tracks;
    };

    // Immutable after import. Nodes include unweighted parents in hierarchy order.
    struct Model
    {
        std::vector<Node> nodes;
        std::vector<Bone> bones;
        std::vector<Clip> clips;
        std::vector<Vertex> vertices;
        std::vector<Influence> influences;
        std::vector<std::uint32_t> indices;
        std::vector<Section> sections;
        std::vector<Material> materials;
        spatial::AABB bounds;
    };

    struct Pose
    {
        std::vector<Matrix4f> locals;
        std::vector<Matrix4f> globals;
        std::vector<Matrix4f> skin;
    };

    // -1 selects the reference pose. Times are in seconds and clamp to the clip.
    void EvaluatePose(const Model &model, int clip, float seconds, Pose &pose);
}

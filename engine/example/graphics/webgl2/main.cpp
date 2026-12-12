#include "render/passes/unlit_mesh_pass.h"
#include "resource/shader_defines.h"
#include <emscripten/html5.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace
{
    using namespace kpengine;
    constexpr auto api = GraphicsAPIType::GRAPHICS_API_WEBGL2;

    render::UnlitMeshProduct MakeProduct()
    {
        render::UnlitMeshProduct product{};
        auto &mesh = product.mesh;
        auto face = [&](Vector3f a, Vector3f b, Vector3f c, Vector3f d) {
            const auto start = uint32_t(mesh.vertices.size());
            mesh.vertices.push_back({a, {}, {0, 0}});
            mesh.vertices.push_back({b, {}, {1, 0}});
            mesh.vertices.push_back({c, {}, {1, 1}});
            mesh.vertices.push_back({d, {}, {0, 1}});
            for (uint32_t index : {0, 1, 2, 2, 3, 0}) mesh.indices.push_back(start + index);
        };
        face({-1,-1,-1}, {1,-1,-1}, {1,1,-1}, {-1,1,-1});
        face({1,-1,1}, {-1,-1,1}, {-1,1,1}, {1,1,1});
        face({1,-1,-1}, {1,-1,1}, {1,1,1}, {1,1,-1});
        face({-1,-1,1}, {-1,-1,-1}, {-1,1,-1}, {-1,1,1});
        face({-1,1,-1}, {1,1,-1}, {1,1,1}, {-1,1,1});
        face({-1,-1,1}, {1,-1,1}, {1,-1,-1}, {-1,-1,-1});
        mesh.sections.push_back({0, 36, 0});
        auto &image = product.texture;
        image.width = image.height = 2;
        image.format = TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM;
        image.pixels = {36, 187, 176, 255, 62, 110, 234, 255,
                        255, 188, 81, 255, 247, 97, 85, 255};

        product.vertex = {ShaderStage::SHADER_STAGE_VERTEX, api, {}, R"(#version 300 es
layout(location=0) in vec3 position;
layout(location=1) in vec2 uv;
layout(std140) uniform kp_block_0_0 { mat4 transform; };
out vec2 texcoord;
void main() {
    texcoord = uv;
    gl_Position = transform * vec4(position, 1.0);
})"};
        product.fragment = {ShaderStage::SHADER_STAGE_FRAGMENT, api, {}, R"(#version 300 es
precision highp float;
in vec2 texcoord;
uniform sampler2D kp_texture_1_0;
out vec4 color;
void main() {
    vec2 edge = min(texcoord, 1.0 - texcoord);
    float rim = smoothstep(0.0, 0.012, min(edge.x, edge.y));
    color = vec4(texture(kp_texture_1_0, texcoord).rgb * (0.68 + 0.32 * rim), 1.0);
})"};
        product.fullscreen_vertex = {ShaderStage::SHADER_STAGE_VERTEX, api, {}, R"(#version 300 es
layout(location=0) in vec2 position;
layout(location=1) in vec2 uv;
out vec2 texcoord;
void main() {
    texcoord = uv;
    gl_Position = vec4(position, 0.0, 1.0);
})"};
        product.fullscreen_fragment = {ShaderStage::SHADER_STAGE_FRAGMENT, api, {}, R"(#version 300 es
precision highp float;
in vec2 texcoord;
uniform sampler2D kp_texture_0_0;
out vec4 color;
void main() { color = texture(kp_texture_0_0, texcoord); }
)"};
        const std::array<std::string, 1> defines{"KP_GRAPHICS_API_WEBGL2 1"};
        for (auto *stage : {&product.vertex, &product.fragment, &product.fullscreen_vertex, &product.fullscreen_fragment})
            if (!resource::PrepareWebGL2Source(stage->source, defines)) return {};
        return product;
    }

    struct Example
    {
        std::unique_ptr<graphics::RenderBackend> backend = graphics::RenderBackend::CreateGraphicsBackEnd(api);
        render::UnlitMeshProduct product = MakeProduct();
        render::UnlitMeshPass pass;
        uint64_t generation{};
        double start = -1;

        bool Stop()
        {
            std::fprintf(stderr, "WebGL 2: %s\n", backend->GetValidationDiagnostic().value_or("Scene failed").c_str());
            backend->WaitIdle();
            pass.Cleanup(*backend);
            backend->Cleanup();
            return false;
        }

        bool Frame(double now)
        {
            if (!backend->IsFrameReady())
                return !backend->GetValidationDiagnostic() || Stop();
            if (generation != backend->GetDeviceGeneration())
            {
                if (!pass.Initialize(*backend, product)) return Stop();
                generation = backend->GetDeviceGeneration();
                start = now;
            }
            const auto extent = backend->GetRenderExtent();
            const float scale = 0.45f * std::min(extent.width, extent.height);
            const float x = scale / extent.width, y = scale / extent.height;
            const float angle = float(now - start) * 0.0006f;
            const float c = std::cos(angle), s = std::sin(angle);
            const float tilt = 0.55f * std::sin(angle * 0.7f);
            const float u = std::cos(tilt), v = std::sin(tilt);
            constexpr float z = 0.45f;
            const std::array<float, 16> matrix{
                x*c, y*v*s, -z*u*s, 0,
                0,   y*u,    z*v,   0,
                x*s, -y*v*c, z*u*c, 0,
                0,   0,      0,     1};
            backend->BeginFrame();
            const bool drawn = pass.Record(*backend, matrix);
            backend->EndFrame();
            if (!drawn || backend->GetValidationDiagnostic()) return Stop();
            if (now == start)
                std::printf("WebGL 2 frame ready (generation %llu)\n", static_cast<unsigned long long>(generation));
            return true;
        }
    };
}

int main()
{
    static Example app;
    static char canvas[] = "#canvas";
    if (!app.backend) return 1;
    app.backend->Initialize(canvas);
    if (!app.backend->GetCommandRecorder())
    {
        app.Stop();
        return 1;
    }
    emscripten_request_animation_frame_loop([](double now, void *user) {
        return static_cast<Example *>(user)->Frame(now);
    }, &app);
    return 0;
}

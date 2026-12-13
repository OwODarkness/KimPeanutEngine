#include "webgl2_backend.h"
#include <algorithm>

namespace kpengine::graphics
{
    bool WebGL2Backend::Fail(std::string message)
    {
        if (!error_) error_ = std::move(message);
        return false;
    }

    void WebGL2Backend::Initialize(WindowHandle window)
    {
        if (context_) return;
        error_.reset();
        if (!window || !*static_cast<const char *>(window))
        {
            Fail("Missing canvas selector");
            return;
        }
        canvas_ = static_cast<const char *>(window);
        EmscriptenWebGLContextAttributes attrs;
        emscripten_webgl_init_context_attributes(&attrs);
        attrs.majorVersion = 2;
        attrs.alpha = attrs.antialias = false;
        attrs.depth = attrs.stencil = true;
        context_ = emscripten_webgl_create_context(canvas_.c_str(), &attrs);
        if (context_ <= 0)
        {
            context_ = 0;
            Fail("WebGL 2 context unavailable");
            return;
        }
        auto lost = [](int, const void *, void *user) {
            auto &self = *static_cast<WebGL2Backend *>(user);
            self.ready_ = false;
            self.ResetObjects(true);
            return true;
        };
        auto restored = [](int, const void *, void *user) {
            static_cast<WebGL2Backend *>(user)->Restore();
            return true;
        };
        if (emscripten_set_webglcontextlost_callback(canvas_.c_str(), this, false, lost) != EMSCRIPTEN_RESULT_SUCCESS ||
            emscripten_set_webglcontextrestored_callback(canvas_.c_str(), this, false, restored) != EMSCRIPTEN_RESULT_SUCCESS)
        {
            Fail("Cannot register context lifecycle callbacks");
            Cleanup();
            return;
        }
        Restore();
    }

    void WebGL2Backend::Restore()
    {
        error_.reset();
        EmscriptenWebGLContextAttributes attrs{};
        if (emscripten_webgl_make_context_current(context_) != EMSCRIPTEN_RESULT_SUCCESS ||
            emscripten_webgl_get_context_attributes(context_, &attrs) != EMSCRIPTEN_RESULT_SUCCESS ||
            attrs.majorVersion != 2 || !attrs.depth || !attrs.stencil || attrs.antialias)
        {
            Fail("WebGL 2 requires a single-sample depth/stencil canvas");
            return;
        }
        GLint fragment{}, vertex{};
        glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &alignment_);
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture_);
        glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &max_attributes_);
        glGetIntegerv(GL_MAX_UNIFORM_BUFFER_BINDINGS, &max_blocks_);
        glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &max_units_);
        texture_units_.resize(max_units_);
        glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &fragment);
        glGetIntegerv(GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, &vertex);
        capabilities_.max_sampled_textures_per_shader_stage = std::min(vertex, fragment);
        capabilities_.max_readonly_storage_buffer_bytes = 16ull *
            std::min<uint64_t>(1024, max_texture_) * std::min<uint64_t>(1024, max_texture_);
        capabilities_.storage_buffer_offset_alignment = sizeof(uint32_t) * 4;
        GLint attachments{}, buffers{};
        glGetIntegerv(GL_MAX_COLOR_ATTACHMENTS, &attachments);
        glGetIntegerv(GL_MAX_DRAW_BUFFERS, &buffers);
        capabilities_.max_color_attachments = std::min(max_colors,
            static_cast<uint32_t>(std::max(0, std::min(attachments, buffers))));
        ConfigureTextureFormats(emscripten_webgl_enable_extension(context_, "EXT_color_buffer_float"));
        ++generation_;
        ready_ = true;
        IsFrameReady();
    }

    bool WebGL2Backend::IsFrameReady()
    {
        if (!ready_ || recording_ || emscripten_is_webgl_context_lost(context_)) return false;
        while (completed_ < submitted_)
        {
            const auto result = glClientWaitSync(fences_[completed_ % frames_in_flight], 0, 0);
            if (result == GL_TIMEOUT_EXPIRED) break;
            if (result == GL_WAIT_FAILED)
            {
                ready_ = false;
                return Fail("Submission fence failed");
            }
            CompleteSubmission();
        }
        if (submitted_ - completed_ == frames_in_flight) return false;
        return emscripten_webgl_get_drawing_buffer_size(context_, &width_, &height_) == EMSCRIPTEN_RESULT_SUCCESS &&
               width_ > 0 && height_ > 0;
    }

    void WebGL2Backend::BeginFrame()
    {
        if (!IsFrameReady())
        {
            Fail("Frame slot unavailable");
            return;
        }
        error_.reset();
        recording_ = true;
    }

    void WebGL2Backend::EndFrame()
    {
        if (!recording_) return;
        if (pass_)
        {
            Fail("Unclosed render pass");
            EndRenderTarget();
        }
        recording_ = false;
        auto &fence = fences_[GetCurrentFrameIndex()];
        fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        ++submitted_;
        if (!fence)
        {
            ready_ = false;
            Fail("Could not fence WebGL submission");
        }
        glFlush();
    }

    void WebGL2Backend::Retire(Kind kind, GLuint name)
    {
        if (!name) return;
        if (recording_ || submitted_ != completed_)
        {
            retired_.push_back({kind, name, submitted_ + uint64_t(recording_)});
            return;
        }
        DeleteObject(kind, name);
    }

    void WebGL2Backend::DeleteObject(Kind kind, GLuint name)
    {
        switch (kind)
        {
        case Kind::Buffer: glDeleteBuffers(1, &name); break;
        case Kind::Texture: glDeleteTextures(1, &name); break;
        case Kind::Target: glDeleteFramebuffers(1, &name); break;
        case Kind::Sampler: glDeleteSamplers(1, &name); break;
        case Kind::Program: glDeleteProgram(name); break;
        case Kind::Vao: glDeleteVertexArrays(1, &name); break;
        }
    }

    void WebGL2Backend::CompleteSubmission()
    {
        auto &fence = fences_[completed_ % frames_in_flight];
        if (fence) glDeleteSync(fence);
        fence = nullptr;
        ++completed_;
        while (!retired_.empty() && retired_.front().serial <= completed_)
        {
            const auto &object = retired_.front();
            DeleteObject(object.kind, object.name);
            retired_.pop_front();
        }
        while (!transient_sets_.empty() && transient_sets_.front().first <= completed_)
        {
            sets_.Drop(transient_sets_.front().second);
            transient_sets_.pop_front();
        }
    }

    void WebGL2Backend::WaitIdle()
    {
        if (!context_ || emscripten_is_webgl_context_lost(context_)) return;
        if (recording_)
        {
            Fail("WaitIdle during recording");
            return;
        }
        // Synchronous ownership boundary only. Normal callbacks poll the fence.
        glFinish();
        while (completed_ < submitted_) CompleteSubmission();
        for (const auto &object : retired_) DeleteObject(object.kind, object.name);
        retired_.clear();
        for (const auto &set : transient_sets_) sets_.Drop(set.second);
        transient_sets_.clear();
    }

    void WebGL2Backend::ResetObjects(bool lost)
    {
        recording_ = pass_ = false;
        vertex_array_ = 0;
        if (!lost)
        {
            WaitIdle();
            glUseProgram(0);
            for (auto &[h, obj] : targets_.live) Retire(Kind::Target, obj.fbo);
            for (auto &[h, obj] : images_.live) Retire(Kind::Texture, obj.name);
            for (auto &[h, obj] : buffers_.live)
            {
                Retire(Kind::Buffer, obj.name);
                Retire(Kind::Texture, obj.storage_texture);
            }
            for (auto &[h, obj] : programs_.live)
            {
                RetireVertexArrays(obj);
                Retire(Kind::Program, obj.name);
            }
            for (auto &[h, names] : samplers_.live) RetireSampler(names);
        }
        fences_.fill(nullptr);
        pipeline_ = {};
        target_ = {};
        submitted_ = completed_ = 0;
        retired_.clear();
        transient_sets_.clear();
        targets_.Clear();
        images_.Clear();
        buffers_.Clear();
        meshes_.Clear();
        samplers_.Clear();
        programs_.Clear();
        sets_.Clear();
        bound_.clear();
        capabilities_ = {};
    }

    void WebGL2Backend::Cleanup()
    {
        if (!context_) return;
        emscripten_set_webglcontextlost_callback(canvas_.c_str(), nullptr, false, nullptr);
        emscripten_set_webglcontextrestored_callback(canvas_.c_str(), nullptr, false, nullptr);
        ResetObjects(emscripten_is_webgl_context_lost(context_) ||
                     emscripten_webgl_make_context_current(context_) != EMSCRIPTEN_RESULT_SUCCESS);
        emscripten_webgl_destroy_context(context_);
        context_ = 0;
        ready_ = false;
    }
}

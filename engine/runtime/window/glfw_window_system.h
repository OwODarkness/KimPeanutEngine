#ifndef KPENGINE_RUNTIME_GLFW_WINDOW_SYSTEM_H
#define KPENGINE_RUNTIME_GLFW_WINDOW_SYSTEM_H


#include "window_system.h"

struct GLFWwindow;
namespace kpengine
{
    class GLFW_WindowSystem : public WindowSystem
    {
    public:
        bool Initialize(const WindowCreateInfo &create_info) override;
        void PollEvents() override;
        void SwapBuffers() override;
        WindowCaptureResult CaptureWindow() override;
        WindowHandle GetNativeHandle() const override;
        bool ShouldClose() const override;
        void SetMouseCapture(bool captured) override;
        bool IsMouseCaptured() const override;
        bool SetFullscreen(bool enabled) override;
        bool IsFullscreen() const override;
        void RequestWindowSize(int width, int height) override;
        void Cleanup() override;
        ~GLFW_WindowSystem();

    private:
        static void OnErrorCallback(int error_code, const char *msg);
        static void OnFrameBufferSizeCallback(GLFWwindow *window, int width, int height);
        
        static void OnMouseButtonCallback(GLFWwindow* window, int button, int action, int mods);
        static void OnKeyCallback(GLFWwindow* window, int key, int scancode, int action, int mods);
        static void OnCursorPosCallback(GLFWwindow* window, double xpos, double ypos);
        static void OnScrollCallback(GLFWwindow* window, double xoffset, double yoffset);
    
    private:
        struct WindowedPlacement
        {
            int x = 0, y = 0;
            int width = 0, height = 0;
            bool maximized = false;
        };

        std::optional<WindowedPlacement> windowed_placement_;
        bool should_make_context_ = false;
        GLFWwindow* window_ = nullptr;
        bool mouse_captured_ = false;
    };
}

#endif

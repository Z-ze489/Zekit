#pragma once
#include <Windows.h>
#include <glad/glad.h>

namespace GL {

 /// Which GPU the current OpenGL context actually lands on;
 /// used on dual-GPU machines to verify the discrete GPU is selected.
	struct RendererInfo {
		const char* vendor = "";      /// < GL_VENDOR, e.g. "NVIDIA Corporation" / "Intel"
		const char* renderer = "";    /// < GL_RENDERER, e.g. "NVIDIA GeForce RTX 4060 Laptop GPU/PCIe/SSE2"
		const char* version = "";     /// < GL_VERSION, e.g. "4.6.0 NVIDIA 560.94"
		bool isDiscrete = false;      /// < Determines whether it is a discrete GPU by vendor/renderer keywords
	};

	class GLContext {
	public:
		GLContext() = default;
		~GLContext();

  // Copying forbidden, moving allowed
		GLContext(const GLContext&) = delete;
		GLContext& operator=(const GLContext&) = delete;
		GLContext(GLContext&&) noexcept;
		GLContext& operator=(GLContext&&) noexcept;

        // Attaches the context to the window (calls GetDC internally)
        // major/minor default to 4.6, core profile
        bool Create(HWND hwnd, int major = 4, int minor = 6,
            bool coreProfile = true);

        /// @brief Creates a context in the same share group as `share` and attaches it to `hwnd`.
        /// @param share Existing context; the new context shares named objects with it. Need not be current.
        /// @return false = creation failed; fall back to a standalone context rather than continue with an empty RC.
        /// Both contexts must use the same pixel format, or sharing silently fails.
        bool CreateShared(HWND hwnd, const GLContext& share,
            int major = 4, int minor = 6, bool coreProfile = true);

        // Activates/deactivates
        void MakeCurrent();
        void DoneCurrent();

        // Swaps buffers (needs the window's HDC, which is actually the internal m_hDC)
        void SwapBuffers();

        /// @brief Same as SwapBuffers(), reporting whether ::SwapBuffers succeeded.
        bool SwapBuffersChecked();

        /// @brief Sets the swap interval: 0 = do not wait for vertical blank, 1 = wait (default)
        /// @note Goes through `wglSwapIntervalEXT`;
        /// silently does nothing when the extension is unsupported, so it is only best-effort.
        /// @note Idempotent: if the value equals the previous one, it is not sent again.
        void SetSwapInterval(int interval);

        /// @brief Whether the local driver supports controlling the swap interval (whether wglSwapIntervalEXT was obtained)
        bool canSetSwapInterval() const { return s_swapIntervalSupported; }

        /// @brief The swap interval currently sent (default 1)
        int swapInterval() const { return m_swapInterval; }

        // Queries
        HDC   GetHDC() const { return m_hDC; }
        HGLRC GetHGLRC() const { return m_hRC; }
        HWND  GetHWND() const { return m_hwnd; }
        bool  IsValid() const { return m_hRC != nullptr; }

        /// @brief Actively releases the GL context / DC and returns the HWND to the window system.
        /// @note Must be called before switching backends (UseRenderer);
        /// otherwise vkCreateSwapchainKHR on the same HWND reports VK_ERROR_NATIVE_WINDOW_IN_USE_KHR.
        /// Internally this is Destroy, and the destructor runs it again (idempotent).
        void Release() { Destroy(); }

        // Shader helper functions.
        GLuint compileShader(GLenum type, const char* source);
        GLuint createProgram(const char* vertSrc, const char* fragSrc);

        // Gets the actual version reported by the current context (meaningful only after creation)
        void GetVersion(int& major, int& minor) const;

        /// Queries the renderer actually in use, e.g. to confirm the discrete GPU is selected on dual-GPU machines.
        /// Requires this object to be the current context (after Create() returns and inside exec()).
        /// When unavailable, each string is empty and isDiscrete = false.
        RendererInfo GetRendererInfo() const;

    private:
        // Creates a temporary window + context solely to load WGL extension function pointers
        static bool LoadWGLExtensions();

        /// @brief Common body of `Create` / `CreateShared`
        /// @param shareHGLRC Sharing source; nullptr = create a standalone context
        bool CreateImpl(HWND hwnd, HGLRC shareHGLRC, int major, int minor, bool coreProfile);

        void Destroy();

        HWND  m_hwnd = nullptr;   // Not owned
        HDC   m_hDC = nullptr;   // Obtained from GetDC, ReleaseDC on destruction
        HGLRC m_hRC = nullptr;

        int   m_swapInterval = 1;   /// < Desired swap interval (semantic value)
        /// @brief Whether it was **actually** sent to the driver (see the notes on SetSwapInterval)
        bool  m_swapApplied = false;

        static bool s_wglLoaded;   // Only needs to be loaded once globally
        static bool s_swapIntervalSupported;   /// < Whether wglSwapIntervalEXT was obtained
	};
}

#include "pch.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include "ZeGLApi.h"

#if defined(__ANDROID__)
#  include <android/native_window.h>
#endif

#include "ZeEglContext.h"
#include "include/ZeLog.h"

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <iostream>
#include <atomic>
#include <strings.h>
#include <string>
#include <utility>
#include <vector>

namespace {
    PFNEGLBINDAPIPROC             pEglBindAPI             = nullptr;
    PFNEGLCHOOSECONFIGPROC        pEglChooseConfig        = nullptr;
    PFNEGLCREATECONTEXTPROC       pEglCreateContext       = nullptr;
    PFNEGLCREATEWINDOWSURFACEPROC pEglCreateWindowSurface = nullptr;
    PFNEGLCREATEPBUFFERSURFACEPROC pEglCreatePbufferSurface = nullptr;
    PFNEGLDESTROYCONTEXTPROC      pEglDestroyContext      = nullptr;
    PFNEGLDESTROYSURFACEPROC      pEglDestroySurface      = nullptr;
    PFNEGLGETDISPLAYPROC          pEglGetDisplay          = nullptr;
    PFNEGLGETERRORPROC            pEglGetError            = nullptr;
    PFNEGLGETPLATFORMDISPLAYPROC  pEglGetPlatformDisplay  = nullptr;
    PFNEGLGETPROCADDRESSPROC      pEglGetProcAddress      = nullptr;
    PFNEGLINITIALIZEPROC          pEglInitialize          = nullptr;
    PFNEGLMAKECURRENTPROC         pEglMakeCurrent         = nullptr;
    PFNEGLSWAPBUFFERSPROC         pEglSwapBuffers         = nullptr;
    PFNEGLSWAPINTERVALPROC        pEglSwapInterval        = nullptr;
    PFNEGLTERMINATEPROC           pEglTerminate           = nullptr;

    std::string g_eglError;

    bool LoadEgl() {
        if (pEglInitialize) return true;

        const char* lib =
#if defined(__ANDROID__) || defined(__OHOS__)
            "libEGL.so";
#else
            "libEGL.so.1";
#endif
        if (const char* v = std::getenv("ZEKIT_EGL_LIB"))
            if (*v) lib = v;

        void* h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
        if (!h) {
            g_eglError = std::string("EGL library '") + lib +
                "' not found (install: sudo apt install libegl1). "
                "without it OpenGL cannot start either -- both backends will fail.";
            return false;
        }

#define ZEKIT_EGL_SYM(slot, name)                                          \
        slot = reinterpret_cast<decltype(slot)>(dlsym(h, name));           \
        if (!slot) {                                                       \
            g_eglError = std::string("EGL library is missing entry '") +   \
                         name + "'";                                       \
            return false;                                                  \
        }
        ZEKIT_EGL_SYM(pEglBindAPI,             "eglBindAPI")
        ZEKIT_EGL_SYM(pEglChooseConfig,        "eglChooseConfig")
        ZEKIT_EGL_SYM(pEglCreateContext,       "eglCreateContext")
        ZEKIT_EGL_SYM(pEglCreateWindowSurface, "eglCreateWindowSurface")
        pEglCreatePbufferSurface = reinterpret_cast<PFNEGLCREATEPBUFFERSURFACEPROC>(
            dlsym(h, "eglCreatePbufferSurface"));
        ZEKIT_EGL_SYM(pEglDestroyContext,      "eglDestroyContext")
        ZEKIT_EGL_SYM(pEglDestroySurface,      "eglDestroySurface")
        ZEKIT_EGL_SYM(pEglGetDisplay,          "eglGetDisplay")
        ZEKIT_EGL_SYM(pEglGetError,            "eglGetError")
        ZEKIT_EGL_SYM(pEglGetPlatformDisplay,  "eglGetPlatformDisplay")
        ZEKIT_EGL_SYM(pEglGetProcAddress,      "eglGetProcAddress")
        ZEKIT_EGL_SYM(pEglInitialize,          "eglInitialize")
        ZEKIT_EGL_SYM(pEglMakeCurrent,         "eglMakeCurrent")
        ZEKIT_EGL_SYM(pEglSwapBuffers,         "eglSwapBuffers")
        ZEKIT_EGL_SYM(pEglSwapInterval,        "eglSwapInterval")
        ZEKIT_EGL_SYM(pEglTerminate,           "eglTerminate")
#undef ZEKIT_EGL_SYM

        if (const char* v = std::getenv("ZEKIT_TRACE_LIFECYCLE"))
            if (*v && *v != '0')
                ZEKIT_LOGD("gl", "EGL loaded: %s", lib);
        return true;
    }
}

#define eglBindAPI             pEglBindAPI
#define eglChooseConfig        pEglChooseConfig
#define eglCreateContext       pEglCreateContext
#define eglCreateWindowSurface pEglCreateWindowSurface
#define eglCreatePbufferSurface pEglCreatePbufferSurface
#define eglDestroyContext      pEglDestroyContext
#define eglDestroySurface      pEglDestroySurface
#define eglGetDisplay          pEglGetDisplay
#define eglGetError            pEglGetError
#define eglGetPlatformDisplay  pEglGetPlatformDisplay
#define eglGetProcAddress      pEglGetProcAddress
#define eglInitialize          pEglInitialize
#define eglMakeCurrent         pEglMakeCurrent
#define eglSwapBuffers         pEglSwapBuffers
#define eglSwapInterval        pEglSwapInterval
#define eglTerminate           pEglTerminate

namespace GL {

    namespace {

        void* LoadGlProc(const char* name) {
            void* p = reinterpret_cast<void*>(eglGetProcAddress(name));
            if (p) return p;

            static void* libGL = dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
            if (libGL) p = dlsym(libGL, name);
            return p;
        }

        enum class DeviceClass {
            Discrete,
            Integrated,
            Unknown,
            Software,
        };

        bool Contains(const char* haystack, const char* needle) {
            if (!haystack || !needle || !*needle) return false;
            const size_t n = std::strlen(needle);
            for (const char* p = haystack; *p; ++p) {
                if (::strncasecmp(p, needle, n) == 0) return true;
            }
            return false;
        }

        DeviceClass Classify(const char* s, bool isSoftware) {
            if (isSoftware) return DeviceClass::Software;
            if (Contains(s, "llvmpipe") || Contains(s, "softpipe") ||
                Contains(s, "swrast")   || Contains(s, "swiftshader")) {
                return DeviceClass::Software;
            }
            if (Contains(s, "nvidia") || Contains(s, "amd") ||
                Contains(s, "ati technologies") || Contains(s, "advanced micro devices") ||
                Contains(s, "radeon")) {
                return DeviceClass::Discrete;
            }
            if (Contains(s, "intel")) return DeviceClass::Integrated;
            return DeviceClass::Unknown;
        }

        int Rank(DeviceClass cls, Rhi::Gpu gpu) {
            static const DeviceClass kDiscreteFirst[]   = {
                DeviceClass::Discrete, DeviceClass::Integrated,
                DeviceClass::Unknown,  DeviceClass::Software,
            };
            static const DeviceClass kIntegratedFirst[] = {
                DeviceClass::Integrated, DeviceClass::Discrete,
                DeviceClass::Unknown,    DeviceClass::Software,
            };

            const DeviceClass* order = kDiscreteFirst;
            size_t count = sizeof(kDiscreteFirst) / sizeof(kDiscreteFirst[0]);

            if (gpu == Rhi::Gpu::Integrated) {
                order = kIntegratedFirst;
                count = sizeof(kIntegratedFirst) / sizeof(kIntegratedFirst[0]);
            } else if (gpu == Rhi::Gpu::Discrete) {
                return cls == DeviceClass::Discrete ? 0 : INT_MAX;
            }

            for (size_t i = 0; i < count; ++i) {
                if (order[i] == cls) return static_cast<int>(i);
            }
            return INT_MAX;
        }

        template <size_t N>
        void CopyStr(char (&dst)[N], const char* src) {
            std::snprintf(dst, N, "%s", src ? src : "");
        }

        void ApplyPrimeOffloadEnv(Rhi::Gpu gpu) {
            if (gpu == Rhi::Gpu::Integrated) {
                unsetenv("__NV_PRIME_RENDER_OFFLOAD");
                return;
            }
            if (!std::getenv("__NV_PRIME_RENDER_OFFLOAD")) {
                setenv("__NV_PRIME_RENDER_OFFLOAD", "1", 1);
            }
        }

        const EGLint kConfigAttrs[] = {
            EGL_SURFACE_TYPE,    EGL_WINDOW_BIT,
            EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
            EGL_RED_SIZE,   8,
            EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE,  8,
            EGL_ALPHA_SIZE, 8,
            EGL_NONE
        };

    }

#if defined(__ANDROID__) || defined(__OHOS__)
    bool EglContext::CreateGlesOnNativeWindow(void* nativeWindow,
                                              const char* platformTag,
                                              bool setBuffersGeometry) {
        if (IsValid()) return true;
        if (!nativeWindow) {
            ZEKIT_LOGE("gl", "%s: window is null", platformTag);
            return false;
        }

        if (!LoadEgl()) {
            ZEKIT_LOGE("gl", "%s: %s", platformTag, g_eglError.c_str());
            return false;
        }
        m_deviceInfo = {};

        auto Fail = [this, platformTag](const char* what) {
            ZEKIT_LOGE("gl", "%s: %s (EGL error 0x%x)", platformTag, what,
                static_cast<unsigned>(eglGetError()));
            Destroy();
            return false;
        };

        EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (dpy == EGL_NO_DISPLAY) return Fail("eglGetDisplay(EGL_DEFAULT_DISPLAY) failed");

        EGLint mj = 0, mn = 0;
        if (!eglInitialize(dpy, &mj, &mn)) return Fail("eglInitialize failed");
        if (!eglBindAPI(EGL_OPENGL_ES_API)) return Fail("eglBindAPI(EGL_OPENGL_ES_API) failed");

        const EGLint cfgAttrs[] = {
            EGL_SURFACE_TYPE,    EGL_WINDOW_BIT,
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
            EGL_RED_SIZE,     8,
            EGL_GREEN_SIZE,   8,
            EGL_BLUE_SIZE,    8,
            EGL_ALPHA_SIZE,   8,
            EGL_DEPTH_SIZE,   0,
            EGL_STENCIL_SIZE, 0,
            EGL_NONE
        };
        EGLConfig cfg = nullptr;
        EGLint    nc  = 0;
        if (!eglChooseConfig(dpy, cfgAttrs, &cfg, 1, &nc) || nc == 0)
            return Fail("eglChooseConfig found no GLES3 window config");

        const EGLint ctxAttrs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
        EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttrs);
        if (ctx == EGL_NO_CONTEXT) return Fail("eglCreateContext(GLES3) failed");

        if (setBuffersGeometry) {
#if defined(__ANDROID__)
            EGLint nativeFmt = 0;
            eglGetConfigAttrib(dpy, cfg, EGL_NATIVE_VISUAL_ID, &nativeFmt);
            ANativeWindow_setBuffersGeometry(
                static_cast<ANativeWindow*>(nativeWindow), 0, 0, nativeFmt);
#endif
        }

        EGLSurface surf = eglCreateWindowSurface(dpy, cfg,
            (EGLNativeWindowType)nativeWindow, nullptr);
        if (surf == EGL_NO_SURFACE) return Fail("eglCreateWindowSurface failed");
        if (!eglMakeCurrent(dpy, surf, surf, ctx)) return Fail("eglMakeCurrent failed");

        m_dpy    = dpy;
        m_surf   = surf;
        m_ctx    = ctx;
        m_config = cfg;

        while (glGetError() != GL_NO_ERROR) {}

        const auto str = [](GLenum e) -> const char* {
            const char* s = reinterpret_cast<const char*>(glGetString(e));
            return s ? s : "";
        };
        std::snprintf(m_deviceInfo.name,   sizeof(m_deviceInfo.name),   "%s", str(GL_RENDERER));
        std::snprintf(m_deviceInfo.driver, sizeof(m_deviceInfo.driver), "%s", str(GL_VERSION));
        std::snprintf(m_deviceInfo.api,    sizeof(m_deviceInfo.api),    "OpenGL ES");
        m_deviceInfo.isDiscrete = false;
        m_deviceInfo.valid = true;

        ZEKIT_LOGI("gl", "%s: GLES%d.%d renderer=%s version=%s", platformTag,
            static_cast<int>(mj), static_cast<int>(mn), str(GL_RENDERER), str(GL_VERSION));
        return true;
    }

#if defined(__ANDROID__)
    bool EglContext::CreateAndroid(void* nativeWindow, Rhi::Gpu gpu) {
        (void)gpu;
        return CreateGlesOnNativeWindow(nativeWindow, "CreateAndroid",
                                        true);
    }
#endif

#if defined(__OHOS__)
    bool EglContext::CreateOHOS(void* nativeWindow, Rhi::Gpu gpu) {
        (void)gpu;
        return CreateGlesOnNativeWindow(nativeWindow, "CreateOHOS",
                                        false);
    }
#endif

#endif

    EglContext::~EglContext() {
        Destroy();
    }

#if !defined(__ANDROID__) && !defined(__OHOS__)
    bool EglContext::Create(void* x11Display, unsigned long long xid,
                            int major, int minor, bool coreProfile,
                            Rhi::Gpu gpu, unsigned long nativeVisualId) {
        if (IsValid()) return true;
        if (!x11Display || xid == 0) {
            ZEKIT_LOGE("gl", "Create: missing X11 display or window id");
            return false;
        }

        if (!LoadEgl()) {
            ZEKIT_LOGE("gl", "%s", g_eglError.c_str());
            return false;
        }

        m_deviceInfo = {};

        ApplyPrimeOffloadEnv(gpu);

        auto Fail = [this](const char* what) {
            ZEKIT_LOGE("gl", "%s (EGL error 0x%x)", what,
                static_cast<unsigned>(eglGetError()));
            Destroy();
            return false;
        };

        auto queryDevices = reinterpret_cast<PFNEGLQUERYDEVICESEXTPROC>(
            eglGetProcAddress("eglQueryDevicesEXT"));
        auto deviceString = reinterpret_cast<PFNEGLQUERYDEVICESTRINGEXTPROC>(
            eglGetProcAddress("eglQueryDeviceStringEXT"));

        EGLConfig cfg = nullptr;
        auto prepare = [&](EGLDisplay d) -> bool {
            EGLint mj = 0, mn = 0;
            if (!eglInitialize(d, &mj, &mn)) return false;
            eglBindAPI(EGL_OPENGL_API);
            EGLConfig c = nullptr;
            EGLint nc = 0;
            EGLConfig cands[64] = {};
            if (!eglChooseConfig(d, kConfigAttrs, cands, 64, &nc) || nc == 0) return false;

            c = cands[0];
            if (nativeVisualId != 0) {
                bool matched = false;
                for (EGLint i = 0; i < nc; ++i) {
                    EGLint vid = 0;
                    if (eglGetConfigAttrib(d, cands[i], EGL_NATIVE_VISUAL_ID, &vid)
                        && static_cast<unsigned long>(vid) == nativeVisualId) {
                        c = cands[i];
                        matched = true;
                        break;
                    }
                }
                if (!matched) {
                    ZEKIT_LOGE("gl",
                        "no EGLConfig matches window visual(0x%lx): this window uses a "
                        "32-bit ARGB visual (per-pixel transparent overlay) and this "
                        "driver cannot create a GL surface for it",
                        static_cast<unsigned long>(nativeVisualId));
                    return false;
                }
            }
            cfg = c;
            return true;
        };

        EGLDisplay dpy = EGL_NO_DISPLAY;
        bool pickedByDevice = false;

        if (queryDevices && deviceString) {
            EGLint n = 0;
            if (queryDevices(0, nullptr, &n) && n > 0) {
                std::vector<EGLDeviceEXT> devs(static_cast<size_t>(n));
                if (queryDevices(n, devs.data(), &n)) {
                    std::vector<std::pair<int, EGLDeviceEXT>> cand;
                    cand.reserve(static_cast<size_t>(n));
                    for (EGLint i = 0; i < n; ++i) {
                        const char* vendor = deviceString(devs[i], EGL_VENDOR);
                        const char* exts   = deviceString(devs[i], EGL_EXTENSIONS);
                        const bool soft = Contains(exts, "EGL_MESA_device_software");
                        const int r = Rank(Classify(vendor, soft), gpu);
                        if (r != INT_MAX) cand.emplace_back(r, devs[i]);
                    }
                    std::sort(cand.begin(), cand.end(),
                        [](const std::pair<int, EGLDeviceEXT>& a,
                           const std::pair<int, EGLDeviceEXT>& b) {
                            return a.first < b.first;
                        });

                    for (const auto& c : cand) {
                        EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_DEVICE_EXT,
                                                             c.second, nullptr);
                        if (d == EGL_NO_DISPLAY) continue;
                        if (prepare(d)) {
                            dpy = d;
                            pickedByDevice = true;
                            break;
                        }
                        eglTerminate(d);
                    }
                }
            }
        }

        if (!pickedByDevice) {
            dpy = eglGetPlatformDisplay(EGL_PLATFORM_X11_EXT, x11Display, nullptr);
            if (dpy == EGL_NO_DISPLAY)
                dpy = eglGetDisplay(static_cast<EGLNativeDisplayType>(x11Display));
            if (dpy == EGL_NO_DISPLAY) return Fail("no usable EGL display");
            if (!prepare(dpy)) return Fail("no EGL config for window surface + OpenGL");

            if (gpu == Rhi::Gpu::Discrete) {
                ZEKIT_LOGW("gl",
                    "no GPU can present to an X11 window through EGL_PLATFORM_DEVICE_EXT "
                    "on this driver; trying the platform-default display instead");
            }
        }

        m_dpy = dpy;

        EGLSurface surf = eglCreateWindowSurface(
            dpy, cfg, static_cast<EGLNativeWindowType>(xid), nullptr);
        if (surf == EGL_NO_SURFACE)
            return Fail("eglCreateWindowSurface failed");

        EGLContext ctx = EGL_NO_CONTEXT;
        if (coreProfile) {
            const EGLint attrs[] = {
                EGL_CONTEXT_MAJOR_VERSION, major,
                EGL_CONTEXT_MINOR_VERSION, minor,
                EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
                EGL_NONE
            };
            ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, attrs);
        }
        if (ctx == EGL_NO_CONTEXT && coreProfile) {
            const EGLint attrs[] = {
                EGL_CONTEXT_MAJOR_VERSION, 3,
                EGL_CONTEXT_MINOR_VERSION, 3,
                EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
                EGL_NONE
            };
            ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, attrs);
        }
        if (ctx == EGL_NO_CONTEXT) {
            const EGLint attrs[] = { EGL_NONE };
            ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, attrs);
        }
        if (ctx == EGL_NO_CONTEXT)
            return Fail("eglCreateContext failed");

        m_surf   = surf;
        m_ctx    = ctx;
        m_config = cfg;

        if (!eglMakeCurrent(dpy, surf, surf, ctx))
            return Fail("eglMakeCurrent failed");

        if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(&LoadGlProc)))
            return Fail("gladLoadGLLoader failed");

        const char* vendor   = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
        const char* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        const char* version  = reinterpret_cast<const char*>(glGetString(GL_VERSION));

        CopyStr(m_deviceInfo.name,   renderer ? renderer : "(unknown renderer)");
        CopyStr(m_deviceInfo.driver, version  ? version  : "(unknown version)");
        CopyStr(m_deviceInfo.api,    "OpenGL");
        m_deviceInfo.isDiscrete =
            Classify(vendor, false) == DeviceClass::Discrete ||
            Classify(renderer, false) == DeviceClass::Discrete;
        m_deviceInfo.valid = true;

        if (gpu == Rhi::Gpu::Discrete && !m_deviceInfo.isDiscrete) {
            ZEKIT_LOGE("gl",
                "Gpu::Discrete requested but the actual GL renderer is '%s' "
                "(not a discrete GPU). __NV_PRIME_RENDER_OFFLOAD=1 was already set "
                "before creation, so PRIME offload did not expose the discrete GPU. "
                "Common causes: no NVIDIA discrete GPU or driver missing (check nvidia-smi); "
                "the X screen is not driven by NVIDIA (hybrid laptops need PRIME offload "
                "configured); or use Rhi::Api::Vulkan instead, where per-GPU selection is "
                "done precisely by the library without environment variables or driver "
                "configuration (also the library's default backend)",
                m_deviceInfo.name);
            Destroy();
            return false;
        }

        return true;
    }

    bool EglContext::CreateOffscreen(void* x11Display,
                                     int major, int minor, bool coreProfile,
                                     Rhi::Gpu gpu) {
        if (IsValid()) return true;
        if (!LoadEgl()) {
            ZEKIT_LOGE("gl", "CreateOffscreen: %s", g_eglError.c_str());
            return false;
        }
        m_deviceInfo = {};
        ApplyPrimeOffloadEnv(gpu);

        auto makeContext = [&](EGLDisplay d, EGLConfig cfg) -> EGLContext {
            EGLContext ctx = EGL_NO_CONTEXT;
            if (coreProfile) {
                const EGLint attrs[] = {
                    EGL_CONTEXT_MAJOR_VERSION, major,
                    EGL_CONTEXT_MINOR_VERSION, minor,
                    EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
                    EGL_NONE
                };
                ctx = eglCreateContext(d, cfg, EGL_NO_CONTEXT, attrs);
            }
            if (ctx == EGL_NO_CONTEXT && coreProfile) {
                const EGLint attrs[] = {
                    EGL_CONTEXT_MAJOR_VERSION, 3,
                    EGL_CONTEXT_MINOR_VERSION, 3,
                    EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
                    EGL_NONE
                };
                ctx = eglCreateContext(d, cfg, EGL_NO_CONTEXT, attrs);
            }
            if (ctx == EGL_NO_CONTEXT) {
                const EGLint attrs[] = { EGL_NONE };
                ctx = eglCreateContext(d, cfg, EGL_NO_CONTEXT, attrs);
            }
            return ctx;
        };

        const EGLint kSurfacelessAttrs[] = {
            EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
            EGL_NONE
        };
        const EGLint kPbufferAttrs[] = {
            EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
            EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
            EGL_NONE
        };

        auto fillDeviceInfo = [this]() -> bool {
            if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(&LoadGlProc))) {
                Destroy();
                return false;
            }
            const char* vendor = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
            const char* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
            const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
            CopyStr(m_deviceInfo.name, renderer ? renderer : "(unknown renderer)");
            CopyStr(m_deviceInfo.driver, version ? version : "(unknown version)");
            CopyStr(m_deviceInfo.api, "OpenGL");
            m_deviceInfo.isDiscrete =
                Classify(vendor, false) == DeviceClass::Discrete ||
                Classify(renderer, false) == DeviceClass::Discrete;
            m_deviceInfo.valid = true;
            return true;
        };

        auto tryDisplay = [&](EGLDisplay d, const EGLint* cfgAttrs, bool allowSurface) -> bool {
            if (d == EGL_NO_DISPLAY) return false;
            EGLint mj = 0, mn = 0;
            if (!eglInitialize(d, &mj, &mn)) return false;
            if (!eglBindAPI(EGL_OPENGL_API)) return false;

            EGLConfig cands[64] = {};
            EGLint nc = 0;
            if (!eglChooseConfig(d, cfgAttrs, cands, 64, &nc) || nc == 0) return false;

            for (EGLint i = 0; i < nc; ++i) {
                EGLContext ctx = makeContext(d, cands[i]);
                if (ctx == EGL_NO_CONTEXT) continue;

                EGLSurface surf = EGL_NO_SURFACE;
                if (allowSurface && pEglCreatePbufferSurface) {
                    const EGLint pb[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
                    surf = eglCreatePbufferSurface(d, cands[i], pb);
                }
                if (!eglMakeCurrent(d, surf, surf, ctx)) {
                    if (surf != EGL_NO_SURFACE) eglDestroySurface(d, surf);
                    eglDestroyContext(d, ctx);
                    continue;
                }

                m_dpy = d;
                m_surf = (surf == EGL_NO_SURFACE) ? nullptr : surf;
                m_ctx = ctx;
                m_config = cands[i];
                // The offscreen display may alias the host window's EGLDisplay; never terminate it on release.
                m_ownsDisplay = false;
                m_offscreen = (surf == EGL_NO_SURFACE);
                return fillDeviceInfo();
            }
            return false;
        };

        EGLDisplay surfaceless = EGL_NO_DISPLAY;
        if (pEglGetPlatformDisplay) {
#ifdef EGL_PLATFORM_SURFACELESS_MESA
            surfaceless = eglGetPlatformDisplay(
                static_cast<EGLenum>(EGL_PLATFORM_SURFACELESS_MESA),
                EGL_DEFAULT_DISPLAY, nullptr);
#endif
        }
        if (tryDisplay(surfaceless, kSurfacelessAttrs, false)) return true;

        if (x11Display) {
            EGLDisplay d = eglGetPlatformDisplay
                ? eglGetPlatformDisplay(EGL_PLATFORM_X11_EXT, x11Display, nullptr)
                : EGL_NO_DISPLAY;
            if (d != EGL_NO_DISPLAY && tryDisplay(d, kPbufferAttrs, true)) return true;
        }

        EGLDisplay def = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (def != EGL_NO_DISPLAY) {
            if (tryDisplay(def, kPbufferAttrs, true)) return true;
            if (tryDisplay(def, kSurfacelessAttrs, false)) return true;
        }

        ZEKIT_LOGW("gl", "CreateOffscreen: no usable EGL display/context (EGL error 0x%x)",
            static_cast<unsigned>(pEglGetError ? pEglGetError() : 0));
        return false;
    }

#endif // !__ANDROID__ && !__OHOS__

#if defined(ZEKIT_HAS_WAYLAND)
    // Wayland GL surface. wl_egl_window lives in libwayland-egl and the
    // platform-surface entry point is an EXT (loaded via eglGetProcAddress),
    // so neither needs a compile-time header beyond the opaque void* handles.
    namespace {
        struct WaylandEglFns {
            void* (*create)(void* surface, int w, int h) = nullptr;
            void  (*destroy)(void* window) = nullptr;
            void  (*resize)(void* window, int w, int h, int dx, int dy) = nullptr;
            PFNEGLCREATEPLATFORMWINDOWSURFACEPROC createSurface = nullptr;

            bool Load() {
                if (create) return true;
                static void* lib = dlopen("libwayland-egl.so.1", RTLD_NOW | RTLD_LOCAL);
                if (!lib) lib = dlopen("libwayland-egl.so", RTLD_NOW | RTLD_LOCAL);
                if (!lib) return false;
                create  = reinterpret_cast<decltype(create)>(dlsym(lib, "wl_egl_window_create"));
                destroy = reinterpret_cast<decltype(destroy)>(dlsym(lib, "wl_egl_window_destroy"));
                resize  = reinterpret_cast<decltype(resize)>(dlsym(lib, "wl_egl_window_resize"));
                createSurface = reinterpret_cast<PFNEGLCREATEPLATFORMWINDOWSURFACEPROC>(
                    eglGetProcAddress("eglCreatePlatformWindowSurfaceEXT"));
                return create && destroy && resize && createSurface;
            }
        };
        WaylandEglFns& WlEgl() { static WaylandEglFns f; return f; }
    }

    bool EglContext::CreateWayland(void* waylandDisplay, void* waylandSurface,
                                   int width, int height,
                                   int major, int minor, bool coreProfile,
                                   Rhi::Gpu gpu) {
        if (IsValid()) return true;
        if (!waylandDisplay || !waylandSurface || width <= 0 || height <= 0) {
            ZEKIT_LOGE("gl", "CreateWayland: missing wl_display / wl_surface / size");
            return false;
        }
        if (!LoadEgl()) { ZEKIT_LOGE("gl", "%s", g_eglError.c_str()); return false; }
        auto& fns = WlEgl();
        if (!fns.Load()) {
            ZEKIT_LOGE("gl",
                "wl_egl_window / eglCreatePlatformWindowSurfaceEXT unavailable "
                "(install libwayland-egl-backend-dev + a Mesa EGL driver)");
            return false;
        }

        m_deviceInfo = {};
        auto Fail = [this](const char* what) {
            ZEKIT_LOGE("gl", "%s (EGL error 0x%x)", what,
                static_cast<unsigned>(eglGetError()));
            Destroy();
            return false;
        };

        // Wayland platform display -- do NOT go through EGL_PLATFORM_DEVICE_EXT:
        // a device display cannot present to a wl_surface on mainstream drivers.
        EGLDisplay dpy = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_EXT,
                                               waylandDisplay, nullptr);
        if (dpy == EGL_NO_DISPLAY) return Fail("no Wayland EGL display");

        EGLint mj = 0, mn = 0;
        if (!eglInitialize(dpy, &mj, &mn)) return Fail("eglInitialize failed on Wayland display");
        eglBindAPI(EGL_OPENGL_API);

        EGLConfig cfg = nullptr;
        EGLint nc = 0;
        EGLConfig cands[64] = {};
        if (!eglChooseConfig(dpy, kConfigAttrs, cands, 64, &nc) || nc == 0)
            return Fail("no EGL config for Wayland window surface");
        cfg = cands[0];

        void* wlwin = fns.create(waylandSurface, width, height);
        if (!wlwin) return Fail("wl_egl_window_create failed");

        EGLSurface surf = fns.createSurface(dpy, cfg, wlwin, nullptr);
        if (surf == EGL_NO_SURFACE) { fns.destroy(wlwin); return Fail("eglCreatePlatformWindowSurface failed"); }

        EGLContext ctx = EGL_NO_CONTEXT;
        if (coreProfile) {
            const EGLint attrs[] = {
                EGL_CONTEXT_MAJOR_VERSION, major,
                EGL_CONTEXT_MINOR_VERSION, minor,
                EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
                EGL_NONE
            };
            ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, attrs);
        }
        if (ctx == EGL_NO_CONTEXT) {
            const EGLint attrs[] = { EGL_CONTEXT_MAJOR_VERSION, 3,
                                     EGL_CONTEXT_MINOR_VERSION, 3,
                                     EGL_CONTEXT_OPENGL_PROFILE_MASK,
                                     EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE };
            ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, attrs);
        }
        if (ctx == EGL_NO_CONTEXT) {
            const EGLint attrs[] = { EGL_NONE };
            ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, attrs);
        }
        if (ctx == EGL_NO_CONTEXT) { fns.destroy(wlwin); return Fail("eglCreateContext failed"); }

        m_dpy = dpy;
        m_surf = surf;
        m_ctx = ctx;
        m_config = cfg;
        m_wlWindow = wlwin;
        m_ownsDisplay = true;

        if (!eglMakeCurrent(dpy, surf, surf, ctx)) return Fail("eglMakeCurrent failed");
        if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(&LoadGlProc)))
            return Fail("gladLoadGLLoader failed");

        const char* vendor = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
        const char* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        CopyStr(m_deviceInfo.name, renderer ? renderer : "(unknown)");
        CopyStr(m_deviceInfo.driver, version ? version : "(unknown)");
        CopyStr(m_deviceInfo.api, "OpenGL (Wayland)");
        m_deviceInfo.isDiscrete = Classify(vendor, false) == DeviceClass::Discrete ||
                                  Classify(renderer, false) == DeviceClass::Discrete;
        m_deviceInfo.valid = true;
        (void)gpu;  // device selection is the compositor's on Wayland
        return true;
    }

    void EglContext::ResizeWayland(int width, int height) {
        if (m_wlWindow && width > 0 && height > 0)
            WlEgl().resize(m_wlWindow, width, height, 0, 0);
    }
#endif // ZEKIT_HAS_WAYLAND

    bool EglContext::CreateShared(void* x11Display, unsigned long long xid,
                                  const EglContext& share,
                                  int major, int minor, bool coreProfile) {
        if (IsValid()) return true;
        if (!share.IsValid()) return false;
        if (!x11Display || xid == 0) return false;
        if (!share.m_dpy || !share.m_config) return false;

        if (!LoadEgl()) {
            ZEKIT_LOGE("gl", "%s", g_eglError.c_str());
            return false;
        }
        m_deviceInfo = {};

        auto Fail = [this](const char* what) {
            ZEKIT_LOGE("gl", "%s (EGL error 0x%x)", what,
                static_cast<unsigned>(eglGetError()));
            Destroy();
            return false;
        };

        m_dpy    = share.m_dpy;
        m_config = share.m_config;
        m_ownsDisplay = false;

        m_surf = eglCreateWindowSurface(
            static_cast<EGLDisplay>(m_dpy), static_cast<EGLConfig>(m_config),
            reinterpret_cast<EGLNativeWindowType>(static_cast<uintptr_t>(xid)),
            nullptr);
        if (static_cast<EGLSurface>(m_surf) == EGL_NO_SURFACE)
            return Fail("eglCreateWindowSurface(child) failed");

        auto MakeCtx = [&](int mj, int mn, bool core) -> EGLContext {
            if (!core) {
                const EGLint plain[] = { EGL_NONE };
                return eglCreateContext(static_cast<EGLDisplay>(m_dpy),
                    static_cast<EGLConfig>(m_config),
                    static_cast<EGLContext>(share.m_ctx), plain);
            }
            const EGLint attrs[] = {
                EGL_CONTEXT_MAJOR_VERSION, mj,
                EGL_CONTEXT_MINOR_VERSION, mn,
                EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
                EGL_NONE
            };
            return eglCreateContext(static_cast<EGLDisplay>(m_dpy),
                static_cast<EGLConfig>(m_config),
                static_cast<EGLContext>(share.m_ctx), attrs);
        };

        m_ctx = MakeCtx(major, minor, coreProfile);
        if (!m_ctx && coreProfile) m_ctx = MakeCtx(3, 3, true);
        if (!m_ctx)                m_ctx = MakeCtx(0, 0, false);
        if (static_cast<EGLContext>(m_ctx) == EGL_NO_CONTEXT)
            return Fail("eglCreateContext(shared) failed");

        if (!eglMakeCurrent(static_cast<EGLDisplay>(m_dpy),
                            static_cast<EGLSurface>(m_surf),
                            static_cast<EGLSurface>(m_surf),
                            static_cast<EGLContext>(m_ctx)))
            return Fail("eglMakeCurrent(shared) failed");

        if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(&LoadGlProc)))
            return Fail("gladLoadGLLoader(shared) failed");

        const char* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        const char* version  = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        CopyStr(m_deviceInfo.name,   renderer ? renderer : "(unknown renderer)");
        CopyStr(m_deviceInfo.driver, version  ? version  : "(unknown version)");
        CopyStr(m_deviceInfo.api,    "OpenGL");

        return true;
    }

    void EglContext::Destroy() {
        EGLDisplay dpy = static_cast<EGLDisplay>(m_dpy);
        if (dpy != EGL_NO_DISPLAY) {
            eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            if (m_surf)   eglDestroySurface(dpy, static_cast<EGLSurface>(m_surf));
            if (m_ctx)    eglDestroyContext(dpy, static_cast<EGLContext>(m_ctx));
            if (m_ownsDisplay) eglTerminate(dpy);
        }
#if defined(ZEKIT_HAS_WAYLAND)
        // The wl_egl_window must outlive the EGLSurface (destroyed above) and
        // be destroyed before the wl_surface itself.
        if (m_wlWindow) { WlEgl().destroy(m_wlWindow); m_wlWindow = nullptr; }
#endif
        m_surf   = nullptr;
        m_ctx    = nullptr;
        m_config = nullptr;
        m_dpy    = nullptr;
        m_offscreen = false;
        m_deviceInfo = {};
    }

    void EglContext::MakeCurrent() {
        if (!m_dpy) return;
        const EGLSurface surf = m_surf ? static_cast<EGLSurface>(m_surf) : EGL_NO_SURFACE;
        eglMakeCurrent(static_cast<EGLDisplay>(m_dpy),
            surf, surf, static_cast<EGLContext>(m_ctx));
    }

    void EglContext::DoneCurrent() {
        if (!m_dpy) return;
        eglMakeCurrent(static_cast<EGLDisplay>(m_dpy),
            EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    }

    void EglContext::SwapBuffers() {
        (void)SwapBuffersChecked();
    }

    bool EglContext::SwapBuffersChecked() {
        if (!m_dpy || !m_ctx) return false;
        if (!m_surf) return m_offscreen;
        const EGLBoolean ok = eglSwapBuffers(static_cast<EGLDisplay>(m_dpy),
                                             static_cast<EGLSurface>(m_surf));
        if (ok != EGL_TRUE) {
            static std::atomic<int> logged{ 0 };
            if (logged.fetch_add(1) < 5)
                ZEKIT_LOGD("gl", "eglSwapBuffers failed err=0x%x (surf=%p)",
                    static_cast<unsigned>(pEglGetError()), m_surf);
            return false;
        }
        return true;
    }

    void EglContext::SetSwapInterval(int interval) {
        if (interval == m_swapInterval) return;
        m_swapInterval = interval;
        if (!m_dpy || !m_surf) return;
        eglSwapInterval(static_cast<EGLDisplay>(m_dpy), interval);
    }

}

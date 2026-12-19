
#include "pch.h"

#include "ZeRhiBackend.h"

#if !defined(_WIN32) && !defined(__linux__) && !defined(__ANDROID__) \
 && !defined(__OHOS__) && !defined(__APPLE__)

#include "include/ZeLog.h"

namespace Rhi {

    class UnsupportedBackend final : public IBackend {
    public:
        explicit UnsupportedBackend(Api api) : m_api(api) {}
        ~UnsupportedBackend() override = default;

        Api  api()     const override { return m_api; }
        bool IsReady() const override { return false; }

        bool Init(void*, int, int) override {
            static bool reported = false;
            if (!reported) {
                reported = true;
                ZEKIT_LOGW("render",
                    "render backend '%s' is not implemented on this platform yet; "
                    "only the message loop will run and nothing will be drawn "
                    "(implement it in ZeRenderBackend.cpp, see Rhi::CreateBackend)",
                    ApiName(m_api));
            }
            return false;
        }

        void Shutdown() override {}
        bool Resize(int, int) override { return false; }

        bool DrawFrame(const Kit::FrameCollector&, int, int, float, float, float) override {
            return false;
        }

        void AttachTextureSinks(void*, void*) override {}
        void DetachTextureSinks(void*, void*) override {}

    private:
        Api m_api;
    };

    IBackend* CreateBackend(Api api) {
        if (api == Api::Software) return CreateSoftwareBackend();
        return new UnsupportedBackend(api);
    }

    void DestroyBackend(IBackend* backend) {
        delete backend;
    }

}

#endif

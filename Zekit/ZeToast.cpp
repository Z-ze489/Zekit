
#include "pch.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#else
#include <unistd.h>
#include <sys/wait.h>
#endif

#include "include/ZeToast.h"
#include "include/ZeOverlayWindow.h"
#include "include/Zekit.h"

#include "ZeFrameCollector.h"
#include "ZeDrawUtil.h"
#include "ZeValueAnim.h"
#include "ZeRoundedRectShape.h"

namespace Kit {

    namespace {
        constexpr float kShadowPad = 8.0f;
        constexpr float kFallbackLineH = 20.0f;
        constexpr float kCloseSize = 18.0f;
        constexpr float kCloseGap = 16.0f;

        float BorderOf(const BoxStyle& box) {
            return std::max({ box.border.width[0], box.border.width[1],
                              box.border.width[2], box.border.width[3] });
        }

        // UTF-8 码点边界（只取首字节需要的字节数，不引入额外依赖）。
        std::size_t Utf8UnitLen(unsigned char c) {
            if (c < 0x80) return 1;
            if ((c & 0xE0) == 0xC0) return 2;
            if ((c & 0xF0) == 0xE0) return 3;
            if ((c & 0xF8) == 0xF0) return 4;
            return 1;
        }

        // 按可用宽度贪心折行：保留显式 '\n'，逐码点测量。
        // measure 与绘制共用同一字体度量（MeasureText 是 advance 累加，无字偶距，
        // 因此逐码点累加与整行测量一致）。
        template <typename MeasureFn>
        std::vector<std::string> WrapLines(std::string_view text, float availW, MeasureFn measure) {
            std::vector<std::string> out;
            if (availW <= 0.0f) return drawutil::SplitLines(text);

            std::size_t paraStart = 0;
            while (true) {
                const std::size_t nl = text.find('\n', paraStart);
                const std::string_view para = (nl == std::string_view::npos)
                    ? text.substr(paraStart)
                    : text.substr(paraStart, nl - paraStart);

                if (para.empty()) {
                    out.emplace_back();
                }
                else if (measure(para) <= availW) {
                    out.emplace_back(para);
                }
                else {
                    std::string cur;
                    float curW = 0.0f;
                    std::size_t i = 0;
                    while (i < para.size()) {
                        std::size_t len = Utf8UnitLen(static_cast<unsigned char>(para[i]));
                        if (i + len > para.size()) len = para.size() - i;
                        const std::string_view unit = para.substr(i, len);
                        const float uw = measure(unit);
                        if (!cur.empty() && curW + uw > availW) {
                            out.push_back(std::move(cur));
                            cur.clear();
                            curW = 0.0f;
                        }
                        cur.append(unit);
                        curW += uw;
                        i += len;
                    }
                    if (!cur.empty() || para.empty()) out.push_back(std::move(cur));
                }

                if (nl == std::string_view::npos) break;
                paraStart = nl + 1;
            }
            if (out.empty()) out.emplace_back();
            return out;
        }

        void PaintGlyph(FrameCollector& fc, ToastLevel level, float cx, float cy,
            float d, const Color4f& color) {
            const float t = d * 0.105f;
            switch (level) {
            case ToastLevel::Success: {
                drawutil::PaintThickSegment(fc,
                    cx - d * 0.24f, cy + d * 0.01f, cx - d * 0.06f, cy + d * 0.19f, t, color);
                drawutil::PaintThickSegment(fc,
                    cx - d * 0.06f, cy + d * 0.19f, cx + d * 0.26f, cy - d * 0.17f, t, color);
                break;
            }
            case ToastLevel::Error: {
                drawutil::PaintThickSegment(fc,
                    cx - d * 0.17f, cy - d * 0.17f, cx + d * 0.17f, cy + d * 0.17f, t, color);
                drawutil::PaintThickSegment(fc,
                    cx + d * 0.17f, cy - d * 0.17f, cx - d * 0.17f, cy + d * 0.17f, t, color);
                break;
            }
            case ToastLevel::Warning: {
                drawutil::PaintThickSegment(fc,
                    cx, cy - d * 0.24f, cx, cy + d * 0.06f, t, color);
                drawutil::PaintCircle(fc, cx, cy + d * 0.24f, d * 0.062f, color);
                break;
            }
            case ToastLevel::Info:
            default: {
                drawutil::PaintCircle(fc, cx, cy - d * 0.20f, d * 0.068f, color);
                drawutil::PaintThickSegment(fc,
                    cx, cy - d * 0.02f, cx, cy + d * 0.24f, t, color);
                break;
            }
            }
        }
    }

    Toast::Toast() {
        ApplyTheme(Themes::Light());
    }

    void Toast::Show(std::string text, ToastLevel level, int durationMs) {
        Item it;
        it.text = std::move(text);
        it.level = level;
        it.bornMs = detail::NowMs();
        it.durationMs = durationMs;
        items_.push_back(std::move(it));
        BumpHitIndexEpoch();

        playSound(level);

        if (maxVisible_ > 0) {
            while (static_cast<int>(items_.size()) > maxVisible_)
                items_.erase(items_.begin());
        }

        requestRepaint();
    }

    void Toast::ShowInfo(std::string text, int durationMs) {
        Show(std::move(text), ToastLevel::Info, durationMs);
    }
    void Toast::ShowSuccess(std::string text, int durationMs) {
        Show(std::move(text), ToastLevel::Success, durationMs);
    }
    void Toast::ShowWarning(std::string text, int durationMs) {
        Show(std::move(text), ToastLevel::Warning, durationMs);
    }
    void Toast::ShowError(std::string text, int durationMs) {
        Show(std::move(text), ToastLevel::Error, durationMs);
    }

    void Toast::Clear() {
        if (rejectIfMovedFrom(__func__)) return;
        if (items_.empty()) return;
        items_.clear();
        BumpHitIndexEpoch();
        syncOverlay();
        requestRepaint();
    }

    void Toast::SetPlace(ToastPlace p) {
        if (rejectIfMovedFrom(__func__)) return;
            place_ = p; requestRepaint();   RequestWindowRedraw();}
    void Toast::SetMaxVisible(int n) {
        if (rejectIfMovedFrom(__func__)) return;
        maxVisible_ = n;
        if (maxVisible_ > 0) {
            while (static_cast<int>(items_.size()) > maxVisible_)
                items_.erase(items_.begin());
        }
        requestRepaint();
        RequestWindowRedraw();
    }

    void Toast::SetMaxWidth(float w) {
        if (rejectIfMovedFrom(__func__)) return;
            maxWidth_ = (w > 0.0f) ? w : 0.0f; requestRepaint();   RequestWindowRedraw();}    void Toast::SetMargin(float m) {
        if (rejectIfMovedFrom(__func__)) return;
            margin_ = (m > 0.0f) ? m : 0.0f; requestRepaint();   RequestWindowRedraw();}    void Toast::SetItemGap(float g) {
        if (rejectIfMovedFrom(__func__)) return;
            itemGap_ = (g > 0.0f) ? g : 0.0f; requestRepaint();   RequestWindowRedraw();}    void Toast::SetFadeDuration(int ms) {
        if (rejectIfMovedFrom(__func__)) return;
            fadeMs_ = (ms < 1) ? 1 : ms; requestRepaint();   RequestWindowRedraw();}
    void Toast::SetBackground(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        box_.colors.get(WidgetState::Normal).background = c;
        markStyled();
        requestRepaint();
        RequestWindowRedraw();
    }
    void Toast::SetTextColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        textStyle_.colors.get(WidgetState::Normal).text = c;
        markStyled();
        requestRepaint();
        RequestWindowRedraw();
    }
    void Toast::SetFontSize(unsigned int pixelSize) {
        if (rejectIfMovedFrom(__func__)) return;
        textStyle_.font.pixelSize = pixelSize;
        markStyled();
        requestRepaint();
        RequestWindowRedraw();
    }

    void Toast::SetInteractive(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (interactive_ == on) return;
        interactive_ = on;
        hoverRow_ = -1;
        hoverClose_ = false;
        pressedCloseRow_ = -1;
        pressedBody_ = false;
        requestRepaint();
        RequestWindowRedraw();
    }

    void Toast::SetClickToClose(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        clickToClose_ = on;
        RequestWindowRedraw();
    }

    void Toast::SetPauseOnHover(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (pauseOnHover_ == on) return;
        pauseOnHover_ = on;
        syncHoverPause();
        requestRepaint();
        RequestWindowRedraw();
    }

    void Toast::SetSound(ToastSound mode) {
        if (rejectIfMovedFrom(__func__)) return;
        sound_ = mode;
        RequestWindowRedraw();
    }

    void Toast::SetSoundFile(const std::string& path) {
        if (rejectIfMovedFrom(__func__)) return;
        soundFile_ = path;
        RequestWindowRedraw();
    }

    void Toast::SetCustomSound(std::function<void()> fn) {
        if (rejectIfMovedFrom(__func__)) return;
        customSound_ = std::move(fn);
        RequestWindowRedraw();
    }

    void Toast::playSound(ToastLevel level) {
#ifdef _WIN32
        switch (sound_) {
        case ToastSound::Off:
            return;
        case ToastSound::Custom: {
            if (!soundFile_.empty()) {
                const int n = MultiByteToWideChar(CP_UTF8, 0, soundFile_.c_str(),
                    static_cast<int>(soundFile_.size()), nullptr, 0);
                std::wstring w(static_cast<size_t>(n > 0 ? n : 0), L'\0');
                if (n > 0) {
                    MultiByteToWideChar(CP_UTF8, 0, soundFile_.c_str(),
                        static_cast<int>(soundFile_.size()), &w[0], n);
                    if (PlaySoundW(w.c_str(), nullptr,
                            SND_FILENAME | SND_ASYNC | SND_NODEFAULT))
                        return;
                }
                if (customSound_) customSound_();
                return;
            }
            if (customSound_) { customSound_(); return; }
            return;
        }
        case ToastSound::System:
        default: {
            UINT id = MB_ICONASTERISK;
            if (level == ToastLevel::Error)   id = MB_ICONHAND;
            else if (level == ToastLevel::Warning) id = MB_ICONEXCLAMATION;
            MessageBeep(id);
            return;
        }
        }
#else
        {
            std::string file;
            const char* themeEvent = nullptr;
            if (sound_ == ToastSound::Custom) {
                if (!soundFile_.empty()) file = soundFile_;
                else { if (customSound_) customSound_(); return; }
            }
            else if (sound_ == ToastSound::Off) {
                return;
            }
            else {
                themeEvent = "message";
                if (level == ToastLevel::Error)        themeEvent = "dialog-error";
                else if (level == ToastLevel::Warning) themeEvent = "dialog-warning";
            }

            const pid_t mid = ::fork();
            if (mid == 0) {
                const pid_t pid = ::fork();
                if (pid == 0) {
                    if (!file.empty()) {
                        ::execlp("paplay", "paplay", file.c_str(), (char*)nullptr);
                        ::execlp("canberra-gtk-play", "canberra-gtk-play",
                                 "-f", file.c_str(), (char*)nullptr);
                    } else {
                        ::execlp("paplay", "paplay",
                                 std::string("/usr/share/sounds/freedesktop/stereo/")
                                     + themeEvent + ".oga", (char*)nullptr);
                        ::execlp("canberra-gtk-play", "canberra-gtk-play",
                                 "-i", themeEvent, (char*)nullptr);
                    }
                    ::_exit(127);
                }
                ::_exit(0);
            }
            if (mid > 0) {
                int st = 0;
                ::waitpid(mid, &st, 0);
            }
        }
#endif
    }

    int Toast::rowAtPoint(float px, float py) const {
        if (!interactive_ || items_.empty()) return -1;
        const StackGeom g = computeStack();
        if (!g.valid) return -1;
        const std::size_t n = std::min(items_.size(), g.rows.size());
        for (std::size_t i = 0; i < n; ++i) {
            const RowRect& r = g.rows[i];
            if (px >= r.x && px <= r.x + r.w && py >= r.y && py <= r.y + r.h)
                return static_cast<int>(i);
        }
        return -1;
    }

    void Toast::closeRectOf(const RowRect& r, float& cx, float& cy, float& size) const {
        const float bt = BorderOf(box_);
        size = kCloseSize;
        cx = r.x + r.w - bt - box_.padding.right - size * 0.5f;
        cy = r.y + r.h * 0.5f;
    }

    bool Toast::hitCloseOf(const RowRect& r, float px, float py) const {
        float cx = 0.0f, cy = 0.0f, s = 0.0f;
        closeRectOf(r, cx, cy, s);
        const float h = s * 0.5f + 3.0f;
        return px >= cx - h && px <= cx + h && py >= cy - h && py <= cy + h;
    }

    void Toast::removeAt(std::size_t idx) {
        const std::size_t itemIdx = visualToItemIndex(idx);
        if (itemIdx >= items_.size()) return;
        items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(itemIdx));
        BumpHitIndexEpoch();
        hoverRow_ = -1;
        hoverClose_ = false;
        pressedCloseRow_ = -1;
        pressedBody_ = false;
        requestRepaint();
    }

    std::size_t Toast::visualToItemIndex(std::size_t row) const {
        if (items_.empty()) return 0;
        if (row >= items_.size()) row = items_.size() - 1;
        const bool topAnchored = (place_ == ToastPlace::TopCenter
            || place_ == ToastPlace::TopLeft || place_ == ToastPlace::TopRight
            || place_ == ToastPlace::Center);
        return topAnchored ? (items_.size() - 1 - row) : row;
    }

    void Toast::syncHoverPause() const {
        const long long now = detail::NowMs();
        for (std::size_t i = 0; i < items_.size(); ++i) {
            Item& it = items_[i];
            const bool shouldPause = pauseOnHover_ && hoverAny_ && hoverRow_ >= 0
                && static_cast<std::size_t>(hoverRow_) == visualToItemIndex(i);
            if (shouldPause && !it.paused) {
                it.paused = true;
                it.pausedAtMs = now;
            }
            else if (!shouldPause && it.paused) {
                it.pausedTotalMs += std::max(0LL, now - it.pausedAtMs);
                it.paused = false;
                it.pausedAtMs = 0;
            }
        }
    }

    long long Toast::effectiveAge(const Item& it, long long nowMs) const {
        if (it.paused) return it.pausedAtMs - it.bornMs - it.pausedTotalMs;
        return nowMs - it.bornMs - it.pausedTotalMs;
    }

    const BoxStyle& Toast::themeBox(const Theme& t) const {
        return t.toast.box;
    }

    void Toast::ApplyTheme(const Theme& t) {
        BoxWidget::ApplyTheme(t);
        textStyle_ = t.toast.text;
        accentWidth_ = t.toast.accentWidth;
        accentInfo_ = t.toast.accentInfo;
        accentSuccess_ = t.toast.accentSuccess;
        accentWarning_ = t.toast.accentWarning;
        accentError_ = t.toast.accentError;
        iconSize_ = (t.toast.iconSize > 0.0f) ? t.toast.iconSize : 0.0f;
        iconGap_ = (t.toast.iconGap > 0.0f) ? t.toast.iconGap : 0.0f;
        iconGlyph_ = t.toast.iconGlyph;
        minWidth_ = (t.toast.minWidth > 0.0f) ? t.toast.minWidth : 0.0f;
        closeGlyph_ = t.toast.closeGlyph;
        closeHoverBg_ = t.toast.closeHoverBg;
    }

    Color4f Toast::accentOf(ToastLevel level) const {
        switch (level) {
        case ToastLevel::Success: return accentSuccess_;
        case ToastLevel::Warning: return accentWarning_;
        case ToastLevel::Error:   return accentError_;
        case ToastLevel::Info:
        default:                  return accentInfo_;
        }
    }

    float Toast::hintWidth() const {
        if (prefWidth() > 0.0f) return prefWidth();
        return 0.0f;
    }
    float Toast::hintHeight() const {
        if (prefHeight() > 0.0f) return prefHeight();
        return 0.0f;
    }

    float Toast::lineHeight() const {
        if (Window* w = window()) {
            const TextMetrics tm = w->MeasureText("Hg", textStyle_.font);
            if (tm.height > 0.0f) return tm.height;
        }
        if (textStyle_.font.pixelSize > 0)
            return static_cast<float>(textStyle_.font.pixelSize) * 1.35f;
        return kFallbackLineH;
    }

    float Toast::textChromeWidth() const {
        const float bt = BorderOf(box_);
        const float closeSpan = interactive_ ? (kCloseSize + kCloseGap) : 0.0f;
        return accentWidth_ + iconSpan() + closeSpan
            + box_.padding.left + box_.padding.right + bt * 2.0f;
    }

    float Toast::itemHeight(const Item& it, float rowWidth) const {
        const float bt = BorderOf(box_);
        const float availW = std::max(0.0f, rowWidth - textChromeWidth());
        std::size_t n = 0;
        if (Window* w = window()) {
            auto measure = [w, this](std::string_view s) {
                return w->MeasureText(s, textStyle_.font).width;
            };
            n = WrapLines(it.text, availW, measure).size();
        }
        else {
            n = drawutil::SplitLines(it.text).size();
        }
        const float textH = lineHeight() * static_cast<float>(n)
            + box_.padding.top + box_.padding.bottom + bt * 2.0f;
        if (iconSize_ > 0.0f) {
            const float iconH = iconSize_ + box_.padding.top + box_.padding.bottom + bt * 2.0f;
            return std::max(textH, iconH);
        }
        return textH;
    }

    float Toast::itemWidth(const Item& it) const {
        const float bt = BorderOf(box_);
        float contentW = 0.0f;
        if (Window* w = window()) {
            for (const std::string& line : drawutil::SplitLines(it.text))
                contentW = std::max(contentW, w->MeasureText(line, textStyle_.font).width);
        }
        const float closeSpan = interactive_ ? (kCloseSize + kCloseGap) : 0.0f;
        float w = contentW + accentWidth_ + iconSpan() + closeSpan
            + box_.padding.left + box_.padding.right + bt * 2.0f;
        if (minWidth_ > 0.0f) w = std::max(w, minWidth_);
        return w;
    }

    bool Toast::measureStack(float& width, float& height) const {
        width = 0.0f;
        height = 0.0f;
        if (items_.empty()) return false;

        float widest = 0.0f;
        for (const Item& it : items_)
            widest = std::max(widest, itemWidth(it));

        if (maxWidth_ > 0.0f) widest = std::min(widest, maxWidth_);
        widest = std::max(widest, 1.0f);

        // 行数取决于最终条宽（长文本会折行），所以先定宽再逐条算高。
        float totalH = 0.0f;
        for (const Item& it : items_)
            totalH += itemHeight(it, widest);
        totalH += itemGap_ * static_cast<float>(items_.size() - 1);

        width = widest;
        height = std::max(totalH, 1.0f);
        return true;
    }

    Toast::StackGeom Toast::computeStack() const {
        StackGeom g;
        if (items_.empty()) return g;

        float widest = 0.0f;
        for (const Item& it : items_)
            widest = std::max(widest, itemWidth(it));

        float w = widest;
        if (maxWidth_ > 0.0f) w = std::min(w, maxWidth_);
        float winW = 0.0f, winH = 0.0f;
        if (Window* win = window()) {
            winW = static_cast<float>(win->width());
            winH = static_cast<float>(win->height());
        }
        if (winW > 0.0f) w = std::min(w, std::max(1.0f, winW - margin_ * 2.0f));
        w = std::max(w, 1.0f);

        const bool topAnchored = (place_ == ToastPlace::TopCenter
            || place_ == ToastPlace::TopLeft || place_ == ToastPlace::TopRight
            || place_ == ToastPlace::Center);
        std::vector<std::size_t> order(items_.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
        if (topAnchored) std::reverse(order.begin(), order.end());

        std::vector<float> hs;
        hs.reserve(items_.size());
        float totalH = 0.0f;
        for (std::size_t idx : order) {
            const float h = itemHeight(items_[idx], w);
            hs.push_back(h);
            totalH += h;
        }
        totalH += itemGap_ * static_cast<float>(hs.size() - 1);

        float x = 0.0f, y = 0.0f;
        switch (place_) {
        case ToastPlace::TopCenter:    x = (winW - w) * 0.5f; y = margin_; break;
        case ToastPlace::TopLeft:      x = margin_;           y = margin_; break;
        case ToastPlace::TopRight:     x = winW - margin_ - w; y = margin_; break;
        case ToastPlace::BottomCenter: x = (winW - w) * 0.5f; y = winH - margin_ - totalH; break;
        case ToastPlace::BottomLeft:   x = margin_;           y = winH - margin_ - totalH; break;
        case ToastPlace::BottomRight:  x = winW - margin_ - w; y = winH - margin_ - totalH; break;
        case ToastPlace::Center:       x = (winW - w) * 0.5f; y = (winH - totalH) * 0.5f; break;
        }
        if (winW <= 0.0f) x = 0.0f;
        if (winH <= 0.0f) y = 0.0f;
        if (x < 0.0f) x = 0.0f;
        if (y < 0.0f) y = 0.0f;

        g.x = x; g.y = y; g.w = w; g.h = totalH;

        float cy = y;
        g.itemIndex = order;
        for (float h : hs) {
            g.rows.push_back(RowRect{ x, cy, w, h });
            cy += h + itemGap_;
        }
        g.valid = true;
        return g;
    }

    float Toast::alphaOf(const Item& it, long long nowMs) const {
        const float fade = static_cast<float>(fadeMs_ > 0 ? fadeMs_ : 1);
        const long long age = effectiveAge(it, nowMs);
        if (age < 0) return 0.0f;

        if (age < fadeMs_)
            return std::clamp(static_cast<float>(age) / fade, 0.0f, 1.0f);

        if (it.durationMs <= 0) return 1.0f;

        const long long remain = static_cast<long long>(it.durationMs) - age;
        if (remain < fadeMs_)
            return std::clamp(static_cast<float>(remain) / fade, 0.0f, 1.0f);
        return 1.0f;
    }

    long long Toast::nextFrameDelayMs(long long nowMs) const {
        syncHoverPause();
        const long long fade = static_cast<long long>(fadeMs_ > 0 ? fadeMs_ : 1);
        long long best = -1;
        for (const Item& it : items_) {
            if (it.paused) continue;
            const long long age = effectiveAge(it, nowMs);
            long long d = -1;
            if (age < 0) {
                d = 0;
            }
            else if (age < fade) {
                d = 16;   // 淡入中：按 ~16ms 节流
            }
            else if (it.durationMs > 0) {
                const long long remain = static_cast<long long>(it.durationMs) - age;
                if (remain <= 0)      d = 0;                 // 已到期，本帧清除
                else if (remain <= fade) d = 16;             // 淡出中：按 ~16ms 节流
                else                  d = remain - fade;     // 静置期：预约淡出起点
            }
            if (d >= 0 && (best < 0 || d < best)) best = d;
        }
        return best;
    }

    bool Toast::needNextFrame(long long nowMs) const {
        return nextFrameDelayMs(nowMs) >= 0;
    }

    void Toast::stepAnimation() const {
        syncHoverPause();
        const long long now = detail::NowMs();

        items_.erase(
            std::remove_if(items_.begin(), items_.end(),
                [this, now](const Item& it) {
                    return it.durationMs > 0 && effectiveAge(it, now) >= it.durationMs;
                }),
            items_.end());

        const long long delay = nextFrameDelayMs(now);
        if (delay >= 0) {
            if (Window* w = window()) w->RequestFrameWake(static_cast<int>(delay));
        }
    }

    bool Toast::wantsAnimationFrame() const {
        if (items_.empty()) return false;
        syncHoverPause();
        const long long now = detail::NowMs();
        const long long fade = static_cast<long long>(fadeMs_ > 0 ? fadeMs_ : 1);
        for (const Item& it : items_) {
            if (it.paused) continue;
            const long long age = effectiveAge(it, now);
            if (age < fade) return true;   // 淡入中（含 age < 0）
            if (it.durationMs > 0) {
                const long long remain = static_cast<long long>(it.durationMs) - age;
                if (remain <= fade) return true;   // 淡出中或待清除
            }
        }
        return false;
    }

    Toast::~Toast() = default;
    Toast::Toast(Toast&&) noexcept = default;

    bool Toast::nativePopup() const {
        return overlay_ && overlay_->isVisible();
    }

    void Toast::syncOverlay() const {
        if (interactive_) return;
        if (items_.empty()) {
            if (overlay_) overlay_->Hide();
            return;
        }

        Window* w = this->window();
        if (!w || w->IsClosed()) return;
        if (!OverlayWindow::SupportsNative(*w)) return;

        if (!overlay_) {
            overlay_ = std::make_unique<OverlayWindow>(*w, OverlayLayer::Toast);
            auto* self = const_cast<Toast*>(this);
            overlay_->SetOnTakenOver([self] { self->Clear(); });
            OverlayContent content;
            content.paint = [this](FrameCollector& fc) { paintStack(fc, true); };
            overlay_->SetContent(std::move(content));
            overlay_->SetBackground(Color4f{ 0.0f, 0.0f, 0.0f, 0.0f });
            overlay_->SetOnHostGeometryChanged([this] { syncOverlay(); });
            overlay_->SetClickThrough(true);
        }

        const StackGeom g = computeStack();
        if (!g.valid) { overlay_->Hide(); return; }

        const bool sameGeom = (g.x == overlayX_ && g.y == overlayY_
                               && g.w == overlayW_ && g.h == overlayH_);
        overlayX_ = g.x; overlayY_ = g.y; overlayW_ = g.w; overlayH_ = g.h;

        if (overlay_->isVisible() && sameGeom) overlay_->Repaint();
        else                                    overlay_->Show(g.x, g.y, g.w, g.h);
    }

    bool Toast::paintsOnTop() const {
        return !items_.empty() && !nativePopup();
    }

    bool Toast::HitTest(float x, float y) const {
        if (!interactive_) return false;
        return rowAtPoint(x, y) >= 0;
    }

    bool Toast::OnMousePress(MouseEvent& e) {
        if (!interactive_ || items_.empty()) return false;
        const StackGeom g = computeStack();
        if (!g.valid) return false;

        const int row = rowAtPoint(e.x, e.y);
        if (row < 0 || row >= static_cast<int>(g.rows.size())) return false;

        if (hitCloseOf(g.rows[static_cast<std::size_t>(row)], e.x, e.y)) {
            pressedCloseRow_ = row;
        }
        else {
            pressedBody_ = clickToClose_;
        }
        e.accept();
        requestRepaint();
        return true;
    }

    bool Toast::OnMouseMove(MouseEvent& e) {
        if (!interactive_ || items_.empty()) return false;

        const int row = rowAtPoint(e.x, e.y);
        const bool onClose = (row >= 0) &&
            hitCloseOf(computeStack().rows[static_cast<std::size_t>(row)], e.x, e.y);

        const bool changed = (row != hoverRow_) || (onClose != hoverClose_) || !hoverAny_;
        hoverAny_ = true;
        hoverRow_ = row;
        hoverClose_ = onClose;
        syncHoverPause();
        if (changed) requestRepaint();
        return false;
    }

    bool Toast::OnMouseRelease(MouseEvent& e) {
        if (!interactive_) { pressedCloseRow_ = -1; pressedBody_ = false; return false; }

        const bool wasClose = (pressedCloseRow_ >= 0);
        const bool wantClose = wasClose || pressedBody_;
        pressedCloseRow_ = -1;
        pressedBody_ = false;
        if (!wantClose || items_.empty()) { requestRepaint(); return false; }

        const int row = rowAtPoint(e.x, e.y);
        if (row < 0) { requestRepaint(); return false; }

        const StackGeom g = computeStack();
        if (row >= static_cast<int>(g.rows.size())) { requestRepaint(); return false; }

        const RowRect& r = g.rows[static_cast<std::size_t>(row)];
        if (wasClose) {
            if (hitCloseOf(r, e.x, e.y)) removeAt(static_cast<std::size_t>(row));
        }
        else if (clickToClose_) {
            removeAt(static_cast<std::size_t>(row));
        }
        requestRepaint();
        return true;
    }

    void Toast::OnMouseLeave() {
        if (!hoverAny_ && hoverRow_ < 0 && !hoverClose_) return;
        hoverAny_ = false;
        hoverRow_ = -1;
        hoverClose_ = false;
        pressedBody_ = false;
        syncHoverPause();
        requestRepaint();
    }

    void Toast::Paint(FrameCollector& fc) const {
        stepAnimation();
        syncOverlay();

        if (items_.empty()) return;
        if (!paintsOnTop()) return;
        paintContent(fc);
    }

    void Toast::paintContent(FrameCollector& fc) const {
        paintStack(fc, false);
    }

    void Toast::paintStack(FrameCollector& fc, bool local) const {
        stepAnimation();
        if (items_.empty()) return;

        StackGeom g = computeStack();
        if (!g.valid) return;

        if (local) {
            const float dx = g.x, dy = g.y;
            g.x -= dx; g.y -= dy;
            for (RowRect& r : g.rows) { r.x -= dx; r.y -= dy; }
        }

        fc.ResetClip();

        const float bt = BorderOf(box_);
        const float radius = resolveRadius(box_, fc.GetTheme());
        const ColorSet cs = box_.colors.get(WidgetState::Normal);
        const Color4f baseText = textStyle_.colors.get(WidgetState::Normal).text;
        const float lineH = lineHeight();
        const long long now = detail::NowMs();

        const std::size_t n = std::min(items_.size(), g.rows.size());
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t itemIdx = (i < g.itemIndex.size()) ? g.itemIndex[i] : i;
            const Item& it = items_[itemIdx];
            const RowRect& r = g.rows[i];

            const float a = alphaOf(it, now);
            if (a <= 0.001f) continue;

            if (box_.shadow.enabled) {
                Color4f sc = box_.shadow.color;
                sc.a *= a * box_.opacity;
                if (sc.a > 0.0f) {
                    const float ex = box_.shadow.spread;
                    fc.PushClip(r.x - kShadowPad, r.y - kShadowPad,
                                r.w + 2.0f * kShadowPad, r.h + 2.0f * kShadowPad);
                    drawutil::PaintRoundedRect(fc, r.x + box_.shadow.offsetX - ex,
                        r.y + box_.shadow.offsetY - ex,
                        r.w + 2.0f * ex, r.h + 2.0f * ex, radius, sc);
                    fc.PopClip();
                }
            }

            fc.PushClip(r.x, r.y, r.w, r.h);

            Color4f bg = cs.background;
            bg.a *= a;
            drawutil::PaintRoundedRect(fc, r.x, r.y, r.w, r.h, radius, bg);

            if (accentWidth_ > 0.0f) {
                Color4f acc = accentOf(it.level);
                acc.a *= a;
                const float ar = std::min(radius, accentWidth_ * 0.5f);
                drawutil::PaintRoundedRect(fc, r.x, r.y, accentWidth_, r.h, ar, acc);
            }

            float circleCx = 0.0f;
            if (iconSize_ > 0.0f) {
                Color4f acc = accentOf(it.level);
                acc.a *= a;
                Color4f glyph = iconGlyph_;
                glyph.a *= a;

                const float bx = r.x + bt + box_.padding.left;
                circleCx = bx + iconSize_ * 0.5f;
                const float circleCy = r.y + r.h * 0.5f;

                drawutil::PaintCircle(fc, circleCx, circleCy, iconSize_ * 0.5f, acc);
                PaintGlyph(fc, it.level, circleCx, circleCy, iconSize_, glyph);
            }

            const float textLeft = r.x + accentWidth_ + box_.padding.left
                + iconSpan();
            const float availW = std::max(0.0f, r.w - textChromeWidth());
            const std::vector<std::string> lines = WrapLines(it.text, availW,
                [&fc, this](std::string_view s) {
                    return fc.MeasureText(s, textStyle_.font).width;
                });

            float ty = r.y + bt + box_.padding.top;
            for (const std::string& line : lines) {
                if (!line.empty() && availW > 0.0f) {
                    std::string shown = line;
                    TextMetrics tm = fc.MeasureText(shown, textStyle_.font);
                    if (tm.width > availW) {
                        shown = drawutil::EllipsizeToWidth(fc, line, textStyle_.font, availW);
                        tm = fc.MeasureText(shown, textStyle_.font);
                    }
                    if (tm.width > 0.0f) {
                        Color4f fg = baseText;
                        fg.a *= a;
                        fc.AddText(shown, textStyle_.font, textLeft, ty + tm.ascent, fg);
                    }
                }
                ty += lineH;
            }

            if (interactive_) {
                float ccx = 0.0f, ccy = 0.0f, csz = 0.0f;
                closeRectOf(r, ccx, ccy, csz);
                const float h = csz * 0.5f;

                const bool hovered = (hoverRow_ == static_cast<int>(i)) && hoverClose_;
                const bool pressed = (pressedCloseRow_ == static_cast<int>(i));
                if (hovered || pressed) {
                    Color4f bg = closeHoverBg_;
                    if (pressed) bg.a = std::min(1.0f, bg.a * 2.0f);
                    bg.a *= a;
                    if (bg.a > 0.0f)
                        drawutil::PaintCircle(fc, ccx, ccy, h, bg);
                }

                Color4f gl = (closeGlyph_.a > 0.0f) ? closeGlyph_ : baseText;
                if (closeGlyph_.a <= 0.0f) gl.a *= 0.55f;
                if (hovered) gl.a = std::min(1.0f, gl.a * 1.6f);
                gl.a *= a;

                const float arm = csz * 0.28f;
                const float th = std::max(1.5f, csz * 0.11f);
                drawutil::PaintThickSegment(fc, ccx - arm, ccy - arm, ccx + arm, ccy + arm, th, gl);
                drawutil::PaintThickSegment(fc, ccx + arm, ccy - arm, ccx - arm, ccy + arm, th, gl);
            }

            fc.PopClip();
        }
    }

    void Toast::requestRepaint() {
        RequestWindowRedraw();
    }
}

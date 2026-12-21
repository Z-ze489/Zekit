#include "pch.h"

#include "ZeBuiltinFileDialog.h"

#include "include/ZeButton.h"
#include "include/ZeCheckbox.h"
#include "include/ZeComboBox.h"
#include "include/ZeInputBox.h"
#include "include/ZeLabel.h"
#include "include/ZeListView.h"
#include "include/ZePanel.h"
#include "include/ZeScrollView.h"
#include "include/ZeTextEditBase.h"
#include "include/ZeTheme.h"
#include "ZeDrawUtil.h"
#include "ZeFrameCollector.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#include <sys/stat.h>

#if defined(_WIN32)
#  include <io.h>
#else
#  include <unistd.h>
#endif

namespace Kit {

    namespace {

        namespace fs = std::filesystem;

        // =============================================================
        //  Small string / path helpers
        // =============================================================

        std::string ToLowerAscii(std::string s) {
            for (char& c : s)
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            return s;
        }

        std::string Trim(const std::string& s) {
            std::size_t b = 0, e = s.size();
            while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
            while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
            return s.substr(b, e - b);
        }

        std::string PathText(const fs::path& p) {
            // Paths are UTF-8 throughout Kit/FileDialog; on Linux .string() is raw bytes.
            return p.string();
        }

        fs::path PathFromUtf8(const std::string& s) {
            return fs::path(s);
        }

        bool IsAbsolutePath(const std::string& s) {
            if (s.empty()) return false;
            if (s[0] == '/') return true;
#if defined(_WIN32)
            if (s.size() >= 2 && s[1] == ':') return true;
#endif
            return false;
        }

        std::string ExpandTilde(const std::string& s) {
            if (s.empty() || s[0] != '~') return s;
            if (s.size() == 1 || s[1] == '/') {
                const char* home = ::getenv("HOME");
                if (home && *home) return std::string(home) + s.substr(1);
            }
            return s;
        }

        std::string NormalizeDirPath(const std::string& input) {
            if (input.empty()) return {};
            std::string s = ExpandTilde(Trim(input));
            if (s.empty()) return {};
            std::error_code ec;
            fs::path p = IsAbsolutePath(s) ? PathFromUtf8(s)
                                           : fs::absolute(PathFromUtf8(s), ec);
            if (ec) p = PathFromUtf8(s);
            p = p.lexically_normal();
            std::string out = PathText(p);
            while (out.size() > 1 && out.back() == '/') out.pop_back();
            return out;
        }

        std::string JoinPath(const std::string& dir, const std::string& name) {
            if (name.empty()) return dir;
            if (IsAbsolutePath(name)) return NormalizeDirPath(name);
            fs::path p = PathFromUtf8(dir) / PathFromUtf8(name);
            return PathText(p.lexically_normal());
        }

        // Wildcard match (case-insensitive ASCII); supports '*' and '?'.
        bool WildcardMatch(const std::string& rawPat, const std::string& rawName) {
            const std::string pat = ToLowerAscii(rawPat);
            const std::string name = ToLowerAscii(rawName);
            std::size_t pi = 0, ni = 0, star = std::string::npos, mark = 0;
            while (ni < name.size()) {
                if (pi < pat.size() && (pat[pi] == '?' || pat[pi] == name[ni])) {
                    ++pi; ++ni;
                } else if (pi < pat.size() && pat[pi] == '*') {
                    star = pi++;
                    mark = ni;
                } else if (star != std::string::npos) {
                    pi = star + 1;
                    ni = ++mark;
                } else {
                    return false;
                }
            }
            while (pi < pat.size() && pat[pi] == '*') ++pi;
            return pi == pat.size();
        }

        bool MatchesPatternSet(const std::string& patterns, const std::string& name) {
            std::size_t start = 0;
            while (start <= patterns.size()) {
                std::size_t end = patterns.find(';', start);
                if (end == std::string::npos) end = patterns.size();
                const std::string pat = Trim(patterns.substr(start, end - start));
                if (!pat.empty() && WildcardMatch(pat, name)) return true;
                if (end == patterns.size()) break;
                start = end + 1;
            }
            return false;
        }

        std::string FormatSize(std::uintmax_t bytes) {
            static const char* kUnits[] = { "B", "KB", "MB", "GB", "TB" };
            double v = static_cast<double>(bytes);
            int unit = 0;
            while (v >= 1024.0 && unit < 4) { v /= 1024.0; ++unit; }
            char buf[64];
            if (unit == 0)
                std::snprintf(buf, sizeof buf, "%llu B", static_cast<unsigned long long>(bytes));
            else
                std::snprintf(buf, sizeof buf, "%.1f %s", v, kUnits[unit]);
            return buf;
        }

        std::time_t FileTimeToTimeT(const fs::file_time_type& ft) {
            using namespace std::chrono;
            const auto sys = time_point_cast<system_clock::duration>(
                ft - fs::file_time_type::clock::now() + system_clock::now());
            return system_clock::to_time_t(sys);
        }

        std::string FormatTime(std::time_t t) {
            if (t == 0) return {};
            std::tm tmv{};
#if defined(_WIN32)
            localtime_s(&tmv, &t);
#else
            localtime_r(&t, &tmv);
#endif
            char buf[32];
            std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", &tmv);
            return buf;
        }

        std::string DefaultTitle(const FileDialogDesc& desc) {
            if (!desc.title.empty()) return desc.title;
            switch (desc.mode) {
            case FileDialogDesc::Mode::Save:       return "保存文件";
            case FileDialogDesc::Mode::PickFolder: return "选择文件夹";
            default:                               return "打开文件";
            }
        }

        std::string FsErrorText(const std::error_code& ec) {
            if (ec == std::errc::permission_denied)
                return "无法读取目录：权限不足";
            if (ec == std::errc::no_such_file_or_directory)
                return "无法读取目录：目录不存在";
            if (ec == std::errc::not_a_directory)
                return "无法读取目录：不是目录";
            return "无法读取目录：" + ec.message();
        }

        std::string FindExecutable(const char* exe) {
            const char* pathEnv = ::getenv("PATH");
            if (!pathEnv) return {};
#if defined(_WIN32)
            (void)exe;
            return {};
#else
            for (const char* p = pathEnv; *p; ) {
                const char* sep = std::strchr(p, ':');
                const std::size_t len = sep ? static_cast<std::size_t>(sep - p)
                                            : std::strlen(p);
                if (len > 0) {
                    std::string cand(p, len);
                    cand += '/';
                    cand += exe;
                    if (::access(cand.c_str(), X_OK) == 0) return cand;
                }
                if (!sep) break;
                p = sep + 1;
            }
            return {};
#endif
        }

        long long NowMs() {
            using namespace std::chrono;
            return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
        }

        // =============================================================
        //  Data model
        // =============================================================

        struct Entry {
            std::string  name;
            bool         isDir = false;
            bool         isMessage = false;
            std::uintmax_t size = 0;
            std::time_t  mtime = 0;
            std::string  message;
        };

        // =============================================================
        //  Row widget of the right-hand file list
        // =============================================================

        struct FilePalette {
            FontDesc font;
            FontDesc headerFont;
            Color4f  text{ 0, 0, 0, 1 };
            Color4f  muted{ 0.4f, 0.4f, 0.4f, 1 };
            Color4f  danger{ 0.8f, 0.2f, 0.2f, 1 };
            Color4f  hover{ 0.5f, 0.5f, 0.5f, 0.12f };
            Color4f  selected{ 0.1f, 0.4f, 0.9f, 0.18f };
            Color4f  background{ 1, 1, 1, 1 };
            Color4f  border{ 0.8f, 0.8f, 0.8f, 1 };
            Color4f  headerBackground{ 0.94f, 0.94f, 0.96f, 1 };
            Color4f  headerText{ 0.35f, 0.35f, 0.4f, 1 };
            float    rowHeight = 28.0f;
        };

        constexpr float kFdHeaderH = 28.0f;
        constexpr float kFdPadX = 10.0f;
        constexpr float kFdSizeW = 92.0f;
        constexpr float kFdTimeW = 140.0f;

        // Shared row style for the directory list and the file list: both sides must use
        // the exact same hover/selected colors (from Theme) and the same row height.
        struct FdRowStyle {
            Color4f hover{ 0, 0, 0, 0 };
            Color4f selected{ 0, 0, 0, 0 };
            float   rowHeight = 28.0f;
        };

        FdRowStyle ResolveFdRowStyle(const Theme& t) {
            FdRowStyle s;
            s.hover = t.table.rowHoverColor;
            s.selected = t.table.rowSelectedColor;
            if (s.hover.a <= 0.0f) {
                s.hover = t.primary;
                s.hover.a = 0.06f;
            }
            if (s.selected.a <= 0.0f) {
                s.selected = t.primary;
                s.selected.a = 0.16f;
            }
            s.rowHeight = (t.table.rowHeight > 0.0f) ? t.table.rowHeight
                         : ((t.list.itemHeight > 0.0f) ? t.list.itemHeight : 28.0f);
            return s;
        }

        class FileRowWidget : public Widget {
        public:
            explicit FileRowWidget(Entry e) : entry_(std::move(e)) {}
            explicit FileRowWidget(const std::string& message) {
                entry_.isMessage = true;
                entry_.message = message;
            }

            const Entry& entry() const { return entry_; }
            bool isMessage() const { return entry_.isMessage; }

            void SetSelected(bool on) {
                if (selected_ == on) return;
                selected_ = on;
                RequestWindowRedraw();
            }
            void SetHovered(bool on) {
                if (hovered_ == on) return;
                hovered_ = on;
                RequestWindowRedraw();
            }
            void SetRowHeight(float h) {
                rowH_ = (h > 0.0f) ? h : 28.0f;
                SetHeight(rowH_);
            }
            void SetPalette(const FilePalette& p) {
                palette_ = p;
                RequestWindowRedraw();
            }

            float hintHeight() const override {
                return prefHeight() > 0.0f ? prefHeight() : rowH_;
            }

            void Paint(FrameCollector& fc) const override {
                const float w = width();
                const float h = height();
                if (w <= 0.0f || h <= 0.0f) return;

                if (selected_ || hovered_) {
                    const Color4f bg = selected_ ? palette_.selected : palette_.hover;
                    if (bg.a > 0.0f)
                        drawutil::PaintRoundedRect(fc, x(), y(), w, h, 3.0f, bg);
                }

                const TextMetrics tm = fc.MeasureText("Ag", palette_.font);
                const float textTop = y() + std::max(0.0f, (h - tm.height) * 0.5f);

                if (entry_.isMessage) {
                    const std::string shown = drawutil::EllipsizeToWidth(
                        fc, entry_.message, palette_.font, std::max(0.0f, w - kFdPadX * 2.0f));
                    drawutil::PaintTextAt(fc, shown, palette_.font, x() + kFdPadX, textTop, palette_.danger);
                    return;
                }

                const float sizeColW = kFdSizeW;
                const float timeColW = kFdTimeW;
                const float nameW = std::max(0.0f, w - kFdPadX * 2.0f - sizeColW - timeColW);

                std::string displayName = entry_.name;
                if (entry_.isDir) displayName += "/";

                const std::string shownName = drawutil::EllipsizeToWidth(
                    fc, displayName, palette_.font, nameW);
                drawutil::PaintTextAt(fc, shownName, palette_.font,
                    x() + kFdPadX, textTop, palette_.text);

                std::string sizeText;
                if (!entry_.isDir) sizeText = FormatSize(entry_.size);
                const float sizeX = x() + kFdPadX + nameW;
                if (!sizeText.empty()) {
                    const TextMetrics stm = fc.MeasureText(sizeText, palette_.font);
                    const float rightEdge = sizeX + sizeColW - kFdPadX;
                    drawutil::PaintTextAt(fc, sizeText, palette_.font,
                        std::max(sizeX, rightEdge - stm.width), textTop, palette_.muted);
                }

                const std::string timeText = FormatTime(entry_.mtime);
                if (!timeText.empty()) {
                    const float timeX = sizeX + sizeColW;
                    const std::string shownTime = drawutil::EllipsizeToWidth(
                        fc, timeText, palette_.font, std::max(0.0f, timeColW - kFdPadX));
                    drawutil::PaintTextAt(fc, shownTime, palette_.font,
                        timeX, textTop, palette_.muted);
                }
            }

        private:
            Entry       entry_;
            FilePalette palette_;
            bool        selected_ = false;
            bool        hovered_ = false;
            float       rowH_ = 28.0f;
        };

        // =============================================================
        //  Right-hand file list: columns + multi-select + double-click
        // =============================================================

        class FileListView : public ScrollView {
        public:
            FileListView() {
                SetScrollDirection(ScrollDirection::Vertical);
                SetFocusable(true);
                SetAlign(AlignItems::Stretch);
                ApplyTheme(Themes::Light());
            }

            std::function<void(int)> onDoubleClick;
            std::function<void(int)> onActivate;
            std::function<void()>    onSelectionChanged;

            void SetEntries(std::vector<Entry> entries) {
                entries_ = std::move(entries);
                error_.clear();
                rebuild();
            }

            void SetErrorMessage(const std::string& msg) {
                entries_.clear();
                error_ = msg;
                rebuild();
            }

            void SetAllowMultiple(bool on) {
                allowMultiple_ = on;
                if (!on && selected_.size() > 1) selected_.resize(1);
            }
            bool allowMultiple() const { return allowMultiple_; }

            std::size_t entryCount() const { return entries_.size(); }

            const Entry& entryAt(int i) const {
                static const Entry kEmpty;
                if (i < 0 || i >= static_cast<int>(entries_.size())) return kEmpty;
                return entries_[static_cast<std::size_t>(i)];
            }

            const std::vector<int>& selectedIndices() const { return selected_; }

            void ClearSelection() {
                if (selected_.empty() && current_ < 0 && anchor_ < 0) return;
                selected_.clear();
                current_ = -1;
                anchor_ = -1;
                syncRows();
                RequestWindowRedraw();
            }

            bool entryRect(const std::string& name, float& x, float& y,
                float& w, float& h) const {
                for (std::size_t i = 0; i < entries_.size(); ++i) {
                    if (entries_[i].isMessage || entries_[i].name != name) continue;
                    if (i >= rows_.size() || !rows_[i]) continue;
                    Widget* r = rows_[i];
                    x = r->x();
                    y = r->y();
                    w = r->width();
                    h = r->height();
                    return w > 0.0f && h > 0.0f;
                }
                return false;
            }

            void ApplyTheme(const Theme& t) override {
                palette_.font = t.table.cell.font;
                palette_.headerFont = t.table.header.font;
                palette_.text = t.table.cell.colors.get(WidgetState::Normal).text;
                palette_.headerText = t.table.header.colors.get(WidgetState::Normal).text;
                palette_.muted = t.muted;
                palette_.danger = t.danger;
                const FdRowStyle rowStyle = ResolveFdRowStyle(t);
                palette_.hover = rowStyle.hover;
                palette_.selected = rowStyle.selected;
                palette_.background = (t.table.background.a > 0.0f) ? t.table.background : t.surface;
                palette_.border = (t.table.borderColor.a > 0.0f) ? t.table.borderColor : t.border;
                palette_.headerBackground = (t.table.headerBackground.a > 0.0f)
                    ? t.table.headerBackground : t.bg;
                palette_.rowHeight = rowStyle.rowHeight;

                borderColor_ = palette_.border;
                borderWidth_ = (t.table.borderWidth > 0.0f) ? t.table.borderWidth : 1.0f;
                focusColor_ = t.primary;
                rowHeight_ = palette_.rowHeight;

                SetPadding(borderWidth_ + 1.0f,
                           kFdHeaderH + borderWidth_ + 1.0f,
                           borderWidth_ + 1.0f,
                           borderWidth_ + 1.0f);

                for (Widget* r : rows_) {
                    auto* row = static_cast<FileRowWidget*>(r);
                    row->SetPalette(palette_);
                    row->SetRowHeight(rowHeight_);
                }
                Invalidate();
                RequestWindowRedraw();
            }

            bool OnMousePress(MouseEvent& e) override {
                if (!isEnabled()) return false;
                if (ScrollView::OnMousePress(e)) return true;
                if (e.button != MouseButton::Left) return false;

                const int i = rowAtPoint(e.x, e.y);
                if (i < 0 || i >= static_cast<int>(entries_.size())) return false;
                if (entries_[static_cast<std::size_t>(i)].isMessage) return false;

                const long long now = NowMs();
                const bool isDouble = (now - lastClickMs_ <= 450) &&
                    lastClickRow_ == i &&
                    std::fabs(e.x - lastClickX_) < 4.0f &&
                    std::fabs(e.y - lastClickY_) < 4.0f;
                lastClickMs_ = now;
                lastClickRow_ = i;
                lastClickX_ = e.x;
                lastClickY_ = e.y;

                if (isDouble) {
                    if (!IsSelected(i)) {
                        selected_.clear();
                        selected_.push_back(i);
                        anchor_ = i;
                        current_ = i;
                        syncRows();
                        RequestWindowRedraw();
                        if (onSelectionChanged) onSelectionChanged();
                    }
                    pressedRow_ = i;
                    e.accept();
                    if (onDoubleClick) onDoubleClick(i);
                    return true;
                }

                SelectByUser(i, e.modifiers);
                pressedRow_ = i;
                e.accept();
                return true;
            }

            bool OnMouseRelease(MouseEvent& e) override {
                if (!isEnabled()) {
                    pressedRow_ = -1;
                    return ScrollView::OnMouseRelease(e);
                }
                if (pressedRow_ >= 0) {
                    pressedRow_ = -1;
                    e.accept();
                    return true;
                }
                return ScrollView::OnMouseRelease(e);
            }

            bool OnMouseMove(MouseEvent& e) override {
                if (ScrollView::OnMouseMove(e)) return true;
                int i = isEnabled() ? rowAtPoint(e.x, e.y) : -1;
                if (i < 0 || i >= static_cast<int>(entries_.size()) ||
                    entries_[static_cast<std::size_t>(i)].isMessage)
                    i = -1;
                if (i != hovered_) {
                    hovered_ = i;
                    syncRows();
                }
                return false;
            }

            void OnMouseLeave() override {
                if (hovered_ >= 0) {
                    hovered_ = -1;
                    syncRows();
                }
                ScrollView::OnMouseLeave();
            }

            bool OnKeyPress(KeyEvent& e) override {
                if (!isEnabled()) return false;
                const int n = static_cast<int>(entries_.size());
                if (n <= 0) return false;
                int target = current_;
                switch (e.key) {
                case Key::DownArrow: target = (target < 0) ? 0 : target + 1; break;
                case Key::UpArrow:   target = (target < 0) ? n - 1 : target - 1; break;
                case Key::Home:      target = 0; break;
                case Key::End:       target = n - 1; break;
                case Key::Enter:
                    if (target < 0 && !selected_.empty()) target = selected_.front();
                    if (target >= 0 && target < n &&
                        !entries_[static_cast<std::size_t>(target)].isMessage) {
                        e.accept();
                        if (onActivate) onActivate(target);
                        return true;
                    }
                    return false;
                default:
                    return false;
                }
                target = std::clamp(target, 0, n - 1);
                // Skip message rows if any.
                if (entries_[static_cast<std::size_t>(target)].isMessage)
                    return false;
                SelectByUser(target, e.modifiers);
                e.accept();
                return true;
            }

            void OnFocusIn() override { RequestWindowRedraw(); }
            void OnFocusOut() override { RequestWindowRedraw(); }

            void Paint(FrameCollector& fc) const override {
                if (width() <= 0.0f || height() <= 0.0f) return;

                drawutil::PaintBox(fc, x(), y(), width(), height(), 6.0f,
                    borderWidth_, borderColor_, palette_.background);

                // Column header sits in the top padding strip.
                const float hx = x() + borderWidth_;
                const float hy = y() + borderWidth_;
                const float hw = std::max(0.0f, width() - borderWidth_ * 2.0f);
                if (hw > 0.0f && kFdHeaderH > 0.0f) {
                    drawutil::PaintRoundedRect(fc, hx, hy, hw, kFdHeaderH, 0.0f,
                        palette_.headerBackground);
                    drawutil::PaintHLine(fc, hx, hy + kFdHeaderH - 1.0f, hw, 1.0f,
                        borderColor_);

                    const TextMetrics tm = fc.MeasureText("Ag", palette_.headerFont);
                    const float textTop = hy + std::max(0.0f, (kFdHeaderH - tm.height) * 0.5f);
                    const float nameW = std::max(0.0f,
                        hw - kFdPadX * 2.0f - kFdSizeW - kFdTimeW);
                    drawutil::PaintTextAt(fc, "名称", palette_.headerFont,
                        hx + kFdPadX, textTop, palette_.headerText);
                    drawutil::PaintTextAt(fc, "大小", palette_.headerFont,
                        hx + kFdPadX + nameW, textTop, palette_.headerText);
                    drawutil::PaintTextAt(fc, "修改时间", palette_.headerFont,
                        hx + kFdPadX + nameW + kFdSizeW, textTop, palette_.headerText);
                }

                ScrollView::Paint(fc);

                if (showsFocusRing(fc.GetTheme())) {
                    const Theme& th = fc.GetTheme();
                    drawutil::PaintBox(fc, x(), y(), width(), height(), 6.0f,
                        th.focusRing.width, FocusRingColor(th), Color4f{ 0.0f, 0.0f, 0.0f, 0.0f });
                }
            }

        private:
            bool IsSelected(int i) const {
                return std::find(selected_.begin(), selected_.end(), i) != selected_.end();
            }

            void SelectByUser(int i, KeyboardModifiers mods) {
                if (i < 0 || i >= static_cast<int>(entries_.size())) return;
                if (entries_[static_cast<std::size_t>(i)].isMessage) return;

                const bool shift = hasModifier(mods, KeyboardModifiers::Shift);
                const bool ctrl = hasModifier(mods, KeyboardModifiers::Control);

                if (allowMultiple_ && shift && anchor_ >= 0 &&
                    anchor_ < static_cast<int>(entries_.size()) &&
                    !entries_[static_cast<std::size_t>(anchor_)].isMessage) {
                    selected_.clear();
                    int a = anchor_, b = i;
                    if (a > b) std::swap(a, b);
                    for (int k = a; k <= b; ++k) {
                        if (!entries_[static_cast<std::size_t>(k)].isMessage)
                            selected_.push_back(k);
                    }
                } else if (allowMultiple_ && ctrl) {
                    auto it = std::find(selected_.begin(), selected_.end(), i);
                    if (it != selected_.end()) selected_.erase(it);
                    else selected_.push_back(i);
                    anchor_ = i;
                } else {
                    selected_.clear();
                    selected_.push_back(i);
                    anchor_ = i;
                }
                current_ = i;
                ensureVisible(i);
                syncRows();
                RequestWindowRedraw();
                if (onSelectionChanged) onSelectionChanged();
            }

            void rebuild() {
                ClearChildren();
                rows_.clear();
                hovered_ = -1;
                pressedRow_ = -1;
                selected_.clear();
                current_ = -1;
                anchor_ = -1;
                lastClickRow_ = -1;
                lastClickMs_ = 0;

                if (!error_.empty()) {
                    auto& placed = AddChild(FileRowWidget(error_));
                    placed.SetRowHeight(rowHeight_);
                    placed.SetPalette(palette_);
                    rows_.push_back(&placed);
                } else {
                    rows_.reserve(entries_.size());
                    for (const Entry& e : entries_) {
                        auto& placed = AddChild(FileRowWidget(e));
                        placed.SetRowHeight(rowHeight_);
                        placed.SetPalette(palette_);
                        rows_.push_back(&placed);
                    }
                }
                Invalidate();
                RequestWindowRedraw();
            }

            void syncRows() {
                for (std::size_t i = 0; i < rows_.size() && i < entries_.size(); ++i) {
                    auto* row = static_cast<FileRowWidget*>(rows_[i]);
                    row->SetSelected(IsSelected(static_cast<int>(i)));
                    row->SetHovered(hovered_ == static_cast<int>(i));
                }
                if (!error_.empty() && rows_.size() == 1) {
                    static_cast<FileRowWidget*>(rows_[0])->SetSelected(false);
                    static_cast<FileRowWidget*>(rows_[0])->SetHovered(false);
                }
            }

            int rowAtPoint(float px, float py) const {
                for (std::size_t i = 0; i < rows_.size(); ++i) {
                    const Widget* r = rows_[i];
                    if (!r) continue;
                    const float w = r->width(), h = r->height();
                    if (w <= 0.0f || h <= 0.0f) continue;
                    if (px >= r->x() && px < r->x() + w &&
                        py >= r->y() && py < r->y() + h)
                        return static_cast<int>(i);
                }
                return -1;
            }

            void ensureVisible(int index) {
                if (index < 0 || index >= static_cast<int>(rows_.size())) return;
                const Widget* r = rows_[static_cast<std::size_t>(index)];
                if (!r) return;
                const float rh = r->height();
                if (rh <= 0.0f) return;
                const float viewTop = contentTop();
                const float viewH = contentAvailableH();
                if (viewH <= 0.0f) return;
                const float top = r->y();
                const float bottom = top + rh;
                if (top < viewTop)
                    SetScrollY(scrollY() - (viewTop - top));
                else if (bottom > viewTop + viewH)
                    SetScrollY(scrollY() + (bottom - (viewTop + viewH)));
            }

            std::vector<Entry>    entries_;
            std::string           error_;
            std::vector<Widget*>  rows_;
            FilePalette           palette_;
            std::vector<int>      selected_;
            int                   anchor_ = -1;
            int                   current_ = -1;
            int                   hovered_ = -1;
            int                   pressedRow_ = -1;
            bool                  allowMultiple_ = false;
            long long             lastClickMs_ = 0;
            int                   lastClickRow_ = -1;
            float                 lastClickX_ = 0.0f;
            float                 lastClickY_ = 0.0f;
            float                 rowHeight_ = 28.0f;
            Color4f               borderColor_{ 0, 0, 0, 0 };
            float                 borderWidth_ = 1.0f;
            Color4f               focusColor_{ 0, 0, 0, 0 };
        };

        // Left-hand directory list: a ListView with a 12px horizontal content inset so row
        // text aligns with the file list (kFdPadX + border inset) and hover/selected fills
        // never touch the container border. Colors/row height are shared with the file list.
        class DirListView : public ListView {
        public:
            DirListView() {
                ApplyTheme(Themes::Light());
            }
            void ApplyTheme(const Theme& t) override {
                ListView::ApplyTheme(t);
                const FdRowStyle rs = ResolveFdRowStyle(t);
                SetItemHeight(rs.rowHeight);
                SetItemHoverColor(rs.hover);
                SetItemSelectedColor(rs.selected);
                SetPadding(12.0f, 1.0f, 4.0f, 1.0f);
                // Long directory names truncate with an ellipsis inside the row's text rect
                // (keep the trailing 4px clear so ink never enters the panel's 12px right inset).
                SetItemOverflow(TextOverflow::Ellipsis);
                SetItemPaddingX(0.0f, 4.0f);
            }
        };

        // Secondary (ghost) button: transparent fill + border + body text at rest,
        // faint neutral tint on hover, slightly stronger tint while pressed.
        // All colors derive from the active theme so dark mode stays dark.
        class FdGhostButton : public Button {
        public:
            explicit FdGhostButton(std::string text = std::string())
                : Button(std::move(text)) {
                ApplyTheme(Themes::Light());
            }
            void ApplyTheme(const Theme& t) override {
                TextWidget::ApplyTheme(t);
                BoxStyle& b = box();
                b.shadow.enabled = false;
                b.outline.enabled = false;
                b.border.width[Border::Top] = 1.0f;
                b.border.width[Border::Right] = 1.0f;
                b.border.width[Border::Bottom] = 1.0f;
                b.border.width[Border::Left] = 1.0f;

                // Shared modalDialog ghost tokens (same set as ModalDialog secondary buttons).
                const auto& md = t.modalDialog;
                const Color4f baseBg = (md.ghostBackground.a > 0.0f) ? md.ghostBackground : t.bg;
                const Color4f border = (md.ghostBorder.a > 0.0f) ? md.ghostBorder : t.border;
                const Color4f text = (md.ghostText.a > 0.0f) ? md.ghostText : t.text;
                const float hoverMix = (md.ghostHoverOverlay > 0.0f) ? md.ghostHoverOverlay : 0.06f;
                const Color4f hoverBg = Color4f{
                    baseBg.r + (text.r - baseBg.r) * hoverMix,
                    baseBg.g + (text.g - baseBg.g) * hoverMix,
                    baseBg.b + (text.b - baseBg.b) * hoverMix,
                    baseBg.a + (text.a - baseBg.a) * hoverMix };
                const Color4f pressedBg = Color4f{
                    baseBg.r + (text.r - baseBg.r) * hoverMix * 2.0f,
                    baseBg.g + (text.g - baseBg.g) * hoverMix * 2.0f,
                    baseBg.b + (text.b - baseBg.b) * hoverMix * 2.0f,
                    baseBg.a + (text.a - baseBg.a) * hoverMix * 2.0f };
                const Color4f transparent{ 0.0f, 0.0f, 0.0f, 0.0f };

                auto set = [&](WidgetState st, const Color4f& bg, const Color4f& bd,
                               const Color4f& fg) {
                    ColorSet& c = b.colors.get(st);
                    c.background = bg;
                    c.border = bd;
                    c.text = fg;
                    c.decoration = fg;
                    ColorSet& tc = textStyle().colors.get(st);
                    tc.text = fg;
                    tc.decoration = fg;
                };
                set(WidgetState::Normal, baseBg, border, text);
                set(WidgetState::Hover, hoverBg, border, text);
                set(WidgetState::Pressed, pressedBg, border, text);
                set(WidgetState::Focused, baseBg, border, text);
                set(WidgetState::Disabled, baseBg, t.border, t.muted);
                set(WidgetState::Loading, baseBg, t.border, t.muted);
            }
        };

        // Borderless icon-only close button: transparent at rest, 8% neutral hover,
        // 16% pressed, and a thin 12px "X" stroked with anti-aliased segments.
        class FdCloseButton : public Button {
        public:
            FdCloseButton() : Button(std::string()) {
                SetFocusable(false);
                ApplyTheme(Themes::Light());
            }
            void ApplyTheme(const Theme& t) override {
                TextWidget::ApplyTheme(t);
                const auto& md = t.modalDialog;
                iconNormal_ = (md.closeColor.a > 0.0f) ? md.closeColor : t.muted;
                iconHover_ = (md.closeHoverColor.a > 0.0f) ? md.closeHoverColor : t.text;
                BoxStyle& b = box();
                b.shadow.enabled = false;
                b.outline.enabled = false;
                b.border.width[Border::Top] = 0.0f;
                b.border.width[Border::Right] = 0.0f;
                b.border.width[Border::Bottom] = 0.0f;
                b.border.width[Border::Left] = 0.0f;
                b.radiusMode = RadiusMode::Custom;
                b.customRadius = 6.0f;

                const Color4f transparent{ 0.0f, 0.0f, 0.0f, 0.0f };
                Color4f hoverBg = (md.closeHoverBackground.a > 0.0f)
                    ? md.closeHoverBackground : t.text.withAlpha(0.08f);
                const Color4f pressedBg = t.text.withAlpha(0.16f);
                auto set = [&](WidgetState st, const Color4f& bg) {
                    ColorSet& c = b.colors.get(st);
                    c.background = bg;
                    c.border = transparent;
                    c.text = transparent;
                    c.decoration = transparent;
                };
                set(WidgetState::Normal, transparent);
                set(WidgetState::Hover, hoverBg);
                set(WidgetState::Pressed, pressedBg);
                set(WidgetState::Focused, transparent);
                set(WidgetState::Disabled, transparent);
                set(WidgetState::Loading, transparent);
                for (int i = 0; i < static_cast<int>(WidgetState::Count); ++i)
                    textStyle().colors.sets[i] = ColorSet{ transparent, transparent,
                        transparent, transparent };
            }

        protected:
            void paintContent(FrameCollector& fc) const override {
                const float cx = x() + width() * 0.5f;
                const float cy = y() + height() * 0.5f;
                const float half = 6.0f;
                const Color4f c = (isHovered() || isPressed()) ? iconHover_ : iconNormal_;
                drawutil::PaintThickSegment(fc, cx - half, cy - half,
                    cx + half, cy + half, 1.6f, c);
                drawutil::PaintThickSegment(fc, cx + half, cy - half,
                    cx - half, cy + half, 1.6f, c);
            }

        private:
            Color4f iconNormal_{ 0.4f, 0.4f, 0.4f, 1.0f };
            Color4f iconHover_{ 0.1f, 0.1f, 0.1f, 1.0f };
        };

        // Keyboard filter: Esc cancels globally; Enter confirms when focus is on a plain control.
        class DialogKeyFilter : public EventFilter {
        public:
            std::function<void()> onCancel;
            std::function<void()> onConfirm;

            bool onKey(Window& win, KeyEvent& e) override {
                if (e.type != EventType::KeyPress) return false;
                if (e.key == Key::Escape) {
                    if (onCancel) onCancel();
                    e.accept();
                    return true;
                }
                if (e.key == Key::Enter) {
                    Widget* f = win.focusedWidget();
                    if (!f) {
                        if (onConfirm) onConfirm();
                        e.accept();
                        return true;
                    }
                    if (dynamic_cast<TextEditBase*>(f) ||
                        dynamic_cast<ComboBox*>(f) ||
                        dynamic_cast<Button*>(f) ||
                        dynamic_cast<FileListView*>(f) ||
                        dynamic_cast<ListView*>(f))
                        return false;
                    if (onConfirm) onConfirm();
                    e.accept();
                    return true;
                }
                return false;
            }
        };

    } // namespace

    // =============================================================
    //  BuiltinFileDialog::Impl
    // =============================================================

    struct BuiltinFileDialog::Impl {
        // ---- Session ----
        Window*  host_ = nullptr;
        Window*  win_ = nullptr;
        FileDialogDesc desc_;
        bool     hostWasEnabled_ = true;
        bool     accepted_ = false;
        bool     done_ = false;
        std::vector<std::string> results_;
        std::unique_ptr<DialogKeyFilter> filter_;

        // ---- State ----
        std::string currentDir_;
        std::string pathHint_;
        std::string filterSummary_;
        std::string pendingOverwritePath_;
        bool        showHidden_ = false;
        bool        overwritePromptVisible_ = false;
        int         filterIndex_ = 0;
        std::vector<std::string> filterLabels_;
        std::vector<std::string> filterPatterns_;
        std::vector<Entry>       entries_;
        std::size_t dirCount_ = 0;
        std::size_t fileCount_ = 0;

        // ---- Widgets (owned by win_; raw pointers only) ----
        Panel*       root_ = nullptr;
        Panel*       filterRow_ = nullptr;
        Label*       titleLabel_ = nullptr;
        Label*       hintLabel_ = nullptr;
        Label*       filterLabel_ = nullptr;
        Label*       fileNameLabel_ = nullptr;
        Label*       confirmNameLabel_ = nullptr;
        Button*      upBtn_ = nullptr;
        FdCloseButton* closeBtn_ = nullptr;
        Button*      confirmBtn_ = nullptr;
        Button*      cancelBtn_ = nullptr;
        InputBox*    pathInput_ = nullptr;
        InputBox*    fileNameInput_ = nullptr;
        DirListView* dirList_ = nullptr;
        FileListView* fileList_ = nullptr;
        ComboBox*    filterCombo_ = nullptr;
        Checkbox*    hiddenCheck_ = nullptr;
        Panel*       overlay_ = nullptr;

        // =========================================================
        //  Build
        // =========================================================

        bool init(Window& host, const FileDialogDesc& desc) {
            host_ = &host;
            desc_ = desc;

            const int initW = 760, initH = 520;
            win_ = &host.CreateChildWindow(0, 0, initW, initH, ChildKind::Owned, true);
            if (!win_ || win_->IsClosed()) return false;

            win_->SetTitle(DefaultTitle(desc));
            win_->SetMinimumSize(640, 420);
            win_->SetResizable(true);
            win_->SetBorderlessResizable(true);
            win_->SetRoundedCorners(true);
            win_->SetSize(initW, initH);
            win_->CenterInHost();

            const Theme& th = host.theme();

            // ---- Root column ----
            root_ = &win_->AddWidget(Panel(FlexDirection::Column));
            root_->SetFillWindow(true);
            root_->SetPadding(14.0f, 12.0f, 12.0f, 12.0f);
            root_->SetGap(8.0f, 8.0f);
            root_->SetBackground(th.bg);

            // ---- Title row (custom close button) ----
            {
                auto& row = root_->AddWidget(Panel(FlexDirection::Row));
                row.SetGap(8.0f, 8.0f);
                row.SetAlign(AlignItems::Center);
                row.SetPadding(0.0f, 0.0f, 0.0f, 0.0f);

                titleLabel_ = &row.AddWidget(Label(DefaultTitle(desc)));
                titleLabel_->SetFlexGrow(1.0f);
                titleLabel_->SetHeight(26.0f);
                titleLabel_->SetOverflow(TextOverflow::Ellipsis);
                titleLabel_->SetTextAlign(TextHAlign::Left, TextVAlign::Middle);
                titleLabel_->SetBold(true);

                closeBtn_ = &row.AddWidget(FdCloseButton());
                closeBtn_->SetSize(26.0f, 26.0f);
                closeBtn_->SetOnClick([this] { cancel(); });
            }

            // ---- Path row ----
            {
                auto& row = root_->AddWidget(Panel(FlexDirection::Row));
                row.SetGap(8.0f, 8.0f);
                row.SetAlign(AlignItems::Center);
                row.SetPadding(0.0f, 0.0f, 0.0f, 0.0f);

                upBtn_ = &row.AddWidget(Button("上级"));
                upBtn_->SetSize(64.0f, 30.0f);
                upBtn_->SetOnClick([this] { goUp(); });

                pathInput_ = &row.AddWidget(InputBox("输入路径后按回车跳转"));
                pathInput_->SetFlexGrow(1.0f);
                pathInput_->SetHeight(30.0f);
                pathInput_->SetOnReturn([this](const std::string& text) {
                    submitPathText(text);
                });
            }

            // ---- Path hint ----
            hintLabel_ = &root_->AddWidget(Label(""));
            hintLabel_->SetHeight(18.0f);
            hintLabel_->SetOverflow(TextOverflow::Ellipsis);
            hintLabel_->SetTextAlign(TextHAlign::Left, TextVAlign::Middle);
            hintLabel_->SetTextColor(th.danger);
            hintLabel_->SetFontSize(12);

            // ---- Middle: directory list + file list ----
            {
                auto& mid = root_->AddWidget(Panel(FlexDirection::Row));
                mid.SetGap(8.0f, 8.0f);
                mid.SetPadding(0.0f, 0.0f, 0.0f, 0.0f);
                mid.SetVerticalPolicy(SizePolicy::Expanding);

                dirList_ = &mid.AddWidget(DirListView());
                dirList_->SetWidth(190.0f);
                dirList_->SetVerticalPolicy(SizePolicy::Expanding);
                dirList_->SetOnSelectionChanged([this](Widget&, int idx) {
                    onDirListSelected(idx);
                });

                fileList_ = &mid.AddWidget(FileListView());
                fileList_->SetFlexGrow(1.0f);
                fileList_->SetVerticalPolicy(SizePolicy::Expanding);
                fileList_->SetAllowMultiple(
                    desc.mode == FileDialogDesc::Mode::Open && desc.allowMultiple);
                fileList_->onDoubleClick = [this](int row) { onFileRowActivated(row); };
                fileList_->onActivate = [this](int row) { onFileRowActivated(row); };
                fileList_->onSelectionChanged = [this] { onFileSelectionChanged(); };
            }

            // ---- Filter row ----
            {
                filterRow_ = &root_->AddWidget(Panel(FlexDirection::Row));
                filterRow_->SetGap(8.0f, 8.0f);
                filterRow_->SetAlign(AlignItems::Center);
                filterRow_->SetPadding(0.0f, 0.0f, 0.0f, 0.0f);

                filterLabel_ = &filterRow_->AddWidget(Label("筛选"));
                filterLabel_->SetHeight(26.0f);
                filterLabel_->SetTextAlign(TextHAlign::Left, TextVAlign::Middle);

                filterCombo_ = &filterRow_->AddWidget(ComboBox("筛选"));
                filterCombo_->SetWidth(220.0f);
                filterCombo_->SetHeight(30.0f);

                hiddenCheck_ = &filterRow_->AddWidget(Checkbox("显示隐藏文件"));
                hiddenCheck_->SetHeight(26.0f);
                hiddenCheck_->SetOnToggled([this](Widget&, bool on) {
                    showHidden_ = on;
                    refreshEntries();
                });
            }

            // ---- Bottom row ----
            {
                auto& row = root_->AddWidget(Panel(FlexDirection::Row));
                row.SetGap(8.0f, 8.0f);
                row.SetAlign(AlignItems::Center);
                row.SetJustify(JustifyContent::End);
                row.SetPadding(0.0f, 0.0f, 0.0f, 0.0f);

                fileNameLabel_ = &row.AddWidget(Label("文件名"));
                fileNameLabel_->SetHeight(26.0f);
                fileNameLabel_->SetTextAlign(TextHAlign::Left, TextVAlign::Middle);

                fileNameInput_ = &row.AddWidget(InputBox("文件名"));
                fileNameInput_->SetFlexGrow(1.0f);
                fileNameInput_->SetHeight(30.0f);
                fileNameInput_->SetOnReturn([this](const std::string&) { confirm(); });

                const bool pickFolder = (desc.mode == FileDialogDesc::Mode::PickFolder);
                const float btnW = pickFolder ? 126.0f : 96.0f;
                confirmBtn_ = &row.AddWidget(Button(pickFolder ? "选择此文件夹" : "确定"));
                confirmBtn_->SetSize(btnW, 30.0f);
                confirmBtn_->SetOnClick([this] { confirm(); });

                cancelBtn_ = &row.AddWidget(FdGhostButton("取消"));
                cancelBtn_->SetSize(btnW, 30.0f);
                // row gap (8) + 4 = 12px between the primary and secondary actions
                cancelBtn_->SetMargin(4.0f, 0.0f, 0.0f, 0.0f);
                cancelBtn_->SetOnClick([this] { cancel(); });
            }

            // ---- Overwrite confirmation overlay (second top-level root, hidden) ----
            {
                overlay_ = &win_->AddWidget(Panel(FlexDirection::Column));
                overlay_->SetFillWindow(true);
                overlay_->SetJustify(JustifyContent::Center);
                overlay_->SetAlign(AlignItems::Center);
                overlay_->SetPadding(0.0f, 0.0f, 0.0f, 0.0f);
                overlay_->SetGap(0.0f, 0.0f);
                overlay_->SetBackground(Color4f{ 0.0f, 0.0f, 0.0f, 0.35f });

                auto& card = overlay_->AddWidget(Panel(FlexDirection::Column));
                card.SetWidth(380.0f);
                card.SetPadding(th.modalDialog.paddingLeft, th.modalDialog.paddingTop,
                    th.modalDialog.paddingRight, th.modalDialog.paddingBottom);
                card.SetGap(th.modalDialog.titleGap, th.modalDialog.titleGap);
                card.SetBackground(th.modalDialog.background.a > 0.0f
                    ? th.modalDialog.background : th.surface);
                card.SetBorder(1.0f, th.modalDialog.borderColor.a > 0.0f
                    ? th.modalDialog.borderColor : th.border);
                card.SetRadius(th.modalDialog.radius);

                auto& title = card.AddWidget(Label("文件已存在"));
                title.SetHeight(24.0f);
                title.SetTextAlign(TextHAlign::Left, TextVAlign::Middle);
                title.SetBold(true);

                confirmNameLabel_ = &card.AddWidget(Label(""));
                confirmNameLabel_->SetHeight(22.0f);
                confirmNameLabel_->SetOverflow(TextOverflow::Ellipsis);
                confirmNameLabel_->SetTextAlign(TextHAlign::Left, TextVAlign::Middle);

                auto& btns = card.AddWidget(Panel(FlexDirection::Row));
                btns.SetGap(8.0f, 8.0f);
                btns.SetJustify(JustifyContent::End);
                btns.SetPadding(0.0f, 0.0f, 0.0f, 0.0f);

                auto& yes = btns.AddWidget(Button("覆盖"));
                yes.SetSize(88.0f, 30.0f);
                yes.SetOnClick([this] { confirmOverwrite(true); });

                auto& no = btns.AddWidget(Button("取消"));
                no.SetSize(88.0f, 30.0f);
                no.SetOnClick([this] { confirmOverwrite(false); });
                overlay_->SetVisible(false);
            }

            // ---- Filters ----
            const std::size_t nPairs = std::min(desc.filterLabels.size(),
                                                desc.filterPatterns.size());
            for (std::size_t i = 0; i < nPairs; ++i) {
                filterLabels_.push_back(desc.filterLabels[i]);
                filterPatterns_.push_back(desc.filterPatterns[i]);
            }
            std::vector<std::string> comboItems;
            for (const std::string& l : filterLabels_) comboItems.push_back(l);
            comboItems.push_back("全部文件");
            filterCombo_->SetItems(comboItems);
            const int nFilters = static_cast<int>(filterLabels_.size());
            if (nFilters <= 0) filterIndex_ = 0;
            else filterIndex_ = std::clamp(desc.filterIndex, 0, nFilters);
            filterCombo_->SetSelectedIndex(filterIndex_);
            filterCombo_->SetOnSelectionChanged([this](Widget&, int idx) {
                setFilterIndex(idx);
            });

            filterSummary_.clear();
            for (std::size_t i = 0; i < filterLabels_.size(); ++i) {
                if (!filterSummary_.empty()) filterSummary_ += '|';
                filterSummary_ += filterLabels_[i];
                filterSummary_ += '(';
                filterSummary_ += filterPatterns_[i];
                filterSummary_ += ')';
            }
            if (!filterSummary_.empty()) filterSummary_ += '|';
            filterSummary_ += "全部文件(*)";

            // ---- Initial directory ----
            currentDir_ = ChooseInitialDir(desc.initialDir);
            pathInput_->SetText(currentDir_);

            // ---- Mode-specific visibility ----
            if (desc.mode == FileDialogDesc::Mode::PickFolder) {
                if (fileNameLabel_) fileNameLabel_->SetVisible(false);
                if (fileNameInput_) fileNameInput_->SetVisible(false);
                if (filterLabel_) filterLabel_->SetVisible(false);
                if (filterCombo_) filterCombo_->SetVisible(false);
            }
            if (desc.mode == FileDialogDesc::Mode::Save) {
                if (!desc.defaultName.empty() && fileNameInput_)
                    fileNameInput_->SetText(desc.defaultName);
            }

            refreshEntries();

            // Initial focus: filename in Save, otherwise the file list.
            if (desc.mode == FileDialogDesc::Mode::Save && fileNameInput_)
                win_->setFocusedWidget(fileNameInput_);
            else if (fileList_)
                win_->setFocusedWidget(fileList_);

            win_->RenderNow();
            return true;
        }

        std::string ChooseInitialDir(const std::string& requested) const {
            std::error_code ec;
            if (!requested.empty()) {
                const std::string norm = NormalizeDirPath(requested);
                if (!norm.empty() && fs::is_directory(PathFromUtf8(norm), ec))
                    return norm;
            }
            const char* home = ::getenv("HOME");
            if (home && *home) {
                const std::string h = NormalizeDirPath(home);
                ec.clear();
                if (!h.empty() && fs::is_directory(PathFromUtf8(h), ec))
                    return h;
            }
            return "/";
        }

        // =========================================================
        //  Listing / filtering
        // =========================================================

        bool MatchesCurrentFilter(const std::string& name) const {
            if (filterIndex_ < 0 ||
                filterIndex_ >= static_cast<int>(filterPatterns_.size()))
                return true; // "全部文件"
            return MatchesPatternSet(filterPatterns_[static_cast<std::size_t>(filterIndex_)], name);
        }

        void refreshEntries() {
            std::vector<Entry> dirs;
            std::vector<Entry> files;
            std::string err;

            std::error_code ec;
            const fs::path base = PathFromUtf8(currentDir_);
            fs::directory_iterator it(base, ec);
            if (ec) {
                err = FsErrorText(ec);
            } else {
                const fs::directory_iterator end;
                for (; it != end; it.increment(ec)) {
                    if (ec) {
                        if (err.empty()) err = FsErrorText(ec);
                        break;
                    }
                    const auto& de = *it;
                    std::string name = de.path().filename().string();
                    if (name.empty() || name == "." || name == "..") continue;
                    if (!showHidden_ && name[0] == '.') continue;

                    std::error_code sec;
                    const bool isDir = de.is_directory(sec);
                    if (sec) continue;

                    Entry e;
                    e.name = name;
                    e.isDir = isDir;
                    sec.clear();
                    const auto ft = de.last_write_time(sec);
                    if (!sec) e.mtime = FileTimeToTimeT(ft);
                    if (!isDir) {
                        sec.clear();
                        const std::uintmax_t sz = de.file_size(sec);
                        if (!sec) e.size = sz;
                    }

                    if (isDir) {
                        dirs.push_back(std::move(e));
                    } else if (desc_.mode != FileDialogDesc::Mode::PickFolder &&
                               MatchesCurrentFilter(name)) {
                        files.push_back(std::move(e));
                    }
                }
            }

            const auto lessEntry = [](const Entry& a, const Entry& b) {
                const std::string la = ToLowerAscii(a.name);
                const std::string lb = ToLowerAscii(b.name);
                if (la != lb) return la < lb;
                return a.name < b.name;
            };
            std::sort(dirs.begin(), dirs.end(), lessEntry);
            std::sort(files.begin(), files.end(), lessEntry);

            dirCount_ = dirs.size();
            fileCount_ = files.size();

            // Left directory list: ".." + subdirectories (snapshot names before moving).
            std::vector<std::string> leftItems;
            leftItems.push_back("..");
            for (const Entry& d : dirs) leftItems.push_back(d.name);

            entries_.clear();
            entries_.reserve(dirs.size() + files.size());
            for (auto& d : dirs) entries_.push_back(std::move(d));
            for (auto& f : files) entries_.push_back(std::move(f));
            if (dirList_) {
                dirList_->SetItems(leftItems);
                dirList_->SetSelectedIndex(-1);
            }

            // Right list: entries or a one-line error prompt.
            if (fileList_) {
                if (!err.empty()) {
                    entries_.clear();
                    fileCount_ = 0;
                    dirCount_ = 0;
                    fileList_->SetErrorMessage(err);
                } else {
                    fileList_->SetEntries(entries_);
                }
            }

            if (win_) win_->RequestRedraw();
        }

        void SetHint(const std::string& text) {
            pathHint_ = text;
            if (hintLabel_) hintLabel_->SetText(text);
        }

        // =========================================================
        //  Navigation
        // =========================================================

        bool navigateTo(const std::string& dir) {
            std::error_code ec;
            const std::string norm = NormalizeDirPath(dir);
            if (norm.empty()) return false;
            if (!fs::is_directory(PathFromUtf8(norm), ec)) return false;
            currentDir_ = norm;
            SetHint("");
            if (pathInput_) pathInput_->SetText(currentDir_);
            refreshEntries();
            if (fileList_) fileList_->ClearSelection();
            return true;
        }

        bool enterDirectory(const std::string& path) {
            return navigateTo(path);
        }

        bool submitPathText(const std::string& text) {
            const std::string raw = Trim(text);
            if (raw.empty()) {
                SetHint("路径不能为空");
                return false;
            }
            const std::string expanded = ExpandTilde(raw);
            std::error_code ec;
            fs::path p = IsAbsolutePath(expanded)
                ? PathFromUtf8(expanded)
                : PathFromUtf8(currentDir_) / PathFromUtf8(expanded);
            p = p.lexically_normal();
            const std::string norm = PathText(p);
            if (!fs::is_directory(p, ec)) {
                // Keep the current listing untouched; just report the problem.
                SetHint("路径不存在或不是目录：" + raw);
                return false;
            }
            return navigateTo(norm);
        }

        bool goUp() {
            const fs::path cur = PathFromUtf8(currentDir_);
            fs::path parent = cur.parent_path();
            if (parent.empty()) return false;
            const std::string norm = NormalizeDirPath(PathText(parent));
            if (norm.empty() || norm == currentDir_) return false;
            return navigateTo(norm);
        }

        void onDirListSelected(int idx) {
            if (!dirList_ || idx < 0) return;
            if (idx == 0) {
                goUp();
                return;
            }
            const std::string name = dirList_->itemAt(static_cast<std::size_t>(idx));
            if (name.empty()) return;
            navigateTo(JoinPath(currentDir_, name));
        }

        void onFileSelectionChanged() {
            if (!fileList_ || desc_.mode != FileDialogDesc::Mode::Save) return;
            const auto& sel = fileList_->selectedIndices();
            if (sel.size() != 1) return;
            const Entry& e = fileList_->entryAt(sel[0]);
            if (!e.isDir && !e.isMessage && fileNameInput_)
                fileNameInput_->SetText(e.name);
        }

        void onFileRowActivated(int row) {
            if (!fileList_) return;
            const Entry e = fileList_->entryAt(row);
            if (e.isMessage) return;
            if (e.isDir) {
                navigateTo(JoinPath(currentDir_, e.name));
                return;
            }
            if (fileNameInput_) fileNameInput_->SetText(e.name);
            confirm();
        }

        bool activateEntry(const std::string& name) {
            if (!fileList_) return false;
            for (int i = 0; i < static_cast<int>(fileList_->entryCount()); ++i) {
                const Entry& e = fileList_->entryAt(i);
                if (e.isMessage || e.name != name) continue;
                onFileRowActivated(i);
                return true;
            }
            return false;
        }

        // =========================================================
        //  Confirm / cancel
        // =========================================================

        void acceptPath(const std::string& path) {
            results_.clear();
            results_.push_back(path);
            accepted_ = true;
            done_ = true;
            overwritePromptVisible_ = false;
            if (overlay_) overlay_->SetVisible(false);
        }

        void showOverwritePrompt(const std::string& path) {
            pendingOverwritePath_ = path;
            overwritePromptVisible_ = true;
            if (confirmNameLabel_) {
                confirmNameLabel_->SetText(PathText(PathFromUtf8(path).filename()) +
                    " 已存在，是否覆盖？");
            }
            if (overlay_) overlay_->SetVisible(true);
            if (win_) win_->RequestRedraw();
        }

        void confirmOverwrite(bool yes) {
            if (!overwritePromptVisible_) return;
            overwritePromptVisible_ = false;
            if (overlay_) overlay_->SetVisible(false);
            const std::string path = pendingOverwritePath_;
            pendingOverwritePath_.clear();
            if (yes && !path.empty()) acceptPath(path);
            if (win_) win_->RequestRedraw();
        }

        fs::path ResolveUserPath(const std::string& raw, bool appendDefaultExt) const {
            std::string s = ExpandTilde(Trim(raw));
            fs::path p = IsAbsolutePath(s)
                ? PathFromUtf8(s)
                : (PathFromUtf8(currentDir_) / PathFromUtf8(s));
            p = p.lexically_normal();
            if (appendDefaultExt && !desc_.defaultExt.empty()) {
                const std::string leaf = p.filename().string();
                if (!leaf.empty() && leaf.find('.') == std::string::npos)
                    p += "." + desc_.defaultExt;
            }
            return p;
        }

        bool confirm() {
            if (overwritePromptVisible_) return false;

            if (desc_.mode == FileDialogDesc::Mode::PickFolder) {
                acceptPath(currentDir_);
                return true;
            }

            if (desc_.mode == FileDialogDesc::Mode::Save) {
                if (!fileNameInput_) return false;
                const std::string raw = Trim(fileNameInput_->Text());
                if (raw.empty()) {
                    SetHint("请输入文件名");
                    return false;
                }
                if (!raw.empty() && (raw.back() == '/' || raw.back() == '\\')) {
                    SetHint("请输入文件名");
                    return false;
                }
                std::error_code ec;
                fs::path p = ResolveUserPath(raw, true);
                const std::string leaf = p.filename().string();
                if (leaf.empty() || leaf == "." || leaf == "..") {
                    SetHint("请输入有效的文件名");
                    return false;
                }
                if (fs::is_directory(p, ec)) {
                    SetHint("目标路径是目录，无法保存");
                    return false;
                }
                ec.clear();
                const bool exists = fs::exists(p, ec);
                if (exists && desc_.overwritePrompt) {
                    SetHint("");
                    showOverwritePrompt(PathText(p));
                    return false;
                }
                SetHint("");
                acceptPath(PathText(p));
                return true;
            }

            // Open
            std::vector<std::string> paths;
            if (fileList_) {
                for (int idx : fileList_->selectedIndices()) {
                    const Entry& e = fileList_->entryAt(idx);
                    if (e.isMessage || e.isDir) continue;
                    paths.push_back(JoinPath(currentDir_, e.name));
                }
            }
            if (paths.empty() && fileNameInput_) {
                const std::string raw = Trim(fileNameInput_->Text());
                if (!raw.empty()) {
                    const fs::path p = ResolveUserPath(raw, false);
                    std::error_code ec;
                    if (fs::is_regular_file(p, ec)) {
                        paths.push_back(PathText(p));
                    } else {
                        SetHint("文件不存在：" + raw);
                        return false;
                    }
                }
            }
            if (paths.empty()) {
                SetHint("请选择要打开的文件");
                return false;
            }
            if (!desc_.allowMultiple) paths.resize(1);
            SetHint("");
            results_ = std::move(paths);
            accepted_ = true;
            done_ = true;
            return true;
        }

        void cancel() {
            accepted_ = false;
            results_.clear();
            done_ = true;
        }

        void setHintInternal(const std::string& s) { SetHint(s); }

        void setFilterIndex(int index) {
            const int nFilters = static_cast<int>(filterLabels_.size());
            const int idx = std::clamp(index, 0, nFilters);
            if (idx == filterIndex_) {
                // Selection may have been changed programmatically to the same value; still refresh.
            }
            filterIndex_ = idx;
            if (filterCombo_ && filterCombo_->selectedIndex() != filterIndex_)
                filterCombo_->SetSelectedIndex(filterIndex_);
            refreshEntries();
        }

        void setShowHidden(bool on) {
            showHidden_ = on;
            if (hiddenCheck_ && hiddenCheck_->checked() != on)
                hiddenCheck_->SetChecked(on);
            refreshEntries();
        }

        void setFileName(const std::string& name) {
            if (fileNameInput_) fileNameInput_->SetText(name);
        }
    };

    // =============================================================
    //  BuiltinFileDialog public API
    // =============================================================

    namespace {
        BuiltinFileDialog::TestDriver g_fdTestDriver;
    }

    BuiltinFileDialog::BuiltinFileDialog()
        : m_impl(std::make_unique<Impl>()) {}

    BuiltinFileDialog::~BuiltinFileDialog() = default;

    void BuiltinFileDialog::SetTestDriver(TestDriver driver) {
        g_fdTestDriver = std::move(driver);
    }

    BuiltinFileDialog::BackendInfo BuiltinFileDialog::ResolveBackend() {
        std::string mode = "auto";
        if (const char* env = ::getenv("ZEKIT_FILE_DIALOG")) {
            const std::string v = ToLowerAscii(Trim(env ? env : ""));
            if (!v.empty()) mode = v;
        }

#if defined(__linux__) && !defined(__OHOS__)
        const std::string z = FindExecutable("zenity");
        const std::string k = FindExecutable("kdialog");
        if (mode == "builtin") return BackendInfo{ Backend::Builtin, "builtin" };
        if (mode == "native") {
            if (!z.empty()) return BackendInfo{ Backend::Native, "zenity" };
            if (!k.empty()) return BackendInfo{ Backend::Native, "kdialog" };
            return BackendInfo{ Backend::Native, "native" };
        }
        // auto (or unknown value)
        if (!z.empty()) return BackendInfo{ Backend::Native, "zenity" };
        if (!k.empty()) return BackendInfo{ Backend::Native, "kdialog" };
        return BackendInfo{ Backend::Builtin, "builtin" };
#else
        if (mode == "builtin") return BackendInfo{ Backend::Builtin, "builtin" };
        return BackendInfo{ Backend::Native, "native" };
#endif
    }

    bool BuiltinFileDialog::Available() {
        return true;
    }

    bool BuiltinFileDialog::Show(Window& host, const FileDialogDesc& desc,
        std::vector<std::string>& out) {
        out.clear();
        if (host.IsClosed()) return false;

        BuiltinFileDialog dlg;
        Impl& impl = *dlg.m_impl;
        if (!impl.init(host, desc)) return false;

        impl.filter_ = std::make_unique<DialogKeyFilter>();
        impl.filter_->onCancel = [&impl] { impl.cancel(); };
        impl.filter_->onConfirm = [&impl] { impl.confirm(); };
        if (impl.win_)
            impl.win_->InstallEventFilter(*impl.filter_);

        impl.hostWasEnabled_ = host.isEnabled();
        host.SetEnabled(false);

        Window& win = *impl.win_;

        if (g_fdTestDriver) {
            win.RenderNow();
            g_fdTestDriver(dlg);
            if (!impl.done_ && !win.IsClosed())
                win.RenderNow();
        }

        while (!impl.done_ && !win.IsClosed() && !host.IsClosed()) {
            if (!host.PollEvents(16)) break;
        }

        const bool ok = impl.accepted_ && !impl.results_.empty();
        if (ok) out = impl.results_;

        if (!host.IsClosed()) host.SetEnabled(impl.hostWasEnabled_);

        // Detach the filter before the dialog window is torn down.
        impl.filter_.reset();

        // Destroy the child dialog window immediately; nothing below may touch `win`.
        if (!host.IsClosed())
            host.DestroyChildWindow(win);

        return ok;
    }

    void BuiltinFileDialog::processEvents(int ms) {
        if (!m_impl || !m_impl->host_ || !m_impl->win_) return;
        if (ms < 0) ms = 0;
        const long long deadline = NowMs() + ms;
        do {
            if (!m_impl->host_->PollEvents(8)) break;
            if (m_impl->done_ || m_impl->win_->IsClosed() || m_impl->host_->IsClosed())
                break;
        } while (NowMs() < deadline);
    }

    Window& BuiltinFileDialog::window() const { return *m_impl->win_; }
    const std::string& BuiltinFileDialog::currentDir() const { return m_impl->currentDir_; }
    const std::string& BuiltinFileDialog::fileName() const {
        static const std::string kEmpty;
        return m_impl->fileNameInput_ ? m_impl->fileNameInput_->Text() : kEmpty;
    }
    void BuiltinFileDialog::setFileName(const std::string& name) {
        m_impl->setFileName(name);
        if (m_impl->win_) m_impl->win_->RequestRedraw();
    }
    bool BuiltinFileDialog::showHidden() const { return m_impl->showHidden_; }
    void BuiltinFileDialog::setShowHidden(bool on) { m_impl->setShowHidden(on); }
    int BuiltinFileDialog::filterIndex() const { return m_impl->filterIndex_; }
    void BuiltinFileDialog::setFilterIndex(int index) { m_impl->setFilterIndex(index); }
    const std::string& BuiltinFileDialog::filterSummary() const {
        return m_impl->filterSummary_;
    }
    std::size_t BuiltinFileDialog::entryCount() const { return m_impl->entries_.size(); }
    std::size_t BuiltinFileDialog::fileCount() const { return m_impl->fileCount_; }
    std::size_t BuiltinFileDialog::dirCount() const { return m_impl->dirCount_; }
    bool BuiltinFileDialog::entryRect(const std::string& name, float& x, float& y,
        float& w, float& h) const {
        return m_impl->fileList_ && m_impl->fileList_->entryRect(name, x, y, w, h);
    }
    bool BuiltinFileDialog::enterDirectory(const std::string& path) {
        const bool ok = m_impl->enterDirectory(path);
        if (m_impl->win_) m_impl->win_->RequestRedraw();
        return ok;
    }
    bool BuiltinFileDialog::submitPathText(const std::string& text) {
        const bool ok = m_impl->submitPathText(text);
        if (m_impl->win_) m_impl->win_->RequestRedraw();
        return ok;
    }
    bool BuiltinFileDialog::goUp() {
        const bool ok = m_impl->goUp();
        if (m_impl->win_) m_impl->win_->RequestRedraw();
        return ok;
    }
    bool BuiltinFileDialog::activateEntry(const std::string& name) {
        const bool ok = m_impl->activateEntry(name);
        if (m_impl->win_) m_impl->win_->RequestRedraw();
        return ok;
    }
    bool BuiltinFileDialog::confirm() { return m_impl->confirm(); }
    void BuiltinFileDialog::cancel() { m_impl->cancel(); }
    void BuiltinFileDialog::confirmOverwrite(bool yes) { m_impl->confirmOverwrite(yes); }
    bool BuiltinFileDialog::overwritePromptVisible() const {
        return m_impl->overwritePromptVisible_;
    }
    const std::string& BuiltinFileDialog::pathHint() const { return m_impl->pathHint_; }
    bool BuiltinFileDialog::accepted() const { return m_impl->accepted_; }
    const std::vector<std::string>& BuiltinFileDialog::results() const {
        return m_impl->results_;
    }

} // namespace Kit

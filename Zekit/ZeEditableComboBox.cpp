
#include "pch.h"

#include <algorithm>
#include <string>
#include <utility>

#include "include/ZeEditableComboBox.h"
#include "include/ZeInputBox.h"
#include "include/Zekit.h"

namespace Kit {

    namespace detail {

        class FaceEditor : public InputBox {
        public:
            using InputBox::InputBox;

            /// 面内编辑器不是独立 Tab 停靠点：Tab 落在外层 EditableComboBox，由 OnFocusIn 转交焦点。
            bool isFocusTarget() const override { return false; }

            /// 编辑器持焦点时，弹层导航键交给父 EditableComboBox（ComboBox OnKeyPress 处理打开/上下/确认/Esc）
            bool OnKeyPress(KeyEvent& e) override {
                if (auto* ecb = dynamic_cast<EditableComboBox*>(parent())) {
                    if (ecb->isOpen()) {
                        switch (e.key) {
                        case Key::UpArrow:
                        case Key::DownArrow:
                        case Key::Enter:
                        case Key::Escape:
                        case Key::Home:
                        case Key::End:
                            return false;   // bubble to ComboBox
                        default: break;
                        }
                    } else if (e.key == Key::DownArrow || e.key == Key::UpArrow) {
                        return false;       // bubble: ComboBox::OnKeyPress opens the popup
                    } else if (e.key == Key::Space && !isReadOnly()) {
                        // 编辑框里的空格：吃掉 KeyPress，避免冒泡到 ComboBox 打开下拉；
                        // 具体空格字符由紧随其后的 CharInput 插入。
                        e.accept();
                        return true;
                    }
                }
                return InputBox::OnKeyPress(e);
            }

            void OnFocusOut() override {
                InputBox::OnFocusOut();
                if (auto* ecb = dynamic_cast<EditableComboBox*>(parent()))
                    ecb->Close();
            }

            // 指针移到内嵌编辑框时，外层面框的 hover 边框也需要重绘（父子是独立绘制缓存）。
            void OnMouseEnter() override {
                InputBox::OnMouseEnter();
                if (Widget* p = parent()) {
                    p->InvalidatePaint();
                    p->RequestWindowRedraw();
                }
            }
            void OnMouseLeave() override {
                InputBox::OnMouseLeave();
                if (Widget* p = parent()) {
                    p->InvalidatePaint();
                    p->RequestWindowRedraw();
                }
            }

            void ApplyTheme(const Theme& t) override {
                InputBox::ApplyTheme(t);
                MakeTransparent();
            }

            // 编辑框先处理自身按下/松开，再让事件继续冒泡到外层 ComboBox 处理面区域点击（开合弹层）。
            bool OnMousePress(MouseEvent& e) override {
                InputBox::OnMousePress(e);
                return false;
            }
            bool OnMouseRelease(MouseEvent& e) override {
                InputBox::OnMouseRelease(e);
                return false;
            }

        private:
            void MakeTransparent() {
                box_.colors = MultiStateColors{};
                box_.border = Border{};
                box_.padding = Padding{};
                box_.radiusMode = RadiusMode::None;
                box_.customRadius = 0.0f;
                box_.shadow.enabled = false;
                box_.outline.enabled = false;
                box_.opacity = 1.0f;
            }
        };

    }

    using FaceEditor = detail::FaceEditor;

    namespace {
        constexpr float kMinArrowStrip = 14.0f;
    }

    EditableComboBox::EditableComboBox(std::string placeholder)
        : ComboBox(placeholder) {
        FaceEditor box(placeholder);
        box.SetPlaceholder(placeholder);
        box.SetPadding(0.0f, 0.0f, 0.0f, 0.0f);
        box.SetBorderWidth(0.0f);
        box.SetRadius(0.0f);
        box.textStyle() = textStyle_;

        editor_ = &this->AddWidgetUnchecked(std::move(box));

        editor_->SetOnTextChanged(SelfAction1<const std::string&>(
            [](Widget& self, const std::string& s) {
                if (auto* ecb = dynamic_cast<EditableComboBox*>(self.parent()))
                    ecb->notifyTextChanged(s);
            }));
    }

    int EditableComboBox::indexOfText(const std::string& text) const {
        const auto& list = items();
        for (std::size_t i = 0; i < list.size(); ++i)
            if (list[i] == text) return static_cast<int>(i);
        return -1;
    }

    void EditableComboBox::SetValue(const std::string& text) {
        if (rejectIfMovedFrom(__func__)) return;
        if (!editor_) return;

        suppressTextNotify_ = true;
        editor_->SetText(text);
        suppressTextNotify_ = false;

        const int idx = indexOfText(text);
        if (idx != selectedIndex()) ComboBox::SetSelectedIndex(idx);

        RequestWindowRedraw();
    }

    std::string EditableComboBox::value() const {
        return editor_ ? editor_->Text() : std::string();
    }

    void EditableComboBox::SetPlaceholder(std::string text) {
        if (rejectIfMovedFrom(__func__)) return;
        ComboBox::SetPlaceholder(text);
        if (editor_) editor_->SetPlaceholder(text);
        RequestWindowRedraw();
    }

    void EditableComboBox::SetEditorReadOnly(bool ro) {
        if (rejectIfMovedFrom(__func__)) return;
        if (editor_) editor_->SetReadOnly(ro);
        RequestWindowRedraw();
    }

    bool EditableComboBox::editorHasFocus() const {
        return editor_ && editor_->hasFocus();
    }

    void EditableComboBox::OnFocusIn() {
        if (editor_ && !editor_->hasFocus()) {
            if (Window* w = window()) w->setFocusedWidget(editor_);
        }
    }

    void EditableComboBox::onSetEnabled(bool enabled) {
        if (rejectIfMovedFrom(__func__)) return;
        ComboBox::onSetEnabled(enabled);
        if (editor_) editor_->SetEnabled(enabled);
    }

    WidgetState EditableComboBox::currentState() const {
        if (!isEnabled()) return WidgetState::Disabled;
        if (hasFocus() || (editor_ && editor_->hasFocus())) return WidgetState::Focused;
        if (editor_ && editor_->isHovered()) return WidgetState::Hover;
        return ComboBox::currentState();
    }

    void EditableComboBox::SetOnTextChanged(std::function<void(const std::string&)> handler) {
        if (rejectIfMovedFrom(__func__)) return;
        onText_ = std::move(handler);
    }

    void EditableComboBox::SetOnTextChanged(SelfAction1<const std::string&> handler) {
        if (rejectIfMovedFrom(__func__)) return;
        onTextSelf_ = std::move(handler);
    }

    void EditableComboBox::notifyTextChanged(const std::string& text) {
        WidgetHandle<EditableComboBox> self(*this);
        const int idx = indexOfText(text);
        if (idx != selectedIndex()) ComboBox::SetSelectedIndex(idx);
        if (!self) return;

        if (!suppressTextNotify_) {
            {
                auto cb = onText_;
                if (cb) cb(text);
            }
            if (!self) return;
            {
                auto cb = onTextSelf_;
                if (cb) cb(*self, text);
            }
        }
        if (!self) return;
        RequestWindowRedraw();
    }

    void EditableComboBox::commitSelection(int index) {
        WidgetHandle<EditableComboBox> self(*this);
        ComboBox::commitSelection(index);
        if (!self) return;

        if (editor_) {
            editor_->SetText(selectedText());
        }
        if (!self) return;
        RequestWindowRedraw();
    }

    void EditableComboBox::ApplyTheme(const Theme& t) {
        ComboBox::ApplyTheme(t);
        syncEditorStyle();
    }

    void EditableComboBox::syncEditorStyle() const {
        if (!editor_) return;

        TextStyle& es = editor_->textStyle();

        const FontDesc& want = textStyle_.font;
        if (!(editor_->textStyle().font == want)) {
            editor_->SetFontDesc(want);
        }

        es.colors = textStyle_.colors;

        es.hAlign = TextHAlign::Left;
        es.vAlign = TextVAlign::Middle;
    }

    void EditableComboBox::paintContent(FrameCollector& fc) const {
        syncEditorStyle();

        if (editor_) {
            float cx = 0.0f, cy = 0.0f, cw = 0.0f, ch = 0.0f;
            contentRect(cx, cy, cw, ch);

            const float strip = gap() + std::max(arrowSize(), kMinArrowStrip) + 2.0f;
            const float ew = std::max(0.0f, cw - strip);

            const float bt = box().border.width[Border::Top];
            const float bb = box().border.width[Border::Bottom];
            const float innerY = y() + bt;
            const float innerH = std::max(0.0f, height() - bt - bb);

            if (cx != lastX_ || innerY != lastY_ || ew != lastW_ || innerH != lastH_) {
                editor_->SetGeometry(cx, innerY, ew, innerH);
                lastX_ = cx;
                lastY_ = innerY;
                lastW_ = ew;
                lastH_ = innerH;
            }
        }

        ComboBox::paintContent(fc);
    }

    bool EditableComboBox::clipChildrenRect(float& ox, float& oy,
        float& ow, float& oh) const {
        const float bl = box().border.width[Border::Left];
        const float br = box().border.width[Border::Right];
        const float bt = box().border.width[Border::Top];
        const float bb = box().border.width[Border::Bottom];

        ox = x() + bl;
        oy = y() + bt;
        ow = std::max(0.0f, width() - bl - br);
        oh = std::max(0.0f, height() - bt - bb);
        return ow > 0.0f && oh > 0.0f;
    }

}

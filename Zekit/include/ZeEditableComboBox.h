/// @file ZeEditableComboBox.h
/// @brief Editable combo box: select from the list, or type directly on the face
/// Adds an InputBox child in the face text area;
/// the base class must not paint its own face text (drawsOwnFaceText false).

#pragma once
#include "ZeComboBox.h"

#include <functional>
#include <string>

namespace Kit {

    namespace detail { class FaceEditor; }   /// < in-face edit box (implemented in .cpp)

    /// @brief Editable combo box
    class EditableComboBox : public ComboBox {
    public:
        /// @brief Constructs
        /// @param placeholder placeholder hint when empty (fed to both the face and the edit box)
        explicit EditableComboBox(std::string placeholder = std::string());

        /// @brief Enable/disable together with the embedded face editor (keeps text/caret muted when disabled)
        void onSetEnabled(bool enabled) override;

        // Value (free text)

        /// @brief Sets the text on the face (programmatic path: does not fire callbacks)
        /// @note Text exactly equal to an item syncs the selected state to that item; otherwise free text (-1).
        void SetValue(const std::string& text);

        /// @brief Returns the current text on the face
        std::string value() const;

        /// @brief Sets the placeholder hint (updates both the base class copy and the edit box copy)
        /// Shadows `ComboBox::SetPlaceholder`; semantics are a superset (changes both places).
        void SetPlaceholder(std::string text);

        // Callbacks (fired only on the user path)

        /// @brief "Text changed" callback (fired after the user types / deletes / pastes)
        void SetOnTextChanged(std::function<void(const std::string&)> handler);
        /// @brief "Text changed" callback (sender-carrying version)
        void SetOnTextChanged(SelfAction1<const std::string&> handler);

        // In-face edit box (optional fine-tuning).

        /// @brief Whether the in-face edit box is read-only (when read-only, the arrow still selects from the list)
        void SetEditorReadOnly(bool ro);
        /// @brief Whether the in-face edit box currently holds keyboard focus
        bool editorHasFocus() const;

    protected:
        /// @brief Focus entry: forward focus to the in-face editor (single logical Tab stop, typing works immediately)
        void OnFocusIn() override;

        /// @brief While the editor holds focus, the whole combo shows the focused face (border / ring)
        WidgetState currentState() const override;

        /// @brief The text on the face is painted by the embedded edit box -> the base class no longer paints that line
        bool drawsOwnFaceText() const override { return false; }

        /// @brief This widget positions its own child (the single embedded edit box, position computed in `paintContent`)
        /// @details Overriding it writes that intent into the type, so the layout diagnostic no longer fires for this class.
        bool arrangesChildren() const override { return true; }

        /// @brief The user picked an item from the popup panel -> sync it into the edit box
        void commitSelection(int index) override;

        /// @brief Positions the edit box and syncs the text style, then calls the base class to paint the face frame, arrow and popup panel.
        void paintContent(FrameCollector& fc) const override;

        /// @brief Clips the in-face edit box paint / hit test to inside the face frame (within the stroke)
        /// The edit box is a child widget and Widget::clipChildrenRect returns false by default, so text can overflow the frame
        /// vertically when the font exceeds the frame height, or rightward past the arrow when the value is wider than the text area.
        bool clipChildrenRect(float& ox, float& oy, float& ow, float& oh) const override;

        /// @brief Theme injection; also syncs the face text style to the edit box.
        void ApplyTheme(const Theme& t) override;

    private:
        /// @brief Body changed (the edit box "text changed" callback is routed here)
        void notifyTextChanged(const std::string& text);
        /// @brief Finds the item exactly equal to text among the items (-1 = none)
        int indexOfText(const std::string& text) const;
        /// @brief Syncs the face text style to the edit box (once per frame, with a difference check)
        void syncEditorStyle() const;

        detail::FaceEditor* editor_ = nullptr;   /// < the copy in the tree (raw pointer: the object lives in this widget storage)

        // position placed last frame; written back to the edit box only on change to avoid per-frame SetGeometry jitter
        mutable float lastX_ = -1.0f, lastY_ = -1.0f, lastW_ = -1.0f, lastH_ = -1.0f;

        bool suppressTextNotify_ = false;        /// < suppresses callbacks during programmatic SetValue
        std::function<void(const std::string&)> onText_;
        SelfAction1<const std::string&> onTextSelf_;
    };

} // namespace Kit

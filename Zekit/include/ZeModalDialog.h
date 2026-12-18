// Modal dialog: a real Win32 window, called like an ordinary widget.
// Show() registers the dialog in the host's managed table, so it outlives the enclosing scope;
// opening disables the host (true modality).
// The scrim is a visual-only overlay on the host; input blocking comes from the disabled host.

#pragma once
#include "Zekit.h"            // Window (real window) / Panel (content root); no cycle: Zekit.h does not know this header
#include "ZeButton.h"         // Action buttons are routed into the modal button row
#include "ZeHBoxLayout.h"     // Button row layout (natural width + wrap)
#include "ZeSelfAction.h"
#include "ZeTheme.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

namespace Kit {

    // Semantic category of the sound cue (not a specific sound file).
    // The library only decides which kind of cue fits the moment; the platform
    // maps the default to the system sound and the app may override it.
    enum class SoundProfile {
        None,       // Silent (same as SetSoundEnabled(false))
        Info,       // Notification / ordinary dialog shown
        Warning,    // Warning (default: a dialog usually wants attention)
        Question,   // Question (confirm / choose)
        Error,      // Failure / dangerous action
        Success,    // Completed
    };

    namespace detail {
        // Shared state of a dialog (created by Show; referenced by the handle and by the window-close callback).
        // Window::SetOnClosed finds it through a weak_ptr and fires onClosed;
        // if the handle is gone the lock fails and nothing is sent.
        // Restoring the host and unmounting the scrim do not depend on the handle still being alive.
        struct ModalState {
            Window* host = nullptr;        // Host window (not owned)
            Window* win  = nullptr;        // The dialog window itself (owned by host, not owned here)
            Panel*  content = nullptr;     // Content root (child of win, stretches to fill)
            Widget* chrome = nullptr;      // Self-drawn card + title bar (first top-level child of win)
            HBoxLayout* buttonRow = nullptr; // Internal right-aligned action button row (created on first Button)

            std::string title;

            // ---- Appearance / behavior ----
            bool    scrimEnabled = true;                  // Whether the host scrim is painted
            Color4f scrimColor{ 0.0f, 0.0f, 0.0f, 0.0f }; // alpha 0 = follow theme
            bool    closeOnScrim = false;                 // Clicking the scrim closes the dialog (off by default)

            bool    soundEnabled = true;
            SoundProfile soundProfile = SoundProfile::Warning;
            std::string  soundFile;

            bool    closable = true;         // Whether the system close box is enabled (SetClosable)

            std::string defaultButtonName;   // Triggered by Enter
            std::string cancelButtonName;    // Triggered by Esc

            // Set by Accept() so the close-request hook lets the programmatic path through
            bool forceClose = false;

            // Content-fit height state (internal): last applied content-fit height + reentrancy guard
            int  fittedHeight = 0;
            bool fitting = false;

            // ---- 会话生命周期（内部状态）----
            bool active = false;   // 是否仍在模态会话栈中（KeyFilter 门禁；dismiss 后置 false）
            bool closed = false;   // onClosed 是否已派发（保证派生清理与回调幂等）

            // ---- Callbacks ----
            std::function<bool(SoundProfile)> onSoundRequest;
            SelfAction onClosed;
            SelfAction onAccepted;
            std::function<bool(Widget&)> onRequestClose;   // true = close allowed
        };
    } // namespace detail

    // Modal dialog: a lightweight handle to a real window, not a Widget; it wraps a Kit::Window.
    // Show() returns it by value, so it can be captured for configuration or discarded;
    // the host owns the real object either way.
    class ModalDialog {
    public:
        // Open options (value semantics; the defaults describe a regular dialog).
        struct Options {
            std::string title;                  // Title bar text
            float width  = 420.0f;              // Client size in pixels
            float height = 260.0f;
            bool  scrim        = true;          // Paint the scrim (on by default)
            bool  sound        = true;          // Play a sound cue (on by default)
            SoundProfile soundProfile = SoundProfile::Warning;
            bool  resizable    = false;         // Allow resizing by dragging the border
            std::string defaultButton;          // objectName of the primary/default button (optional)
            bool  closeOnScrim = false;         // Clicking the scrim dismisses the dialog (off by default)
        };

        // ===================================================================
        // Creation
        // ===================================================================

        // Recommended entry point: open a modal dialog on the host, return its handle.
        // host must outlive the dialog. The handle may be ignored; the dialog lives in the host's managed table.
        // On failure (no native windows) returns a closed handle whose every call is a safe no-op.
        static ModalDialog Show(Window& host);
        static ModalDialog Show(Window& host, Options opt);

        // Default constructor = empty handle (isOpen() is false, all calls are no-ops).
        // Use it as a "not shown yet / already gone" placeholder; use Show() to open.
        ModalDialog() = default;

        // ---- Value semantics: move only (two copies would close twice) ----
        ModalDialog(ModalDialog&&) noexcept = default;
        ModalDialog& operator=(ModalDialog&&) noexcept = default;
        ModalDialog(const ModalDialog&) = delete;
        ModalDialog& operator=(const ModalDialog&) = delete;

        // Destructor does not close the dialog; the library-owned window stays open.
        // Intentional: `Show(win);` must work, and closing here would make that one-liner flash and vanish.
        ~ModalDialog() = default;

        // Content

        // Add content to the dialog (takes ownership; laid out in the inner Panel).
        // Buttons (Button and subclasses) are routed into the internal right-aligned button row;
        // every other widget goes into the body column, in call order.
        // Same shape as win.AddWidget(btn).
        template<class T>
        T& AddWidget(T&& w) {
            if constexpr (std::is_base_of_v<Button, std::decay_t<T>>) {
                if (!m_state->buttonRow) {
                    HBoxLayout row;
                    row.SetObjectName("\xC2\xA7""ModalButtonRow");
                    row.SetGap(8.0f, 8.0f);
                    row.SetJustify(JustifyContent::End);
                    row.SetAlign(AlignItems::Center);
                    m_state->buttonRow = &m_state->content->AddWidget(std::move(row));
                }
                T& ref = m_state->buttonRow->AddWidget(std::forward<T>(w));
                onContentChanged();
                return ref;
            } else {
                T& ref = m_state->content->AddWidget(std::forward<T>(w));
                onContentChanged();
                return ref;
            }
        }

        // Content root panel (padding and gap preset; SetPadding / SetGap still apply)
        Panel& content() const { return *m_state->content; }

        // Title / geometry

        void SetTitle(std::string title);
        const std::string& title() const;

        // Set the client size in pixels; effective immediately while open
        void SetWindowSize(float w, float h);
        // Client width in pixels; 0 when the handle is invalid
        float windowWidth() const;
        // Client height in pixels; 0 when the handle is invalid
        float windowHeight() const;

        // Re-center on the host client area
        void CenterInHost();

        // Whether the border can be dragged to resize
        void SetResizable(bool on);

        // State / closing

        // Whether the dialog is still open (false when the handle is invalid)
        bool isOpen() const;

        // Close the dialog (idempotent). Restores the host, unmounts the scrim and fires OnClosed.
        // Closing is not destroying: the object stays in the host's managed table (reclaim it with Window::DestroyClosedChildWindows()).
        void Close();

        // Confirm: fire OnAccepted then Close()
        void Accept();

        // Cancel: go through the OnRequestClose hook, then Close() if not blocked
        void Reject();

        // Show or hide the system close box; with it hidden, Esc still requests a close
        void SetClosable(bool on);
        // Whether the system close box is currently enabled
        bool isClosable() const;

        // Scrim: the darkening layer on the host.

        // Whether the scrim is painted (on by default). Visual only: modality comes from disabling the host, not from the scrim.
        void SetScrimEnabled(bool on);
        // Whether the scrim is currently painted
        bool scrimEnabled() const;
        // Whether clicking the scrim closes the dialog (off by default: modal dismissal uses button/Esc)
        void SetCloseOnScrim(bool on);
        // Whether clicking the scrim currently closes the dialog
        bool closeOnScrim() const;

        // Scrim color (alpha 0 = follow the theme's modalDialog.scrimColor)
        void SetScrimColor(const Color4f& c);

        // Sound

        // Whether a sound cue is wanted (on by default)
        void SetSoundEnabled(bool on);
        // Whether a sound cue is currently wanted
        bool soundEnabled() const;

        // Semantic category of the cue (Warning by default)
        void SetSoundProfile(SoundProfile p);
        // Current cue category
        SoundProfile soundProfile() const;

        // Play the cue manually (Show() does it automatically; apps may call it later)
        void PlaySound();

        // Replace the default cue with your own; return false to fall back to the default.
        void SetOnSoundRequest(std::function<bool(SoundProfile)> cb);

        // Convenience: use an audio file as the cue (best effort per platform)
        void SetOnSoundFile(std::string path);

        // Buttons

        // Set the objectName of the default button (triggered by Enter); ignored if not found
        void SetDefaultButtonName(std::string name);
        // Set the objectName of the cancel button (triggered by Esc; when unset, Esc
        // goes straight to the close-request hook)
        void SetCancelButtonName(std::string name);

        // Callbacks

        // After closing for any reason (close box / Esc / Accept / programmatic Close).
        // Inside the callback isOpen() is already false and the host is restored.
        void SetOnClosed(SelfAction cb);

        // User confirmed (Accept())
        void SetOnAccepted(SelfAction cb);

        // User requested a close (close box / Esc): asked before closing, you decide.
        // cb returns true = allow the close, false = block it (window stays open). Empty callback allows every close.
        // Do not call Close() from the callback to allow it (re-enters this hook); return true instead.
        void SetOnRequestClose(std::function<bool(Widget&)> cb);

        // Low-level escape hatch.

        // The underlying native window (nullptr when the handle is invalid)
        Window* nativeWindow() const;

        // Content root (useful with Kit::As<Panel> inside callbacks; rarely needed)
        Widget* sender() const;

    private:
        // 内容变化后：按内容自然高度自动增高窗口（不缩小）、并把初始焦点落到默认按钮/第一个可聚焦控件
        void onContentChanged();

        std::shared_ptr<detail::ModalState> m_state;
    };

} // namespace Kit

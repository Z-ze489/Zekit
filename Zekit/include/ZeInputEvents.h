// Input events: mouse / keyboard enums and value-semantic event objects.
// Events are valid only during the current dispatch; copy needed fields instead of storing a pointer.
// A widget sets `accepted` to mark the event consumed, which stops bubbling.

#pragma once

#include <cstdint>
#include <vector>

namespace Kit {

    // Enums: event categories.

    // Event type enum.
    // Must stay in sync with MouseEvent::type / KeyEvent::type: adding an event type means updating both.
    // Intended for callers that only care what happened (logs, debug output, statistics).
    enum class EventType {
        None,           // No event (placeholder value, ignore when received)
        MousePress,     // Mouse button pressed
        MouseRelease,   // Mouse button released
        MouseMove,      // Mouse moved
        MouseWheel,     // Mouse wheel
        KeyPress,       // Key pressed
        KeyRelease,     // Key released
        CharInput       // Character input (text with IME and case already handled)
    };

    // Mouse button enum.
    // See MouseEvent::button.
    enum class MouseButton {
        None = 0,   // No button (for events such as MouseMove)
        Left,       // Left button
        Right,      // Right button
        Middle,     // Middle button
        X1,         // Side button 1 (usually "back")
        X2          // Side button 2 (usually "forward")
    };

    // Enums: keys

    // Semantic key enum (uint32_t) with identical values across platforms;
    // platform layers translate native codes into these.
    // Never compare Key against a native code. Uncovered keys: KeyEvent::virtualKey returns the raw platform code.
    // Describes physical keys, not text; for actual input use CharInput and KeyEvent::character.
    enum class Key : uint32_t {
        None = 0,           // No key (placeholder value)

        // Letter keys
        A = 'A', B = 'B', C = 'C', D = 'D', E = 'E',
        F = 'F', G = 'G', H = 'H', I = 'I', J = 'J',
        K = 'K', L = 'L', M = 'M', N = 'N', O = 'O',
        P = 'P', Q = 'Q', R = 'R', S = 'S', T = 'T',
        U = 'U', V = 'V', W = 'W', X = 'X', Y = 'Y', Z = 'Z',

        // Digit keys (main keyboard area)
        Key0 = '0', Key1 = '1', Key2 = '2', Key3 = '3', Key4 = '4',
        Key5 = '5', Key6 = '6', Key7 = '7', Key8 = '8', Key9 = '9',

        // Punctuation keys (US standard keyboard layout)
        Semicolon = 0xBA,   // ; :
        Equal = 0xBB,   // = +
        Comma = 0xBC,   // , <
        Minus = 0xBD,   // - _
        Period = 0xBE,   // . >
        Slash = 0xBF,   // / ?
        Backtick = 0xC0,   // ` ~
        LeftBracket = 0xDB,   // [ {
        Backslash = 0xDC,   // \ |
        RightBracket = 0xDD,   // ] }
        Quote = 0xDE,   // ' "

        // Function keys F1 ~ F24
        F1 = 0x70, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
        F13 = 0x7C, F14, F15, F16, F17, F18, F19, F20, F21, F22, F23, F24,

        // Control keys
        Escape = 0x1B,
        Tab = 0x09,
        CapsLock = 0x14,
        Shift = 0x10,
        Control = 0x11,
        Alt = 0x12,
        Space = 0x20,
        Enter = 0x0D,
        Backspace = 0x08,

        // Editing keys
        Insert = 0x2D,
        Delete = 0x2E,
        Home = 0x24,
        End = 0x23,
        PageUp = 0x21,
        PageDown = 0x22,

        // Arrow keys
        LeftArrow = 0x25,
        UpArrow = 0x26,
        RightArrow = 0x27,
        DownArrow = 0x28,

        // Numeric keypad
        NumPad0 = 0x60, NumPad1, NumPad2, NumPad3, NumPad4,
        NumPad5, NumPad6, NumPad7, NumPad8, NumPad9,
        NumPadMultiply = 0x6A,
        NumPadAdd = 0x6B,
        NumPadSubtract = 0x6D,
        NumPadDecimal = 0x6E,
        NumPadDivide = 0x6F,
        //NumPadEnter = 0x0D, Enter

        // Media keys
        VolumeMute = 0xAD,
        VolumeDown = 0xAE,
        VolumeUp = 0xAF,
        MediaNextTrack = 0xB0,
        MediaPrevTrack = 0xB1,
        MediaStop = 0xB2,
        MediaPlayPause = 0xB3,
        LaunchMail = 0xB4,
        LaunchMediaSelect = 0xB5,
        LaunchApp1 = 0xB6,
        LaunchApp2 = 0xB7,

        // System keys
        LeftWindows = 0x5B,
        RightWindows = 0x5C,
        Apps = 0x5D,
        PrintScreen = 0x2C,
        ScrollLock = 0x91,
        Pause = 0x13,
        NumLock = 0x90,
        Sleep = 0x5F,
    };

    // Keyboard modifier keys (bit flags that can be combined).
    // Each value is an independent bit flag: combine with operator| and check with hasModifier.
    enum class KeyboardModifiers : uint32_t {
        NoModifier = 0,     // No modifier held
        Shift = 1 << 0,     // Shift key
        Control = 1 << 1,   // Ctrl / Control key
        Alt = 1 << 2,       // Alt key
    };

    // Returns true when the given modifier flag is held down in `mods`.
    inline bool hasModifier(KeyboardModifiers mods, KeyboardModifiers flag) {
        return (static_cast<uint32_t>(mods) & static_cast<uint32_t>(flag)) != 0;
    }

    // Bitwise or: combines two modifier sets, handy for compound shortcuts.
    inline KeyboardModifiers operator|(KeyboardModifiers a, KeyboardModifiers b) {
        return static_cast<KeyboardModifiers>(
            static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
    }

    // Bitwise or-assign: merges modifier set `b` into `a`.
    inline KeyboardModifiers& operator|=(KeyboardModifiers& a, KeyboardModifiers b) {
        a = a | b;
        return a;
    }

    // Value-semantic event objects.

    // Mouse event (press, release, move, wheel); pure value object, stack allocated, copyable, no heap allocation.
    // Coordinates are client-area coordinates (origin top-left, Y down, pixels), same space as widget geometry.
    // Set e.accepted = true to consume and stop bubbling; leave false to pass back to parent.
    struct MouseEvent {
        EventType         type = EventType::None;   // Event type (logging/debug only)
        float             x = 0.0f;                 // Client X coordinate (pixels)
        float             y = 0.0f;                 // Client Y coordinate (pixels)
        MouseButton       button = MouseButton::None; // Triggering button (meaningless on move)
        int               wheelDelta = 0;           // Wheel delta (plus or minus 120 per notch)
        KeyboardModifiers modifiers = KeyboardModifiers::NoModifier; // Modifiers held down

        // True once the event is marked handled (stops bubbling to the parent widget).
        bool accepted = false;

        // Marks the event handled (same as `accepted = true`, more readable).
        void accept() { accepted = true; }

        // Returns whether the event was already handled.
        bool isAccepted() const { return accepted; }
    };

    // Touch phase (used with TouchEvent).
    enum class TouchPhase : uint32_t {
        Begin = 0,   // This finger just went down
        Update,      // A finger is moving
        End,         // This finger was lifted
        Cancel,      // The whole gesture was taken over by the system (call / back gesture / app backgrounded)
    };

    // Application lifecycle state (mobile only); desktop never receives these (Capability::AppLifecycle is 0).
    // On Paused, persist what must survive immediately;
    // LowMemory is the more urgent variant (release everything you can).
    // Destructors never run when the process is killed, so saving must be driven by these signals.
    enum class AppLifecycle : uint32_t {
        None = 0,
        Resumed,      // Back in the foreground with a window, work can continue
        Paused,       // Moved to the background and may be killed at any time (save now)
        LowMemory,    // System memory is tight, release everything possible
        Terminating,  // About to exit (last chance to clean up)
    };

    // One finger position (an element of TouchEvent::pointers).
    struct TouchPoint {
        uint32_t id = 0;    // Pointer id (given by the platform, reused after the finger lifts)
        float    x = 0.0f;  // Client X coordinate (pixels)
        float    y = 0.0f;  // Client Y coordinate (pixels)
    };

    /// @brief Touch event (multi-touch)
    /// Single-finger input is also synthesized into a MouseEvent, so one touch may produce both a mouse and a touch event.
    /// @note `pointers` is a snapshot of all fingers at event time;
    /// an End event still includes the lifted finger, so count `activeCount()`.
    struct TouchEvent {
        TouchPhase phase = TouchPhase::Begin;   /// < Which phase of the gesture this event is in

        /// @brief The finger that changed in this phase
        /// Single-finger widgets only need id/x/y; no need to look through pointers[].
        uint32_t   pointerId = 0;
        float      x = 0.0f;                    /// < Coordinates of the changed finger (follows pointerId)
        float      y = 0.0f;

        /// @brief Snapshot of all fingers pressed at the same time (`pointerCount` is the number of valid elements)
        static constexpr uint32_t kMaxPointers = 10;
        uint32_t   pointerCount = 0;
        TouchPoint pointers[kMaxPointers]{};

        KeyboardModifiers modifiers = KeyboardModifiers::NoModifier; /// < Modifier keys held at the same time (external keyboard)

        /// @brief Whether the event has been marked as handled (true = bubbling stops, not passed to the parent widget)
        bool accepted = false;

        /// @brief Marks the event as handled (equivalent to `accepted = true`, semantic form)
        void accept() { accepted = true; }

        /// @brief Queries whether the event has been handled
        bool isAccepted() const { return accepted; }

        /// @brief Number of fingers still held down at this moment
        /// @note `Cancel` is always 0; `End` does not count the finger that lifted, so do not use `pointerCount` directly.
        uint32_t activeCount() const {
            if (phase == TouchPhase::Cancel) return 0;
            if (phase == TouchPhase::End)
                return pointerCount > 0 ? pointerCount - 1 : 0;
            return pointerCount;
        }
    };

    /// @brief Keyboard event (key press, key release, character input)
    /// Pure value object, no heap allocation;
    /// covers KeyPress/KeyRelease/CharInput with physical key (virtualKey/key/nativeScanCode/isRepeat) and text (character, CharInput only) dimensions.
    /// Use key + modifiers for shortcuts; use character (char32_t code point) for text entry.
    struct KeyEvent {
        EventType         type = EventType::None;   /// < Event type (KeyPress / KeyRelease / CharInput)
        Key               key = Key::None;          /// < Semantic key (uncovered keys are Key::None)

        /// @brief Platform raw key code (escape hatch, only needed when key is None)
        /// @warning Content varies by platform (Win32 VK_*, X11 keysym, macOS keyCode);
        /// values are not consistent across platforms.
        /// Base cross-platform logic on @ref key instead.
        uint32_t          virtualKey = 0;

        uint32_t          nativeScanCode = 0;       /// < Keyboard hardware scan code (for distinguishing physical key positions)
        bool              isRepeat = false;         /// < Whether this is an auto-repeat caused by holding the key
        KeyboardModifiers modifiers = KeyboardModifiers::NoModifier; /// < Modifier keys held at the same time

        /// @brief The character actually input (valid only for CharInput)
        /// @note Uses `char32_t` instead of `wchar_t`, which is only 16 bits on Windows and cannot hold code points outside the BMP.
        /// The platform layer passes the full code point; the widget side encodes it as UTF-8.
        char32_t          character = 0;

        /// @brief Whether the event has been marked as handled (true = bubbling stops, not passed to the parent widget)
        bool accepted = false;

        /// @brief Marks the event as handled (equivalent to `accepted = true`, semantic form)
        void accept() { accepted = true; }

        /// @brief Queries whether the event has been handled
        bool isAccepted() const { return accepted; }
    };

    // Event filter

    class Window;
    class Widget;

    /// @brief Event filter base class: inspects an event before it reaches a widget and may intercept it.
    /// Filters run in installation order without short-circuit;
    /// any returning true discards the event after the whole chain finishes.
    /// The host stores only a weak reference; the filter must not be copied or moved once installed.
    class EventFilter {
    public:
        virtual ~EventFilter();

        /// @brief Mouse event filtering (press / release / move / wheel)
        /// @return true = intercept the event, widgets no longer receive it; false = let it through
        /// @note Passes through by default. Filters that only care about the keyboard need not override this.
        virtual bool onMouse(Window& win, MouseEvent& e) { (void)win; (void)e; return false; }

        /// @brief Keyboard event filtering (press / release / character input)
        /// @param win Window the event belongs to
        /// @param e The event (may be modified, or observed read-only)
        /// @return true = intercept the event, widgets no longer receive it; false = let it through
        virtual bool onKey(Window& win, KeyEvent& e) { (void)win; (void)e; return false; }

        /// @brief Touch event filtering (begin / update / end / cancel)
        /// @param win Window the event belongs to
        /// @param e The event (may be modified, or observed read-only)
        /// @return true = intercept the event, widgets no longer receive it; false = let it through
        /// @note Passes through by default. Touch filters run before widget touch dispatch.
        virtual bool onTouch(Window& win, TouchEvent& e) { (void)win; (void)e; return false; }

    private:
        friend class Window;
        friend class Widget;

        /// @brief A record of "what I am installed on" (for reverse unregistration at destruction)
        /// Window and Widget are never both non-null; the installation target is either a window or a widget.
        struct Install {
            Window*  window = nullptr;
            Widget*  widget = nullptr;
            uint64_t id = 0;
        };

        /// @brief Which hosts this filter is currently installed on (non-owning; hosts detach on destruction)
        /// @note One filter can be installed on multiple hosts at once, so a table is needed rather than a single pointer.
        std::vector<Install> installs_;

        /// @brief Records a window-level installation (called only by Window::InstallEventFilter)
        void addInstall(Window* w, uint64_t id) { installs_.push_back(Install{ w, nullptr, id }); }

        /// @brief Records a widget-level installation (called only by Widget::InstallEventFilter)
        void addInstall(Widget* w, uint64_t id) { installs_.push_back(Install{ nullptr, w, id }); }

        /// @brief Forgets an installation on a window (called on window destruction or RemoveEventFilter)
        void forgetInstall(Window* w);

        /// @brief Forgets an installation on a widget (called on widget destruction or RemoveEventFilter)
        void forgetInstall(Widget* w);

        /// @brief After a widget is moved (AddWidget value takeover), replaces the old address in the installation record with the new one
        /// @note Called only by Widget's move constructor; the address changed, so the ledger must follow.
        void relinkWidget(Widget* from, Widget* to) {
            for (Install& r : installs_)
                if (r.widget == from) r.widget = to;
        }
    };

} // namespace Kit

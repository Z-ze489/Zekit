/// @file ZeCursorKind.h
/// @brief Mouse cursor style leaf enum shared by the widget and platform layers.
/// @note Value order is unrelated to Win32 IDC_*; the platform layer owns the mapping.

#pragma once

namespace Kit {

    /// @brief Mouse cursor style
    enum class Cursor {
        Arrow,        /// < Default arrow
        Pointer,      /// < Hand (clickable / selector)
        Text,         /// < I-beam (text selectable / editable)
        NotAllowed,   /// < Not allowed
        Wait,         /// < Busy
        Grab,         /// < Grabbable
        Grabbing,     /// < Grabbing
        SizeWE,       /// < Horizontal resize
        SizeNS,       /// < Vertical resize
        SizeNWSE,     /// < Diagonal resize (top-left <-> bottom-right)
        SizeNESW      /// < Diagonal resize (top-right <-> bottom-left)
    };

} // namespace Kit

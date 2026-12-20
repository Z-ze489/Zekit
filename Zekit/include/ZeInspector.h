/// @file ZeInspector.h
/// @brief Built-in debug inspector overlay: picker, widget tree, property panel and frame profiler.
/// Public header is self-contained (only color4f.h + standard types).
/// The inspector is disabled by default; when disabled every hook short-circuits on an
/// atomic flag and builds no nodes, allocates nothing and performs no sampling.

#pragma once

#include "color4f.h"

namespace Kit {

    class Widget;
    class Window;
    struct Theme;

    /// @brief Colors, font size and panel geometry of the built-in inspector overlay.
    /// With followTheme == true (the default) colors and the base font size follow the active
    /// window theme; set followTheme = false to use the explicit fields below.
    struct InspectorTheme {
        Color4f panelBg{ 0.10f, 0.12f, 0.15f, 0.95f };       /// < panel background
        Color4f panelText{ 0.93f, 0.95f, 0.98f, 1.0f };      /// < primary panel text
        Color4f muted{ 0.62f, 0.67f, 0.74f, 1.0f };          /// < secondary panel text
        Color4f border{ 0.27f, 0.32f, 0.39f, 1.0f };         /// < panel / section border
        Color4f accent{ 0.23f, 0.51f, 0.96f, 1.0f };         /// < accent / selection
        Color4f hoverBorder{ 1.0f, 0.70f, 0.16f, 1.0f };     /// < hover highlight outline
        Color4f lockedBorder{ 0.16f, 0.80f, 0.45f, 1.0f };   /// < locked selection outline
        Color4f damageFill{ 0.95f, 0.27f, 0.27f, 0.18f };    /// < damage rect fill
        Color4f damageBorder{ 0.95f, 0.27f, 0.27f, 0.90f };  /// < damage rect outline
        Color4f rowHover{ 1.0f, 1.0f, 1.0f, 0.10f };         /// < tree row hover
        Color4f rowSelected{ 0.23f, 0.51f, 0.96f, 0.35f };   /// < tree row selected
        Color4f graphLine{ 0.29f, 0.78f, 0.95f, 1.0f };      /// < frame time graph bars
        Color4f graphBg{ 0.0f, 0.0f, 0.0f, 0.25f };          /// < frame time graph background
        unsigned fontSize = 12;                              /// < panel font pixel size
        float panelWidth = 300.0f;                           /// < panel width in pixels
        bool followTheme = true;                             /// < derive palette from the active Theme

        /// @brief Builds an inspector theme from a library Theme (colors + font size).
        static InspectorTheme FromTheme(const Theme& theme);
    };

    /// @brief Global debug inspector facade.
    /// Enable with SetEnabled(true), Toggle() or the per-window hotkey (default F12).
    /// All state is global; every live window renders the overlay while enabled.
    class Inspector {
    public:
        /// @brief Whether the inspector is currently enabled (default false)
        static bool IsEnabled();

        /// @brief Enables or disables the inspector globally.
        /// Disabling restores widgets temporarily hidden by the inspector and releases all sampling state.
        static void SetEnabled(bool enabled);

        /// @brief Toggles IsEnabled()
        static void Toggle();

        /// @brief Replaces the inspector palette / font size
        static void SetTheme(const InspectorTheme& theme);

        // ---- Introspection helpers (additive; useful for tests and tooling) ----

        /// @brief Active inspector theme (default palette if never set)
        static const InspectorTheme& CurrentTheme();

        /// @brief Widget currently under the picker cursor, or nullptr
        static Widget* HoveredWidget();

        /// @brief Widget selected (locked) by the picker or tree view, or nullptr
        static Widget* SelectedWidget();

        /// @brief Window owning SelectedWidget(), or nullptr
        static Window* SelectedWindow();

        /// @brief Whether the current selection is locked by a picker click
        static bool IsLocked();

        /// @brief Selects (and locks) a widget; ignores null and moved-from objects
        static void SelectWidget(Widget* widget);

        /// @brief Clears the current selection and unlocks the picker
        static void ClearSelection();

        /// @brief Expands every node of the tree view for a window
        static void ExpandAll(Window& window);

        /// @brief Collapses every node of the tree view for a window
        static void CollapseAll(Window& window);

        /// @brief Whether a widget is expanded in the tree view (default true)
        static bool IsExpanded(const Widget* widget);

        /// @brief Sets a widget's tree expansion state
        static void SetExpanded(const Widget* widget, bool expanded);

        /// @brief Toggles a widget's tree expansion state
        static void ToggleExpanded(const Widget* widget);

        /// @brief Number of live widgets in a window's tree (moved-from shells excluded)
        static int NodeCount(const Window& window);

        /// @brief Number of widget rows currently visible in the tree view (after collapsing)
        static int VisibleRowCount(const Window& window);

        /// @brief Temporarily changes the selected widget's visibility (records for RestoreHidden)
        static bool SetSelectedVisible(bool visible);

        /// @brief Temporarily hides the selected widget (same as SetSelectedVisible(false))
        static bool HideSelected();

        /// @brief Restores every widget hidden through the inspector to its previous visibility
        static bool RestoreHidden();

        /// @brief Number of widgets currently tracked as inspector-hidden
        static int HiddenCount();

        /// @brief Enables / disables damage-rectangle visualization
        static bool SetShowDamage(bool on);

        /// @brief Whether damage-rectangle visualization is enabled
        static bool ShowDamage();

        /// @brief Number of damage rectangles recorded for the last/current frame of a window
        static int DamageRectCount(const Window& window);

        /// @brief Duration of the last rendered frame of a window in milliseconds (0 when unknown)
        static double LastFrameMs(const Window& window);

        /// @brief Paint-time attribution of the selected widget in the last frame (ms; <0 if not painted)
        static double SelectedPaintMs();

        /// @brief Draw command (batch) count of the last frame of a window
        static int DrawCommandCount(const Window& window);

        /// @brief Number of frame-time samples retained (up to 120)
        static int FrameSampleCount();

        /// @brief Frame-time sample by index (0 = oldest retained sample), milliseconds
        static double FrameSampleMs(int index);

        // Aliases for convenience in tools.
        static Widget* Hovered() { return HoveredWidget(); }
        static Widget* Selected() { return SelectedWidget(); }
        static bool Locked() { return IsLocked(); }
    };

} // namespace Kit

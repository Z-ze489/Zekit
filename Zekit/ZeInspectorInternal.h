/// @file ZeInspectorInternal.h
/// @brief Internal hooks between the widget/window layer and the built-in inspector.
/// Not part of the public API; callers in the library must guard every hook with
/// Inspector::IsEnabled() (or an equivalent once-per-frame flag) so the disabled path
/// stays free of sampling, allocations and tree walks.

#pragma once

#include "include/ZeInputEvents.h"

namespace Kit {
    class Widget;
    class Window;
    class FrameCollector;

    namespace InspectorDetail {

        // ---- Frame hooks (Zekit.cpp) ----
        void BeginFrame(Window& win, int width, int height);
        void RecordDamage(Window& win, const Widget& widget);
        void PaintOverlay(Window& win, FrameCollector& fc, int width, int height);
        void EndFrame(Window& win, double frameMs, int widgetCount, int drawCommands);

        // Selected-widget paint timing attribution.
        const Widget* SelectedForWindow(const Window& win);
        void SetSelectedPaintMs(const Window& win, double ms);

        // ---- Input hooks ----
        bool OnMouseMove(Window& win, float x, float y, KeyboardModifiers modifiers);
        bool OnMousePress(Window& win, float x, float y, MouseButton button, KeyboardModifiers modifiers);
        bool OnMouseRelease(Window& win, float x, float y, MouseButton button, KeyboardModifiers modifiers);
        bool OnMouseWheel(Window& win, float x, float y, int wheelDelta, KeyboardModifiers modifiers);

        // ---- Lifetime hooks ----
        void OnWindowDestroyed(Window& win);
        void OnWidgetDetached(Window& win, const Widget* widget);
        void OnSubtreeDetaching(Window& win, const Widget& root);

        // Implemented in Zekit.cpp: requests a redraw on every live window.
        void RequestRedrawAllWindows();

    } // namespace InspectorDetail
} // namespace Kit

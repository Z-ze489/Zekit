// ZeLayoutInternal.h
// 布局传播去抖（L3）的线程局部上下文：一次 notifyLayoutInputChanged 上行传播
// 只做一次"窗口定位 + 布局轮推进 + 帧请求 + hover 重同步"，其余各层只标脏。
// 窗口定位是惰性的：只有链上存在未被 laying_/propagating_ 门过滤的 LayoutBase
// 层级时才真正做 window() 上行查找——布局写回（SetPosition/SetActual 路径）整条
// 链都被门过滤，因此完全不触发查找，零额外开销。
// 内部头：不随公开 API 交付（Zekit/include/ 之外），仅在 Zekit/ 源码目录内使用。

#pragma once

namespace Kit {
    class Window;
    class Widget;

    namespace detail {
        // 一次上行传播的线程局部状态（UI 线程独占契约内使用，不跨线程共享）
        struct PropagationCtx {
            Window* win = nullptr;          // 所属窗口（惰性解析；nullptr = 整条链未挂载）
            Widget* origin = nullptr;       // 传播起点（惰性窗口定位用）
            bool    winResolved = false;    // 是否已做过窗口定位
            int     depth = 0;              // 传播嵌套深度（>0 表示传播进行中）
            bool    windowTouched = false;  // 本传播是否已做"轮推进 + 帧请求 + hover 重同步"
        };
        thread_local inline PropagationCtx g_propCtx;

        /// @brief 一次上行传播的作用域。
        ///        最外层作用域建立上下文（origin + 惰性窗口解析状态）并在退出时清理；
        ///        嵌套作用域只增加深度追踪，复用已解析的窗口。
        ///        直接进入 LayoutBase::OnLayoutInputChanged / Widget::notifyLayoutInputChanged
        ///        都从这里开始，保证挂载窗口的节点不会因上下文缺失误走"未挂载同步回调"分支。
        struct PropagationScope {
            const bool outermost;
            explicit PropagationScope(Widget* origin) : outermost(g_propCtx.depth == 0) {
                if (outermost) {
                    g_propCtx.origin = origin;
                    g_propCtx.win = nullptr;
                    g_propCtx.winResolved = false;
                    g_propCtx.windowTouched = false;
                }
                ++g_propCtx.depth;
            }
            ~PropagationScope() {
                --g_propCtx.depth;
                if (outermost) {
                    g_propCtx.origin = nullptr;
                    g_propCtx.win = nullptr;
                    g_propCtx.winResolved = false;
                    g_propCtx.windowTouched = false;
                }
            }
            PropagationScope(const PropagationScope&) = delete;
            PropagationScope& operator=(const PropagationScope&) = delete;
        };

        /// @brief 惰性定位当前传播所属窗口：首次调用时经传播起点做一次 window() 上行，
        ///        此后 O(1) 复用。无传播进行中返回 nullptr。
        inline Window* ResolvePropagationWindow() {
            if (g_propCtx.depth <= 0) return nullptr;
            if (!g_propCtx.winResolved) {
                g_propCtx.winResolved = true;
                g_propCtx.win = g_propCtx.origin ? g_propCtx.origin->window() : nullptr;
            }
            return g_propCtx.win;
        }

        /// @brief 当前传播是否已做过窗口侧去抖动作（轮推进/帧请求/hover 重同步）
        inline bool PropagationWindowTouched() { return g_propCtx.windowTouched; }

        /// @brief 标记窗口侧去抖动作已做（整条传播只做一次）
        inline void MarkPropagationWindowTouched() { g_propCtx.windowTouched = true; }
    } // namespace detail
} // namespace Kit

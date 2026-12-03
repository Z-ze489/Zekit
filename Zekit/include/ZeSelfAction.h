/// @file ZeSelfAction.h
/// @brief Event callback protocol: the callback receives the widget that raised the event as Widget&, one shared copy for all widgets.
/// The library injects the sender at dispatch time (onClick_(*this)), so it is always the mounted entity regardless of moves.
/// Cast to a concrete type with Kit::As<T>() when needed.

#pragma once
#include <functional>

namespace Kit {
    class Widget;   /// < A forward declaration suffices: std::function<void(Widget&)> does not need the complete definition

    /// @brief Event callback (with sender, without data)
    /// The Widget& parameter is the widget that raised the event;
    /// the library injects it at dispatch time, so callers must not capture it.
    /// There is only this one definition in the whole library; new widgets must not define their own alias.
    using SelfAction = std::function<void(Widget&)>;

    /// @brief Event callback (with sender, carrying one payload)
    /// @tparam P payload type (e.g. `const std::string&`, `float`); usually a reference to avoid a copy
    template <class P>
    using SelfAction1 = std::function<void(Widget&, P)>;

    /// @brief Event callback (with sender, carrying two payloads)
    /// For cases where one event carries two values (the scroll x/y of `ScrollView`).
    template <class P1, class P2>
    using SelfAction2 = std::function<void(Widget&, P1, P2)>;

} // namespace Kit

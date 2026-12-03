/// @brief Library internal: formats value text for slider / progress bar widgets.
/// Template forms: "{}" -> integer, "%" -> C format string (double arg), otherwise literal.
/// "%d"/"%i" are rewritten to "%ld" before passing a long; other specifiers must match the caller's type.

#pragma once

#include <cmath>
#include <cstdio>
#include <string>

namespace Kit {
    namespace detail {

        /// @brief Formats a numeric value according to a template
        /// @param fmt The user's template; an empty template yields an empty string
        /// @return The text to display
        inline std::string FormatValueText(const std::string& fmt, double value) {
            if (fmt.empty()) return {};

            // (1) "{}": integer placeholder
            if (fmt.find("{}") != std::string::npos) {
                std::string text = fmt;
                const long iv = std::lround(value);
                text.replace(text.find("{}"), 2, std::to_string(iv));
                return text;
            }

            // (2) "%": C format string. %d / %i are first rewritten to %ld (see the UB note in the file header)
            if (fmt.find('%') != std::string::npos) {
                std::string f = fmt;
                bool wantInt = false;
                for (const char* sp : { "%d", "%i" }) {
                    for (std::size_t at = f.find(sp); at != std::string::npos;
                        at = f.find(sp, at + 3)) {
                        f.replace(at, 2, "%ld");    // "%ld" does not contain "%d", so it does not self-match
                        wantInt = true;
                    }
                }
                char buf[64];
                if (wantInt) std::snprintf(buf, sizeof buf, f.c_str(), static_cast<long>(std::lround(value)));
                else         std::snprintf(buf, sizeof buf, f.c_str(), value);
                return std::string(buf);
            }

            // (3) Static text
            return fmt;
        }

    } // namespace detail
} // namespace Kit

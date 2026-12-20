#pragma once

// Internal helpers shared by widget-tree misuse diagnostics.
// One-shot logging is de-duplicated process-wide so repeated misuse cannot spam logs.

#include <cstdlib>
#include <mutex>
#include <set>
#include <string>
#include <typeinfo>

#if defined(__GNUG__)
#  include <cxxabi.h>
#endif

namespace Kit::Defense {

    inline std::string Demangle(const std::type_info& ti) {
        const char* raw = ti.name();
#if defined(__GNUG__)
        int st = 0;
        char* demangled = abi::__cxa_demangle(raw, nullptr, nullptr, &st);
        if (st == 0 && demangled) {
            std::string out(demangled);
            std::free(demangled);
            return out;
        }
        std::free(demangled);
#endif
        return raw ? std::string(raw) : std::string("?");
    }

    inline bool LogOnce(const std::string& key) {
        static std::mutex m;
        static std::set<std::string> seen;
        std::lock_guard<std::mutex> lock(m);
        return seen.insert(key).second;
    }

} // namespace Kit::Defense

/// @file ZeSysAction.cpp
/// @brief Implementation of Kit::Sys desktop actions (see include/ZeSysAction.h)
///
/// Cross-platform translation unit: platform branches live inside the
/// functions, so the file joins every platform build via the source glob.

#include "pch.h"

#include <string>
#include <cstdint>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <unistd.h>
#include <sys/stat.h>
#include <cstdio>
#endif

#include "include/ZeSysAction.h"
#include "include/ZeLog.h"

namespace Kit {

    namespace Sys {

#if defined(_WIN32)

        namespace {

            std::wstring Utf8ToWide(const std::string& utf8) {
                if (utf8.empty()) return std::wstring();
                const int n = ::MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(),
                    static_cast<int>(utf8.size()), nullptr, 0);
                if (n <= 0) return std::wstring();
                std::wstring out(static_cast<std::size_t>(n), L'\0');
                ::MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(),
                    static_cast<int>(utf8.size()), out.data(), n);
                while (!out.empty() && out.back() == L'\0') out.pop_back();
                return out;
            }

            // Resolves against the process working directory (dynamic length
            // handles paths beyond MAX_PATH) and normalises separators.
            std::wstring AbsoluteWide(const std::wstring& w) {
                const DWORD n = ::GetFullPathNameW(w.c_str(), 0, nullptr, nullptr);
                if (n <= 0) return w;
                std::wstring out(static_cast<std::size_t>(n), L'\0');
                const DWORD m = ::GetFullPathNameW(w.c_str(), n, out.data(), nullptr);
                out.resize(m > 0 ? static_cast<std::size_t>(m) : 0);
                while (!out.empty() && out.back() == L'\0') out.pop_back();
                for (wchar_t& c : out) if (c == L'/') c = L'\\';
                return out;
            }

        } // namespace

        bool OpenInFileExplorer(const std::string& utf8Path) {
            if (utf8Path.empty()) return false;
            const std::wstring w = AbsoluteWide(Utf8ToWide(utf8Path));
            if (w.empty()) return false;

            const DWORD attr = ::GetFileAttributesW(w.c_str());
            if (attr == INVALID_FILE_ATTRIBUTES) {
                ZEKIT_LOGE("sys", "OpenInFileExplorer: path not found (%s)",
                           utf8Path.c_str());
                return false;
            }

            if (attr & FILE_ATTRIBUTE_DIRECTORY) {
                // Folder: open a window on the folder itself.
                const HINSTANCE h = ::ShellExecuteW(nullptr, L"open", w.c_str(),
                                                    nullptr, nullptr, SW_SHOWNORMAL);
                const bool ok = reinterpret_cast<intptr_t>(h) > 32;
                if (!ok) ZEKIT_LOGE("sys", "OpenInFileExplorer: ShellExecuteW failed");
                return ok;
            }

            // File: explorer /select opens the parent folder with the file selected.
            const std::wstring params = L"/select,\"" + w + L"\"";
            const HINSTANCE h = ::ShellExecuteW(nullptr, L"open", L"explorer.exe",
                                                params.c_str(), nullptr, SW_SHOWNORMAL);
            const bool ok = reinterpret_cast<intptr_t>(h) > 32;
            if (!ok) ZEKIT_LOGE("sys", "OpenInFileExplorer: explorer /select failed");
            return ok;
        }

#elif defined(__linux__)

        namespace {

            // Percent-encodes every byte outside RFC 3986 unreserved + '/', so
            // a UTF-8 path (spaces, CJK) becomes a valid file:// URI.
            std::string PathToUri(const std::string& absPath) {
                static const char* hex = "0123456789ABCDEF";
                std::string uri = "file://";
                for (const unsigned char c : absPath) {
                    const bool keep = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                        || (c >= '0' && c <= '9') || c == '-' || c == '_'
                        || c == '.' || c == '~' || c == '/';
                    if (keep) {
                        uri += static_cast<char>(c);
                    } else {
                        uri += '%';
                        uri += hex[c >> 4];
                        uri += hex[c & 0x0F];
                    }
                }
                return uri;
            }

            std::string AbsolutePath(const std::string& path) {
                if (!path.empty() && path.front() == '/') return path;
                char buf[4096];
                if (::getcwd(buf, sizeof buf) != nullptr) {
                    std::string abs = buf;
                    if (abs.back() != '/') abs += '/';
                    abs += path;
                    return abs;
                }
                return path;
            }

            std::string ParentDirectory(const std::string& absPath) {
                const std::size_t slash = absPath.find_last_of('/');
                if (slash == std::string::npos || slash == 0) return std::string("/");
                return absPath.substr(0, slash);
            }

            // Runs a helper command, drains its output and reports the exit
            // status (stderr silenced, same pattern as the X11 platform layer).
            bool RunHelper(const std::string& cmd) {
                std::FILE* p = ::popen((cmd + " 2>/dev/null").c_str(), "r");
                if (p == nullptr) return false;
                char buf[256];
                while (::fread(buf, 1, sizeof buf, p) > 0) {}
                const int rc = ::pclose(p);
                return rc == 0;
            }

        } // namespace

        bool OpenInFileExplorer(const std::string& utf8Path) {
            if (utf8Path.empty()) return false;

            struct stat st{};
            if (::stat(utf8Path.c_str(), &st) != 0) {
                ZEKIT_LOGE("sys", "OpenInFileExplorer: path not found (%s)",
                           utf8Path.c_str());
                return false;
            }
            const std::string abs = AbsolutePath(utf8Path);

            if (S_ISDIR(st.st_mode)) {
                // Folder: open a window on the folder itself.
                return RunHelper("xdg-open \"" + abs + "\"");
            }

            // File: the freedesktop file-manager contract selects the file in
            // its parent folder; opening the parent folder is the fallback.
            const std::string dbus =
                "dbus-send --session"
                " --dest=org.freedesktop.FileManager1"
                " --type=method_call"
                " /org/freedesktop/FileManager1"
                " org.freedesktop.FileManager1.ShowItems"
                " array:string:\"" + PathToUri(abs) + "\" string:\"\"";
            if (RunHelper(dbus)) return true;

            return RunHelper("xdg-open \"" + ParentDirectory(abs) + "\"");
        }

#else

        bool OpenInFileExplorer(const std::string& utf8Path) {
            (void)utf8Path;
            return false;   // no file-manager integration on this platform
        }

#endif

    } // namespace Sys

} // namespace Kit

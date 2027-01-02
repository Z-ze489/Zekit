/// @file ZeNet.h
/// @brief Kit::Net -- minimal HTTP client built on the platform's own networking
///        library (no vendored third-party code).
///
/// Windows: WinHTTP (winhttp.dll, a system component; winhttp.lib is linked
///          through pch.h's #pragma comment, downstream links only Zekit.lib).
/// Linux:   the system libcurl when the build finds it; otherwise the client
///          reports IsAvailable() == false and every operation fails cleanly.
///
/// All URLs and paths are UTF-8 (library-wide convention). Nothing here throws:
/// transport failures land in HttpResponse::error / the return value.
///
/// @par Example
/// @code
/// Kit::Net::HttpClient net;
/// net.SetTimeout(15000);
/// auto r = net.Get("https://example.com/manifest.json");
/// if (r.ok) { ... }
///
/// bool ok = net.Download("https://example.com/tool.zip", "C:/tools/tool.zip",
///                        [](std::uint64_t done, std::uint64_t total) { ... });
/// @endcode

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace Kit {

    /// @brief Network client: blocking HTTP(S) GET and streamed file download
    namespace Net {

        /// @brief Outcome of an HTTP request (HttpClient::Get)
        struct HttpResponse {
            bool        ok = false;      /// < true when the server answered with a 2xx status
            int         status = 0;      /// < HTTP status code; 0 when no response was received
            std::string body;            /// < Response body (Get only)
            std::string contentType;     /// < Content-Type header value; empty when absent
            std::string error;           /// < Human-readable failure description (empty when ok)
        };

        /// @brief HTTP(S) client configured through chainable setters.
        ///
        /// Value semantics: movable, not copyable. One instance is meant to be
        /// used from one thread at a time; create one client per thread when
        /// several threads must download at once. The client reuses its
        /// underlying session/connection across calls on Windows.
        class HttpClient {
        public:
            /// @brief Progress sink for Download
            /// @param done  Bytes received so far
            /// @param total Total content length announced by the server (0 when unknown)
            using ProgressFn = std::function<void(std::uint64_t done, std::uint64_t total)>;

            /// @brief Cancellation hook for Download; return true to abort the transfer
            using CancelFn = std::function<bool()>;

            HttpClient();
            ~HttpClient();
            HttpClient(HttpClient&& other) noexcept;
            HttpClient& operator=(HttpClient&& other) noexcept;
            HttpClient(const HttpClient&) = delete;
            HttpClient& operator=(const HttpClient&) = delete;

            /// @brief Whether this build provides networking.
            /// false on platforms/builds without a backend (e.g. Linux built without libcurl).
            static bool IsAvailable();

            // ---- Configuration (chainable, same protocol as FileDialog) ----

            /// @brief Sets the timeout in milliseconds; <= 0 restores the default (30 s).
            /// @note Windows: resolve / connect / send / receive per-operation limit.
            ///       Linux Get: whole-request limit; Linux Download: connect timeout plus a
            ///       30 s stall detector so large slow downloads are not cut off.
            HttpClient& SetTimeout(int ms);
            int timeout() const;

            /// @brief Sets the User-Agent header (default "ZekitNet/1.0")
            HttpClient& SetUserAgent(std::string ua);
            const std::string& userAgent() const;

            /// @brief Whether to follow HTTP redirects (default true).
            /// Redirects are always followed with a guard that forbids HTTPS -> HTTP downgrade.
            HttpClient& SetFollowRedirects(bool on);
            bool followRedirects() const;

            // ---- Operations (blocking) ----

            /// @brief Performs an HTTP(S) GET and returns the body in memory.
            ///
            /// @param url Absolute http:// or https:// URL.
            /// @return ok == true only for 2xx; transport failures fill error instead of throwing.
            /// @note Intended for small payloads (manifests, JSON). The body is capped at 64 MiB.
            HttpResponse Get(const std::string& url);

            /// @brief Streams an HTTP(S) GET into a file.
            ///
            /// Writes to "<destPath>.part" and renames it into place only after the
            /// transfer completed successfully (atomic replace, same convention as
            /// Json::toFile). A cancelled or failed transfer leaves no partial file.
            /// TLS certificate verification stays on; there is no switch to disable it.
            ///
            /// @param url Absolute http:// or https:// URL.
            /// @param destPath Destination file (UTF-8). Parent directory must exist.
            /// @param progress Optional progress callback, invoked per received chunk.
            /// @param cancel Optional cancellation hook, polled per received chunk.
            /// @param errorOut Optional; receives a human-readable reason on failure.
            /// @return true on success (2xx and the file was moved into place).
            bool Download(const std::string& url, const std::string& destPath,
                          const ProgressFn& progress = {},
                          const CancelFn& cancel = {},
                          std::string* errorOut = nullptr);

        private:
            struct Impl;                  /// < opaque platform state (keeps OS headers out of this file)
            std::unique_ptr<Impl> m_impl;
        };

    } // namespace Net

} // namespace Kit

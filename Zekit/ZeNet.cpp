/// @file ZeNet.cpp
/// @brief Implementation of Kit::Net::HttpClient (see include/ZeNet.h)
///
/// Cross-platform translation unit: the platform branches live inside the file,
/// so it joins every platform build via the source glob (same layout as ZeSysAction.cpp).
///
///   Windows : WinHTTP (winhttp.dll; winhttp.lib arrives via pch.h's #pragma comment)
///   Linux   : system libcurl when the build defines ZEKIT_HAS_CURL
///             (CMake find_package(CURL)); otherwise the stub below reports unavailable.

#include "pch.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#elif defined(__linux__) && defined(ZEKIT_HAS_CURL)
#include <curl/curl.h>
#endif

#include "include/ZeNet.h"
#include "include/ZeLog.h"

namespace Kit {

    namespace Net {

        /// @brief Upper bound for in-memory responses (Get only); streaming Download has no cap.
        static constexpr std::size_t kMaxBodyBytes = 64u * 1024u * 1024u;

        // ---- Platform state owned by a client -----------------------------------
        // Opaque to the public header (pimpl): keeps OS headers out of it.

        struct HttpClient::Impl {
            int         timeoutMs = 30000;              /// < <= 0 means default
            bool        followRedirects = true;
            std::string userAgent = "ZekitNet/1.0";

#if defined(_WIN32)
            void* session = nullptr;                    /// < HINTERNET, created lazily and reused
            ~Impl() {
                if (session) {
                    ::WinHttpCloseHandle(static_cast<HINTERNET>(session));
                    session = nullptr;
                }
            }
#else
            ~Impl() = default;
#endif
        };

        // ---- Shared lifecycle and configuration -----------------------------------

        HttpClient::HttpClient() : m_impl(std::make_unique<Impl>()) {}

        HttpClient::~HttpClient() = default;

        HttpClient::HttpClient(HttpClient&& other) noexcept = default;

        HttpClient& HttpClient::operator=(HttpClient&& other) noexcept = default;

        HttpClient& HttpClient::SetTimeout(int ms) {
            if (m_impl) m_impl->timeoutMs = ms;
            return *this;
        }

        int HttpClient::timeout() const {
            return (m_impl && m_impl->timeoutMs > 0) ? m_impl->timeoutMs : 30000;
        }

        HttpClient& HttpClient::SetUserAgent(std::string ua) {
            if (m_impl) {
                m_impl->userAgent = ua.empty() ? std::string("ZekitNet/1.0") : std::move(ua);
#if defined(_WIN32)
                // WinHttpOpen bakes the agent into the session: drop it so the next
                // request reopens one with the new name.
                if (m_impl->session) {
                    ::WinHttpCloseHandle(static_cast<HINTERNET>(m_impl->session));
                    m_impl->session = nullptr;
                }
#endif
            }
            return *this;
        }

        const std::string& HttpClient::userAgent() const {
            static const std::string kFallback = "ZekitNet/1.0";
            return m_impl ? m_impl->userAgent : kFallback;
        }

        HttpClient& HttpClient::SetFollowRedirects(bool on) {
            if (m_impl) m_impl->followRedirects = on;
            return *this;
        }

        bool HttpClient::followRedirects() const {
            return m_impl ? m_impl->followRedirects : true;
        }

#if defined(_WIN32)

        namespace {

            std::wstring Utf8ToWide(const std::string& s) {
                if (s.empty()) return std::wstring();
                const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(),
                    static_cast<int>(s.size()), nullptr, 0);
                if (n <= 0) return std::wstring();
                std::wstring out(static_cast<std::size_t>(n), L'\0');
                ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(),
                    static_cast<int>(s.size()), out.data(), n);
                return out;
            }

            std::string WideToUtf8(const std::wstring& s) {
                if (s.empty()) return std::string();
                const int n = ::WideCharToMultiByte(CP_UTF8, 0, s.c_str(),
                    static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
                if (n <= 0) return std::string();
                std::string out(static_cast<std::size_t>(n), '\0');
                ::WideCharToMultiByte(CP_UTF8, 0, s.c_str(),
                    static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
                return out;
            }

            /// @brief Owning wrapper for a WinHTTP handle (HINTERNET)
            struct Handle {
                HINTERNET h = nullptr;
                Handle() = default;
                explicit Handle(HINTERNET x) noexcept : h(x) {}
                Handle(const Handle&) = delete;
                Handle& operator=(const Handle&) = delete;
                ~Handle() { reset(); }

                void reset(HINTERNET x = nullptr) noexcept {
                    if (h) ::WinHttpCloseHandle(h);
                    h = x;
                }
            };

            std::string Win32ErrorText(DWORD code) {
                wchar_t* buf = nullptr;
                const DWORD n = ::FormatMessageW(
                    FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                    FORMAT_MESSAGE_IGNORE_INSERTS,
                    nullptr, code, 0, reinterpret_cast<wchar_t*>(&buf), 0, nullptr);
                std::string out;
                if (n > 0 && buf != nullptr) {
                    std::wstring w(buf, n);
                    while (!w.empty() && (w.back() == L'\r' || w.back() == L'\n')) w.pop_back();
                    out = WideToUtf8(w);
                }
                if (buf) ::LocalFree(buf);
                if (out.empty()) out = "Win32 error " + std::to_string(code);
                return out;
            }

            struct UrlParts {
                bool           secure = false;
                std::wstring   host;
                INTERNET_PORT  port = 0;
                std::wstring   path;   // starts with '/', query kept, fragment removed
            };

            /// @brief Parses an absolute http:// or https:// URL (UTF-8)
            bool ParseUrl(const std::string& url, UrlParts& out, std::string& err) {
                const std::size_t schemeEnd = url.find("://");
                if (schemeEnd == std::string::npos) {
                    err = "not an absolute URL: " + url;
                    return false;
                }
                std::string scheme = url.substr(0, schemeEnd);
                for (char& c : scheme)
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (scheme == "https")      out.secure = true;
                else if (scheme == "http")  out.secure = false;
                else {
                    err = "unsupported URL scheme: " + scheme;
                    return false;
                }

                const std::size_t pos = schemeEnd + 3;
                const std::size_t authEnd = url.find_first_of("/?#", pos);
                const std::string authority = url.substr(
                    pos, authEnd == std::string::npos ? std::string::npos : authEnd - pos);
                if (authority.empty()) {
                    err = "missing host in URL: " + url;
                    return false;
                }

                std::string host, port;
                if (authority.front() == '[') {                    // IPv6 literal
                    const std::size_t close = authority.find(']');
                    if (close == std::string::npos) {
                        err = "malformed IPv6 host in URL: " + url;
                        return false;
                    }
                    host = authority.substr(0, close + 1);
                    if (close + 1 < authority.size() && authority[close + 1] == ':')
                        port = authority.substr(close + 2);
                } else {
                    const std::size_t colon = authority.rfind(':');
                    if (colon != std::string::npos) {
                        host = authority.substr(0, colon);
                        port = authority.substr(colon + 1);
                    } else {
                        host = authority;
                    }
                }
                if (host.empty()) {
                    err = "missing host in URL: " + url;
                    return false;
                }

                int portValue = out.secure ? 443 : 80;
                if (!port.empty()) {
                    char* end = nullptr;
                    const long v = std::strtol(port.c_str(), &end, 10);
                    if (end == port.c_str() || *end != '\0' || v <= 0 || v > 65535) {
                        err = "invalid port in URL: " + port;
                        return false;
                    }
                    portValue = static_cast<int>(v);
                }
                out.port = static_cast<INTERNET_PORT>(portValue);
                out.host = Utf8ToWide(host);

                std::string path;
                if (authEnd != std::string::npos && url[authEnd] != '#')
                    path = url.substr(authEnd);
                const std::size_t frag = path.find('#');
                if (frag != std::string::npos) path.erase(frag);
                if (path.empty()) path = "/";
                else if (path.front() == '?') path.insert(path.begin(), '/');
                out.path = Utf8ToWide(path);
                return true;
            }

            /// @brief Lazily opens the shared WinHTTP session for this client.
            /// Takes the session slot by pointer so this helper never names the private Impl type.
            HINTERNET EnsureSession(void*& sessionSlot, const std::string& userAgent,
                                    int timeoutMs, std::string& err) {
                HINTERNET s = static_cast<HINTERNET>(sessionSlot);
                if (!s) {
                    const std::wstring ua = Utf8ToWide(userAgent);
                    s = ::WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
                    if (!s) {
                        // Older systems without automatic proxy support fall back to the default proxy.
                        s = ::WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                          WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
                    }
                    if (!s) {
                        err = "WinHttpOpen failed: " + Win32ErrorText(::GetLastError());
                        return nullptr;
                    }
                    sessionSlot = s;
                }
                // resolve / connect / send / receive per-operation timeouts
                ::WinHttpSetTimeouts(s, timeoutMs, timeoutMs, timeoutMs, timeoutMs);
                return s;
            }

            /// @brief An opened GET request plus the response metadata read from its headers
            struct Opened {
                Handle         connect;
                Handle         request;
                DWORD          status = 0;
                std::uint64_t  total = 0;         // Content-Length, 0 when unknown
                std::string    contentType;
            };

            /// @brief Opens a GET request and waits for the response headers.
            /// On success the body is still pending and must be read via ReadBody.
            bool OpenGet(void*& sessionSlot, const std::string& userAgent, bool followRedirects,
                         int timeoutMs, const std::string& url, Opened& out, std::string& err) {
                UrlParts u;
                if (!ParseUrl(url, u, err)) return false;

                HINTERNET session = EnsureSession(sessionSlot, userAgent, timeoutMs, err);
                if (!session) return false;

                out.connect.reset(::WinHttpConnect(session, u.host.c_str(), u.port, 0));
                if (!out.connect.h) {
                    err = "WinHttpConnect failed: " + Win32ErrorText(::GetLastError());
                    return false;
                }

                out.request.reset(::WinHttpOpenRequest(
                    out.connect.h, L"GET", u.path.c_str(), nullptr,
                    WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                    u.secure ? WINHTTP_FLAG_SECURE : 0));
                if (!out.request.h) {
                    err = "WinHttpOpenRequest failed: " + Win32ErrorText(::GetLastError());
                    return false;
                }

                // Follow redirects only when enabled, and never downgrade https -> http.
                const DWORD redirect = followRedirects
                    ? WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP
                    : WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
                ::WinHttpSetOption(out.request.h, WINHTTP_OPTION_REDIRECT_POLICY,
                                   const_cast<DWORD*>(&redirect), sizeof(redirect));

                if (!::WinHttpSendRequest(out.request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                          WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
                    err = "WinHttpSendRequest failed: " + Win32ErrorText(::GetLastError());
                    return false;
                }
                if (!::WinHttpReceiveResponse(out.request.h, nullptr)) {
                    err = "WinHttpReceiveResponse failed: " + Win32ErrorText(::GetLastError());
                    return false;
                }

                DWORD status = 0;
                DWORD statusSize = sizeof(status);
                if (::WinHttpQueryHeaders(out.request.h,
                        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                        WINHTTP_NO_HEADER_INDEX)) {
                    out.status = status;
                }

                wchar_t typeBuf[256] = {};
                DWORD typeSize = sizeof(typeBuf);
                if (::WinHttpQueryHeaders(out.request.h, WINHTTP_QUERY_CONTENT_TYPE,
                        WINHTTP_HEADER_NAME_BY_INDEX, typeBuf, &typeSize,
                        WINHTTP_NO_HEADER_INDEX)) {
                    const std::size_t chars = std::min<std::size_t>(
                        typeSize / sizeof(wchar_t), sizeof(typeBuf) / sizeof(wchar_t));
                    std::wstring ct(typeBuf, chars);
                    while (!ct.empty() && ct.back() == L'\0') ct.pop_back();
                    out.contentType = WideToUtf8(ct);
                }

                wchar_t lenBuf[32] = {};
                DWORD lenSize = sizeof(lenBuf);
                if (::WinHttpQueryHeaders(out.request.h, WINHTTP_QUERY_CONTENT_LENGTH,
                        WINHTTP_HEADER_NAME_BY_INDEX, lenBuf, &lenSize,
                        WINHTTP_NO_HEADER_INDEX)) {
                    const std::size_t chars = std::min<std::size_t>(
                        lenSize / sizeof(wchar_t), sizeof(lenBuf) / sizeof(wchar_t) - 1);
                    std::uint64_t v = 0;
                    for (std::size_t i = 0; i < chars && lenBuf[i] >= L'0' && lenBuf[i] <= L'9'; ++i)
                        v = v * 10 + static_cast<std::uint64_t>(lenBuf[i] - L'0');
                    out.total = v;
                }

                return true;
            }

            /// @brief Streams the response body in chunks.
            /// @param sink returns false to abort; the sink is responsible for setting err.
            /// @return false on transport error or sink abort.
            bool ReadBody(HINTERNET request,
                          const std::function<bool(const char*, std::size_t)>& sink,
                          std::string& err) {
                char buf[64 * 1024];
                for (;;) {
                    DWORD available = 0;
                    if (!::WinHttpQueryDataAvailable(request, &available)) {
                        err = "WinHttpQueryDataAvailable failed: " + Win32ErrorText(::GetLastError());
                        return false;
                    }
                    if (available == 0) return true;          // end of body

                    const DWORD toRead = std::min<DWORD>(available, sizeof(buf));
                    DWORD read = 0;
                    if (!::WinHttpReadData(request, buf, toRead, &read)) {
                        err = "WinHttpReadData failed: " + Win32ErrorText(::GetLastError());
                        return false;
                    }
                    if (read == 0) return true;
                    if (!sink(buf, static_cast<std::size_t>(read))) return false;
                }
            }

        } // namespace

        bool HttpClient::IsAvailable() { return true; }

        HttpResponse HttpClient::Get(const std::string& url) {
            HttpResponse r;
            if (!m_impl) {
                r.error = "client has been moved from";
                return r;
            }

            Opened op;
            std::string err;
            if (!OpenGet(m_impl->session, m_impl->userAgent, m_impl->followRedirects,
                         timeout(), url, op, err)) {
                ZEKIT_LOGE("net", "Get: %s", err.c_str());
                r.error = std::move(err);
                return r;
            }
            r.status = static_cast<int>(op.status);
            r.contentType = op.contentType;
            if (op.status < 200 || op.status >= 300) {
                r.error = "HTTP " + std::to_string(op.status);
                return r;
            }

            std::string body;
            if (op.total > 0 && op.total <= kMaxBodyBytes)
                body.reserve(static_cast<std::size_t>(op.total));

            if (!ReadBody(op.request.h, [&](const char* data, std::size_t n) {
                    if (body.size() + n > kMaxBodyBytes) {
                        err = "response body exceeds " + std::to_string(kMaxBodyBytes) + " bytes";
                        return false;
                    }
                    body.append(data, n);
                    return true;
                }, err)) {
                ZEKIT_LOGE("net", "Get: %s", err.c_str());
                r.error = std::move(err);
                return r;
            }

            r.body = std::move(body);
            r.ok = true;
            return r;
        }

        bool HttpClient::Download(const std::string& url, const std::string& destPath,
                                  const ProgressFn& progress, const CancelFn& cancel,
                                  std::string* errorOut) {
            auto fail = [&](std::string msg) {
                if (errorOut) *errorOut = msg;
                return false;
            };
            if (!m_impl) return fail("client has been moved from");

            Opened op;
            std::string err;
            if (!OpenGet(m_impl->session, m_impl->userAgent, m_impl->followRedirects,
                         timeout(), url, op, err)) {
                ZEKIT_LOGE("net", "Download: %s", err.c_str());
                return fail(std::move(err));
            }
            if (op.status < 200 || op.status >= 300) {
                return fail("HTTP " + std::to_string(op.status));
            }

            const std::wstring wDest = Utf8ToWide(destPath);
            const std::wstring wPart = wDest + L".part";
            std::FILE* file = nullptr;
            if (::_wfopen_s(&file, wPart.c_str(), L"wb") != 0 || file == nullptr) {
                return fail("cannot open for writing: " + destPath + ".part");
            }

            std::uint64_t received = 0;
            bool cancelled = false;

            const bool readOk = ReadBody(op.request.h, [&](const char* data, std::size_t n) -> bool {
                if (cancel && cancel()) {
                    cancelled = true;
                    err = "cancelled";
                    return false;
                }
                if (std::fwrite(data, 1, n, file) != n) {
                    err = "write failed: " + destPath + ".part";
                    return false;
                }
                received += n;
                if (progress) progress(received, op.total);
                return true;
            }, err);

            std::fclose(file);

            if (!readOk) {
                ::DeleteFileW(wPart.c_str());
                if (cancelled) return fail("cancelled");
                ZEKIT_LOGE("net", "Download: %s", err.c_str());
                return fail(std::move(err));
            }

            if (!::MoveFileExW(wPart.c_str(), wDest.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                const std::string why = Win32ErrorText(::GetLastError());
                ::DeleteFileW(wPart.c_str());
                return fail("cannot move into place: " + destPath + " (" + why + ")");
            }
            return true;
        }

#elif defined(__linux__) && defined(ZEKIT_HAS_CURL)

        namespace {

            void EnsureCurlInit() {
                static const bool once = [] {
                    ::curl_global_init(CURL_GLOBAL_DEFAULT);
                    return true;
                }();
                (void)once;
            }

            /// @brief Owning wrapper for a libcurl easy handle
            struct CurlHandle {
                CURL* h = nullptr;
                CurlHandle() : h(::curl_easy_init()) {}
                ~CurlHandle() { if (h) ::curl_easy_cleanup(h); }
                CurlHandle(const CurlHandle&) = delete;
                CurlHandle& operator=(const CurlHandle&) = delete;
            };

            /// @brief Applies the options shared by Get and Download.
            /// @param wholeTimeoutMs > 0 bounds the whole transfer (Get);
            ///        <= 0 uses a connect timeout plus a stall detector (Download).
            void Configure(CURL* h, bool followRedirects, const std::string& userAgent,
                           const std::string& url, int wholeTimeoutMs) {
                ::curl_easy_setopt(h, CURLOPT_URL, url.c_str());
                ::curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, followRedirects ? 1L : 0L);
                ::curl_easy_setopt(h, CURLOPT_MAXREDIRS, 5L);
                ::curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
                ::curl_easy_setopt(h, CURLOPT_USERAGENT, userAgent.c_str());
                ::curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 1L);   // keep certificate validation on
                ::curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 2L);
                if (wholeTimeoutMs > 0) {
                    ::curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT_MS,
                                       static_cast<long>(wholeTimeoutMs));
                    ::curl_easy_setopt(h, CURLOPT_TIMEOUT_MS,
                                       static_cast<long>(wholeTimeoutMs));
                } else {
                    ::curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT_MS, 15000L);
                    // Abort a stalled transfer instead of hanging forever.
                    ::curl_easy_setopt(h, CURLOPT_LOW_SPEED_LIMIT, 1L);
                    ::curl_easy_setopt(h, CURLOPT_LOW_SPEED_TIME, 30L);
                }
            }

            size_t WriteToString(char* ptr, size_t size, size_t nmemb, void* ud) {
                auto* out = static_cast<std::string*>(ud);
                const std::size_t n = size * nmemb;
                if (out->size() + n > kMaxBodyBytes) return 0;   // 0 aborts the transfer
                out->append(ptr, n);
                return n;
            }

            struct DownloadState {
                std::FILE*        file = nullptr;
                const HttpClient::ProgressFn* progress = nullptr;
                const HttpClient::CancelFn*   cancel = nullptr;
                bool              cancelled = false;
            };

            size_t WriteToFile(char* ptr, size_t size, size_t nmemb, void* ud) {
                auto* st = static_cast<DownloadState*>(ud);
                const std::size_t n = size * nmemb;
                return std::fwrite(ptr, 1, n, st->file) == n ? n : 0;
            }

            int XferInfo(void* ud, curl_off_t dltotal, curl_off_t dlnow,
                         curl_off_t /*ultotal*/, curl_off_t /*ulnow*/) {
                auto* st = static_cast<DownloadState*>(ud);
                if (st->cancel && (*st->cancel)()) {
                    st->cancelled = true;
                    return 1;                                   // non-zero aborts the transfer
                }
                if (st->progress)
                    (*st->progress)(static_cast<std::uint64_t>(dlnow),
                                    static_cast<std::uint64_t>(dltotal > 0 ? dltotal : 0));
                return 0;
            }

        } // namespace

        bool HttpClient::IsAvailable() { return true; }

        HttpResponse HttpClient::Get(const std::string& url) {
            HttpResponse r;
            if (!m_impl) {
                r.error = "client has been moved from";
                return r;
            }

            EnsureCurlInit();
            CurlHandle curl;
            if (!curl.h) {
                r.error = "curl_easy_init failed";
                return r;
            }

            std::string body;
            Configure(curl.h, m_impl->followRedirects, m_impl->userAgent, url, timeout());
            ::curl_easy_setopt(curl.h, CURLOPT_WRITEFUNCTION, &WriteToString);
            ::curl_easy_setopt(curl.h, CURLOPT_WRITEDATA, &body);

            const CURLcode rc = ::curl_easy_perform(curl.h);
            long code = 0;
            ::curl_easy_getinfo(curl.h, CURLINFO_RESPONSE_CODE, &code);
            r.status = static_cast<int>(code);

            char* ct = nullptr;
            if (::curl_easy_getinfo(curl.h, CURLINFO_CONTENT_TYPE, &ct) == CURLE_OK && ct)
                r.contentType = ct;

            if (rc != CURLE_OK) {
                r.error = ::curl_easy_strerror(rc);
                ZEKIT_LOGE("net", "Get: %s", r.error.c_str());
                return r;
            }
            if (r.status < 200 || r.status >= 300) {
                r.error = "HTTP " + std::to_string(r.status);
                return r;
            }
            r.body = std::move(body);
            r.ok = true;
            return r;
        }

        bool HttpClient::Download(const std::string& url, const std::string& destPath,
                                  const ProgressFn& progress, const CancelFn& cancel,
                                  std::string* errorOut) {
            auto fail = [&](std::string msg) {
                if (errorOut) *errorOut = msg;
                return false;
            };
            if (!m_impl) return fail("client has been moved from");

            EnsureCurlInit();
            CurlHandle curl;
            if (!curl.h) return fail("curl_easy_init failed");

            const std::string partPath = destPath + ".part";
            std::FILE* file = std::fopen(partPath.c_str(), "wb");
            if (!file) return fail("cannot open for writing: " + partPath);

            DownloadState st;
            st.file = file;
            st.progress = progress ? &progress : nullptr;
            st.cancel = cancel ? &cancel : nullptr;

            Configure(curl.h, m_impl->followRedirects, m_impl->userAgent, url, 0);
            ::curl_easy_setopt(curl.h, CURLOPT_WRITEFUNCTION, &WriteToFile);
            ::curl_easy_setopt(curl.h, CURLOPT_WRITEDATA, &st);
            ::curl_easy_setopt(curl.h, CURLOPT_XFERINFOFUNCTION, &XferInfo);
            ::curl_easy_setopt(curl.h, CURLOPT_XFERINFODATA, &st);
            ::curl_easy_setopt(curl.h, CURLOPT_NOPROGRESS, 0L);

            const CURLcode rc = ::curl_easy_perform(curl.h);
            std::fclose(file);

            long code = 0;
            ::curl_easy_getinfo(curl.h, CURLINFO_RESPONSE_CODE, &code);
            const int status = static_cast<int>(code);

            if (rc != CURLE_OK) {
                std::remove(partPath.c_str());
                if (st.cancelled) return fail("cancelled");
                const std::string why = ::curl_easy_strerror(rc);
                ZEKIT_LOGE("net", "Download: %s", why.c_str());
                return fail(why);
            }
            if (status < 200 || status >= 300) {
                std::remove(partPath.c_str());
                return fail("HTTP " + std::to_string(status));
            }
            if (std::rename(partPath.c_str(), destPath.c_str()) != 0) {
                std::remove(partPath.c_str());
                return fail("cannot move into place: " + destPath);
            }
            return true;
        }

#else   // no HTTP backend on this platform / build

        bool HttpClient::IsAvailable() { return false; }

        HttpResponse HttpClient::Get(const std::string& url) {
            (void)url;
            HttpResponse r;
            r.error = "network unavailable: no HTTP backend in this build";
            ZEKIT_LOGW("net", "Kit::Net::HttpClient::Get: no HTTP backend in this build");
            return r;
        }

        bool HttpClient::Download(const std::string&, const std::string&, const ProgressFn&,
                                  const CancelFn&, std::string* errorOut) {
            if (errorOut) *errorOut = "network unavailable: no HTTP backend in this build";
            ZEKIT_LOGW("net", "Kit::Net::HttpClient::Download: no HTTP backend in this build");
            return false;
        }

#endif

    } // namespace Net

} // namespace Kit

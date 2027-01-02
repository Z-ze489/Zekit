#include "include/ZeJSON.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <locale.h>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Kit {

namespace detail {

class OutSink {
public:

    void put(char c) {
        if (len_ == cap_) grow();
        buf_[len_++] = c;
    }

    void write(const char* p, std::size_t n) {
        if (n >= kBig) {
            drain();
            raw(p, n);
            return;
        }
        if (len_ + n > cap_) {
            if (cap_ < kBig) upgrade();
            if (len_ + n > cap_) drain();
        }
        std::memcpy(buf_ + len_, p, n);
        len_ += n;
    }

    void fill(std::size_t n, char c) {
        while (n--) put(c);
    }

    char* take(std::size_t n) {
        if (len_ + n > cap_) {
            if (cap_ < kBig) upgrade();
            if (len_ + n > cap_) drain();
        }
        char* p = buf_ + len_;
        len_ += n;
        return p;
    }
    void giveBack(std::size_t unused) { len_ -= unused; }

    OutSink& operator<<(const char* s) { write(s, std::strlen(s)); return *this; }
    OutSink& operator<<(char c)        { put(c); return *this; }

    void flush() { drain(); }

protected:
    virtual void raw(const char* p, std::size_t n) = 0;

private:
    static constexpr std::size_t kSmall = 4 * 1024;
    static constexpr std::size_t kBig   = 1024 * 1024;

    void grow() {
        if (cap_ < kBig) upgrade();
        else             drain();
    }

    void upgrade() {
        std::unique_ptr<char[]> nb(new char[kBig]);
        std::memcpy(nb.get(), buf_, len_);
        big_  = std::move(nb);
        buf_  = big_.get();
        cap_  = kBig;
    }

    void drain() {
        if (len_ == 0) return;
        const std::size_t n = len_;
        len_ = 0;
        raw(buf_, n);
    }

    char                    small_[kSmall];
    char*                   buf_ = small_;
    std::size_t             cap_ = kSmall;
    std::size_t             len_ = 0;
    std::unique_ptr<char[]> big_;
};

class StringSink : public OutSink {
public:
    explicit StringSink(std::string& s) : s_(s) {}
protected:
    void raw(const char* p, std::size_t n) override { s_.append(p, n); }
private:
    std::string& s_;
};

class StreamSink : public OutSink {
public:
    explicit StreamSink(std::ostream& os) : os_(os) {}

    void finish() {
        flush();
        os_.flush();
        if (!os_) throw Exception(Exception::Code::Io, "write failed");
    }
protected:
    void raw(const char* p, std::size_t n) override {
        os_.write(p, n);
        if (!os_) throw Exception(Exception::Code::Io, "write failed");
    }
private:
    std::ostream& os_;
};

}

namespace detail {

struct ObjIndex {
    std::vector<std::uint32_t> slot;
    std::uint32_t              mask = 0;
    std::uint32_t              used = 0;

    static std::uint64_t hash(std::string_view k) noexcept {
        std::uint64_t h = 1469598103934665603ull;
        std::size_t   i = 0;
        for (; i + 8 <= k.size(); i += 8) {
            std::uint64_t w;
            std::memcpy(&w, k.data() + i, 8);
            h = (h ^ w) * 1099511628211ull;
        }
        std::uint64_t tail = 0;
        for (; i < k.size(); ++i) {
            tail = (tail << 8) | static_cast<unsigned char>(k[i]);
        }
        h = (h ^ tail) * 1099511628211ull;
        h ^= static_cast<std::uint64_t>(k.size());
        h ^= h >> 33; h *= 0xff51afd7ed558ccdull;
        h ^= h >> 29; h *= 0xc4ceb9fe1a85ec53ull;
        h ^= h >> 32;
        return h;
    }

    void init(std::size_t n) {
        std::size_t cap = 32;
        while (cap < n * 2) cap <<= 1;
        slot.assign(cap, 0);
        mask = static_cast<std::uint32_t>(cap - 1);
        used = 0;
    }
};

}

namespace {

inline bool keyEq(const std::string& a, std::string_view b) noexcept {
    return a.size() == b.size() &&
           (a.empty() || std::memcmp(a.data(), b.data(), a.size()) == 0);
}

inline void insertSlot(detail::ObjIndex& ix, const JsonObject::value_type* base,
                       std::size_t i) noexcept {
    const std::string& k = base[i].first;
    std::uint32_t h = static_cast<std::uint32_t>(detail::ObjIndex::hash(k)) & ix.mask;
    while (ix.slot[h]) {
        if (keyEq(base[ix.slot[h] - 1].first, k)) return;
        h = (h + 1) & ix.mask;
    }
    ix.slot[h] = static_cast<std::uint32_t>(i + 1);
    ++ix.used;
}

}

JsonObject::JsonObject() = default;
JsonObject::JsonObject(std::initializer_list<value_type> init) : v_(init) {}
JsonObject::JsonObject(const JsonObject& other) : v_(other.v_) {}
JsonObject::JsonObject(JsonObject&& other) noexcept : v_(std::move(other.v_)) {}
JsonObject::~JsonObject() = default;

JsonObject& JsonObject::operator=(const JsonObject& other) {
    v_ = other.v_;
    idx_.reset();
    return *this;
}
JsonObject& JsonObject::operator=(JsonObject&& other) noexcept {
    v_ = std::move(other.v_);
    idx_.reset();
    return *this;
}

void JsonObject::dropIndex() noexcept { idx_.reset(); }

void JsonObject::buildIndex() const {

    if (v_.size() > 0x7FFFFFFFull) return;
    auto ix = std::make_unique<detail::ObjIndex>();
    ix->init(v_.size());
    const value_type* base = v_.data();
    for (std::size_t i = 0; i < v_.size(); ++i) insertSlot(*ix, base, i);
    idx_ = std::move(ix);
}

void JsonObject::onAppend() {

    if (v_.empty()) return;
    if (v_.size() > 0x7FFFFFFFull) { dropIndex(); return; }
    if ((idx_->used + 2) * 2 > idx_->slot.size()) {
        try { buildIndex(); } catch (...) { dropIndex(); }
        return;
    }
    insertSlot(*idx_, v_.data(), v_.size() - 1);
}

const JsonObject::value_type* JsonObject::lookupIndexed(std::string_view k) const noexcept {
    if (!idx_ || idx_->slot.empty()) return nullptr;
    std::uint32_t h = static_cast<std::uint32_t>(detail::ObjIndex::hash(k)) & idx_->mask;
    for (int probe = 0; probe < 128; ++probe) {
        const std::uint32_t s = idx_->slot[h];
        if (!s) return nullptr;
        const value_type& e = v_[s - 1];
        if (keyEq(e.first, k)) return &e;
        h = (h + 1) & idx_->mask;
    }

    for (const auto& e : v_) {
        if (keyEq(e.first, k)) return &e;
    }
    return nullptr;
}

const JsonObject::value_type* JsonObject::find(std::string_view key) const noexcept {
    if (idx_) return lookupIndexed(key);
    for (const auto& e : v_) {
        if (keyEq(e.first, key)) return &e;
    }
    return nullptr;
}

JsonObject::value_type* JsonObject::find(std::string_view key) noexcept {
    return const_cast<value_type*>(static_cast<const JsonObject&>(*this).find(key));
}

void JsonObject::clear() noexcept {
    v_.clear();
    dropIndex();
}

void JsonObject::pop_back() {
    v_.pop_back();
    dropIndex();
}

JsonObject::iterator JsonObject::insert(const_iterator pos, value_type v) {
    dropIndex();
    return v_.insert(pos, std::move(v));
}

JsonObject::iterator JsonObject::erase(const_iterator pos) {
    dropIndex();
    return v_.erase(pos);
}

namespace {

constexpr int         kHardMaxDepth      = 4096;
constexpr int         kMaxIndent         = 16;
constexpr std::size_t kMaxAutoGrowIndex  = 1000000;

constexpr std::size_t kIndexMinKeys = 64;
constexpr unsigned    kIndexHeat    = 3;
struct LookupHeat { const void* obj = nullptr; unsigned hits = 0; };
thread_local LookupHeat g_heat;
std::atomic<unsigned long> g_tmpSeq{0};

double strtodC(const char* s, char** end) {
#if defined(_MSC_VER)
    static _locale_t cLocale = _create_locale(LC_NUMERIC, "C");
    return _strtod_l(s, end, cLocale);
#elif defined(__GLIBC__) || defined(__APPLE__) || defined(__FreeBSD__) || defined(__ANDROID__)
    static locale_t cLocale = newlocale(LC_NUMERIC_MASK, "C", static_cast<locale_t>(nullptr));
    if (cLocale) return strtod_l(s, end, cLocale);
    return std::strtod(s, end);
#else
    return std::strtod(s, end);
#endif
}

const char* typeNameOf(Json::Type t) noexcept {
    switch (t) {
        case Json::Type::Null:   return "null";
        case Json::Type::Bool:   return "bool";
        case Json::Type::Int:    return "integer";
        case Json::Type::UInt:   return "unsigned integer";
        case Json::Type::Float:  return "number";
        case Json::Type::String: return "string";
        case Json::Type::Array:  return "array";
        case Json::Type::Object: return "object";
    }
    return "unknown";
}

std::string hex4(std::uint32_t v) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(v & 0xFFFFu));
    return std::string(buf);
}

void appendHex4(std::uint32_t v, detail::OutSink& out) {
    static const char kHex[] = "0123456789abcdef";
    char b[6] = {'\\', 'u', 0, 0, 0, 0};
    b[2] = kHex[(v >> 12) & 0xFu];
    b[3] = kHex[(v >> 8)  & 0xFu];
    b[4] = kHex[(v >> 4)  & 0xFu];
    b[5] = kHex[v & 0xFu];
    out.write(b, 6);
}

void appendCodepoint(std::uint32_t cp, detail::OutSink& out) {
    if (cp <= 0xFFFFu) {
        appendHex4(cp, out);
    } else {
        std::uint32_t v = cp - 0x10000u;
        appendHex4(0xD800u + (v >> 10), out);
        appendHex4(0xDC00u + (v & 0x3FFu), out);
    }
}

struct PlainOutTable {
    unsigned char v[256];
    constexpr PlainOutTable() : v{} {
        for (int i = 0x20; i <= 0x7E; ++i) v[i] = 1;
        v[static_cast<unsigned char>('"')]  = 0;
        v[static_cast<unsigned char>('\\')] = 0;
    }
};
constexpr PlainOutTable kPlainOut{};

struct PlainOutUtfTable {
    unsigned char v[256];
    constexpr PlainOutUtfTable() : v{} {
        for (int i = 0x20; i <= 0x7E; ++i) v[i] = 1;
        for (int i = 0x80; i <= 0xFF; ++i) v[i] = 1;
        v[static_cast<unsigned char>('"')]  = 0;
        v[static_cast<unsigned char>('\\')] = 0;
        v[0xE2] = 0;
    }
};
constexpr PlainOutUtfTable kPlainOutUtf{};

struct PlainInTable {
    unsigned char v[256];
    constexpr PlainInTable() : v{} {
        for (int i = 0x20; i <= 0x7F; ++i) v[i] = 1;
        v[static_cast<unsigned char>('"')]  = 0;
        v[static_cast<unsigned char>('\\')] = 0;
    }
};
constexpr PlainInTable kPlainIn{};

void escapeString(const std::string& s, detail::OutSink& out, const WriteOptions& w) {
    out.put('"');
    std::size_t i = 0;
    while (i < s.size()) {

        {
            const unsigned char* tbl = w.escapeNonAscii ? kPlainOut.v : kPlainOutUtf.v;
            std::size_t j = i;
            while (j < s.size() && tbl[static_cast<unsigned char>(s[j])]) ++j;
            if (j > i) {
                out.write(s.data() + i, j - i);
                i = j;
                if (i >= s.size()) break;
            }
        }
        unsigned char c = static_cast<unsigned char>(s[i]);
        switch (c) {
            case '"':  out << "\\\""; ++i; continue;
            case '\\': out << "\\\\"; ++i; continue;
            case '\b': out << "\\b";  ++i; continue;
            case '\f': out << "\\f";  ++i; continue;
            case '\n': out << "\\n";  ++i; continue;
            case '\r': out << "\\r";  ++i; continue;
            case '\t': out << "\\t";  ++i; continue;
            default: break;
        }
        if (c < 0x20 || c == 0x7F) {
            appendHex4(c, out);
            ++i;
            continue;
        }
        if (c < 0x80) {
            out.put(static_cast<char>(c));
            ++i;
            continue;
        }

        int n = 0;
        if ((c & 0xE0) == 0xC0) n = 2;
        else if ((c & 0xF0) == 0xE0) n = 3;
        else if ((c & 0xF8) == 0xF0) n = 4;

        bool ok = (n != 0) && (i + static_cast<std::size_t>(n) <= s.size());
        std::uint32_t cp = 0;
        if (ok) {
            for (int k = 1; k < n; ++k) {
                unsigned char cc = static_cast<unsigned char>(s[i + static_cast<std::size_t>(k)]);
                if ((cc & 0xC0) != 0x80) { ok = false; break; }
            }
        }
        if (ok) {
            if (n == 2) {
                cp = (static_cast<std::uint32_t>(c) & 0x1Fu) << 6;
                cp |= static_cast<std::uint32_t>(s[i + 1]) & 0x3Fu;
            } else if (n == 3) {
                cp = (static_cast<std::uint32_t>(c) & 0x0Fu) << 12;
                cp |= (static_cast<std::uint32_t>(s[i + 1]) & 0x3Fu) << 6;
                cp |= static_cast<std::uint32_t>(s[i + 2]) & 0x3Fu;
            } else {
                cp = (static_cast<std::uint32_t>(c) & 0x07u) << 18;
                cp |= (static_cast<std::uint32_t>(s[i + 1]) & 0x3Fu) << 12;
                cp |= (static_cast<std::uint32_t>(s[i + 2]) & 0x3Fu) << 6;
                cp |= static_cast<std::uint32_t>(s[i + 3]) & 0x3Fu;
            }

            if ((n == 2 && cp < 0x80u) ||
                (n == 3 && (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu))) ||
                (n == 4 && (cp < 0x10000u || cp > 0x10FFFFu))) {
                ok = false;
            }
        }
        if (ok && (w.escapeNonAscii || (w.escapeU2028 && (cp == 0x2028u || cp == 0x2029u)))) {
            appendCodepoint(cp, out);
            i += static_cast<std::size_t>(n);
            continue;
        }
        if (ok) {
            out.write(s.data() + i, static_cast<std::size_t>(n));
            i += static_cast<std::size_t>(n);
        } else {

            if (w.escapeNonAscii) appendHex4(0xFFFDu, out);
            else                  out.put(s[i]);
            ++i;
        }
    }
    out.put('"');
}

void appendDouble(double v, detail::OutSink& out, const WriteOptions& w) {
    if (!std::isfinite(v)) {

        if (!w.allowNonFinite) {
            throw Exception(Exception::Code::Range,
                            std::isnan(v)
                                ? "cannot serialize NaN: JSON has no such value; "
                                  "set WriteOptions::allowNonFinite to emit the bare literal"
                                : "cannot serialize Infinity: JSON has no such value; "
                                  "set WriteOptions::allowNonFinite to emit the bare literal");
        }
        out << (std::isnan(v) ? "NaN" : (v < 0 ? "-Infinity" : "Infinity"));
        return;
    }
    if (v == 0.0) {

        out << (std::signbit(v) ? "-0.0" : "0.0");
        return;
    }

    if (v == std::floor(v) && std::fabs(v) <= 9007199254740992.0) {

        char* b = out.take(48);
        std::to_chars_result r = std::to_chars(b, b + 40, v, std::chars_format::fixed, 0);
        std::size_t n = static_cast<std::size_t>(r.ptr - b);
        b[n]     = '.';
        b[n + 1] = '0';
        out.giveBack(48u - n - 2u);
        return;
    }
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L

    {
        char* tc = out.take(64);
        std::to_chars_result r = std::to_chars(tc, tc + 64, v, std::chars_format::general);
        if (r.ec == std::errc()) {
            out.giveBack(64u - static_cast<std::size_t>(r.ptr - tc));
            return;
        }
        out.giveBack(64);
    }
#endif
    char buf[64];
    for (int p = 1; p <= 17; ++p) {
        std::snprintf(buf, sizeof(buf), "%.*g", p, v);
        if (std::strtod(buf, nullptr) == v) break;
    }
    buf[sizeof(buf) - 1] = '\0';

    for (char* q = buf; *q; ++q) {
        if (*q == ',') *q = '.';
    }
    out << buf;
}

std::string quoteChar(char c) {
    unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20) return hex4(u);
    if (u == 0x7F) return hex4(u);
    return std::string(1, c);
}

}

Exception::Exception(Code code, const std::string& message,
                     std::size_t offset, int line, int column)
    : std::runtime_error(message),
      code_(code), offset_(offset), line_(line), column_(column) {}

Json::Json() : data_(nullptr) {}
Json::Json(std::nullptr_t) : data_(nullptr) {}
Json::Json(bool v) : data_(v) {}
Json::Json(int v) : data_(static_cast<std::int64_t>(v)) {}
Json::Json(long v) : data_(static_cast<std::int64_t>(v)) {}
Json::Json(long long v) : data_(static_cast<std::int64_t>(v)) {}
Json::Json(unsigned int v) : data_(static_cast<std::uint64_t>(v)) {}
Json::Json(unsigned long v) : data_(static_cast<std::uint64_t>(v)) {}
Json::Json(unsigned long long v) : data_(static_cast<std::uint64_t>(v)) {}
Json::Json(float v) : data_(static_cast<double>(v)) {}
Json::Json(double v) : data_(v) {}
Json::Json(const char* s) : data_(std::string(s ? s : "")) {}
Json::Json(std::string s) : data_(std::move(s)) {}
Json::Json(Array a) : data_(std::move(a)) {}
Json::Json(Object o) : data_(std::move(o)) {}

namespace {

Json deepCopy(const Json& root) {
    struct Task {
        const Json* src = nullptr;
        Json        acc;
        std::size_t idx = 0;
        std::string key;
    };

    std::vector<Task> st;
    Task first;
    first.src = &root;
    first.acc = root.isArray() ? Json(Json::Array()) : Json(Json::Object());
    st.push_back(std::move(first));

    for (;;) {
        Task& t = st.back();
        const bool        arr = t.src->isArray();
        const std::size_t n   = arr ? t.src->asArray().size() : t.src->asObject().size();

        if (t.idx < n) {
            const Json* child;
            std::string key;
            if (arr) {
                child = &t.src->asArray()[t.idx];
            } else {
                const Json::Object& o = t.src->asObject();
                key   = o[t.idx].first;
                child = &o[t.idx].second;
            }
            ++t.idx;

            if (child->isArray() || child->isObject()) {
                Task sub;
                sub.src = child;
                sub.acc = child->isArray() ? Json(Json::Array()) : Json(Json::Object());
                sub.key = std::move(key);
                st.push_back(std::move(sub));
            } else if (arr) {
                t.acc.asArray().push_back(*child);
            } else {
                t.acc.asObject().emplace_back(std::move(key), *child);
            }
            continue;
        }

        Json        done = std::move(t.acc);
        std::string key  = std::move(t.key);
        st.pop_back();
        if (st.empty()) return done;
        Task& p = st.back();
        if (p.acc.isArray()) p.acc.asArray().push_back(std::move(done));
        else                 p.acc.asObject().emplace_back(std::move(key), std::move(done));
    }
}

}

Json::Json(const Json& other) : data_(nullptr) {
    if (!other.isArray() && !other.isObject()) {
        data_ = other.data_;
        return;
    }
    Json tmp = deepCopy(other);
    data_ = std::move(tmp.data_);
}
Json::Json(Json&& other) noexcept = default;
Json& Json::operator=(const Json& other) {
    if (this == &other) return *this;
    Json tmp(other);
    data_ = std::move(tmp.data_);
    return *this;
}
Json& Json::operator=(Json&& other) noexcept = default;

Json::~Json() {
    if (!isArray() && !isObject()) return;

    struct Helper {
        static void collect(Json& j, std::vector<Json>& out) {
            if (j.isArray()) {
                Array& a = j.asArray();
                for (auto& e : a) {
                    if (e.isArray() || e.isObject()) out.push_back(std::move(e));
                }
                a.clear();
            } else if (j.isObject()) {
                Object& o = j.asObject();
                for (auto& kv : o) {
                    if (kv.second.isArray() || kv.second.isObject()) out.push_back(std::move(kv.second));
                }
                o.clear();
            }
        }
    };

    std::vector<Json> work;
    Helper::collect(*this, work);
    while (!work.empty()) {
        Json j = std::move(work.back());
        work.pop_back();
        Helper::collect(j, work);
    }
}

Json::Type Json::type() const noexcept {
    return static_cast<Type>(data_.index());
}
const char* Json::typeName() const noexcept { return typeNameOf(type()); }

bool Json::isNull()    const noexcept { return type() == Type::Null; }
bool Json::isBool()    const noexcept { return type() == Type::Bool; }
bool Json::isInt()     const noexcept { return type() == Type::Int; }
bool Json::isUInt()    const noexcept { return type() == Type::UInt; }
bool Json::isInteger() const noexcept { return isInt() || isUInt(); }
bool Json::isFloat()   const noexcept { return type() == Type::Float; }
bool Json::isNumber()  const noexcept { return isInteger() || isFloat(); }
bool Json::isString()  const noexcept { return type() == Type::String; }
bool Json::isArray()   const noexcept { return type() == Type::Array; }
bool Json::isObject()  const noexcept { return type() == Type::Object; }

bool Json::asBool() const {
    if (!isBool()) {
        throw Exception(Exception::Code::Type,
                        "asBool(): value is " + std::string(typeName()) + ", not bool");
    }
    return std::get<bool>(data_);
}

std::int64_t Json::asInt64() const {
    if (isInt()) return std::get<std::int64_t>(data_);
    if (isUInt()) {
        std::uint64_t u = std::get<std::uint64_t>(data_);
        if (u <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            return static_cast<std::int64_t>(u);
        throw Exception(Exception::Code::Range,
                        "asInt64(): unsigned value " + std::to_string(u) + " exceeds INT64_MAX");
    }
    if (isFloat()) {
        double d = std::get<double>(data_);
        if (d >= -9223372036854775808.0 && d <= 9223372036854774784.0)
            return static_cast<std::int64_t>(d);
        std::string shown;
        {
            detail::StringSink ss(shown);
            WriteOptions wo;
            wo.allowNonFinite = true;
            appendDouble(d, ss, wo);
            ss.flush();
        }
        throw Exception(Exception::Code::Range,
                        "asInt64(): value " + shown + " is out of int64 range");
    }
    throw Exception(Exception::Code::Type,
                    "asInt64(): value is " + std::string(typeName()) + ", not number");
}

std::uint64_t Json::asUInt64() const {
    if (isUInt()) return std::get<std::uint64_t>(data_);
    if (isInt()) {
        std::int64_t s = std::get<std::int64_t>(data_);
        if (s >= 0) return static_cast<std::uint64_t>(s);
        throw Exception(Exception::Code::Range,
                        "asUInt64(): negative value " + std::to_string(s));
    }
    if (isFloat()) {
        double d = std::get<double>(data_);

        if (d >= 0.0 && d < 18446744073709551616.0)
            return static_cast<std::uint64_t>(d);
        throw Exception(Exception::Code::Range,
                        "asUInt64(): value is out of uint64 range");
    }
    throw Exception(Exception::Code::Type,
                    "asUInt64(): value is " + std::string(typeName()) + ", not number");
}

int Json::asInt() const {
    std::int64_t v = asInt64();
    if (v < std::numeric_limits<int>::min() || v > std::numeric_limits<int>::max()) {
        throw Exception(Exception::Code::Range,
                        "asInt(): " + std::to_string(v) + " does not fit in int");
    }
    return static_cast<int>(v);
}

double Json::asDouble() const {
    if (isInt())  return static_cast<double>(std::get<std::int64_t>(data_));
    if (isUInt()) return static_cast<double>(std::get<std::uint64_t>(data_));
    if (isFloat()) return std::get<double>(data_);
    throw Exception(Exception::Code::Type,
                    "asDouble(): value is " + std::string(typeName()) + ", not number");
}

float Json::asFloat() const {
    double d = asDouble();
    if (std::fabs(d) > static_cast<double>(std::numeric_limits<float>::max())) {
        throw Exception(Exception::Code::Range, "asFloat(): value overflows float");
    }
    return static_cast<float>(d);
}

const std::string& Json::asString() const {
    if (!isString()) {
        throw Exception(Exception::Code::Type,
                        "asString(): value is " + std::string(typeName()) + ", not string");
    }
    return std::get<std::string>(data_);
}

Json::Array& Json::asArray() {
    if (!isArray()) {
        throw Exception(Exception::Code::Type,
                        "asArray(): value is " + std::string(typeName()) + ", not array");
    }
    return std::get<Array>(data_);
}
const Json::Array& Json::asArray() const {
    if (!isArray()) {
        throw Exception(Exception::Code::Type,
                        "asArray(): value is " + std::string(typeName()) + ", not array");
    }
    return std::get<Array>(data_);
}
Json::Object& Json::asObject() {
    if (!isObject()) {
        throw Exception(Exception::Code::Type,
                        "asObject(): value is " + std::string(typeName()) + ", not object");
    }
    return std::get<Object>(data_);
}
const Json::Object& Json::asObject() const {
    if (!isObject()) {
        throw Exception(Exception::Code::Type,
                        "asObject(): value is " + std::string(typeName()) + ", not object");
    }
    return std::get<Object>(data_);
}

Json& Json::operator[](const std::string& key) {
    if (isNull()) data_ = Object();
    if (!isObject()) {
        throw Exception(Exception::Code::Type,
                        "operator[](\"" + key + "\"): value is " +
                        std::string(typeName()) + ", not object");
    }
    if (Json* hit = find(key)) return *hit;
    Object& obj = std::get<Object>(data_);
    obj.emplace_back(key, Json());
    return obj.back().second;
}
Json& Json::operator[](const char* key) {
    return (*this)[std::string(key ? key : "")];
}

const Json& Json::operator[](const std::string& key) const {
    const Json* p = find(key);
    if (!p) {
        throw Exception(Exception::Code::Key,
                        "key \"" + key + "\" not found in object of size " +
                        std::to_string(size()));
    }
    return *p;
}
const Json& Json::operator[](const char* key) const {
    return (*this)[std::string(key ? key : "")];
}

Json& Json::operator[](std::size_t idx) {
    if (isNull()) data_ = Array();
    if (!isArray()) {
        throw Exception(Exception::Code::Type,
                        "operator[](" + std::to_string(idx) + "): value is " +
                        std::string(typeName()) + ", not array");
    }
    Array& arr = std::get<Array>(data_);
    if (idx >= arr.size()) {
        if (idx >= kMaxAutoGrowIndex) {
            throw Exception(Exception::Code::Range,
                            "operator[](" + std::to_string(idx) +
                            "): auto-grow is limited to " + std::to_string(kMaxAutoGrowIndex) +
                            " elements; use push_back() to build large arrays");
        }
        arr.resize(idx + 1);
    }
    return arr[idx];
}
Json& Json::operator[](int idx) {
    if (idx < 0) {
        throw Exception(Exception::Code::Range,
                        "operator[](" + std::to_string(idx) + "): negative array index");
    }
    return (*this)[static_cast<std::size_t>(idx)];
}
const Json& Json::operator[](std::size_t idx) const {
    if (!isArray()) {
        throw Exception(Exception::Code::Type,
                        "operator[](" + std::to_string(idx) + "): value is " +
                        std::string(typeName()) + ", not array");
    }
    const Array& arr = std::get<Array>(data_);
    if (idx >= arr.size()) {
        throw Exception(Exception::Code::Range,
                        "operator[](" + std::to_string(idx) + "): out of range, array size is " +
                        std::to_string(arr.size()));
    }
    return arr[idx];
}
const Json& Json::operator[](int idx) const {
    if (idx < 0) {
        throw Exception(Exception::Code::Range,
                        "operator[](" + std::to_string(idx) + "): negative array index");
    }
    return (*this)[static_cast<std::size_t>(idx)];
}
Json& Json::operator[](unsigned int idx) {
    return (*this)[static_cast<std::size_t>(idx)];
}
const Json& Json::operator[](unsigned int idx) const {
    return (*this)[static_cast<std::size_t>(idx)];
}

Json& Json::atIndexSigned(std::int64_t idx) {
    if (idx < 0) {
        throw Exception(Exception::Code::Range,
                        "operator[](" + std::to_string(idx) + "): negative array index");
    }
    return (*this)[static_cast<std::size_t>(idx)];
}
const Json& Json::atIndexSigned(std::int64_t idx) const {
    if (idx < 0) {
        throw Exception(Exception::Code::Range,
                        "operator[](" + std::to_string(idx) + "): negative array index");
    }
    return (*this)[static_cast<std::size_t>(idx)];
}
Json& Json::atIndexUnsigned(std::uint64_t idx) {
    if (idx > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        throw Exception(Exception::Code::Range,
                        "operator[](" + std::to_string(idx) + "): index does not fit in size_t");
    }
    return (*this)[static_cast<std::size_t>(idx)];
}
const Json& Json::atIndexUnsigned(std::uint64_t idx) const {
    if (idx > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        throw Exception(Exception::Code::Range,
                        "operator[](" + std::to_string(idx) + "): index does not fit in size_t");
    }
    return (*this)[static_cast<std::size_t>(idx)];
}

const Json* Json::find(const std::string& key) const noexcept {
    if (!isObject()) return nullptr;
    const Object& obj = std::get<Object>(data_);
    const std::size_t n = obj.size();
    if (n == 0) return nullptr;

    if (!obj.hasIndex() && n >= kIndexMinKeys) {
        if (g_heat.obj == this) {
            if (++g_heat.hits >= kIndexHeat) {

                try { obj.buildIndex(); } catch (...) {}
            }
        } else {
            g_heat.obj  = this;
            g_heat.hits = 1;
        }
    }

    const Object::value_type* e = obj.find(key);
    return e ? &e->second : nullptr;
}

Json* Json::find(const std::string& key) noexcept {
    return const_cast<Json*>(static_cast<const Json&>(*this).find(key));
}
bool Json::contains(const std::string& key) const noexcept {
    return find(key) != nullptr;
}

Json& Json::set(const std::string& key, Json value) {
    if (isNull()) data_ = Object();
    if (!isObject()) {
        throw Exception(Exception::Code::Type,
                        "set(\"" + key + "\"): value is " +
                        std::string(typeName()) + ", not object");
    }
    if (Json* hit = find(key)) {
        *hit = std::move(value);
        return *this;
    }
    std::get<Object>(data_).emplace_back(key, std::move(value));
    return *this;
}

Json& Json::addMember(const std::string& key, Json value) {
    if (isNull()) data_ = Object();
    if (!isObject()) {
        throw Exception(Exception::Code::Type,
                        "addMember(\"" + key + "\"): value is " +
                        std::string(typeName()) + ", not object");
    }
    Object& obj = std::get<Object>(data_);
    obj.emplace_back(key, std::move(value));
    return *this;
}

Json& Json::push_back(Json value) {
    if (isNull()) data_ = Array();
    if (!isArray()) {
        throw Exception(Exception::Code::Type,
                        "push_back(): value is " + std::string(typeName()) + ", not array");
    }
    Array& arr = std::get<Array>(data_);
    arr.push_back(std::move(value));
    return *this;
}
Json& Json::append(Json value) { return push_back(std::move(value)); }

Json& Json::insert(std::size_t idx, Json value) {
    if (!isArray()) {
        throw Exception(Exception::Code::Type,
                        "insert(): value is " + std::string(typeName()) + ", not array");
    }
    Array& arr = std::get<Array>(data_);
    if (idx > arr.size()) {
        throw Exception(Exception::Code::Range,
                        "insert(" + std::to_string(idx) + "): array size is " +
                        std::to_string(arr.size()));
    }
    arr.insert(arr.begin() + static_cast<std::ptrdiff_t>(idx), std::move(value));
    return *this;
}

Json& Json::resize(std::size_t n) {
    if (isNull()) data_ = Array();
    if (!isArray()) {
        throw Exception(Exception::Code::Type,
                        "resize(): value is " + std::string(typeName()) + ", not array");
    }
    Array& arr = std::get<Array>(data_);

    if (n > arr.max_size()) {
        throw Exception(Exception::Code::Limit,
                        "resize(" + std::to_string(n) + "): exceeds the container limit (" +
                        std::to_string(arr.max_size()) + ")");
    }
    arr.resize(n);
    return *this;
}

Json& Json::erase(const std::string& key) {
    remove(key);
    return *this;
}

bool Json::remove(const std::string& key) {
    if (!isObject()) return false;
    Object& obj = std::get<Object>(data_);
    for (std::size_t i = 0; i < obj.size(); ++i) {
        if (obj[i].first == key) {
            obj.erase(obj.begin() + static_cast<std::ptrdiff_t>(i));
            return true;
        }
    }
    return false;
}

bool Json::removeAt(std::size_t idx) {
    if (!isArray()) return false;
    Array& arr = std::get<Array>(data_);
    if (idx >= arr.size()) return false;
    arr.erase(arr.begin() + static_cast<std::ptrdiff_t>(idx));
    return true;
}

void Json::clear() {
    if (isArray()) {
        std::get<Array>(data_).clear();
    } else if (isObject()) {
        std::get<Object>(data_).clear();
    } else if (isString()) {
        std::get<std::string>(data_).clear();
    } else {
        data_ = nullptr;
    }
}

void Json::reserveArray(std::size_t n) {
    if (isNull()) data_ = Array();
    if (!isArray()) {
        throw Exception(Exception::Code::Type,
                        "reserveArray(): value is " + std::string(typeName()) + ", not array");
    }
    Array& arr = std::get<Array>(data_);
    if (n > arr.max_size()) {
        throw Exception(Exception::Code::Limit,
                        "reserveArray(" + std::to_string(n) + "): exceeds the container limit (" +
                        std::to_string(arr.max_size()) + ")");
    }
    arr.reserve(n);
}
void Json::reserveObject(std::size_t n) {
    if (isNull()) data_ = Object();
    if (!isObject()) {
        throw Exception(Exception::Code::Type,
                        "reserveObject(): value is " + std::string(typeName()) + ", not object");
    }
    Object& obj = std::get<Object>(data_);
    if (n > obj.max_size()) {
        throw Exception(Exception::Code::Limit,
                        "reserveObject(" + std::to_string(n) + "): exceeds the container limit (" +
                        std::to_string(obj.max_size()) + ")");
    }
    obj.reserve(n);
}

namespace {

template <class T>
bool insideElementStorage(const T* base, std::size_t n, const void* p) noexcept {
    if (n == 0) return false;
    const std::uintptr_t b = reinterpret_cast<std::uintptr_t>(base);
    const std::uintptr_t e = b + n * sizeof(T);
    const std::uintptr_t x = reinterpret_cast<std::uintptr_t>(p);
    return x >= b && x < e;
}

void mergeInto(Json& dst, const Json& src) {
    if (&dst == &src) {
        Json copy(src);
        mergeInto(dst, copy);
        return;
    }

    struct Pair { Json* d; const Json* s; };
    std::vector<Pair> st;
    st.push_back(Pair{&dst, &src});

    std::vector<std::unique_ptr<Json>> owned;

    while (!st.empty()) {
        Pair         p = st.back();
        st.pop_back();
        Json&        d = *p.d;
        const Json&  s = *p.s;

        if (s.isObject() && d.isObject()) {
            Json::Object&       dobj = d.asObject();
            const Json*         srcObj = &s;
            if (insideElementStorage(dobj.data(), dobj.size(), &s)) {
                owned.push_back(std::unique_ptr<Json>(new Json(s)));
                srcObj = owned.back().get();
            }
            const Json::Object& sobj = srcObj->asObject();
            const std::size_t   ns   = sobj.size();
            const std::size_t   nd   = dobj.size();

            if (nd >= 64 && ns >= 64) {
                std::unordered_map<std::string, std::size_t> idx;
                idx.reserve(nd + ns);
                for (std::size_t i = 0; i < nd; ++i) idx.emplace(dobj[i].first, i);
                for (std::size_t i = 0; i < ns; ++i) {
                    const Json::Object::value_type& kv = sobj[i];
                    auto ins = idx.emplace(kv.first, dobj.size());
                    if (ins.second) dobj.push_back(Json::Object::value_type(kv.first, kv.second));
                }

                for (std::size_t i = ns; i-- > 0;) {
                    const Json::Object::value_type& kv = sobj[i];
                    st.push_back(Pair{&dobj[idx.find(kv.first)->second].second, &kv.second});
                }
                continue;
            }

            for (std::size_t i = 0; i < ns; ++i) {
                const Json::Object::value_type& kv = sobj[i];
                if (!d.find(kv.first)) d.addMember(kv.first, kv.second);
            }
            for (std::size_t i = ns; i-- > 0;) {
                const Json::Object::value_type& kv = sobj[i];
                if (Json* slot = d.find(kv.first)) st.push_back(Pair{slot, &kv.second});
            }
            continue;
        }

        if (s.isArray() && d.isArray()) {
            Json::Array& arr = d.asArray();
            if (insideElementStorage(arr.data(), arr.size(), &s)) {
                Json copy(s);
                const Json::Array& sa = copy.asArray();
                arr.reserve(arr.size() + sa.size());
                for (const auto& v : sa) arr.push_back(v);
                continue;
            }
            const Json::Array& sa = s.asArray();
            arr.reserve(arr.size() + sa.size());
            for (const auto& v : sa) arr.push_back(v);
            continue;
        }

        d = s;
    }
}

}

Json& Json::merge(const Json& other) {
    mergeInto(*this, other);
    return *this;
}

std::size_t Json::size() const noexcept {
    switch (type()) {
        case Type::Array:  return std::get<Array>(data_).size();
        case Type::Object: return std::get<Object>(data_).size();
        case Type::String: return std::get<std::string>(data_).size();
        default: return 0;
    }
}
bool Json::empty() const noexcept { return size() == 0; }

namespace detail {

class Parser {
public:
    Parser(const std::string& src, const ParseOptions& opt)
        : src_(src), opt_(opt), pos_(0) {
        maxDepth_ = opt_.maxDepth < 1 ? 1
                  : (opt_.maxDepth > kHardMaxDepth ? kHardMaxDepth : opt_.maxDepth);
        trackDup_ = opt_.duplicateKeys != DuplicateKeyPolicy::Allow;
        if (opt_.maxInputBytes != 0 && src_.size() > opt_.maxInputBytes) {
            throw Exception(Exception::Code::Limit,
                            "input is " + std::to_string(src_.size()) +
                            " bytes, exceeding maxInputBytes (" +
                            std::to_string(opt_.maxInputBytes) + ")");
        }
    }

    Json run() {
        if (opt_.allowBom && src_.size() >= 3 &&
            static_cast<unsigned char>(src_[0]) == 0xEF &&
            static_cast<unsigned char>(src_[1]) == 0xBB &&
            static_cast<unsigned char>(src_[2]) == 0xBF) {
            pos_ = 3;
        }
        skipWs();
        if (pos_ >= src_.size()) {
            failAt(src_.empty() ? "empty input; expected a JSON value"
                                : "no JSON value found; input contains only whitespace or comments",
                   pos_);
        }

        std::vector<Frame> st;
        st.reserve(16);
        Json root;
        bool haveValue = false;

        for (;;) {
            if (!haveValue) {
                skipWs();
                if (pos_ >= src_.size()) failAt("unexpected end of input; expected a value", pos_);
                char c = src_[pos_];

                if (c == '[' || c == '{') {
                    if (static_cast<int>(st.size()) + 1 > maxDepth_) failDepth(pos_);

                    Json* slot = openSlot(st, root, c);
                    Frame f;
                    f.kind    = c;
                    f.openPos = pos_;
                    if (c == '[') f.arr = &slot->asArray();
                    else          f.obj = &slot->asObject();
                    if (trackDup_) dupStack_.emplace_back();
                    st.push_back(std::move(f));

                    const char  close = (c == '[') ? ']' : '}';
                    const char* what  = (c == '[') ? "array" : "object";
                    ++pos_;
                    skipWs();
                    if (pos_ >= src_.size()) failEof(close, what, st.back().openPos);
                    if (src_[pos_] == close) {
                        ++pos_;
                        closeTop(st);
                        haveValue = true;
                        continue;
                    }
                    if (c == '{') readKey(st.back());
                    continue;
                }

                Json v = parseScalar();
                if (st.empty()) root = std::move(v);
                else            attach(st.back(), std::move(v));
                haveValue = true;
                continue;
            }

            if (st.empty()) {
                skipWs();
                if (pos_ != src_.size()) {
                    failAt("trailing characters after the top-level value", pos_,
                           "only one top-level JSON value is allowed");
                }
                return root;
            }

            Frame& f = st.back();
            if (f.arr) {
                skipWs();
                if (pos_ >= src_.size()) failEof(']', "array", f.openPos);
                char c = src_[pos_];
                if (c == ']') { ++pos_; closeTop(st); haveValue = true; continue; }
                if (c != ',') {
                    failAt("expected ',' or ']' in array, got '" + quoteChar(c) + "'", pos_,
                           (c == '[' || c == '{' || c == '"' || isDigit(c))
                               ? "missing ',' between array elements"
                               : "unexpected token in array");
                }
                ++pos_;
                skipWs();
                if (pos_ >= src_.size()) failEof(']', "array", f.openPos);
                if (opt_.allowTrailingCommas && src_[pos_] == ']') {
                    ++pos_;
                    closeTop(st);
                    haveValue = true;
                    continue;
                }
                haveValue = false;
                continue;
            }

            skipWs();
            if (pos_ >= src_.size()) failEof('}', "object", f.openPos);
            char c = src_[pos_];
            if (c == '}') { ++pos_; closeTop(st); haveValue = true; continue; }
            if (c != ',') {
                failAt("expected ',' or '}' in object, got '" + quoteChar(c) + "'", pos_,
                       (c == '"' || c == '{' || c == '[' || isDigit(c) || c == '-' ||
                        c == 't' || c == 'f' || c == 'n')
                           ? "missing ',' between object members"
                           : "unexpected token in object");
            }
            ++pos_;
            skipWs();
            if (pos_ >= src_.size()) failEof('}', "object", f.openPos);
            if (opt_.allowTrailingCommas && src_[pos_] == '}') {
                ++pos_;
                closeTop(st);
                haveValue = true;
                continue;
            }
            readKey(f);
            haveValue = false;
        }
    }

private:

    struct Frame {
        Json::Array* arr   = nullptr;
        Json::Object* obj  = nullptr;
        std::string  key;
        std::size_t  openPos = 0;
        std::size_t  keyPos  = 0;
        char         kind    = '[';
    };

    const std::string& src_;
    ParseOptions       opt_;
    std::size_t        pos_;
    int                maxDepth_ = 512;
    bool               trackDup_ = false;
    std::vector<std::unordered_map<std::string, std::size_t>> dupStack_;

    void lineCol(std::size_t pos, int& line, int& col) const noexcept {
        line = 1;
        col = 1;
        std::size_t end = pos < src_.size() ? pos : src_.size();
        for (std::size_t i = 0; i < end; ++i) {
            if (src_[i] == '\n') { ++line; col = 1; }
            else ++col;
        }
    }

    std::string contextAt(std::size_t pos) const {
        std::size_t ls = pos;
        if (ls > src_.size()) ls = src_.size();
        while (ls > 0 && src_[ls - 1] != '\n') --ls;
        std::size_t le = ls;
        while (le < src_.size() && src_[le] != '\n' && src_[le] != '\r') ++le;

        std::size_t from = ls;
        if (pos > from + 40) from = pos - 40;
        std::size_t to = le < from + 80 ? le : from + 80;
        std::string text = src_.substr(from, to - from);
        for (std::size_t i = 0; i < text.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(text[i]);
            if (c < 0x20 || c == 0x7F) text[i] = ' ';
        }
        std::size_t caret = (pos >= from && pos <= to) ? pos - from : 0;
        std::string out = "    " + text + "\n    ";
        out.append(caret, ' ');
        out += '^';
        return out;
    }

    [[noreturn]] void failCode(Exception::Code code, const std::string& msg, std::size_t pos,
                               const std::string& hint = std::string()) const {
        int line = 1, col = 1;
        lineCol(pos, line, col);
        std::string full = "JSON parse error at line " + std::to_string(line) +
                           ", column " + std::to_string(col) +
                           " (offset " + std::to_string(pos) + "): " + msg;
        std::string ctx = contextAt(pos);
        if (!ctx.empty()) full += "\n" + ctx;
        if (!hint.empty()) full += "\n    hint: " + hint;
        throw Exception(code, full, pos, line, col);
    }

    [[noreturn]] void failAt(const std::string& msg, std::size_t pos,
                             const std::string& hint = std::string()) const {
        failCode(Exception::Code::Parse, msg, pos, hint);
    }

    [[noreturn]] void failLimit(const std::string& msg, std::size_t pos,
                                const std::string& hint = std::string()) const {
        failCode(Exception::Code::Limit, msg, pos, hint);
    }

    [[noreturn]] void failEof(char closing, const char* what, std::size_t openPos) const {
        int line = 1, col = 1;
        lineCol(openPos, line, col);
        std::string msg = std::string("unexpected end of input: missing '") + closing +
                          "' to close the " + what + " opened at line " +
                          std::to_string(line) + ", column " + std::to_string(col);
        failAt(msg, src_.size(),
               std::string("add '") + closing + "' at the end of the document");
    }

    void skipWs() {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') { ++pos_; continue; }
            if (opt_.allowComments && c == '/') {
                if (pos_ + 1 >= src_.size()) break;
                if (src_[pos_ + 1] == '/') {
                    pos_ += 2;
                    while (pos_ < src_.size() && src_[pos_] != '\n' && src_[pos_] != '\r') ++pos_;
                    continue;
                }
                if (src_[pos_ + 1] == '*') {
                    std::size_t start = pos_;
                    pos_ += 2;
                    while (pos_ + 1 < src_.size() && !(src_[pos_] == '*' && src_[pos_ + 1] == '/')) {
                        ++pos_;
                    }
                    if (pos_ + 1 >= src_.size()) {
                        failAt("unterminated block comment", start,
                               "close it with '*/'");
                    }
                    pos_ += 2;
                    continue;
                }
            }
            break;
        }
    }

    char peek() const {
        if (pos_ >= src_.size()) failAt("unexpected end of input; expected a value", pos_);
        return src_[pos_];
    }

    static bool isDigit(char c) noexcept {
        return c >= '0' && c <= '9';
    }

    bool matchLiteral(const char* lit) {
        std::size_t n = std::strlen(lit);
        if (pos_ + n > src_.size() || src_.compare(pos_, n, lit) != 0) return false;
        pos_ += n;
        return true;
    }

    [[noreturn]] void failDepth(std::size_t pos) const {
        failLimit("maximum nesting depth (" + std::to_string(maxDepth_) + ") exceeded", pos,
                  "raise ParseOptions::maxDepth (hard cap " + std::to_string(kHardMaxDepth) +
                  ") if this document is legitimate");
    }

    Json parseScalar() {
        char c = src_[pos_];
        if (c == 'n') {
            if (!matchLiteral("null")) failAt("invalid literal; did you mean 'null'?", pos_);
            return Json();
        }
        if (c == 't') {
            if (!matchLiteral("true")) failAt("invalid literal; did you mean 'true'?", pos_);
            return Json(true);
        }
        if (c == 'f') {
            if (!matchLiteral("false")) failAt("invalid literal; did you mean 'false'?", pos_);
            return Json(false);
        }
        if (c == 'N') {
            if (opt_.allowNonFinite && matchLiteral("NaN")) return Json(std::nan(""));
            failAt("non-finite numbers are not valid JSON; enable ParseOptions::allowNonFinite", pos_);
        }
        if (c == 'I') {
            if (opt_.allowNonFinite && matchLiteral("Infinity")) {
                return Json(std::numeric_limits<double>::infinity());
            }
            failAt("non-finite numbers are not valid JSON; enable ParseOptions::allowNonFinite", pos_);
        }
        if (c == '"') return Json(parseString());
        if (opt_.allowNonFinite && (c == '-' || c == '+')) {

            if (matchLiteral("-Infinity")) return Json(-std::numeric_limits<double>::infinity());
            if (matchLiteral("+Infinity")) return Json(std::numeric_limits<double>::infinity());
        }
        if (c == '-' || isDigit(c)) return parseNumber();
        failAt("unexpected character '" + quoteChar(c) +
               "'; expected a value (object, array, string, number, true, false or null)", pos_);
    }

    Json* openSlot(std::vector<Frame>& st, Json& root, char kind) {
        Json placeholder = (kind == '[') ? Json(Json::Array()) : Json(Json::Object());
        if (st.empty()) {
            root = std::move(placeholder);
            return &root;
        }
        Frame& p = st.back();
        if (p.arr) {
            p.arr->push_back(std::move(placeholder));
            return &p.arr->back();
        }
        return addMemberSlot(p, std::move(placeholder));
    }

    Json* addMemberSlot(Frame& p, Json&& value) {
        Json::Object& obj = *p.obj;
        if (!trackDup_) {
            obj.emplace_back(std::move(p.key), std::move(value));
            return &obj.back().second;
        }
        std::unordered_map<std::string, std::size_t>& index = dupStack_.back();
        auto it = index.find(p.key);
        if (it != index.end()) {
            if (opt_.duplicateKeys == DuplicateKeyPolicy::Reject) {
                failAt("duplicate object key \"" + p.key + "\"", p.keyPos,
                       "set ParseOptions::duplicateKeys to KeepLast or Allow to tolerate this");
            }
            obj[it->second].second = std::move(value);
            return &obj[it->second].second;
        }
        index.emplace(p.key, obj.size());
        obj.emplace_back(std::move(p.key), std::move(value));
        return &obj.back().second;
    }

    void closeTop(std::vector<Frame>& st) {
        st.pop_back();
        if (trackDup_) dupStack_.pop_back();
    }

    void readKey(Frame& f) {
        skipWs();
        if (pos_ >= src_.size()) failEof('}', "object", f.openPos);
        if (src_[pos_] != '"') {
            failAt("expected a double-quoted object key, got '" + quoteChar(src_[pos_]) + "'", pos_,
                   "object keys must be strings, e.g. {\"name\": 1}");
        }
        f.keyPos = pos_;
        f.key    = parseString();
        skipWs();
        if (pos_ >= src_.size()) failEof('}', "object", f.openPos);
        if (src_[pos_] != ':') {
            failAt("expected ':' after object key \"" + f.key + "\"", pos_,
                   "each key must be followed by ':'");
        }
        ++pos_;
    }

    void attach(Frame& p, Json&& value) {
        if (p.arr) {
            p.arr->push_back(std::move(value));
            return;
        }
        attachToObject(p, std::move(value));
    }

    void attachToObject(Frame& p, Json&& value) {
        addMemberSlot(p, std::move(value));
    }

    Json parseNumber() {
        std::size_t start = pos_;
        bool negative = false;
        if (src_[pos_] == '-') { negative = true; ++pos_; }
        if (pos_ >= src_.size() || !isDigit(src_[pos_])) {
            failAt("invalid number: expected a digit after '-'", pos_);
        }
        if (src_[pos_] == '0') {
            ++pos_;
            if (pos_ < src_.size() && isDigit(src_[pos_])) {
                failAt("invalid number: leading zeros are not allowed", pos_,
                       "write 0.5 instead of 00.5");
            }
        } else {
            while (pos_ < src_.size() && isDigit(src_[pos_])) ++pos_;
        }

        bool isFloat = false;
        if (pos_ < src_.size() && src_[pos_] == '.') {
            isFloat = true;
            ++pos_;
            if (pos_ >= src_.size() || !isDigit(src_[pos_])) {
                failAt("invalid number: expected digits after the decimal point", pos_);
            }
            while (pos_ < src_.size() && isDigit(src_[pos_])) ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            isFloat = true;
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            if (pos_ >= src_.size() || !isDigit(src_[pos_])) {
                failAt("invalid number: expected digits in the exponent", pos_);
            }
            while (pos_ < src_.size() && isDigit(src_[pos_])) ++pos_;
        }

        std::size_t len = pos_ - start;
        if (opt_.maxNumberDigits != 0 && len > opt_.maxNumberDigits) {
            failLimit("number literal is " + std::to_string(len) +
                   " characters, exceeding maxNumberDigits (" +
                   std::to_string(opt_.maxNumberDigits) + ")", start,
                   "this looks like a malicious or corrupted value");
        }

        if (isFloat) {
            errno = 0;
            char* end = nullptr;
            double d = strtodC(src_.c_str() + start, &end);
            if (end != src_.c_str() + pos_) {
                failAt("invalid number", start);
            }

            if (!std::isfinite(d)) {
                if (!opt_.allowBigNumbers) {
                    failAt("number is out of double range", start,
                           "enable ParseOptions::allowBigNumbers to read it as inf/0");
                }
            }
            return Json(d);
        }

        {
            std::size_t dstart = start + (negative ? 1u : 0u);
            std::size_t digits = pos_ - dstart;
            if (digits <= 19) {
                std::uint64_t mag = 0;
                for (std::size_t i = dstart; i < pos_; ++i) {
                    mag = mag * 10u + static_cast<std::uint64_t>(src_[i] - '0');
                }
                if (!negative) {
                    if (mag <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
                        return Json(static_cast<long long>(mag));
                    return Json(mag);
                }
                if (mag == 0)
                    return Json(-0.0);
                if (mag == 9223372036854775808ULL)
                    return Json(std::numeric_limits<std::int64_t>::min());
                if (mag <= 9223372036854775807ULL)
                    return Json(-static_cast<long long>(mag));
            }
        }

        errno = 0;
        char* end = nullptr;
        long long sv = std::strtoll(src_.c_str() + start, &end, 10);
        if (end != src_.c_str() + pos_) {
            failAt("invalid number", start);
        }
        if (errno == ERANGE) {
            if (!negative) {
                errno = 0;
                char* uend = nullptr;
                unsigned long long uv = std::strtoull(src_.c_str() + start, &uend, 10);
                if (uend == src_.c_str() + pos_ && errno != ERANGE) {
                    return Json(uv);
                }
            }
            if (!opt_.allowBigNumbers) {
                failAt("integer does not fit in 64 bits", start,
                       "enable ParseOptions::allowBigNumbers to read it as double (precision may be lost)");
            }
            return Json(strtodC(src_.c_str() + start, nullptr));
        }
        return Json(static_cast<long long>(sv));
    }

    std::uint32_t parseHex4() {
        if (pos_ + 4 > src_.size()) {
            failAt("incomplete \\u escape: expected 4 hex digits", pos_);
        }
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            char c = src_[pos_++];
            v <<= 4;
            if (c >= '0' && c <= '9')      v |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<std::uint32_t>(c - 'A' + 10);
            else {
                failAt("invalid hex digit '" + quoteChar(c) + "' in \\u escape", pos_ - 1);
            }
        }
        return v;
    }

    static void encodeUtf8(std::uint32_t cp, std::string& out) {
        if (cp <= 0x7Fu) {
            out += static_cast<char>(cp);
        } else if (cp <= 0x7FFu) {
            out += static_cast<char>(0xC0u | (cp >> 6));
            out += static_cast<char>(0x80u | (cp & 0x3Fu));
        } else if (cp <= 0xFFFFu) {
            out += static_cast<char>(0xE0u | (cp >> 12));
            out += static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu));
            out += static_cast<char>(0x80u | (cp & 0x3Fu));
        } else {
            out += static_cast<char>(0xF0u | (cp >> 18));
            out += static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu));
            out += static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu));
            out += static_cast<char>(0x80u | (cp & 0x3Fu));
        }
    }

    std::string parseString() {
        if (pos_ >= src_.size() || src_[pos_] != '"') {
            failAt("expected '\"' to begin a string", pos_);
        }
        std::size_t openPos = pos_;
        ++pos_;
        std::string out;
        if (opt_.maxStringBytes != 0) {
            out.reserve(std::min<std::size_t>(opt_.maxStringBytes, 1024));
        }
        while (true) {

            {
                const char*       base = src_.data();
                const std::size_t n    = src_.size();
                std::size_t       q    = pos_;
                while (q < n && kPlainIn.v[static_cast<unsigned char>(base[q])]) ++q;
                if (q > pos_) {
                    out.append(base + pos_, q - pos_);
                    pos_ = q;
                }
            }
            if (pos_ >= src_.size()) {
                failAt("unterminated string", openPos, "add a closing '\"'");
            }
            if (opt_.maxStringBytes != 0 && out.size() > opt_.maxStringBytes) {
                failLimit("string exceeds maxStringBytes (" +
                       std::to_string(opt_.maxStringBytes) + ")", pos_);
            }
            unsigned char c = static_cast<unsigned char>(src_[pos_++]);
            if (c == '"') break;
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    failAt("unterminated escape sequence", pos_);
                }
                char e = src_[pos_++];
                switch (e) {
                    case '"':  out += '"';  break;
                    case '\\': out += '\\'; break;
                    case '/':  out += '/';  break;
                    case 'b':  out += '\b'; break;
                    case 'f':  out += '\f'; break;
                    case 'n':  out += '\n'; break;
                    case 'r':  out += '\r'; break;
                    case 't':  out += '\t'; break;
                    case 'u': {
                        std::uint32_t cp = parseHex4();
                        if (cp >= 0xD800u && cp <= 0xDBFFu) {
                            if (pos_ + 1 < src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                                pos_ += 2;
                                std::uint32_t lo = parseHex4();
                                if (lo < 0xDC00u || lo > 0xDFFFu) {
                                    failAt("invalid low surrogate after high surrogate", pos_ - 4);
                                }
                                cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                            } else {
                                failAt("lone high surrogate; a \\uD800-\\uDBFF escape must be followed by a low surrogate",
                                       pos_ - 4);
                            }
                        } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
                            failAt("lone low surrogate \\u" + hex4(cp).substr(2), pos_ - 4);
                        }
                        encodeUtf8(cp, out);
                        break;
                    }
                    default:
                        failAt("invalid escape character '" + quoteChar(e) + "'", pos_ - 1,
                               "valid escapes are \\\" \\\\ \\/ \\b \\f \\n \\r \\t \\uXXXX");
                }
            } else if (c < 0x20) {
                failAt("raw control character " + hex4(c) +
                       " inside a string", pos_ - 1,
                       "escape it as \\u00XX, or use \\n / \\t / \\r");
            } else if (c < 0x80) {
                out += static_cast<char>(c);
            } else {

                if (opt_.allowInvalidUtf8) {
                    out += static_cast<char>(c);
                    continue;
                }
                const std::size_t start = pos_ - 1;
                int           need = 0;
                std::uint32_t cp   = 0;
                std::uint32_t min  = 0;
                if ((c & 0xE0u) == 0xC0u)      { need = 1; cp = c & 0x1Fu; min = 0x80u; }
                else if ((c & 0xF0u) == 0xE0u) { need = 2; cp = c & 0x0Fu; min = 0x800u; }
                else if ((c & 0xF8u) == 0xF0u) { need = 3; cp = c & 0x07u; min = 0x10000u; }
                else {
                    failAt("invalid UTF-8: byte " + hex4(c) +
                           " is not a valid sequence start", start,
                           "JSON text must be UTF-8; escape the byte as \\uFFFD or fix the source");
                }
                for (int k = 0; k < need; ++k) {
                    if (pos_ >= src_.size()) {
                        failAt("truncated UTF-8 sequence at end of input", start);
                    }
                    unsigned char cc = static_cast<unsigned char>(src_[pos_]);
                    if ((cc & 0xC0u) != 0x80u) {
                        failAt("invalid UTF-8: expected a continuation byte, got " + hex4(cc), pos_);
                    }
                    cp = (cp << 6) | (cc & 0x3Fu);
                    ++pos_;
                }
                if (cp < min) {
                    failAt("invalid UTF-8: overlong encoding", start);
                }
                if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) {
                    failAt("invalid UTF-8: code point out of range", start);
                }
                out.append(src_, start, pos_ - start);
            }
        }
        return out;
    }
};

}

Json Json::parse(const std::string& text, const ParseOptions& opt) {
    detail::Parser p(text, opt);
    return p.run();
}
Json Json::parse(const char* text, const ParseOptions& opt) {
    if (!text) {
        throw Exception(Exception::Code::Type,
                        "Json::parse(const char*): null pointer");
    }
    return parse(std::string(text), opt);
}

Json Json::fromFile(const std::string& path, const ParseOptions& opt) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) {
        throw Exception(Exception::Code::Io, "cannot open file for reading: " + path);
    }

    std::string text;
    f.seekg(0, std::ios::end);
    std::streamoff sz = f.tellg();
    if (sz >= 0) {
        if (opt.maxInputBytes != 0 &&
            static_cast<std::uint64_t>(sz) > static_cast<std::uint64_t>(opt.maxInputBytes)) {
            throw Exception(Exception::Code::Limit,
                            "file " + path + " is " + std::to_string(sz) +
                            " bytes, exceeding maxInputBytes (" +
                            std::to_string(opt.maxInputBytes) + ")");
        }
        f.seekg(0, std::ios::beg);
        if (!f) {
            throw Exception(Exception::Code::Io, "cannot seek file: " + path);
        }
        text.resize(static_cast<std::size_t>(sz));
        if (sz > 0) {
            f.read(&text[0], static_cast<std::streamsize>(sz));
            if (f.gcount() != static_cast<std::streamsize>(sz)) {
                throw Exception(Exception::Code::Io, "read error while loading: " + path);
            }
        }
    } else {

        f.clear();
        text.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        if (f.bad()) {
            throw Exception(Exception::Code::Io, "read error while loading: " + path);
        }
    }
    return parse(text, opt);
}

namespace {
void checkIndent(const WriteOptions& opt) {
    if (opt.indent > kMaxIndent) {
        throw Exception(Exception::Code::Range,
                        "WriteOptions::indent is " + std::to_string(opt.indent) +
                        ", but the stricter limit is " + std::to_string(kMaxIndent));
    }
}
}

std::string Json::dump(const WriteOptions& opt) const {
    std::string out;
    dumpTo(out, opt);
    return out;
}

std::string Json::dump(int indent) const {
    WriteOptions w;
    w.indent = indent;
    return dump(w);
}

void Json::dumpTo(std::string& out, const WriteOptions& opt) const {
    checkIndent(opt);

    const std::size_t mark = out.size();
    try {
        detail::StringSink sink(out);
        dumpToImpl(sink, opt);
        if (opt.trailingNewline) sink.put('\n');
        sink.flush();
    } catch (...) {
        out.resize(mark);
        throw;
    }
}

void Json::writeTo(std::ostream& os, const WriteOptions& opt) const {
    checkIndent(opt);
    detail::StreamSink sink(os);
    dumpToImpl(sink, opt);
    if (opt.trailingNewline) sink.put('\n');
    sink.finish();
}

void Json::writeScalarTo(const Json& v, detail::OutSink& out, const WriteOptions& opt) {
    switch (v.type()) {
        case Type::Null: out << "null"; return;
        case Type::Bool: out << (std::get<bool>(v.data_) ? "true" : "false"); return;
        case Type::Int: {
            char* b = out.take(24);
            std::to_chars_result r = std::to_chars(b, b + 24, std::get<std::int64_t>(v.data_));
            out.giveBack(24u - static_cast<std::size_t>(r.ptr - b));
            return;
        }
        case Type::UInt: {
            char* b = out.take(24);
            std::to_chars_result r = std::to_chars(b, b + 24, std::get<std::uint64_t>(v.data_));
            out.giveBack(24u - static_cast<std::size_t>(r.ptr - b));
            return;
        }
        case Type::Float:  appendDouble(std::get<double>(v.data_), out, opt); return;
        case Type::String: escapeString(std::get<std::string>(v.data_), out, opt); return;
        case Type::Array:
        case Type::Object:
            return;
    }
}

void Json::dumpToImpl(detail::OutSink& out, const WriteOptions& opt) const {
    const int maxDepth = opt.maxDepth < 1 ? 1
                       : (opt.maxDepth > kHardMaxDepth ? kHardMaxDepth : opt.maxDepth);
    const int ind = opt.indent;

    if (!isArray() && !isObject()) {
        writeScalarTo(*this, out, opt);
        return;
    }

    struct Frame {
        const Json*   node;
        const Array*  arr;
        const Object* obj;
        std::size_t   idx;
        int           level;
    };

    auto pushFrame = [](std::vector<Frame>& st, const Json* node, int level) {
        Frame f;
        f.node  = node;
        f.arr   = node->isArray()  ? &std::get<Array>(node->data_)  : nullptr;
        f.obj   = node->isObject() ? &std::get<Object>(node->data_) : nullptr;
        f.idx   = 0;
        f.level = level;
        st.push_back(f);
    };

    std::vector<Frame> st;
    st.reserve(32);
    pushFrame(st, this, 0);

    while (!st.empty()) {
        Frame&            f  = st.back();
        const bool        isArr = (f.arr != nullptr);
        const std::size_t n = isArr ? f.arr->size() : f.obj->size();

        if (f.idx == 0) {
            if (n == 0) {
                out << (isArr ? "[]" : "{}");
                st.pop_back();
                continue;
            }
            out.put(isArr ? '[' : '{');
        }

        if (f.idx < n) {
            if (f.idx) out.put(',');
            if (ind >= 0) {
                out.put('\n');
                out.fill(static_cast<std::size_t>(f.level + 1) * static_cast<std::size_t>(ind), ' ');
            }
            const Json* child = nullptr;
            if (isArr) {
                child = &(*f.arr)[f.idx];
            } else {
                const Object& obj = *f.obj;
                escapeString(obj[f.idx].first, out, opt);
                out.put(':');
                if (ind >= 0) out.put(' ');
                child = &obj[f.idx].second;
            }
            ++f.idx;
            if (child->isArray() || child->isObject()) {
                const int lv = f.level + 1;
                if (lv > maxDepth) {
                    throw Exception(Exception::Code::Limit,
                                    "serialization depth exceeds WriteOptions::maxDepth (" +
                                    std::to_string(maxDepth) + ")");
                }
                pushFrame(st, child, lv);
            } else {
                writeScalarTo(*child, out, opt);
            }
            continue;
        }

        if (ind >= 0) {
            out.put('\n');
            out.fill(static_cast<std::size_t>(f.level) * static_cast<std::size_t>(ind), ' ');
        }
        out.put(isArr ? ']' : '}');
        st.pop_back();
    }
}

void Json::toFile(const std::string& path, const WriteOptions& opt, bool atomic) const {
    checkIndent(opt);

    std::string target = path;
    if (atomic) {
        target += ".tmp." + std::to_string(g_tmpSeq.fetch_add(1, std::memory_order_relaxed));
    }

    try {
        std::ofstream f(target.c_str(), std::ios::binary | std::ios::trunc);
        if (!f) {
            throw Exception(Exception::Code::Io, "cannot open file for writing: " + target);
        }

        detail::StreamSink sink(f);
        dumpToImpl(sink, opt);
        if (opt.trailingNewline) sink.put('\n');
        sink.finish();
    } catch (...) {
        if (atomic) std::remove(target.c_str());
        throw;
    }

    if (atomic) {
#ifdef _WIN32
        // Windows: std::rename fails when the destination already exists (EEXIST),
        // so a normal save over an existing file would always fail.
        // MoveFileExW with MOVEFILE_REPLACE_EXISTING replaces the target in one step;
        // paths are UTF-8, so convert to UTF-16 first (non-ASCII paths work too).
        bool moved = false;
        const int srcLen = ::MultiByteToWideChar(CP_UTF8, 0, target.c_str(), -1, nullptr, 0);
        const int dstLen = ::MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
        if (srcLen > 0 && dstLen > 0) {
            std::wstring wsrc(static_cast<std::size_t>(srcLen), L'\0');
            std::wstring wdst(static_cast<std::size_t>(dstLen), L'\0');
            ::MultiByteToWideChar(CP_UTF8, 0, target.c_str(), -1, wsrc.data(), srcLen);
            ::MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wdst.data(), dstLen);
            moved = ::MoveFileExW(wsrc.c_str(), wdst.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
        }
        const bool movedOk = moved;
#else
        const bool movedOk = std::rename(target.c_str(), path.c_str()) == 0;
#endif
        if (!movedOk) {
            std::remove(target.c_str());
            throw Exception(Exception::Code::Io,
                            "cannot move temporary file into place: " + path +
                            " (original file was left untouched)");
        }
    }
}

namespace {

bool numbersEqual(const Json& a, const Json& b) {
    if (a.isFloat() && b.isFloat()) return a.asDouble() == b.asDouble();

    if (a.isInteger() && b.isInteger()) {
        if (a.isInt() && b.isInt())   return a.asInt64() == b.asInt64();
        if (a.isUInt() && b.isUInt()) return a.asUInt64() == b.asUInt64();
        const Json& iSide = a.isInt() ? a : b;
        const Json& uSide = a.isInt() ? b : a;
        const std::int64_t  iv = iSide.asInt64();
        const std::uint64_t uv = uSide.asUInt64();
        return iv >= 0 && static_cast<std::uint64_t>(iv) == uv;
    }

    const Json& fSide = a.isFloat() ? a : b;
    const Json& iSide = a.isFloat() ? b : a;
    const double d = fSide.asDouble();
    if (!(d == std::floor(d))) return false;
    if (iSide.isInt()) {
        const std::int64_t v = iSide.asInt64();
        if (d < -9223372036854775808.0 || d >= 9223372036854775808.0) return false;
        return static_cast<std::int64_t>(d) == v;
    }
    const std::uint64_t v = iSide.asUInt64();
    if (d < 0.0 || d >= 18446744073709551616.0) return false;
    return static_cast<std::uint64_t>(d) == v;
}

bool scalarsEqual(const Json& a, const Json& b) {
    if (a.isNumber() && b.isNumber()) return numbersEqual(a, b);
    if (a.type() != b.type()) return false;
    switch (a.type()) {
        case Json::Type::Null:   return true;
        case Json::Type::Bool:   return a.asBool() == b.asBool();
        case Json::Type::String: return a.asString() == b.asString();
        default:                 return false;
    }
}

bool hasDuplicateKeys(const Json::Object& o) {
    const std::size_t n = o.size();
    if (n < 2) return false;
    if (n <= 8) {
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = i + 1; j < n; ++j)
                if (o[i].first == o[j].first) return true;
        return false;
    }
    std::unordered_set<std::string_view> seen;
    seen.reserve(n * 2);
    for (const auto& kv : o)
        if (!seen.insert(kv.first).second) return true;
    return false;
}

bool buildKeyMap(const Json::Object& a, const Json::Object& b, std::vector<std::size_t>& map) {
    const std::size_t n = a.size();
    bool sameOrder = true;
    for (std::size_t i = 0; i < n; ++i) {
        if (a[i].first != b[i].first) { sameOrder = false; break; }
    }
    if (sameOrder) return true;

    std::unordered_map<std::string_view, std::size_t> idx;
    idx.reserve(n * 2);
    for (std::size_t j = 0; j < n; ++j) idx.emplace(b[j].first, j);
    map.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        auto it = idx.find(a[i].first);
        if (it == idx.end()) return false;
        map[i] = it->second;
    }
    return true;
}

bool duplicateKeyObjectsEqual(const Json::Object& a, const Json::Object& b) {
    if (a.size() != b.size()) return false;
    if (a.empty()) return true;

    WriteOptions w;
    w.allowNonFinite = true;
    std::vector<std::pair<std::string, std::string>> ka, kb;
    ka.reserve(a.size());
    kb.reserve(b.size());
    for (const auto& kv : a) ka.emplace_back(kv.first, kv.second.dump(w));
    for (const auto& kv : b) kb.emplace_back(kv.first, kv.second.dump(w));
    std::sort(ka.begin(), ka.end());
    std::sort(kb.begin(), kb.end());
    return ka == kb;
}

}

bool Json::operator==(const Json& other) const {

    const bool thisContainer  = isArray() || isObject();
    const bool otherContainer = other.isArray() || other.isObject();
    if (!thisContainer || !otherContainer) {
        if (thisContainer != otherContainer) return false;
        return scalarsEqual(*this, other);
    }

    struct Frame {
        const Json* a;
        const Json* b;
        std::size_t idx;
        std::vector<std::size_t> map;
    };

    std::vector<Frame> st;

    auto pushPair = [&st](const Json& a, const Json& b) -> bool {
        if (a.type() != b.type()) return false;
        Frame f;
        f.a   = &a;
        f.b   = &b;
        f.idx = 0;
        if (a.isArray()) {
            if (a.asArray().size() != b.asArray().size()) return false;
        } else {
            const Json::Object& oa = a.asObject();
            const Json::Object& ob = b.asObject();
            if (oa.size() != ob.size()) return false;

            if (hasDuplicateKeys(oa) || hasDuplicateKeys(ob)) {
                return duplicateKeyObjectsEqual(oa, ob);
            }
            if (!buildKeyMap(oa, ob, f.map)) return false;
        }
        st.push_back(std::move(f));
        return true;
    };

    if (!pushPair(*this, other)) return false;

    while (!st.empty()) {
        Frame&            f   = st.back();
        const bool        arr = f.a->isArray();
        const std::size_t n   = arr ? f.a->asArray().size() : f.a->asObject().size();

        if (f.idx >= n) {
            st.pop_back();
            continue;
        }

        const std::size_t i = f.idx++;
        const std::size_t j = f.map.empty() ? i : f.map[i];

        const Json* ca;
        const Json* cb;
        if (arr) {
            ca = &f.a->asArray()[i];
            cb = &f.b->asArray()[j];
        } else {
            ca = &f.a->asObject()[i].second;
            cb = &f.b->asObject()[j].second;
        }

        const bool caContainer = ca->isArray() || ca->isObject();
        const bool cbContainer = cb->isArray() || cb->isObject();

        if (!caContainer && !cbContainer) {
            if (!scalarsEqual(*ca, *cb)) return false;
            continue;
        }
        if (ca->type() != cb->type()) return false;
        if (!pushPair(*ca, *cb)) return false;
    }
    return true;
}

bool Json::operator!=(const Json& other) const { return !(*this == other); }

namespace {
struct LineWriterImpl {
    std::ofstream file;
    std::size_t   count = 0;
};
}

JsonLineWriter::JsonLineWriter(const std::string& path, bool truncate) : impl_(nullptr) {
    LineWriterImpl* p = new LineWriterImpl();
    std::ios::openmode mode = std::ios::binary | (truncate ? std::ios::trunc : std::ios::app);
    p->file.open(path.c_str(), mode);
    if (!p->file) {
        delete p;
        throw Exception(Exception::Code::Io, "cannot open file for append: " + path);
    }
    impl_ = p;
}

JsonLineWriter::~JsonLineWriter() {
    LineWriterImpl* p = static_cast<LineWriterImpl*>(impl_);
    if (p) {
        p->file.flush();
        delete p;
    }
    impl_ = nullptr;
}

bool JsonLineWriter::append(const Json& value, const WriteOptions& opt) {
    LineWriterImpl* p = static_cast<LineWriterImpl*>(impl_);
    if (!p) {
        throw Exception(Exception::Code::Io, "JsonLineWriter::append(): writer is not open");
    }
    WriteOptions lineOpt = opt;
    lineOpt.indent = -1;
    lineOpt.trailingNewline = false;
    std::string line = value.dump(lineOpt);
    if (!line.empty()) {
        p->file.write(line.data(), static_cast<std::streamsize>(line.size()));
    }
    p->file.put('\n');
    if (!p->file) {
        throw Exception(Exception::Code::Io, "JsonLineWriter::append(): write failed");
    }
    ++p->count;
    return true;
}

void JsonLineWriter::flush() {
    LineWriterImpl* p = static_cast<LineWriterImpl*>(impl_);
    if (!p) return;
    p->file.flush();
    if (!p->file) {
        throw Exception(Exception::Code::Io, "JsonLineWriter::flush(): flush failed");
    }
}

std::size_t JsonLineWriter::count() const noexcept {
    const LineWriterImpl* p = static_cast<const LineWriterImpl*>(impl_);
    return p ? p->count : 0;
}

struct JsonIndex::Impl {
    const Json*                                  owner = nullptr;
    std::unordered_map<std::string, std::size_t> map;
};

JsonIndex::JsonIndex(const Json& object) : impl_(new Impl()) {
    impl_->owner = &object;
    if (object.isObject()) {
        const JsonObject& o = object.asObject();
        impl_->map.reserve(o.size() * 2 + 8);
        for (std::size_t i = 0; i < o.size(); ++i) {
            impl_->map.emplace(o[i].first, i);
        }
    }
}

JsonIndex::~JsonIndex() = default;
JsonIndex::JsonIndex(JsonIndex&&) noexcept = default;
JsonIndex& JsonIndex::operator=(JsonIndex&&) noexcept = default;

const Json* JsonIndex::find(const std::string& key) const noexcept {
    if (!impl_ || !impl_->owner) return nullptr;
    auto it = impl_->map.find(key);
    if (it == impl_->map.end()) return nullptr;
    try {
        const JsonObject& o = impl_->owner->asObject();
        if (it->second >= o.size()) return nullptr;
        return &o[it->second].second;
    } catch (...) {
        return nullptr;
    }
}

bool JsonIndex::contains(const std::string& key) const noexcept {
    return impl_ && impl_->owner && impl_->map.find(key) != impl_->map.end();
}

std::size_t JsonIndex::size() const noexcept {
    return impl_ ? impl_->map.size() : 0;
}

struct ObjectBuilder::Impl {
    JsonObject                                   items;
    std::unordered_map<std::string, std::size_t> map;
};

ObjectBuilder::ObjectBuilder() : impl_(new Impl()) {}
ObjectBuilder::~ObjectBuilder() = default;
ObjectBuilder::ObjectBuilder(ObjectBuilder&&) noexcept = default;
ObjectBuilder& ObjectBuilder::operator=(ObjectBuilder&&) noexcept = default;

void ObjectBuilder::reserve(std::size_t n) {
    impl_->items.reserve(n);
    impl_->map.reserve(n * 2 + 8);
}

ObjectBuilder& ObjectBuilder::set(std::string key, Json value) {
    auto it = impl_->map.find(key);
    if (it != impl_->map.end()) {
        impl_->items[it->second].second = std::move(value);
        return *this;
    }
    impl_->items.emplace_back(std::move(key), std::move(value));
    impl_->map.emplace(impl_->items.back().first, impl_->items.size() - 1);
    return *this;
}

ObjectBuilder& ObjectBuilder::set(const char* key, Json value) {
    return set(std::string(key ? key : ""), std::move(value));
}

bool ObjectBuilder::contains(const std::string& key) const noexcept {
    return impl_ && impl_->map.find(key) != impl_->map.end();
}

std::size_t ObjectBuilder::size() const noexcept {
    return impl_ ? impl_->items.size() : 0;
}

Json ObjectBuilder::build() && {
    Json out(std::move(impl_->items));
    impl_->items.clear();
    impl_->map.clear();
    return out;
}

bool appendJsonLine(const std::string& path, const Json& value, const WriteOptions& opt) {
    WriteOptions lineOpt = opt;
    lineOpt.indent = -1;
    lineOpt.trailingNewline = false;
    std::string line = value.dump(lineOpt);

    std::ofstream f(path.c_str(), std::ios::binary | std::ios::app);
    if (!f) {
        throw Exception(Exception::Code::Io, "cannot open file for append: " + path);
    }
    if (!line.empty()) {
        f.write(line.data(), static_cast<std::streamsize>(line.size()));
    }
    f.put('\n');
    f.flush();
    if (!f) {
        throw Exception(Exception::Code::Io, "append failed: " + path);
    }
    return true;
}

std::size_t countJsonLines(const std::string& path, const ParseOptions& opt) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) {
        throw Exception(Exception::Code::Io, "cannot open file for reading: " + path);
    }
    std::size_t count = 0;
    std::string line;
    std::size_t lineNo = 0;
    while (std::getline(f, line)) {
        ++lineNo;

        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        bool blank = true;
        for (std::size_t i = 0; i < line.size(); ++i) {
            char c = line[i];
            if (c != ' ' && c != '\t') { blank = false; break; }
        }
        if (blank) continue;
        try {
            Json::parse(line, opt);
        } catch (const Exception& e) {
            throw Exception(Exception::Code::Parse,
                            "invalid JSON on line " + std::to_string(lineNo) +
                            " of " + path + ": " + e.what(),
                            e.offset(), e.line(), e.column());
        }
        ++count;
    }
    return count;
}

}

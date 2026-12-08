// ZeJSON.h - dependency-free JSON library
#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <utility>
#include <variant>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <type_traits>
#include <iosfwd>
#include <memory>

namespace Kit {

namespace detail {
class OutSink;
struct ObjIndex;
}

class Json;

using JsonArray = std::vector<Json>;

// Ordered key-value container with a std::vector-compatible interface
class JsonObject {
public:
    using value_type      = std::pair<std::string, Json>;
    using storage_type    = std::vector<value_type>;
    using iterator        = storage_type::iterator;
    using const_iterator  = storage_type::const_iterator;
    using reference       = value_type&;
    using const_reference = const value_type&;

    JsonObject();
    JsonObject(std::initializer_list<value_type> init);
    JsonObject(const JsonObject& other);
    JsonObject(JsonObject&& other) noexcept;
    JsonObject& operator=(const JsonObject& other);
    JsonObject& operator=(JsonObject&& other) noexcept;
    ~JsonObject();

    // Container interface
    iterator       begin()        noexcept;
    iterator       end()          noexcept;
    const_iterator begin()  const noexcept;
    const_iterator end()    const noexcept;
    const_iterator cbegin() const noexcept;
    const_iterator cend()   const noexcept;

    std::size_t size()     const noexcept;
    bool        empty()    const noexcept;
    std::size_t capacity() const noexcept;
    std::size_t max_size() const noexcept;
    void        reserve(std::size_t n);

    reference       operator[](std::size_t i)       noexcept;
    const_reference operator[](std::size_t i) const noexcept;
    reference       front()       noexcept;
    const_reference front() const noexcept;
    reference       back()        noexcept;
    const_reference back()  const noexcept;

    value_type*       data()       noexcept;
    const value_type* data() const noexcept;

    void     clear() noexcept;
    void     push_back(value_type v);
    void     pop_back();
    iterator insert(const_iterator pos, value_type v);
    iterator erase(const_iterator pos);

    template <class... Args>
    reference emplace_back(Args&&... args) {
        v_.emplace_back(std::forward<Args>(args)...);
        if (idx_) onAppend();
        return v_.back();
    }

    // Lookup
    const value_type* find(std::string_view key) const noexcept;
    value_type*       find(std::string_view key)       noexcept;

    // Index state
    bool              hasIndex()  const noexcept { return idx_ != nullptr; }
    void              buildIndex() const;
    const value_type* lookupIndexed(std::string_view key) const noexcept;

private:
    void dropIndex() noexcept;
    void onAppend();

    storage_type                              v_;
    mutable std::unique_ptr<detail::ObjIndex> idx_;
};

// Duplicate key policy
enum class DuplicateKeyPolicy {
    Allow,
    KeepLast,
    Reject
};

// Parse options
struct ParseOptions {
    int      maxDepth            = 512;    // Maximum nesting depth
    bool     allowComments       = true;   // Allow // and /* */ comments
    bool     allowTrailingCommas = true;   // Allow trailing commas
    bool     allowBom            = true;   // Allow UTF-8 BOM
    bool     allowBigNumbers     = false;  // Allow oversized numbers to degrade to double
    bool     allowNonFinite      = false;  // Allow NaN / Infinity
    DuplicateKeyPolicy duplicateKeys = DuplicateKeyPolicy::Allow;
    std::size_t maxInputBytes    = 0;      // Input byte limit, 0 = unlimited
    std::size_t maxStringBytes   = 0;      // Per-string byte limit, 0 = unlimited
    std::size_t maxNumberDigits  = 4096;   // Maximum characters per number
    bool     allowInvalidUtf8    = false;  // Allow invalid UTF-8
};

// Serialization options
struct WriteOptions {
    int  indent           = -1;     // < 0 = compact output
    bool escapeNonAscii   = false;  // Escape non-ASCII as \uXXXX
    bool escapeU2028      = true;   // Escape U+2028 / U+2029
    bool trailingNewline  = false;  // Append a trailing newline
    int  maxDepth         = 4096;   // Maximum serialization depth
    bool allowNonFinite   = false;  // Emit NaN / Infinity literals
};

// Unified exception type
class Exception : public std::runtime_error {
public:
    enum class Code {
        Parse,
        Type,
        Key,
        Range,
        Limit,
        Io
    };

    Exception(Code code, const std::string& message,
              std::size_t offset = 0, int line = 0, int column = 0);

    Code        code()   const noexcept { return code_; }
    std::size_t offset() const noexcept { return offset_; }
    int         line()   const noexcept { return line_; }
    int         column() const noexcept { return column_; }

private:
    Code        code_;
    std::size_t offset_;
    int         line_;
    int         column_;
};

class Json {
public:
    using Array  = JsonArray;
    using Object = JsonObject;

    // Type tags, order must match the internal variant
    enum class Type : std::uint8_t {
        Null = 0, Bool, Int, UInt, Float, String, Array, Object
    };

    // Construction
    Json();
    Json(std::nullptr_t);
    Json(bool v);
    Json(int v);
    Json(long v);
    Json(long long v);
    Json(unsigned int v);
    Json(unsigned long v);
    Json(unsigned long long v);
    Json(float v);
    Json(double v);
    Json(const char* s);
    Json(std::string s);
    Json(Array a);
    Json(Object o);

    Json(const Json& other);
    Json(Json&& other) noexcept;
    Json& operator=(const Json& other);
    Json& operator=(Json&& other) noexcept;
    ~Json();

    // Parsing and file entry points
    static Json parse(const std::string& text,
                      const ParseOptions& opt = ParseOptions());
    static Json parse(const char* text,
                      const ParseOptions& opt = ParseOptions());
    static Json fromFile(const std::string& path,
                         const ParseOptions& opt = ParseOptions());

    // Type queries
    Type type() const noexcept;
    const char* typeName() const noexcept;

    bool isNull()    const noexcept;
    bool isBool()    const noexcept;
    bool isInt()     const noexcept;
    bool isUInt()    const noexcept;
    bool isInteger() const noexcept;
    bool isFloat()   const noexcept;
    bool isNumber()  const noexcept;
    bool isString()  const noexcept;
    bool isArray()   const noexcept;
    bool isObject()  const noexcept;

    // Value access
    bool               asBool()   const;
    std::int64_t       asInt64()  const;
    std::uint64_t      asUInt64() const;
    int                asInt()    const;
    double             asDouble() const;
    float              asFloat()  const;
    const std::string& asString() const;

    Array&       asArray();
    const Array& asArray() const;
    Object&       asObject();
    const Object& asObject() const;

    // Object access
    Json& operator[](const std::string& key);
    Json& operator[](const char* key);
    const Json& operator[](const std::string& key) const;
    const Json& operator[](const char* key) const;

    // Array access
    Json& operator[](std::size_t idx);
    Json& operator[](int idx);
    Json& operator[](unsigned int idx);
    const Json& operator[](std::size_t idx) const;
    const Json& operator[](int idx) const;
    const Json& operator[](unsigned int idx) const;

    // Other integer index types
    template <typename I,
              typename = std::enable_if_t<std::is_integral<I>::value &&
                                          !std::is_same<std::remove_cv_t<I>, bool>::value &&
                                          !std::is_same<std::remove_cv_t<I>, std::size_t>::value &&
                                          !std::is_same<std::remove_cv_t<I>, int>::value &&
                                          !std::is_same<std::remove_cv_t<I>, unsigned int>::value>>
    Json& operator[](I idx) {
        return std::is_signed<I>::value
                   ? atIndexSigned(static_cast<std::int64_t>(idx))
                   : atIndexUnsigned(static_cast<std::uint64_t>(idx));
    }
    template <typename I,
              typename = std::enable_if_t<std::is_integral<I>::value &&
                                          !std::is_same<std::remove_cv_t<I>, bool>::value &&
                                          !std::is_same<std::remove_cv_t<I>, std::size_t>::value &&
                                          !std::is_same<std::remove_cv_t<I>, int>::value &&
                                          !std::is_same<std::remove_cv_t<I>, unsigned int>::value>>
    const Json& operator[](I idx) const {
        return std::is_signed<I>::value
                   ? atIndexSigned(static_cast<std::int64_t>(idx))
                   : atIndexUnsigned(static_cast<std::uint64_t>(idx));
    }

    Json*       find(const std::string& key) noexcept;
    const Json* find(const std::string& key) const noexcept;
    bool        contains(const std::string& key) const noexcept;

    // Mutation, all return *this for chaining
    Json& set(const std::string& key, Json value);
    Json& addMember(const std::string& key, Json value);
    Json& push_back(Json value);
    Json& append(Json value);
    Json& insert(std::size_t idx, Json value);
    Json& resize(std::size_t n);
    Json& erase(const std::string& key);
    bool   remove(const std::string& key);
    bool   removeAt(std::size_t idx);
    void   clear();
    void   reserveArray(std::size_t n);
    void   reserveObject(std::size_t n);
    Json&  merge(const Json& other);

    // Element count
    std::size_t size() const noexcept;
    bool        empty() const noexcept;

    // Serialization
    std::string dump(const WriteOptions& opt = WriteOptions()) const;
    std::string dump(int indent) const;

    void dumpTo(std::string& out,
                const WriteOptions& opt = WriteOptions()) const;

    void writeTo(std::ostream& os,
                 const WriteOptions& opt = WriteOptions()) const;

    void toFile(const std::string& path,
                const WriteOptions& opt = WriteOptions(),
                bool atomic = true) const;

    // Comparison
    bool operator==(const Json& other) const;
    bool operator!=(const Json& other) const;

private:
    using Storage = std::variant<std::nullptr_t, bool, std::int64_t,
                                 std::uint64_t, double, std::string, Array, Object>;

    Storage data_;

    void dumpToImpl(detail::OutSink& out, const WriteOptions& opt) const;
    static void writeScalarTo(const Json& v, detail::OutSink& out, const WriteOptions& opt);

    Json&       atIndexSigned(std::int64_t idx);
    const Json& atIndexSigned(std::int64_t idx) const;
    Json&       atIndexUnsigned(std::uint64_t idx);
    const Json& atIndexUnsigned(std::uint64_t idx) const;
};

// JsonObject inline implementations
inline JsonObject::iterator       JsonObject::begin()        noexcept { return v_.begin(); }
inline JsonObject::iterator       JsonObject::end()          noexcept { return v_.end(); }
inline JsonObject::const_iterator JsonObject::begin()  const noexcept { return v_.begin(); }
inline JsonObject::const_iterator JsonObject::end()    const noexcept { return v_.end(); }
inline JsonObject::const_iterator JsonObject::cbegin() const noexcept { return v_.cbegin(); }
inline JsonObject::const_iterator JsonObject::cend()   const noexcept { return v_.cend(); }

inline std::size_t JsonObject::size()     const noexcept { return v_.size(); }
inline bool        JsonObject::empty()    const noexcept { return v_.empty(); }
inline std::size_t JsonObject::capacity() const noexcept { return v_.capacity(); }
inline std::size_t JsonObject::max_size() const noexcept { return v_.max_size(); }
inline void        JsonObject::reserve(std::size_t n)    { v_.reserve(n); }

inline JsonObject::reference       JsonObject::operator[](std::size_t i)       noexcept { return v_[i]; }
inline JsonObject::const_reference JsonObject::operator[](std::size_t i) const noexcept { return v_[i]; }
inline JsonObject::reference       JsonObject::front()       noexcept { return v_.front(); }
inline JsonObject::const_reference JsonObject::front() const noexcept { return v_.front(); }
inline JsonObject::reference       JsonObject::back()        noexcept { return v_.back(); }
inline JsonObject::const_reference JsonObject::back()  const noexcept { return v_.back(); }
inline JsonObject::value_type*       JsonObject::data()       noexcept { return v_.data(); }
inline JsonObject::value_type const* JsonObject::data() const noexcept { return v_.data(); }

inline void JsonObject::push_back(value_type v) {
    v_.push_back(std::move(v));
    if (idx_) onAppend();
}

// Read-only index for concurrent queries after construction
class JsonIndex {
public:
    explicit JsonIndex(const Json& object);
    ~JsonIndex();

    JsonIndex(JsonIndex&&) noexcept;
    JsonIndex& operator=(JsonIndex&&) noexcept;
    JsonIndex(const JsonIndex&) = delete;
    JsonIndex& operator=(const JsonIndex&) = delete;

    // Returns nullptr when the key is absent
    const Json* find(const std::string& key) const noexcept;
    bool contains(const std::string& key) const noexcept;
    std::size_t size() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Large-object builder with amortized O(1) insertion
class ObjectBuilder {
public:
    ObjectBuilder();
    ~ObjectBuilder();

    ObjectBuilder(ObjectBuilder&&) noexcept;
    ObjectBuilder& operator=(ObjectBuilder&&) noexcept;
    ObjectBuilder(const ObjectBuilder&) = delete;
    ObjectBuilder& operator=(const ObjectBuilder&) = delete;

    ObjectBuilder& set(std::string key, Json value);
    ObjectBuilder& set(const char* key, Json value);

    bool contains(const std::string& key) const noexcept;
    std::size_t size() const noexcept;
    void reserve(std::size_t n);

    // Hand over the object and reset the builder
    Json build() &&;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// File utilities
bool appendJsonLine(const std::string& path, const Json& value,
                    const WriteOptions& opt = WriteOptions());

// NDJSON appender
class JsonLineWriter {
public:
    explicit JsonLineWriter(const std::string& path, bool truncate = false);
    ~JsonLineWriter();

    JsonLineWriter(const JsonLineWriter&)            = delete;
    JsonLineWriter& operator=(const JsonLineWriter&) = delete;
    JsonLineWriter(JsonLineWriter&&)                 = delete;
    JsonLineWriter& operator=(JsonLineWriter&&)      = delete;

    bool        append(const Json& value,
                       const WriteOptions& opt = WriteOptions());
    void        flush();
    std::size_t count() const noexcept;

private:
    void* impl_;
};

// Count valid lines in an NDJSON file
std::size_t countJsonLines(const std::string& path,
                           const ParseOptions& opt = ParseOptions());

} // namespace Kit

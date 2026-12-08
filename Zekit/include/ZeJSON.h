// ZeJSON.h - 零依赖 JSON 库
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

// 有序键值容器，接口兼容 std::vector<std::pair<std::string, Json>>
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

    // 容器接口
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

    // 查找
    const value_type* find(std::string_view key) const noexcept;
    value_type*       find(std::string_view key)       noexcept;

    // 索引状态
    bool              hasIndex()  const noexcept { return idx_ != nullptr; }
    void              buildIndex() const;
    const value_type* lookupIndexed(std::string_view key) const noexcept;

private:
    void dropIndex() noexcept;
    void onAppend();

    storage_type                              v_;
    mutable std::unique_ptr<detail::ObjIndex> idx_;
};

// 重复键处理策略
enum class DuplicateKeyPolicy {
    Allow,
    KeepLast,
    Reject
};

// 解析选项
struct ParseOptions {
    int      maxDepth            = 512;    // 嵌套深度上限
    bool     allowComments       = true;   // 允许 // 与 /* */ 注释
    bool     allowTrailingCommas = true;   // 允许尾逗号
    bool     allowBom            = true;   // 允许 UTF-8 BOM
    bool     allowBigNumbers     = false;  // 允许超大数字降级为 double
    bool     allowNonFinite      = false;  // 允许 NaN / Infinity
    DuplicateKeyPolicy duplicateKeys = DuplicateKeyPolicy::Allow;
    std::size_t maxInputBytes    = 0;      // 输入字节上限，0 为不限
    std::size_t maxStringBytes   = 0;      // 单个字符串上限，0 为不限
    std::size_t maxNumberDigits  = 4096;   // 单个数字最大字符数
    bool     allowInvalidUtf8    = false;  // 允许非法 UTF-8
};

// 序列化选项
struct WriteOptions {
    int  indent           = -1;     // < 0 紧凑输出
    bool escapeNonAscii   = false;  // 非 ASCII 转 \uXXXX
    bool escapeU2028      = true;   // 转义 U+2028 / U+2029
    bool trailingNewline  = false;  // 末尾追加换行
    int  maxDepth         = 4096;   // 序列化深度上限
    bool allowNonFinite   = false;  // 输出 NaN / Infinity 字面量
};

// 统一异常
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

    // 类型，顺序与内部 variant 一致
    enum class Type : std::uint8_t {
        Null = 0, Bool, Int, UInt, Float, String, Array, Object
    };

    // 构造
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

    // 解析与文件入口
    static Json parse(const std::string& text,
                      const ParseOptions& opt = ParseOptions());
    static Json parse(const char* text,
                      const ParseOptions& opt = ParseOptions());
    static Json fromFile(const std::string& path,
                         const ParseOptions& opt = ParseOptions());

    // 类型判断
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

    // 取值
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

    // 对象访问
    Json& operator[](const std::string& key);
    Json& operator[](const char* key);
    const Json& operator[](const std::string& key) const;
    const Json& operator[](const char* key) const;

    // 数组访问
    Json& operator[](std::size_t idx);
    Json& operator[](int idx);
    Json& operator[](unsigned int idx);
    const Json& operator[](std::size_t idx) const;
    const Json& operator[](int idx) const;
    const Json& operator[](unsigned int idx) const;

    // 其它整数下标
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

    // 修改，均返回自身以支持链式调用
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

    // 元素个数
    std::size_t size() const noexcept;
    bool        empty() const noexcept;

    // 序列化
    std::string dump(const WriteOptions& opt = WriteOptions()) const;
    std::string dump(int indent) const;

    void dumpTo(std::string& out,
                const WriteOptions& opt = WriteOptions()) const;

    void writeTo(std::ostream& os,
                 const WriteOptions& opt = WriteOptions()) const;

    void toFile(const std::string& path,
                const WriteOptions& opt = WriteOptions(),
                bool atomic = true) const;

    // 比较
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

// JsonObject 内联实现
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

// 只读索引，适合建好后多线程并发查询
class JsonIndex {
public:
    explicit JsonIndex(const Json& object);
    ~JsonIndex();

    JsonIndex(JsonIndex&&) noexcept;
    JsonIndex& operator=(JsonIndex&&) noexcept;
    JsonIndex(const JsonIndex&) = delete;
    JsonIndex& operator=(const JsonIndex&) = delete;

    // 键不存在返回 nullptr
    const Json* find(const std::string& key) const noexcept;
    bool contains(const std::string& key) const noexcept;
    std::size_t size() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// 大对象构建器，摊还 O(1) 插入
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

    // 交出对象并清空构建器
    Json build() &&;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// 文件工具
bool appendJsonLine(const std::string& path, const Json& value,
                    const WriteOptions& opt = WriteOptions());

// NDJSON 追加器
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

// 统计 NDJSON 文件中的合法行数
std::size_t countJsonLines(const std::string& path,
                           const ParseOptions& opt = ParseOptions());

} // namespace Kit

/// @file Vec4.h
/// @brief 4D float vector; also the homogeneous-point type consumed by Mat4.
///
/// 16-byte aligned and exactly 16 bytes, matching a GPU vec4 register so matrices can be
/// uploaded or copied without repacking.

#pragma once

#include "Vec3.h"

#include <type_traits>

namespace Kit {

struct alignas(16) Vec4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;

    constexpr Vec4() noexcept = default;
    constexpr Vec4(float x_, float y_, float z_, float w_) noexcept : x(x_), y(y_), z(z_), w(w_) {}
    explicit constexpr Vec4(float s) noexcept : x(s), y(s), z(s), w(s) {}
    explicit constexpr Vec4(const Vec3& xyz, float w_ = 1.0f) noexcept
        : x(xyz.x), y(xyz.y), z(xyz.z), w(w_) {}

    friend constexpr Vec4 operator+(const Vec4& a, const Vec4& b) noexcept {
        return Vec4(a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w);
    }
    friend constexpr Vec4 operator-(const Vec4& a, const Vec4& b) noexcept {
        return Vec4(a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w);
    }
    friend constexpr Vec4 operator*(const Vec4& v, float s) noexcept {
        return Vec4(v.x * s, v.y * s, v.z * s, v.w * s);
    }
    friend constexpr Vec4 operator*(float s, const Vec4& v) noexcept {
        return Vec4(v.x * s, v.y * s, v.z * s, v.w * s);
    }
    friend constexpr Vec4 operator/(const Vec4& v, float s) noexcept {
        return Vec4(v.x / s, v.y / s, v.z / s, v.w / s);
    }

    static constexpr Vec4 Zero() noexcept { return Vec4(0.0f, 0.0f, 0.0f, 0.0f); }
    static constexpr Vec4 One() noexcept { return Vec4(1.0f, 1.0f, 1.0f, 1.0f); }
    static constexpr Vec4 UnitX() noexcept { return Vec4(1.0f, 0.0f, 0.0f, 0.0f); }
    static constexpr Vec4 UnitY() noexcept { return Vec4(0.0f, 1.0f, 0.0f, 0.0f); }
    static constexpr Vec4 UnitZ() noexcept { return Vec4(0.0f, 0.0f, 1.0f, 0.0f); }
    static constexpr Vec4 UnitW() noexcept { return Vec4(0.0f, 0.0f, 0.0f, 1.0f); }

    /// Homogeneous point (w = 1) or direction (w = 0).
    static constexpr Vec4 Point(const Vec3& p) noexcept { return Vec4(p.x, p.y, p.z, 1.0f); }
    static constexpr Vec4 Direction(const Vec3& d) noexcept { return Vec4(d.x, d.y, d.z, 0.0f); }

    constexpr Vec3 XYZ() const noexcept { return Vec3(x, y, z); }

    float& operator[](int i) noexcept { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
    const float& operator[](int i) const noexcept { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }

    Vec4& operator+=(const Vec4& v) noexcept { x += v.x; y += v.y; z += v.z; w += v.w; return *this; }
    Vec4& operator-=(const Vec4& v) noexcept { x -= v.x; y -= v.y; z -= v.z; w -= v.w; return *this; }
    Vec4& operator*=(float s) noexcept { x *= s; y *= s; z *= s; w *= s; return *this; }
    Vec4& operator/=(float s) noexcept { x /= s; y /= s; z /= s; w /= s; return *this; }

    constexpr Vec4 operator-() const noexcept { return Vec4(-x, -y, -z, -w); }

    constexpr float Dot(const Vec4& v) const noexcept { return x * v.x + y * v.y + z * v.z + w * v.w; }
    constexpr float LengthSquared() const noexcept { return x * x + y * y + z * z + w * w; }

    /// Robust length: normal magnitudes use one sqrt; extreme magnitudes are rescaled first so
    /// squaring does not overflow or underflow.
    inline float Length() const noexcept {
        const float len2 = x * x + y * y + z * z + w * w;
        if (len2 > 1e-30f && len2 < 1e30f) return std::sqrt(len2);
        const float m = Kit::Max(Kit::Max(Kit::Abs(x), Kit::Abs(y)), Kit::Max(Kit::Abs(z), Kit::Abs(w)));
        if (!(m > 0.0f)) return 0.0f;
        if (!Kit::IsFinite(m)) return m;
        const float sx = x / m;
        const float sy = y / m;
        const float sz = z / m;
        const float sw = w / m;
        return m * std::sqrt(sx * sx + sy * sy + sz * sz + sw * sw);
    }

    /// Returns zero for a zero-length or non-finite vector, never NaN.
    inline Vec4 Normalized() const noexcept {
        const float len2 = x * x + y * y + z * z + w * w;
        if (len2 > 1e-30f && len2 < 1e30f) [[likely]] {
            const float inv = 1.0f / std::sqrt(len2);
            return Vec4(x * inv, y * inv, z * inv, w * inv);
        }
        if (!Kit::IsFinite(x) || !Kit::IsFinite(y) || !Kit::IsFinite(z) || !Kit::IsFinite(w))
            return Vec4::Zero();
        const float m = Kit::Max(Kit::Max(Kit::Abs(x), Kit::Abs(y)), Kit::Max(Kit::Abs(z), Kit::Abs(w)));
        if (!(m > 0.0f)) return Vec4::Zero();
        const float sx = x / m;
        const float sy = y / m;
        const float sz = z / m;
        const float sw = w / m;
        const float inv = 1.0f / std::sqrt(sx * sx + sy * sy + sz * sz + sw * sw);
        return Vec4(sx * inv, sy * inv, sz * inv, sw * inv);
    }

    inline bool Normalize() noexcept {
        const Vec4 n = Normalized();
        if (!(n.x != 0.0f || n.y != 0.0f || n.z != 0.0f || n.w != 0.0f)) return false;
        *this = n;
        return true;
    }

    /// Divides xyz by w. Returns zero when w is zero instead of producing infinities.
    constexpr Vec3 PerspectiveDivide() const noexcept {
        return w != 0.0f ? Vec3(x / w, y / w, z / w) : Vec3::Zero();
    }

    constexpr Vec4 Abs() const noexcept {
        return Vec4(x < 0.0f ? -x : x, y < 0.0f ? -y : y,
                    z < 0.0f ? -z : z, w < 0.0f ? -w : w);
    }

    constexpr Vec4 Clamp(const Vec4& minValue, const Vec4& maxValue) const noexcept {
        return Vec4(Kit::Clamp(x, minValue.x, maxValue.x),
                    Kit::Clamp(y, minValue.y, maxValue.y),
                    Kit::Clamp(z, minValue.z, maxValue.z),
                    Kit::Clamp(w, minValue.w, maxValue.w));
    }

    static constexpr Vec4 Min(const Vec4& a, const Vec4& b) noexcept {
        return Vec4(a.x < b.x ? a.x : b.x, a.y < b.y ? a.y : b.y,
                    a.z < b.z ? a.z : b.z, a.w < b.w ? a.w : b.w);
    }

    static constexpr Vec4 Max(const Vec4& a, const Vec4& b) noexcept {
        return Vec4(a.x > b.x ? a.x : b.x, a.y > b.y ? a.y : b.y,
                    a.z > b.z ? a.z : b.z, a.w > b.w ? a.w : b.w);
    }

    static constexpr Vec4 Lerp(const Vec4& a, const Vec4& b, float t) noexcept {
        return a + (b - a) * t;
    }

    constexpr bool ApproxEquals(const Vec4& v, float epsilon = 1e-5f) const noexcept {
        return ApproxEqual(x, v.x, epsilon) && ApproxEqual(y, v.y, epsilon)
            && ApproxEqual(z, v.z, epsilon) && ApproxEqual(w, v.w, epsilon);
    }

    inline bool IsFinite() const noexcept {
        return Kit::IsFinite(x) && Kit::IsFinite(y) && Kit::IsFinite(z) && Kit::IsFinite(w);
    }
};

constexpr bool operator==(const Vec4& a, const Vec4& b) noexcept {
    return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
}
constexpr bool operator!=(const Vec4& a, const Vec4& b) noexcept { return !(a == b); }

constexpr float Dot(const Vec4& a, const Vec4& b) noexcept { return a.Dot(b); }
constexpr float LengthSquared(const Vec4& v) noexcept { return v.LengthSquared(); }
inline float Length(const Vec4& v) noexcept { return v.Length(); }
inline Vec4 Normalize(const Vec4& v) noexcept { return v.Normalized(); }
constexpr Vec4 Lerp(const Vec4& a, const Vec4& b, float t) noexcept { return Vec4::Lerp(a, b, t); }

static_assert(sizeof(Vec4) == 4 * sizeof(float), "Vec4 must be exactly 16 bytes");
static_assert(std::is_trivially_copyable_v<Vec4>, "Vec4 must be trivially copyable");

} // namespace Kit

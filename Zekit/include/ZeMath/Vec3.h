/// @file Vec3.h
/// @brief 3D float vector for game math (transforms, lighting, camera and physics).
///
/// 12 bytes, trivially copyable, no allocations. Kept tightly packed so it can be uploaded
/// directly as a vertex attribute; use Vec4 when 16-byte alignment for SIMD matters.

#pragma once

#include "Vec2.h"

#include <type_traits>

namespace Kit {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Vec3() noexcept = default;
    constexpr Vec3(float x_, float y_, float z_) noexcept : x(x_), y(y_), z(z_) {}
    explicit constexpr Vec3(float s) noexcept : x(s), y(s), z(s) {}
    constexpr Vec3(Vec2 xy, float z_) noexcept : x(xy.x), y(xy.y), z(z_) {}

    friend constexpr Vec3 operator+(const Vec3& a, const Vec3& b) noexcept {
        return Vec3(a.x + b.x, a.y + b.y, a.z + b.z);
    }
    friend constexpr Vec3 operator-(const Vec3& a, const Vec3& b) noexcept {
        return Vec3(a.x - b.x, a.y - b.y, a.z - b.z);
    }
    friend constexpr Vec3 operator*(const Vec3& v, float s) noexcept { return Vec3(v.x * s, v.y * s, v.z * s); }
    friend constexpr Vec3 operator*(float s, const Vec3& v) noexcept { return Vec3(v.x * s, v.y * s, v.z * s); }
    friend constexpr Vec3 operator/(const Vec3& v, float s) noexcept { return Vec3(v.x / s, v.y / s, v.z / s); }

    static constexpr Vec3 Zero() noexcept { return Vec3(0.0f, 0.0f, 0.0f); }
    static constexpr Vec3 One() noexcept { return Vec3(1.0f, 1.0f, 1.0f); }
    static constexpr Vec3 UnitX() noexcept { return Vec3(1.0f, 0.0f, 0.0f); }
    static constexpr Vec3 UnitY() noexcept { return Vec3(0.0f, 1.0f, 0.0f); }
    static constexpr Vec3 UnitZ() noexcept { return Vec3(0.0f, 0.0f, 1.0f); }

    constexpr Vec2 XY() const noexcept { return Vec2(x, y); }
    constexpr Vec2 XZ() const noexcept { return Vec2(x, z); }
    constexpr Vec2 YZ() const noexcept { return Vec2(y, z); }

    float& operator[](int i) noexcept { return i == 0 ? x : (i == 1 ? y : z); }
    const float& operator[](int i) const noexcept { return i == 0 ? x : (i == 1 ? y : z); }

    Vec3& operator+=(const Vec3& v) noexcept { x += v.x; y += v.y; z += v.z; return *this; }
    Vec3& operator-=(const Vec3& v) noexcept { x -= v.x; y -= v.y; z -= v.z; return *this; }
    Vec3& operator*=(float s) noexcept { x *= s; y *= s; z *= s; return *this; }
    Vec3& operator/=(float s) noexcept { x /= s; y /= s; z /= s; return *this; }

    constexpr Vec3 operator-() const noexcept { return Vec3(-x, -y, -z); }

    constexpr float Dot(const Vec3& v) const noexcept { return x * v.x + y * v.y + z * v.z; }

    constexpr Vec3 Cross(const Vec3& v) const noexcept {
        return Vec3(y * v.z - z * v.y,
                    z * v.x - x * v.z,
                    x * v.y - y * v.x);
    }

    constexpr float LengthSquared() const noexcept { return x * x + y * y + z * z; }

    /// Robust length: normal magnitudes use one sqrt; extreme magnitudes are rescaled first so
    /// squaring does not overflow or underflow.
    inline float Length() const noexcept {
        const float len2 = x * x + y * y + z * z;
        if (len2 > 1e-30f && len2 < 1e30f) return std::sqrt(len2);
        const float m = Kit::Max(Kit::Abs(x), Kit::Max(Kit::Abs(y), Kit::Abs(z)));
        if (!(m > 0.0f)) return 0.0f;
        if (!Kit::IsFinite(m)) return m;
        const float sx = x / m;
        const float sy = y / m;
        const float sz = z / m;
        return m * std::sqrt(sx * sx + sy * sy + sz * sz);
    }

    constexpr float DistanceSquared(const Vec3& v) const noexcept { return (*this - v).LengthSquared(); }
    inline float Distance(const Vec3& v) const noexcept {
        const Vec3 d = *this - v;
        return d.Length();
    }

    /// Returns zero for a zero-length or non-finite vector, never NaN. Extreme magnitudes
    /// (e.g. 1e-30 / 1e30) are rescaled before squaring.
    inline Vec3 Normalized() const noexcept {
        const float len2 = x * x + y * y + z * z;
        if (len2 > 1e-30f && len2 < 1e30f) [[likely]] {
            const float inv = 1.0f / std::sqrt(len2);
            return Vec3(x * inv, y * inv, z * inv);
        }
        if (!Kit::IsFinite(x) || !Kit::IsFinite(y) || !Kit::IsFinite(z)) return Vec3::Zero();
        const float m = Kit::Max(Kit::Abs(x), Kit::Max(Kit::Abs(y), Kit::Abs(z)));
        if (!(m > 0.0f)) return Vec3::Zero();
        const float sx = x / m;
        const float sy = y / m;
        const float sz = z / m;
        const float inv = 1.0f / std::sqrt(sx * sx + sy * sy + sz * sz);
        return Vec3(sx * inv, sy * inv, sz * inv);
    }

    inline bool Normalize() noexcept {
        const Vec3 n = Normalized();
        if (!(n.x != 0.0f || n.y != 0.0f || n.z != 0.0f)) return false;
        *this = n;
        return true;
    }

    inline Vec3 ProjectedOn(const Vec3& onto) const noexcept {
        const float lenSq = onto.LengthSquared();
        return lenSq > 0.0f ? onto * (Dot(onto) / lenSq) : Vec3::Zero();
    }

    inline Vec3 RejectedFrom(const Vec3& onto) const noexcept {
        const float lenSq = onto.LengthSquared();
        return lenSq > 0.0f ? *this - onto * (Dot(onto) / lenSq) : *this;
    }

    /// Reflects the vector about a plane whose normal is unit length.
    constexpr Vec3 Reflected(const Vec3& normal) const noexcept {
        return *this - normal * (2.0f * Dot(normal));
    }

    /// Rotates around an arbitrary axis (normalized internally) using the right-hand rule.
    inline Vec3 Rotated(const Vec3& axis, float radians) const noexcept {
        const Vec3 a = axis.Normalized();
        if (a.LengthSquared() == 0.0f) return *this;
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        return *this * c + a.Cross(*this) * s + a * (a.Dot(*this) * (1.0f - c));
    }

    /// Angle between two vectors in [0, pi]. Uses atan2(cross, dot) to stay accurate near 0 and pi.
    inline float AngleBetween(const Vec3& v) const noexcept {
        return std::atan2(Cross(v).Length(), Dot(v));
    }

    /// Builds a right-handed orthonormal basis from a unit normal: tangent x bitangent = normal.
    inline void OrthonormalBasis(Vec3& tangent, Vec3& bitangent) const noexcept {
        const Vec3 n = Normalized();
        const Vec3 up = Kit::Abs(n.y) < 0.999f ? Vec3::UnitY() : Vec3::UnitX();
        tangent = up.Cross(n).Normalized();
        bitangent = n.Cross(tangent).Normalized();
    }

    constexpr Vec3 Abs() const noexcept {
        return Vec3(x < 0.0f ? -x : x, y < 0.0f ? -y : y, z < 0.0f ? -z : z);
    }

    constexpr Vec3 Clamp(const Vec3& minValue, const Vec3& maxValue) const noexcept {
        return Vec3(Kit::Clamp(x, minValue.x, maxValue.x),
                    Kit::Clamp(y, minValue.y, maxValue.y),
                    Kit::Clamp(z, minValue.z, maxValue.z));
    }

    static constexpr Vec3 Min(const Vec3& a, const Vec3& b) noexcept {
        return Vec3(a.x < b.x ? a.x : b.x, a.y < b.y ? a.y : b.y, a.z < b.z ? a.z : b.z);
    }

    static constexpr Vec3 Max(const Vec3& a, const Vec3& b) noexcept {
        return Vec3(a.x > b.x ? a.x : b.x, a.y > b.y ? a.y : b.y, a.z > b.z ? a.z : b.z);
    }

    static constexpr Vec3 Lerp(const Vec3& a, const Vec3& b, float t) noexcept {
        return a + (b - a) * t;
    }

    static constexpr Vec3 LerpClamped(const Vec3& a, const Vec3& b, float t) noexcept {
        return Lerp(a, b, Saturate(t));
    }

    /// Shortest-arc spherical interpolation of directions. Inputs need not be unit length;
    /// the result is unit length (or zero if either input is zero).
    static inline Vec3 Slerp(const Vec3& a, const Vec3& b, float t) noexcept {
        const Vec3 na = a.Normalized();
        const Vec3 nb = b.Normalized();
        if (na.LengthSquared() == 0.0f || nb.LengthSquared() == 0.0f) return Vec3::Zero();
        const float d = Kit::Clamp(na.Dot(nb), -1.0f, 1.0f);
        if (d > 0.9995f) return Lerp(na, nb, t).Normalized();
        if (d < -0.9995f) {
            Vec3 tangent, bitangent;
            na.OrthonormalBasis(tangent, bitangent);
            return na.Rotated(bitangent, kPi * t);
        }
        const float theta = std::acos(d);
        const float sinTheta = std::sin(theta);
        const float wa = std::sin((1.0f - t) * theta) / sinTheta;
        const float wb = std::sin(t * theta) / sinTheta;
        return (na * wa + nb * wb).Normalized();
    }

    constexpr bool ApproxEquals(const Vec3& v, float epsilon = 1e-5f) const noexcept {
        return ApproxEqual(x, v.x, epsilon) && ApproxEqual(y, v.y, epsilon) && ApproxEqual(z, v.z, epsilon);
    }

    inline bool IsFinite() const noexcept {
        return Kit::IsFinite(x) && Kit::IsFinite(y) && Kit::IsFinite(z);
    }
};

constexpr bool operator==(const Vec3& a, const Vec3& b) noexcept {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}
constexpr bool operator!=(const Vec3& a, const Vec3& b) noexcept { return !(a == b); }

constexpr float Dot(const Vec3& a, const Vec3& b) noexcept { return a.Dot(b); }
constexpr Vec3 Cross(const Vec3& a, const Vec3& b) noexcept { return a.Cross(b); }
constexpr float LengthSquared(const Vec3& v) noexcept { return v.LengthSquared(); }
inline float Length(const Vec3& v) noexcept { return v.Length(); }
inline Vec3 Normalize(const Vec3& v) noexcept { return v.Normalized(); }
constexpr Vec3 Lerp(const Vec3& a, const Vec3& b, float t) noexcept { return Vec3::Lerp(a, b, t); }
inline Vec3 Slerp(const Vec3& a, const Vec3& b, float t) noexcept { return Vec3::Slerp(a, b, t); }

/// Refracts a unit incident vector through a plane with unit normal and eta = n1 / n2.
/// Returns false on total internal reflection. The normal is expected to face the incident vector.
inline bool Refract(const Vec3& incident, const Vec3& normal, float eta, Vec3& out) noexcept {
    const float cosi = -normal.Dot(incident);
    const float k = 1.0f - eta * eta * (1.0f - cosi * cosi);
    if (k < 0.0f) return false;
    out = incident * eta + normal * (eta * cosi - std::sqrt(k));
    return true;
}

static_assert(sizeof(Vec3) == 3 * sizeof(float), "Vec3 must stay tightly packed for vertex uploads");
static_assert(std::is_trivially_copyable_v<Vec3>, "Vec3 must be trivially copyable");

} // namespace Kit

/// @file Vec2.h
/// @brief 2D float vector for game math (2D rendering, physics, UI geometry).
///
/// Coordinate conventions are intentionally neutral: no implicit Y flip or screen-space assumptions.
/// Angles are measured counter-clockwise from +X in radians. The type is 8 bytes, trivially copyable
/// and free of allocations; all arithmetic is constexpr where possible.

#pragma once

#include "Scalar.h"

#include <type_traits>

namespace Kit {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2() noexcept = default;
    constexpr Vec2(float x_, float y_) noexcept : x(x_), y(y_) {}
    explicit constexpr Vec2(float s) noexcept : x(s), y(s) {}

    friend constexpr Vec2 operator+(Vec2 a, Vec2 b) noexcept { return Vec2(a.x + b.x, a.y + b.y); }
    friend constexpr Vec2 operator-(Vec2 a, Vec2 b) noexcept { return Vec2(a.x - b.x, a.y - b.y); }
    friend constexpr Vec2 operator*(Vec2 v, float s) noexcept { return Vec2(v.x * s, v.y * s); }
    friend constexpr Vec2 operator*(float s, Vec2 v) noexcept { return Vec2(v.x * s, v.y * s); }
    friend constexpr Vec2 operator/(Vec2 v, float s) noexcept { return Vec2(v.x / s, v.y / s); }

    static constexpr Vec2 Zero() noexcept { return Vec2(0.0f, 0.0f); }
    static constexpr Vec2 One() noexcept { return Vec2(1.0f, 1.0f); }
    static constexpr Vec2 UnitX() noexcept { return Vec2(1.0f, 0.0f); }
    static constexpr Vec2 UnitY() noexcept { return Vec2(0.0f, 1.0f); }

    /// Unit vector at the given angle (counter-clockwise from +X).
    static inline Vec2 FromAngle(float radians) noexcept {
        return Vec2(std::cos(radians), std::sin(radians));
    }

    float& operator[](int i) noexcept { return i == 0 ? x : y; }
    const float& operator[](int i) const noexcept { return i == 0 ? x : y; }

    Vec2& operator+=(Vec2 v) noexcept { x += v.x; y += v.y; return *this; }
    Vec2& operator-=(Vec2 v) noexcept { x -= v.x; y -= v.y; return *this; }
    Vec2& operator*=(float s) noexcept { x *= s; y *= s; return *this; }
    Vec2& operator/=(float s) noexcept { x /= s; y /= s; return *this; }

    constexpr Vec2 operator-() const noexcept { return Vec2(-x, -y); }

    constexpr float Dot(Vec2 v) const noexcept { return x * v.x + y * v.y; }

    /// 2D analog of the cross product: signed area of the parallelogram (x1*y2 - y1*x2).
    /// Positive when v is counter-clockwise from *this.
    constexpr float Cross(Vec2 v) const noexcept { return x * v.y - y * v.x; }

    constexpr float LengthSquared() const noexcept { return x * x + y * y; }

    /// Robust length: normal magnitudes use one sqrt; extreme magnitudes are rescaled first so
    /// squaring does not overflow or underflow.
    inline float Length() const noexcept {
        const float len2 = x * x + y * y;
        if (len2 > 1e-30f && len2 < 1e30f) return std::sqrt(len2);
        const float m = Kit::Max(Kit::Abs(x), Kit::Abs(y));
        if (!(m > 0.0f)) return 0.0f;
        if (!Kit::IsFinite(m)) return m;
        const float sx = x / m;
        const float sy = y / m;
        return m * std::sqrt(sx * sx + sy * sy);
    }

    constexpr float DistanceSquared(Vec2 v) const noexcept { return (*this - v).LengthSquared(); }
    inline float Distance(Vec2 v) const noexcept {
        const Vec2 d = *this - v;
        return d.Length();
    }

    /// Unit vector in the same direction. Returns zero for a zero-length or non-finite vector,
    /// never NaN. Extreme magnitudes (e.g. 1e-30 / 1e30) are rescaled before squaring.
    inline Vec2 Normalized() const noexcept {
        const float len2 = x * x + y * y;
        if (len2 > 1e-30f && len2 < 1e30f) [[likely]] {
            const float inv = 1.0f / std::sqrt(len2);
            return Vec2(x * inv, y * inv);
        }
        if (!Kit::IsFinite(x) || !Kit::IsFinite(y)) return Vec2::Zero();
        const float m = Kit::Max(Kit::Abs(x), Kit::Abs(y));
        if (!(m > 0.0f)) return Vec2::Zero();
        const float sx = x / m;
        const float sy = y / m;
        const float inv = 1.0f / std::sqrt(sx * sx + sy * sy);
        return Vec2(sx * inv, sy * inv);
    }

    /// Normalizes in place; returns false (and leaves the vector unchanged) for zero or non-finite input.
    inline bool Normalize() noexcept {
        const Vec2 n = Normalized();
        if (!(n.x != 0.0f || n.y != 0.0f)) return false;
        *this = n;
        return true;
    }

    /// Length of the projection of *this onto onto; zero when onto is zero.
    inline Vec2 ProjectedOn(Vec2 onto) const noexcept {
        const float lenSq = onto.LengthSquared();
        return lenSq > 0.0f ? onto * (Dot(onto) / lenSq) : Vec2::Zero();
    }

    inline Vec2 RejectedFrom(Vec2 onto) const noexcept {
        const float lenSq = onto.LengthSquared();
        return lenSq > 0.0f ? *this - onto * (Dot(onto) / lenSq) : *this;
    }

    /// Reflects across a line whose normal is `normal` (normal must be unit length).
    constexpr Vec2 Reflected(Vec2 normal) const noexcept {
        return *this - normal * (2.0f * Dot(normal));
    }

    /// Rotated 90 degrees counter-clockwise.
    constexpr Vec2 Perpendicular() const noexcept { return Vec2(-y, x); }

    /// Rotates counter-clockwise by `radians`.
    inline Vec2 Rotated(float radians) const noexcept {
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        return Vec2(x * c - y * s, x * s + y * c);
    }

    inline Vec2 Rotated(float cosAngle, float sinAngle) const noexcept {
        return Vec2(x * cosAngle - y * sinAngle, x * sinAngle + y * cosAngle);
    }

    /// Angle of the vector in (-pi, pi], counter-clockwise from +X.
    inline float Angle() const noexcept { return std::atan2(y, x); }

    /// Signed shortest angle in (-pi, pi] from *this to v. Stable near both 0 and pi.
    inline float AngleTo(Vec2 v) const noexcept { return std::atan2(Cross(v), Dot(v)); }

    constexpr Vec2 Abs() const noexcept {
        return Vec2(x < 0.0f ? -x : x, y < 0.0f ? -y : y);
    }

    constexpr Vec2 Clamp(Vec2 minValue, Vec2 maxValue) const noexcept {
        return Vec2(Kit::Clamp(x, minValue.x, maxValue.x), Kit::Clamp(y, minValue.y, maxValue.y));
    }

    static constexpr Vec2 Min(Vec2 a, Vec2 b) noexcept {
        return Vec2(a.x < b.x ? a.x : b.x, a.y < b.y ? a.y : b.y);
    }

    static constexpr Vec2 Max(Vec2 a, Vec2 b) noexcept {
        return Vec2(a.x > b.x ? a.x : b.x, a.y > b.y ? a.y : b.y);
    }

    static constexpr Vec2 Lerp(Vec2 a, Vec2 b, float t) noexcept {
        return a + (b - a) * t;
    }

    static constexpr Vec2 LerpClamped(Vec2 a, Vec2 b, float t) noexcept {
        return Lerp(a, b, Saturate(t));
    }

    constexpr bool ApproxEquals(Vec2 v, float epsilon = 1e-5f) const noexcept {
        return ApproxEqual(x, v.x, epsilon) && ApproxEqual(y, v.y, epsilon);
    }

    inline bool IsFinite() const noexcept {
        return Kit::IsFinite(x) && Kit::IsFinite(y);
    }
};

constexpr bool operator==(Vec2 a, Vec2 b) noexcept { return a.x == b.x && a.y == b.y; }
constexpr bool operator!=(Vec2 a, Vec2 b) noexcept { return !(a == b); }

constexpr float Dot(Vec2 a, Vec2 b) noexcept { return a.Dot(b); }
constexpr float Cross(Vec2 a, Vec2 b) noexcept { return a.Cross(b); }
constexpr float LengthSquared(Vec2 v) noexcept { return v.LengthSquared(); }
inline float Length(Vec2 v) noexcept { return v.Length(); }
inline Vec2 Normalize(Vec2 v) noexcept { return v.Normalized(); }
constexpr Vec2 Lerp(Vec2 a, Vec2 b, float t) noexcept { return Vec2::Lerp(a, b, t); }
constexpr Vec2 Perpendicular(Vec2 v) noexcept { return v.Perpendicular(); }

static_assert(sizeof(Vec2) == 2 * sizeof(float), "Vec2 must stay tightly packed");
static_assert(std::is_trivially_copyable_v<Vec2>, "Vec2 must be trivially copyable");

} // namespace Kit

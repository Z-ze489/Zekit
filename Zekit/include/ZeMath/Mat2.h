/// @file Mat2.h
/// @brief 2x2 float matrix, column-major with column vectors (v' = M * v).
///
/// Default-constructed matrices are identity matrices. Element access is M(row, col);
/// storage is m[col * 2 + row] so data() can be handed to column-major graphics APIs.

#pragma once

#include "Vec2.h"

#include <type_traits>

namespace Kit {

struct alignas(16) Mat2 {
    float m[4] = {1.0f, 0.0f,
                  0.0f, 1.0f};

    constexpr Mat2() noexcept = default;

    static constexpr Mat2 Identity() noexcept { return Mat2(); }

    static constexpr Mat2 Zero() noexcept {
        Mat2 r;
        r.m[0] = r.m[1] = r.m[2] = r.m[3] = 0.0f;
        return r;
    }

    /// Row-major arguments: r00, r01, r10, r11.
    static constexpr Mat2 FromRows(float r00, float r01, float r10, float r11) noexcept {
        Mat2 r;
        r.m[0] = r00; r.m[1] = r10;
        r.m[2] = r01; r.m[3] = r11;
        return r;
    }

    static constexpr Mat2 FromColumns(Vec2 c0, Vec2 c1) noexcept {
        Mat2 r;
        r.m[0] = c0.x; r.m[1] = c0.y;
        r.m[2] = c1.x; r.m[3] = c1.y;
        return r;
    }

    float* data() noexcept { return m; }
    const float* data() const noexcept { return m; }

    constexpr float& operator()(int row, int col) noexcept { return m[col * 2 + row]; }
    constexpr const float& operator()(int row, int col) const noexcept { return m[col * 2 + row]; }

    constexpr Vec2 Column(int col) const noexcept { return Vec2(m[col * 2], m[col * 2 + 1]); }
    constexpr Vec2 Row(int row) const noexcept { return Vec2(m[row], m[2 + row]); }

    constexpr void SetColumn(int col, Vec2 v) noexcept {
        m[col * 2] = v.x;
        m[col * 2 + 1] = v.y;
    }

    constexpr Mat2 Transposed() const noexcept {
        Mat2 r;
        r.m[0] = m[0]; r.m[1] = m[2];
        r.m[2] = m[1]; r.m[3] = m[3];
        return r;
    }

    /// Determinant computed in double precision before rounding back to float.
    inline float Determinant() const noexcept {
        const double det = static_cast<double>(m[0]) * m[3] - static_cast<double>(m[2]) * m[1];
        return static_cast<float>(det);
    }

    /// Inverts into out. Returns false for a singular or non-finite matrix and leaves out unchanged.
    inline bool TryInverse(Mat2& out) const noexcept {
        const double det = static_cast<double>(m[0]) * m[3] - static_cast<double>(m[2]) * m[1];
        if (det == 0.0 || !std::isfinite(det)) return false;
        const double invDet = 1.0 / det;
        Mat2 r;
        r.m[0] = static_cast<float>(static_cast<double>(m[3]) * invDet);
        r.m[1] = static_cast<float>(-static_cast<double>(m[1]) * invDet);
        r.m[2] = static_cast<float>(-static_cast<double>(m[2]) * invDet);
        r.m[3] = static_cast<float>(static_cast<double>(m[0]) * invDet);
        out = r;
        return true;
    }

    /// Returns the inverse, or a zero matrix when singular (use TryInverse to distinguish).
    inline Mat2 Inverse() const noexcept {
        Mat2 r;
        return TryInverse(r) ? r : Mat2::Zero();
    }

    /// Counter-clockwise rotation by radians.
    static inline Mat2 Rotation(float radians) noexcept {
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        return FromRows(c, -s, s, c);
    }

    static constexpr Mat2 Scale(float x, float y) noexcept {
        return FromRows(x, 0.0f, 0.0f, y);
    }

    static constexpr Mat2 Scale(Vec2 s) noexcept { return Scale(s.x, s.y); }

    constexpr Vec2 operator*(Vec2 v) const noexcept {
        return Vec2(m[0] * v.x + m[2] * v.y,
                    m[1] * v.x + m[3] * v.y);
    }

    constexpr Mat2 operator*(const Mat2& b) const noexcept {
        const float* a = m;
        const float* B = b.m;
        Mat2 r;
        r.m[0] = a[0] * B[0] + a[2] * B[1];
        r.m[1] = a[1] * B[0] + a[3] * B[1];
        r.m[2] = a[0] * B[2] + a[2] * B[3];
        r.m[3] = a[1] * B[2] + a[3] * B[3];
        return r;
    }

    constexpr Mat2& operator*=(const Mat2& b) noexcept {
        *this = *this * b;
        return *this;
    }

    constexpr Mat2 operator*(float s) const noexcept {
        return FromColumns(Column(0) * s, Column(1) * s);
    }

    constexpr Mat2 operator+(const Mat2& b) const noexcept {
        return FromColumns(Column(0) + b.Column(0), Column(1) + b.Column(1));
    }

    constexpr Mat2 operator-(const Mat2& b) const noexcept {
        return FromColumns(Column(0) - b.Column(0), Column(1) - b.Column(1));
    }

    constexpr bool ApproxEquals(const Mat2& b, float epsilon = 1e-5f) const noexcept {
        return ApproxEqual(m[0], b.m[0], epsilon) && ApproxEqual(m[1], b.m[1], epsilon)
            && ApproxEqual(m[2], b.m[2], epsilon) && ApproxEqual(m[3], b.m[3], epsilon);
    }
};

constexpr bool operator==(const Mat2& a, const Mat2& b) noexcept {
    return a.m[0] == b.m[0] && a.m[1] == b.m[1] && a.m[2] == b.m[2] && a.m[3] == b.m[3];
}
constexpr bool operator!=(const Mat2& a, const Mat2& b) noexcept { return !(a == b); }

constexpr Mat2 operator*(float s, const Mat2& a) noexcept { return a * s; }
constexpr Mat2 Transpose(const Mat2& a) noexcept { return a.Transposed(); }
inline float Determinant(const Mat2& a) noexcept { return a.Determinant(); }
inline Mat2 Inverse(const Mat2& a) noexcept { return a.Inverse(); }

static_assert(sizeof(Mat2) == 4 * sizeof(float), "Mat2 must be exactly 16 bytes");
static_assert(std::is_trivially_copyable_v<Mat2>, "Mat2 must be trivially copyable");

} // namespace Kit

/// @file Mat3.h
/// @brief 3x3 float matrix, column-major with column vectors (v' = M * v).
///
/// Used for normal transforms, 2D affine transforms embedded in 3D and rotation matrices.
/// Default-constructed matrices are identity matrices.

#pragma once

#include "Vec3.h"

#include <type_traits>

namespace Kit {

struct Mat3 {
    float m[9] = {1.0f, 0.0f, 0.0f,
                  0.0f, 1.0f, 0.0f,
                  0.0f, 0.0f, 1.0f};

    constexpr Mat3() noexcept = default;

    static constexpr Mat3 Identity() noexcept { return Mat3(); }

    static constexpr Mat3 Zero() noexcept {
        Mat3 r;
        for (int i = 0; i < 9; ++i) r.m[i] = 0.0f;
        return r;
    }

    /// Row-major arguments: r00, r01, r02, r10, r11, r12, r20, r21, r22.
    static constexpr Mat3 FromRows(float r00, float r01, float r02,
                                   float r10, float r11, float r12,
                                   float r20, float r21, float r22) noexcept {
        Mat3 r;
        r.m[0] = r00; r.m[1] = r10; r.m[2] = r20;
        r.m[3] = r01; r.m[4] = r11; r.m[5] = r21;
        r.m[6] = r02; r.m[7] = r12; r.m[8] = r22;
        return r;
    }

    static constexpr Mat3 FromColumns(Vec3 c0, Vec3 c1, Vec3 c2) noexcept {
        Mat3 r;
        r.m[0] = c0.x; r.m[1] = c0.y; r.m[2] = c0.z;
        r.m[3] = c1.x; r.m[4] = c1.y; r.m[5] = c1.z;
        r.m[6] = c2.x; r.m[7] = c2.y; r.m[8] = c2.z;
        return r;
    }

    float* data() noexcept { return m; }
    const float* data() const noexcept { return m; }

    constexpr float& operator()(int row, int col) noexcept { return m[col * 3 + row]; }
    constexpr const float& operator()(int row, int col) const noexcept { return m[col * 3 + row]; }

    constexpr Vec3 Column(int col) const noexcept {
        return Vec3(m[col * 3], m[col * 3 + 1], m[col * 3 + 2]);
    }

    constexpr Vec3 Row(int row) const noexcept {
        return Vec3(m[row], m[3 + row], m[6 + row]);
    }

    constexpr void SetColumn(int col, Vec3 v) noexcept {
        m[col * 3] = v.x;
        m[col * 3 + 1] = v.y;
        m[col * 3 + 2] = v.z;
    }

    constexpr Mat3 Transposed() const noexcept {
        Mat3 r;
        for (int c = 0; c < 3; ++c)
            for (int row = 0; row < 3; ++row)
                r.m[c * 3 + row] = m[row * 3 + c];
        return r;
    }

    /// Determinant computed in double precision before rounding back to float.
    inline float Determinant() const noexcept {
        const double a = m[0], b = m[1], c = m[2];
        const double d = m[3], e = m[4], f = m[5];
        const double g = m[6], h = m[7], i = m[8];
        const double det = a * (e * i - f * h) + b * (f * g - d * i) + c * (d * h - e * g);
        return static_cast<float>(det);
    }

    /// Cofactor-based inverse in double precision. Returns false for singular/non-finite input.
    inline bool TryInverse(Mat3& out) const noexcept {
        const double a = m[0], b = m[1], c = m[2];
        const double d = m[3], e = m[4], f = m[5];
        const double g = m[6], h = m[7], i = m[8];
        // Rows of the adjugate are c1 x c2, c2 x c0, c0 x c1 (the inverse is the adjugate transpose / det).
        const double r0x = e * i - f * h;
        const double r0y = f * g - d * i;
        const double r0z = d * h - e * g;
        const double r1x = h * c - i * b;
        const double r1y = i * a - g * c;
        const double r1z = g * b - h * a;
        const double r2x = b * f - c * e;
        const double r2y = c * d - a * f;
        const double r2z = a * e - b * d;
        const double det = a * r0x + b * r0y + c * r0z;
        if (det == 0.0 || !std::isfinite(det)) return false;
        const double invDet = 1.0 / det;
        Mat3 r;
        r.m[0] = static_cast<float>(r0x * invDet);
        r.m[1] = static_cast<float>(r1x * invDet);
        r.m[2] = static_cast<float>(r2x * invDet);
        r.m[3] = static_cast<float>(r0y * invDet);
        r.m[4] = static_cast<float>(r1y * invDet);
        r.m[5] = static_cast<float>(r2y * invDet);
        r.m[6] = static_cast<float>(r0z * invDet);
        r.m[7] = static_cast<float>(r1z * invDet);
        r.m[8] = static_cast<float>(r2z * invDet);
        out = r;
        return true;
    }

    inline Mat3 Inverse() const noexcept {
        Mat3 r;
        return TryInverse(r) ? r : Mat3::Zero();
    }

    static inline Mat3 RotationX(float radians) noexcept {
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        return FromRows(1.0f, 0.0f, 0.0f,
                        0.0f, c, -s,
                        0.0f, s, c);
    }

    static inline Mat3 RotationY(float radians) noexcept {
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        return FromRows(c, 0.0f, s,
                        0.0f, 1.0f, 0.0f,
                        -s, 0.0f, c);
    }

    static inline Mat3 RotationZ(float radians) noexcept {
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        return FromRows(c, -s, 0.0f,
                        s, c, 0.0f,
                        0.0f, 0.0f, 1.0f);
    }

    /// Right-handed rotation around an arbitrary axis (normalized internally).
    static inline Mat3 RotationAxis(Vec3 axis, float radians) noexcept {
        axis = axis.Normalized();
        if (axis.LengthSquared() == 0.0f) return Mat3::Identity();
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        const float t = 1.0f - c;
        const float x = axis.x, y = axis.y, z = axis.z;
        return FromRows(t * x * x + c,     t * x * y - s * z, t * x * z + s * y,
                        t * x * y + s * z, t * y * y + c,     t * y * z - s * x,
                        t * x * z - s * y, t * y * z + s * x, t * z * z + c);
    }

    static constexpr Mat3 Scale(const Vec3& s) noexcept {
        return FromRows(s.x, 0.0f, 0.0f,
                        0.0f, s.y, 0.0f,
                        0.0f, 0.0f, s.z);
    }

    static constexpr Mat3 Scale(float s) noexcept { return Scale(Vec3(s, s, s)); }

    /// 2D translation embedded in the xy plane of a 3x3 affine matrix.
    static constexpr Mat3 Translation(Vec2 t) noexcept {
        Mat3 r;
        r.m[6] = t.x;
        r.m[7] = t.y;
        return r;
    }

    static constexpr Mat3 Translation(float x, float y) noexcept { return Translation(Vec2(x, y)); }

    constexpr Vec3 operator*(const Vec3& v) const noexcept {
        return Vec3(m[0] * v.x + m[3] * v.y + m[6] * v.z,
                    m[1] * v.x + m[4] * v.y + m[7] * v.z,
                    m[2] * v.x + m[5] * v.y + m[8] * v.z);
    }

    constexpr Mat3 operator*(const Mat3& b) const noexcept {
        const float* a = m;
        const float* B = b.m;
        Mat3 r;
        for (int c = 0; c < 3; ++c) {
            const float b0 = B[c * 3];
            const float b1 = B[c * 3 + 1];
            const float b2 = B[c * 3 + 2];
            r.m[c * 3]     = a[0] * b0 + a[3] * b1 + a[6] * b2;
            r.m[c * 3 + 1] = a[1] * b0 + a[4] * b1 + a[7] * b2;
            r.m[c * 3 + 2] = a[2] * b0 + a[5] * b1 + a[8] * b2;
        }
        return r;
    }

    constexpr Mat3& operator*=(const Mat3& b) noexcept {
        *this = *this * b;
        return *this;
    }

    constexpr Mat3 operator*(float s) const noexcept {
        return FromColumns(Column(0) * s, Column(1) * s, Column(2) * s);
    }

    constexpr Mat3 operator+(const Mat3& b) const noexcept {
        return FromColumns(Column(0) + b.Column(0), Column(1) + b.Column(1), Column(2) + b.Column(2));
    }

    constexpr Mat3 operator-(const Mat3& b) const noexcept {
        return FromColumns(Column(0) - b.Column(0), Column(1) - b.Column(1), Column(2) - b.Column(2));
    }

    constexpr bool ApproxEquals(const Mat3& b, float epsilon = 1e-5f) const noexcept {
        for (int i = 0; i < 9; ++i)
            if (!ApproxEqual(m[i], b.m[i], epsilon)) return false;
        return true;
    }
};

constexpr bool operator==(const Mat3& a, const Mat3& b) noexcept {
    for (int i = 0; i < 9; ++i)
        if (a.m[i] != b.m[i]) return false;
    return true;
}
constexpr bool operator!=(const Mat3& a, const Mat3& b) noexcept { return !(a == b); }

constexpr Mat3 operator*(float s, const Mat3& a) noexcept { return a * s; }
constexpr Mat3 Transpose(const Mat3& a) noexcept { return a.Transposed(); }
inline float Determinant(const Mat3& a) noexcept { return a.Determinant(); }
inline Mat3 Inverse(const Mat3& a) noexcept { return a.Inverse(); }

static_assert(sizeof(Mat3) == 9 * sizeof(float), "Mat3 must be tightly packed");
static_assert(std::is_trivially_copyable_v<Mat3>, "Mat3 must be trivially copyable");

} // namespace Kit

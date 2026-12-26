/// @file Mat4.h
/// @brief 4x4 float matrix, column-major with column vectors (v' = M * v).
///
/// Default-constructed matrices are identity matrices. Multiplication A * B applies B first, then A.
/// Storage is m[col * 4 + row], directly compatible with OpenGL, Vulkan, D3D12 and Metal uploads.
///
/// Projection defaults are right-handed + zero-to-one depth (Vulkan/D3D12/Metal style):
///   Mat4::Perspective(fovY, aspect, near, far)
/// Pass Handedness::Left for DirectX-style +Z view space, or ClipDepth::NegativeOneToOne for OpenGL.
///
/// Determinants and inverses are evaluated in double precision and rounded once to float; this is
/// slower than a raw float cofactor expansion but avoids the cascading cancellation that makes naive
/// float inverses drift, especially for non-uniform scale and nested camera matrices.

#pragma once

#include "Mat3.h"
#include "Vec4.h"

#include <type_traits>

namespace Kit {

struct alignas(16) Mat4 {
    float m[16] = {1.0f, 0.0f, 0.0f, 0.0f,
                   0.0f, 1.0f, 0.0f, 0.0f,
                   0.0f, 0.0f, 1.0f, 0.0f,
                   0.0f, 0.0f, 0.0f, 1.0f};

    constexpr Mat4() noexcept = default;

    static constexpr Mat4 Identity() noexcept { return Mat4(); }

    static constexpr Mat4 Zero() noexcept {
        Mat4 r;
        for (int i = 0; i < 16; ++i) r.m[i] = 0.0f;
        return r;
    }

    /// Row-major arguments: r00..r03, r10..r13, r20..r23, r30..r33.
    static constexpr Mat4 FromRows(float r00, float r01, float r02, float r03,
                                   float r10, float r11, float r12, float r13,
                                   float r20, float r21, float r22, float r23,
                                   float r30, float r31, float r32, float r33) noexcept {
        Mat4 r;
        r.m[0] = r00; r.m[1] = r10; r.m[2] = r20; r.m[3] = r30;
        r.m[4] = r01; r.m[5] = r11; r.m[6] = r21; r.m[7] = r31;
        r.m[8] = r02; r.m[9] = r12; r.m[10] = r22; r.m[11] = r32;
        r.m[12] = r03; r.m[13] = r13; r.m[14] = r23; r.m[15] = r33;
        return r;
    }

    static constexpr Mat4 FromColumns(Vec4 c0, Vec4 c1, Vec4 c2, Vec4 c3) noexcept {
        Mat4 r;
        r.SetColumn(0, c0);
        r.SetColumn(1, c1);
        r.SetColumn(2, c2);
        r.SetColumn(3, c3);
        return r;
    }

    /// Copies a 3x3 linear basis into the upper-left corner; translation starts at zero.
    static constexpr Mat4 FromMat3(const Mat3& a) noexcept {
        Mat4 r;
        for (int c = 0; c < 3; ++c)
            for (int row = 0; row < 3; ++row)
                r.m[c * 4 + row] = a.m[c * 3 + row];
        return r;
    }

    constexpr Mat3 ToMat3() const noexcept {
        Mat3 r;
        for (int c = 0; c < 3; ++c)
            for (int row = 0; row < 3; ++row)
                r.m[c * 3 + row] = m[c * 4 + row];
        return r;
    }

    float* data() noexcept { return m; }
    const float* data() const noexcept { return m; }

    constexpr float& operator()(int row, int col) noexcept { return m[col * 4 + row]; }
    constexpr const float& operator()(int row, int col) const noexcept { return m[col * 4 + row]; }

    constexpr Vec4 Column(int col) const noexcept {
        return Vec4(m[col * 4], m[col * 4 + 1], m[col * 4 + 2], m[col * 4 + 3]);
    }

    constexpr Vec4 Row(int row) const noexcept {
        return Vec4(m[row], m[4 + row], m[8 + row], m[12 + row]);
    }

    constexpr void SetColumn(int col, Vec4 v) noexcept {
        m[col * 4] = v.x;
        m[col * 4 + 1] = v.y;
        m[col * 4 + 2] = v.z;
        m[col * 4 + 3] = v.w;
    }

    constexpr Vec3 Translation() const noexcept { return Vec3(m[12], m[13], m[14]); }

    constexpr void SetTranslation(Vec3 t) noexcept {
        m[12] = t.x;
        m[13] = t.y;
        m[14] = t.z;
    }

    constexpr Mat4 Transposed() const noexcept {
        Mat4 r;
        for (int c = 0; c < 4; ++c)
            for (int row = 0; row < 4; ++row)
                r.m[c * 4 + row] = m[row * 4 + c];
        return r;
    }

    /// Determinant evaluated in double precision.
    inline float Determinant() const noexcept {
        double a[4][4];
        ToDoubleRows(m, a);
        const double det = a[0][0] * Minor3(a, 0, 0) - a[0][1] * Minor3(a, 0, 1)
                         + a[0][2] * Minor3(a, 0, 2) - a[0][3] * Minor3(a, 0, 3);
        return static_cast<float>(det);
    }

    /// General 4x4 inverse via double-precision cofactors. Returns false for singular/non-finite input.
    inline bool TryInverse(Mat4& out) const noexcept {
        double a[4][4];
        ToDoubleRows(m, a);
        const double det = a[0][0] * Minor3(a, 0, 0) - a[0][1] * Minor3(a, 0, 1)
                         + a[0][2] * Minor3(a, 0, 2) - a[0][3] * Minor3(a, 0, 3);
        if (det == 0.0 || !std::isfinite(det)) return false;
        const double invDet = 1.0 / det;

        Mat4 r;
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                // inverse(row, col) = cofactor(col, row) / det
                const double minor = Minor3(a, col, row);
                const double value = ((row + col) & 1) ? -minor : minor;
                r.m[col * 4 + row] = static_cast<float>(value * invDet);
            }
        }
        out = r;
        return true;
    }

    inline Mat4 Inverse() const noexcept {
        Mat4 r;
        return TryInverse(r) ? r : Mat4::Zero();
    }

    /// Fast inverse for affine matrices whose last row is (0, 0, 0, 1).
    /// The upper-left 3x3 is inverted in double precision; translation is transformed exactly.
    inline bool TryInverseAffine(Mat4& out) const noexcept {
        Mat3 upper;
        for (int c = 0; c < 3; ++c)
            for (int row = 0; row < 3; ++row)
                upper.m[c * 3 + row] = m[c * 4 + row];

        Mat3 invUpper;
        if (!upper.TryInverse(invUpper)) return false;

        const Vec3 t(m[12], m[13], m[14]);
        const Vec3 invT = -(invUpper * t);
        Mat4 r = Mat4::Identity();
        for (int c = 0; c < 3; ++c)
            for (int row = 0; row < 3; ++row)
                r.m[c * 4 + row] = invUpper.m[c * 3 + row];
        r.m[12] = invT.x;
        r.m[13] = invT.y;
        r.m[14] = invT.z;
        out = r;
        return true;
    }

    inline Mat4 InverseAffine() const noexcept {
        Mat4 r;
        return TryInverseAffine(r) ? r : Mat4::Zero();
    }

    // ---- Transform factories -------------------------------------------------

    static constexpr Mat4 Translation(Vec3 t) noexcept {
        Mat4 r;
        r.m[12] = t.x;
        r.m[13] = t.y;
        r.m[14] = t.z;
        return r;
    }

    static constexpr Mat4 Translation(float x, float y, float z) noexcept {
        return Translation(Vec3(x, y, z));
    }

    static constexpr Mat4 Scale(const Vec3& s) noexcept {
        Mat4 r;
        r.m[0] = s.x;
        r.m[5] = s.y;
        r.m[10] = s.z;
        return r;
    }

    static constexpr Mat4 Scale(float x, float y, float z) noexcept { return Scale(Vec3(x, y, z)); }
    static constexpr Mat4 Scale(float s) noexcept { return Scale(Vec3(s, s, s)); }

    static inline Mat4 RotationX(float radians) noexcept {
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        return FromRows(1.0f, 0.0f, 0.0f, 0.0f,
                        0.0f, c, -s, 0.0f,
                        0.0f, s, c, 0.0f,
                        0.0f, 0.0f, 0.0f, 1.0f);
    }

    static inline Mat4 RotationY(float radians) noexcept {
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        return FromRows(c, 0.0f, s, 0.0f,
                        0.0f, 1.0f, 0.0f, 0.0f,
                        -s, 0.0f, c, 0.0f,
                        0.0f, 0.0f, 0.0f, 1.0f);
    }

    static inline Mat4 RotationZ(float radians) noexcept {
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        return FromRows(c, -s, 0.0f, 0.0f,
                        s, c, 0.0f, 0.0f,
                        0.0f, 0.0f, 1.0f, 0.0f,
                        0.0f, 0.0f, 0.0f, 1.0f);
    }

    /// Right-handed rotation around an arbitrary axis (normalized internally).
    static inline Mat4 RotationAxis(const Vec3& axis, float radians) noexcept {
        return FromMat3(Mat3::RotationAxis(axis, radians));
    }

    // ---- Camera / projection factories --------------------------------------

    /// Perspective projection. fovYRadians is the full vertical field of view.
    /// nearPlane and farPlane are positive distances in front of the camera; 0 < near < far.
    static inline Mat4 Perspective(float fovYRadians, float aspect, float nearPlane, float farPlane,
                                   Handedness handedness = Handedness::Right,
                                   ClipDepth depth = ClipDepth::ZeroToOne) noexcept {
        const float f = 1.0f / std::tan(fovYRadians * 0.5f);
        const float n = nearPlane;
        const float fa = farPlane;
        Mat4 r = Mat4::Zero();
        r.m[0] = f / aspect;
        r.m[5] = f;

        if (handedness == Handedness::Right) {
            r.m[11] = -1.0f;
            if (depth == ClipDepth::ZeroToOne) {
                r.m[10] = -fa / (fa - n);
                r.m[14] = -(fa * n) / (fa - n);
            } else {
                r.m[10] = -(fa + n) / (fa - n);
                r.m[14] = -(2.0f * fa * n) / (fa - n);
            }
        } else {
            r.m[11] = 1.0f;
            if (depth == ClipDepth::ZeroToOne) {
                r.m[10] = fa / (fa - n);
                r.m[14] = -(fa * n) / (fa - n);
            } else {
                r.m[10] = (fa + n) / (fa - n);
                r.m[14] = -(2.0f * fa * n) / (fa - n);
            }
        }
        return r;
    }

    /// Orthographic projection. nearPlane/farPlane are distances in front of the camera.
    static inline Mat4 Ortho(float left, float right, float bottom, float top,
                             float nearPlane, float farPlane,
                             Handedness handedness = Handedness::Right,
                             ClipDepth depth = ClipDepth::ZeroToOne) noexcept {
        Mat4 r = Mat4::Identity();
        const float n = nearPlane;
        const float fa = farPlane;
        const float zLow = (depth == ClipDepth::ZeroToOne) ? 0.0f : -1.0f;
        const float zHigh = 1.0f;

        r.m[0] = 2.0f / (right - left);
        r.m[5] = 2.0f / (top - bottom);
        r.m[12] = -(right + left) / (right - left);
        r.m[13] = -(top + bottom) / (top - bottom);

        if (handedness == Handedness::Right) {
            // Eye-space z = -near maps to zLow, z = -far maps to zHigh.
            r.m[10] = -(zHigh - zLow) / (fa - n);
            r.m[14] = zLow + r.m[10] * n;
        } else {
            // Eye-space z = +near maps to zLow, z = +far maps to zHigh.
            r.m[10] = (zHigh - zLow) / (fa - n);
            r.m[14] = zLow - r.m[10] * n;
        }
        return r;
    }

    /// View matrix looking from eye toward target. Right-handed cameras look down local -Z,
    /// left-handed cameras look down local +Z. Degenerate up vectors fall back to another axis.
    static inline Mat4 LookAt(const Vec3& eye, const Vec3& target, const Vec3& up,
                              Handedness handedness = Handedness::Right) noexcept {
        Vec3 forward = target - eye;
        if (forward.LengthSquared() == 0.0f) return Mat4::Identity();
        forward = forward.Normalized();

        Vec3 right, upAxis;
        if (handedness == Handedness::Right) {
            right = forward.Cross(up);
            if (right.LengthSquared() < 1e-12f) {
                const Vec3 alt = Abs(forward.y) < 0.999f ? Vec3::UnitY() : Vec3::UnitX();
                right = forward.Cross(alt);
            }
            right = right.Normalized();
            upAxis = right.Cross(forward).Normalized();
        } else {
            right = up.Cross(forward);
            if (right.LengthSquared() < 1e-12f) {
                const Vec3 alt = Abs(forward.y) < 0.999f ? Vec3::UnitY() : Vec3::UnitX();
                right = alt.Cross(forward);
            }
            right = right.Normalized();
            upAxis = forward.Cross(right).Normalized();
        }

        const float eyeRight = right.Dot(eye);
        const float eyeUp = upAxis.Dot(eye);
        const float eyeForward = forward.Dot(eye);

        Mat4 r = Mat4::Identity();
        r.m[0] = right.x;  r.m[4] = right.y;  r.m[8] = right.z;   r.m[12] = -eyeRight;
        r.m[1] = upAxis.x; r.m[5] = upAxis.y; r.m[9] = upAxis.z;  r.m[13] = -eyeUp;

        if (handedness == Handedness::Right) {
            r.m[2] = -forward.x; r.m[6] = -forward.y; r.m[10] = -forward.z; r.m[14] = eyeForward;
        } else {
            r.m[2] = forward.x;  r.m[6] = forward.y;  r.m[10] = forward.z;  r.m[14] = -eyeForward;
        }
        return r;
    }

    // ---- Transform application ----------------------------------------------

    /// Transforms a point with the full matrix and divides by w when w != 0.
    inline Vec3 TransformPoint(const Vec3& p) const noexcept {
        const float x = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12];
        const float y = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13];
        const float z = m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14];
        const float w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
        if (w != 0.0f && w != 1.0f) {
            const float invW = 1.0f / w;
            return Vec3(x * invW, y * invW, z * invW);
        }
        return Vec3(x, y, z);
    }

    /// Transforms an affine point without a homogeneous divide (last row must be 0, 0, 0, 1).
    inline Vec3 TransformPointAffine(const Vec3& p) const noexcept {
        return Vec3(m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12],
                    m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
                    m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]);
    }

    /// Transforms a direction (ignores translation).
    inline Vec3 TransformDirection(const Vec3& d) const noexcept {
        return Vec3(m[0] * d.x + m[4] * d.y + m[8] * d.z,
                    m[1] * d.x + m[5] * d.y + m[9] * d.z,
                    m[2] * d.x + m[6] * d.y + m[10] * d.z);
    }

    inline Vec4 operator*(const Vec4& v) const noexcept {
        return Vec4(m[0] * v.x + m[4] * v.y + m[8] * v.z + m[12] * v.w,
                    m[1] * v.x + m[5] * v.y + m[9] * v.z + m[13] * v.w,
                    m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14] * v.w,
                    m[3] * v.x + m[7] * v.y + m[11] * v.z + m[15] * v.w);
    }

    inline Mat4 operator*(const Mat4& b) const noexcept {
        const Vec4 a0 = Column(0);
        const Vec4 a1 = Column(1);
        const Vec4 a2 = Column(2);
        const Vec4 a3 = Column(3);
        Mat4 r;
        const Vec4 b0 = b.Column(0);
        r.SetColumn(0, a0 * b0.x + a1 * b0.y + a2 * b0.z + a3 * b0.w);
        const Vec4 b1 = b.Column(1);
        r.SetColumn(1, a0 * b1.x + a1 * b1.y + a2 * b1.z + a3 * b1.w);
        const Vec4 b2 = b.Column(2);
        r.SetColumn(2, a0 * b2.x + a1 * b2.y + a2 * b2.z + a3 * b2.w);
        const Vec4 b3 = b.Column(3);
        r.SetColumn(3, a0 * b3.x + a1 * b3.y + a2 * b3.z + a3 * b3.w);
        return r;
    }

    inline Mat4& operator*=(const Mat4& b) noexcept {
        *this = *this * b;
        return *this;
    }

    constexpr Mat4 operator*(float s) const noexcept {
        Mat4 r;
        for (int i = 0; i < 16; ++i) r.m[i] = m[i] * s;
        return r;
    }

    constexpr Mat4 operator+(const Mat4& b) const noexcept {
        Mat4 r;
        for (int i = 0; i < 16; ++i) r.m[i] = m[i] + b.m[i];
        return r;
    }

    constexpr Mat4 operator-(const Mat4& b) const noexcept {
        Mat4 r;
        for (int i = 0; i < 16; ++i) r.m[i] = m[i] - b.m[i];
        return r;
    }

    inline bool ApproxEquals(const Mat4& b, float epsilon = 1e-5f) const noexcept {
        for (int i = 0; i < 16; ++i)
            if (!ApproxEqual(m[i], b.m[i], epsilon)) return false;
        return true;
    }

private:
    static inline void ToDoubleRows(const float* src, double a[4][4]) noexcept {
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col)
                a[row][col] = static_cast<double>(src[col * 4 + row]);
    }

    static inline double Minor3(const double a[4][4], int skipRow, int skipCol) noexcept {
        int rows[3];
        int cols[3];
        int ri = 0;
        int ci = 0;
        for (int i = 0; i < 4; ++i) {
            if (i != skipRow) rows[ri++] = i;
            if (i != skipCol) cols[ci++] = i;
        }
        const double a00 = a[rows[0]][cols[0]];
        const double a01 = a[rows[0]][cols[1]];
        const double a02 = a[rows[0]][cols[2]];
        const double a10 = a[rows[1]][cols[0]];
        const double a11 = a[rows[1]][cols[1]];
        const double a12 = a[rows[1]][cols[2]];
        const double a20 = a[rows[2]][cols[0]];
        const double a21 = a[rows[2]][cols[1]];
        const double a22 = a[rows[2]][cols[2]];
        return a00 * (a11 * a22 - a12 * a21)
             - a01 * (a10 * a22 - a12 * a20)
             + a02 * (a10 * a21 - a11 * a20);
    }
};

constexpr Mat4 operator*(float s, const Mat4& a) noexcept { return a * s; }
constexpr Mat4 Transpose(const Mat4& a) noexcept { return a.Transposed(); }
inline float Determinant(const Mat4& a) noexcept { return a.Determinant(); }
inline Mat4 Inverse(const Mat4& a) noexcept { return a.Inverse(); }

static_assert(sizeof(Mat4) == 16 * sizeof(float), "Mat4 must be exactly 64 bytes");
static_assert(std::is_trivially_copyable_v<Mat4>, "Mat4 must be trivially copyable");

} // namespace Kit

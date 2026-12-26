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

#if !defined(ZEMATH_NO_SIMD) && (defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2))
#include <immintrin.h>
#define ZEMATH_SIMD_SSE2 1
#if defined(__AVX2__)
#define ZEMATH_SIMD_AVX2 1
#endif
#endif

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

    /// Determinant evaluated in double precision via shared 2x2 minors.
    inline float Determinant() const noexcept {
        const double a00 = m[0], a01 = m[4], a02 = m[8],  a03 = m[12];
        const double a10 = m[1], a11 = m[5], a12 = m[9],  a13 = m[13];
        const double a20 = m[2], a21 = m[6], a22 = m[10], a23 = m[14];
        const double a30 = m[3], a31 = m[7], a32 = m[11], a33 = m[15];

        const double s0 = a00 * a11 - a10 * a01;
        const double s1 = a00 * a12 - a10 * a02;
        const double s2 = a00 * a13 - a10 * a03;
        const double s3 = a01 * a12 - a11 * a02;
        const double s4 = a01 * a13 - a11 * a03;
        const double s5 = a02 * a13 - a12 * a03;

        const double c5 = a22 * a33 - a32 * a23;
        const double c4 = a21 * a33 - a31 * a23;
        const double c3 = a21 * a32 - a31 * a22;
        const double c2 = a20 * a33 - a30 * a23;
        const double c1 = a20 * a32 - a30 * a22;
        const double c0 = a20 * a31 - a30 * a21;

        const double det = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
        return static_cast<float>(det);
    }

    /// General 4x4 inverse via unrolled double-precision cofactors.
    /// Returns false for singular/non-finite input.
    inline bool TryInverse(Mat4& out) const noexcept {
#if defined(ZEMATH_SIMD_AVX2) && defined(__FMA__)
        // Convert the four columns to double, transpose into rows, then compute the 18 shared
        // 2x2 minors and the four adjugate columns entirely in 256-bit double vectors.
        const __m256d c0 = _mm256_cvtps_pd(_mm_loadu_ps(m + 0));
        const __m256d c1 = _mm256_cvtps_pd(_mm_loadu_ps(m + 4));
        const __m256d c2 = _mm256_cvtps_pd(_mm_loadu_ps(m + 8));
        const __m256d c3 = _mm256_cvtps_pd(_mm_loadu_ps(m + 12));
        const __m256d t0 = _mm256_unpacklo_pd(c0, c1);
        const __m256d t1 = _mm256_unpackhi_pd(c0, c1);
        const __m256d t2 = _mm256_unpacklo_pd(c2, c3);
        const __m256d t3 = _mm256_unpackhi_pd(c2, c3);
        const __m256d Row0 = _mm256_permute2f128_pd(t0, t2, 0x20);
        const __m256d Row1 = _mm256_permute2f128_pd(t1, t3, 0x20);
        const __m256d Row2 = _mm256_permute2f128_pd(t0, t2, 0x31);
        const __m256d Row3 = _mm256_permute2f128_pd(t1, t3, 0x31);

        const __m256d P5_0 = _mm256_permute4x64_pd(Row0, 0x5A);
        const __m256d P5_1 = _mm256_permute4x64_pd(Row1, 0x5A);
        const __m256d P5_2 = _mm256_permute4x64_pd(Row2, 0x5A);
        const __m256d P5_3 = _mm256_permute4x64_pd(Row3, 0x5A);
        const __m256d PB_0 = _mm256_permute4x64_pd(Row0, 0xBF);
        const __m256d PB_1 = _mm256_permute4x64_pd(Row1, 0xBF);
        const __m256d PB_2 = _mm256_permute4x64_pd(Row2, 0xBF);
        const __m256d PB_3 = _mm256_permute4x64_pd(Row3, 0xBF);

        const __m256d Fac0 = MakeFac(P5_2, PB_2, P5_3, PB_3);
        const __m256d Fac1 = MakeFac(P5_1, PB_1, P5_3, PB_3);
        const __m256d Fac2 = MakeFac(P5_1, PB_1, P5_2, PB_2);
        const __m256d Fac3 = MakeFac(P5_0, PB_0, P5_3, PB_3);
        const __m256d Fac4 = MakeFac(P5_0, PB_0, P5_2, PB_2);
        const __m256d Fac5 = MakeFac(P5_0, PB_0, P5_1, PB_1);

        const __m256d Vec0 = _mm256_permute4x64_pd(Row0, 0x01);
        const __m256d Vec1 = _mm256_permute4x64_pd(Row1, 0x01);
        const __m256d Vec2 = _mm256_permute4x64_pd(Row2, 0x01);
        const __m256d Vec3 = _mm256_permute4x64_pd(Row3, 0x01);

        const __m256d Inv0 = _mm256_fmadd_pd(Vec3, Fac2, _mm256_fnmadd_pd(Vec2, Fac1, _mm256_mul_pd(Vec1, Fac0)));
        const __m256d Inv1 = _mm256_fmadd_pd(Vec3, Fac4, _mm256_fnmadd_pd(Vec2, Fac3, _mm256_mul_pd(Vec0, Fac0)));
        const __m256d Inv2 = _mm256_fmadd_pd(Vec3, Fac5, _mm256_fnmadd_pd(Vec1, Fac3, _mm256_mul_pd(Vec0, Fac1)));
        const __m256d Inv3 = _mm256_fmsub_pd(Vec2, Fac5, _mm256_fmsub_pd(Vec1, Fac4, _mm256_mul_pd(Vec0, Fac2)));

        const double det = _mm256_cvtsd_f64(Row0) * _mm256_cvtsd_f64(Inv0)
                         - _mm256_cvtsd_f64(Row1) * _mm256_cvtsd_f64(Inv1)
                         + _mm256_cvtsd_f64(Row2) * _mm256_cvtsd_f64(Inv2)
                         - _mm256_cvtsd_f64(Row3) * _mm256_cvtsd_f64(Inv3);
        if (det == 0.0 || !std::isfinite(det)) return false;
        const __m256d invDet = _mm256_set1_pd(1.0 / det);
        const __m256d signA = _mm256_setr_pd(1.0, -1.0, 1.0, -1.0);
        const __m256d signB = _mm256_setr_pd(-1.0, 1.0, -1.0, 1.0);
        Mat4 r;
        _mm_storeu_ps(r.m + 0,  _mm256_cvtpd_ps(_mm256_mul_pd(Inv0, _mm256_mul_pd(signA, invDet))));
        _mm_storeu_ps(r.m + 4,  _mm256_cvtpd_ps(_mm256_mul_pd(Inv1, _mm256_mul_pd(signB, invDet))));
        _mm_storeu_ps(r.m + 8,  _mm256_cvtpd_ps(_mm256_mul_pd(Inv2, _mm256_mul_pd(signA, invDet))));
        _mm_storeu_ps(r.m + 12, _mm256_cvtpd_ps(_mm256_mul_pd(Inv3, _mm256_mul_pd(signB, invDet))));
        out = r;
        return true;
#else
        const double a00 = m[0], a01 = m[4], a02 = m[8],  a03 = m[12];
        const double a10 = m[1], a11 = m[5], a12 = m[9],  a13 = m[13];
        const double a20 = m[2], a21 = m[6], a22 = m[10], a23 = m[14];
        const double a30 = m[3], a31 = m[7], a32 = m[11], a33 = m[15];

        // 18 shared 2x2 minors (same cofactor structure as glm::inverse, but in double).
        const double Coef00 = a22 * a33 - a32 * a23;
        const double Coef02 = a21 * a33 - a31 * a23;
        const double Coef03 = a21 * a32 - a31 * a22;

        const double Coef04 = a12 * a33 - a32 * a13;
        const double Coef06 = a11 * a33 - a31 * a13;
        const double Coef07 = a11 * a32 - a31 * a12;

        const double Coef08 = a12 * a23 - a22 * a13;
        const double Coef10 = a11 * a23 - a21 * a13;
        const double Coef11 = a11 * a22 - a21 * a12;

        const double Coef12 = a02 * a33 - a32 * a03;
        const double Coef14 = a01 * a33 - a31 * a03;
        const double Coef15 = a01 * a32 - a31 * a02;

        const double Coef16 = a02 * a23 - a22 * a03;
        const double Coef18 = a01 * a23 - a21 * a03;
        const double Coef19 = a01 * a22 - a21 * a02;

        const double Coef20 = a02 * a13 - a12 * a03;
        const double Coef22 = a01 * a13 - a11 * a03;
        const double Coef23 = a01 * a12 - a11 * a02;

        const double Fac0[4] = {Coef00, Coef00, Coef02, Coef03};
        const double Fac1[4] = {Coef04, Coef04, Coef06, Coef07};
        const double Fac2[4] = {Coef08, Coef08, Coef10, Coef11};
        const double Fac3[4] = {Coef12, Coef12, Coef14, Coef15};
        const double Fac4[4] = {Coef16, Coef16, Coef18, Coef19};
        const double Fac5[4] = {Coef20, Coef20, Coef22, Coef23};

        const double Vec0[4] = {a01, a00, a00, a00};
        const double Vec1[4] = {a11, a10, a10, a10};
        const double Vec2[4] = {a21, a20, a20, a20};
        const double Vec3[4] = {a31, a30, a30, a30};

        double Inv0[4], Inv1[4], Inv2[4], Inv3[4];
        for (int k = 0; k < 4; ++k) {
            Inv0[k] = Vec1[k] * Fac0[k] - Vec2[k] * Fac1[k] + Vec3[k] * Fac2[k];
            Inv1[k] = Vec0[k] * Fac0[k] - Vec2[k] * Fac3[k] + Vec3[k] * Fac4[k];
            Inv2[k] = Vec0[k] * Fac1[k] - Vec1[k] * Fac3[k] + Vec3[k] * Fac5[k];
            Inv3[k] = Vec0[k] * Fac2[k] - Vec1[k] * Fac4[k] + Vec2[k] * Fac5[k];
        }

        // Row 0 of the signed adjugate dotted with column 0 of the original matrix is det(A).
        const double det = a00 * Inv0[0] - a10 * Inv1[0] + a20 * Inv2[0] - a30 * Inv3[0];
        if (det == 0.0 || !std::isfinite(det)) return false;
        const double invDet = 1.0 / det;

        Mat4 r;
        for (int k = 0; k < 4; ++k) {
            const double sign = (k & 1) ? -1.0 : 1.0;
            r.m[0 * 4 + k] = static_cast<float>(Inv0[k] * sign * invDet);
            r.m[1 * 4 + k] = static_cast<float>(-Inv1[k] * sign * invDet);
            r.m[2 * 4 + k] = static_cast<float>(Inv2[k] * sign * invDet);
            r.m[3 * 4 + k] = static_cast<float>(-Inv3[k] * sign * invDet);
        }
        out = r;
        return true;
#endif
    }

    inline Mat4 Inverse() const noexcept {
        Mat4 r;
        return TryInverse(r) ? r : Mat4::Zero();
    }

    /// Fast inverse for affine matrices whose last row is (0, 0, 0, 1).
    /// The upper-left 3x3 and the transformed translation are evaluated in double precision
    /// before rounding once, so large translations do not pass through an intermediate float.
    inline bool TryInverseAffine(Mat4& out) const noexcept {
        const double a00 = m[0], a01 = m[4], a02 = m[8];
        const double a10 = m[1], a11 = m[5], a12 = m[9];
        const double a20 = m[2], a21 = m[6], a22 = m[10];

        const double r0x = a11 * a22 - a12 * a21;
        const double r0y = a02 * a21 - a01 * a22;
        const double r0z = a01 * a12 - a02 * a11;
        const double r1x = a12 * a20 - a10 * a22;
        const double r1y = a00 * a22 - a02 * a20;
        const double r1z = a02 * a10 - a00 * a12;
        const double r2x = a10 * a21 - a11 * a20;
        const double r2y = a01 * a20 - a00 * a21;
        const double r2z = a00 * a11 - a01 * a10;

        const double det = a00 * r0x + a01 * r1x + a02 * r2x;
        if (det == 0.0 || !std::isfinite(det)) return false;
        const double invDet = 1.0 / det;

        const double tx = m[12], ty = m[13], tz = m[14];
        const double invTx = -(r0x * tx + r0y * ty + r0z * tz) * invDet;
        const double invTy = -(r1x * tx + r1y * ty + r1z * tz) * invDet;
        const double invTz = -(r2x * tx + r2y * ty + r2z * tz) * invDet;

        Mat4 r = Mat4::Identity();
        r.m[0] = static_cast<float>(r0x * invDet);
        r.m[1] = static_cast<float>(r1x * invDet);
        r.m[2] = static_cast<float>(r2x * invDet);
        r.m[4] = static_cast<float>(r0y * invDet);
        r.m[5] = static_cast<float>(r1y * invDet);
        r.m[6] = static_cast<float>(r2y * invDet);
        r.m[8] = static_cast<float>(r0z * invDet);
        r.m[9] = static_cast<float>(r1z * invDet);
        r.m[10] = static_cast<float>(r2z * invDet);
        r.m[12] = static_cast<float>(invTx);
        r.m[13] = static_cast<float>(invTy);
        r.m[14] = static_cast<float>(invTz);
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
        // Evaluate the projection ratios in double and round once; this is off the per-vertex
        // hot path and removes most of the float cancellation at large far/near ratios.
        const double f = 1.0 / std::tan(static_cast<double>(fovYRadians) * 0.5);
        const double n = nearPlane;
        const double fa = farPlane;
        const double invRange = 1.0 / (fa - n);
        Mat4 r = Mat4::Zero();
        r.m[0] = static_cast<float>(f / static_cast<double>(aspect));
        r.m[5] = static_cast<float>(f);

        if (handedness == Handedness::Right) {
            r.m[11] = -1.0f;
            if (depth == ClipDepth::ZeroToOne) {
                r.m[10] = static_cast<float>(-fa * invRange);
                r.m[14] = static_cast<float>(-(fa * n) * invRange);
            } else {
                r.m[10] = static_cast<float>(-(fa + n) * invRange);
                r.m[14] = static_cast<float>(-(2.0 * fa * n) * invRange);
            }
        } else {
            r.m[11] = 1.0f;
            if (depth == ClipDepth::ZeroToOne) {
                r.m[10] = static_cast<float>(fa * invRange);
                r.m[14] = static_cast<float>(-(fa * n) * invRange);
            } else {
                r.m[10] = static_cast<float>((fa + n) * invRange);
                r.m[14] = static_cast<float>(-(2.0 * fa * n) * invRange);
            }
        }
        return r;
    }

    /// Orthographic projection. nearPlane/farPlane are distances in front of the camera.
    static inline Mat4 Ortho(float left, float right, float bottom, float top,
                             float nearPlane, float farPlane,
                             Handedness handedness = Handedness::Right,
                             ClipDepth depth = ClipDepth::ZeroToOne) noexcept {
        const double l = left, rr = right, b = bottom, t = top;
        const double n = nearPlane, fa = farPlane;
        const double zLow = (depth == ClipDepth::ZeroToOne) ? 0.0 : -1.0;
        const double zHigh = 1.0;
        const double invW = 1.0 / (rr - l);
        const double invH = 1.0 / (t - b);
        const double invD = 1.0 / (fa - n);

        Mat4 r = Mat4::Identity();
        r.m[0] = static_cast<float>(2.0 * invW);
        r.m[5] = static_cast<float>(2.0 * invH);
        r.m[12] = static_cast<float>(-(rr + l) * invW);
        r.m[13] = static_cast<float>(-(t + b) * invH);

        if (handedness == Handedness::Right) {
            // Eye-space z = -near maps to zLow, z = -far maps to zHigh.
            const double m10 = -(zHigh - zLow) * invD;
            r.m[10] = static_cast<float>(m10);
            r.m[14] = static_cast<float>(zLow + m10 * n);
        } else {
            // Eye-space z = +near maps to zLow, z = +far maps to zHigh.
            const double m10 = (zHigh - zLow) * invD;
            r.m[10] = static_cast<float>(m10);
            r.m[14] = static_cast<float>(zLow - m10 * n);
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
        const Vec4 r = (*this) * Vec4(p, 1.0f);
        if (r.w != 0.0f && r.w != 1.0f) {
            const float invW = 1.0f / r.w;
            return Vec3(r.x * invW, r.y * invW, r.z * invW);
        }
        return Vec3(r.x, r.y, r.z);
    }

    /// Transforms an affine point without a homogeneous divide (last row must be 0, 0, 0, 1).
    inline Vec3 TransformPointAffine(const Vec3& p) const noexcept {
        return ((*this) * Vec4(p, 1.0f)).XYZ();
    }

    /// Transforms a direction (ignores translation).
    inline Vec3 TransformDirection(const Vec3& d) const noexcept {
        return ((*this) * Vec4(d, 0.0f)).XYZ();
    }

    inline Vec4 operator*(const Vec4& v) const noexcept {
#if defined(ZEMATH_SIMD_SSE2)
        return MulVec4Simd(m, v);
#else
        return Vec4(m[0] * v.x + m[4] * v.y + m[8] * v.z + m[12] * v.w,
                    m[1] * v.x + m[5] * v.y + m[9] * v.z + m[13] * v.w,
                    m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14] * v.w,
                    m[3] * v.x + m[7] * v.y + m[11] * v.z + m[15] * v.w);
#endif
    }

    inline Mat4 operator*(const Mat4& b) const noexcept {
#if defined(ZEMATH_SIMD_AVX2)
        return MulMat4Avx2(m, b.m);
#elif defined(ZEMATH_SIMD_SSE2)
        return MulMat4Sse(m, b.m);
#else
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
#endif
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
#if defined(ZEMATH_SIMD_AVX2) && defined(__FMA__)
    // Given u5=[u2,u2,u1,u1], ubf=[u3,u3,u3,u2] and the matching forms of v,
    // returns (m23, m23, m13, m12) for the row pair (u, v).
    static inline __m256d MakeFac(__m256d u5, __m256d ubf,
                                  __m256d v5, __m256d vbf) noexcept {
        return _mm256_fnmadd_pd(ubf, v5, _mm256_mul_pd(u5, vbf));
    }
#endif

#if defined(ZEMATH_SIMD_SSE2)
    static inline Vec4 MulVec4Simd(const float* mat, const Vec4& v) noexcept {
        const __m128 c0 = _mm_loadu_ps(mat + 0);
        const __m128 c1 = _mm_loadu_ps(mat + 4);
        const __m128 c2 = _mm_loadu_ps(mat + 8);
        const __m128 c3 = _mm_loadu_ps(mat + 12);
        const __m128 vv = _mm_loadu_ps(&v.x);
        const __m128 x = _mm_shuffle_ps(vv, vv, 0x00);
        const __m128 y = _mm_shuffle_ps(vv, vv, 0x55);
        const __m128 z = _mm_shuffle_ps(vv, vv, 0xAA);
        const __m128 w = _mm_shuffle_ps(vv, vv, 0xFF);
#if defined(__FMA__)
        const __m128 r = _mm_fmadd_ps(c3, w, _mm_fmadd_ps(c2, z, _mm_fmadd_ps(c1, y, _mm_mul_ps(c0, x))));
#else
        const __m128 r = _mm_add_ps(_mm_add_ps(_mm_mul_ps(c0, x), _mm_mul_ps(c1, y)),
                                    _mm_add_ps(_mm_mul_ps(c2, z), _mm_mul_ps(c3, w)));
#endif
        Vec4 out;
        _mm_storeu_ps(&out.x, r);
        return out;
    }

    static inline __m128 MulColumnSse(__m128 a0, __m128 a1, __m128 a2, __m128 a3,
                                      const float* bcol) noexcept {
        const __m128 bc = _mm_loadu_ps(bcol);
        const __m128 x = _mm_shuffle_ps(bc, bc, 0x00);
        const __m128 y = _mm_shuffle_ps(bc, bc, 0x55);
        const __m128 z = _mm_shuffle_ps(bc, bc, 0xAA);
        const __m128 w = _mm_shuffle_ps(bc, bc, 0xFF);
#if defined(__FMA__)
        return _mm_add_ps(_mm_fmadd_ps(a0, x, _mm_mul_ps(a1, y)),
                          _mm_fmadd_ps(a2, z, _mm_mul_ps(a3, w)));
#else
        return _mm_add_ps(_mm_add_ps(_mm_mul_ps(a0, x), _mm_mul_ps(a1, y)),
                          _mm_add_ps(_mm_mul_ps(a2, z), _mm_mul_ps(a3, w)));
#endif
    }

    static inline Mat4 MulMat4Sse(const float* a, const float* b) noexcept {
        const __m128 a0 = _mm_loadu_ps(a + 0);
        const __m128 a1 = _mm_loadu_ps(a + 4);
        const __m128 a2 = _mm_loadu_ps(a + 8);
        const __m128 a3 = _mm_loadu_ps(a + 12);
        Mat4 r;
        _mm_storeu_ps(r.m + 0,  MulColumnSse(a0, a1, a2, a3, b + 0));
        _mm_storeu_ps(r.m + 4,  MulColumnSse(a0, a1, a2, a3, b + 4));
        _mm_storeu_ps(r.m + 8,  MulColumnSse(a0, a1, a2, a3, b + 8));
        _mm_storeu_ps(r.m + 12, MulColumnSse(a0, a1, a2, a3, b + 12));
        return r;
    }

#if defined(ZEMATH_SIMD_AVX2)
    static inline __m256 MulColumnPairAvx2(__m256 a0, __m256 a1, __m256 a2, __m256 a3,
                                           const float* bcols) noexcept {
        const __m256 bc = _mm256_loadu_ps(bcols);
        const __m256 x = _mm256_permute_ps(bc, 0x00);
        const __m256 y = _mm256_permute_ps(bc, 0x55);
        const __m256 z = _mm256_permute_ps(bc, 0xAA);
        const __m256 w = _mm256_permute_ps(bc, 0xFF);
#if defined(__FMA__)
        return _mm256_add_ps(_mm256_fmadd_ps(a0, x, _mm256_mul_ps(a1, y)),
                             _mm256_fmadd_ps(a2, z, _mm256_mul_ps(a3, w)));
#else
        return _mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(a0, x), _mm256_mul_ps(a1, y)),
                             _mm256_add_ps(_mm256_mul_ps(a2, z), _mm256_mul_ps(a3, w)));
#endif
    }

    static inline Mat4 MulMat4Avx2(const float* a, const float* b) noexcept {
        const __m256 a0 = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(a + 0));
        const __m256 a1 = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(a + 4));
        const __m256 a2 = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(a + 8));
        const __m256 a3 = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(a + 12));
        Mat4 r;
        const __m256 c01 = MulColumnPairAvx2(a0, a1, a2, a3, b + 0);
        _mm_storeu_ps(r.m + 0, _mm256_castps256_ps128(c01));
        _mm_storeu_ps(r.m + 4, _mm256_extractf128_ps(c01, 1));
        const __m256 c23 = MulColumnPairAvx2(a0, a1, a2, a3, b + 8);
        _mm_storeu_ps(r.m + 8, _mm256_castps256_ps128(c23));
        _mm_storeu_ps(r.m + 12, _mm256_extractf128_ps(c23, 1));
        return r;
    }
#endif
#endif
};

constexpr bool operator==(const Mat4& a, const Mat4& b) noexcept {
    for (int i = 0; i < 16; ++i)
        if (a.m[i] != b.m[i]) return false;
    return true;
}
constexpr bool operator!=(const Mat4& a, const Mat4& b) noexcept { return !(a == b); }

constexpr Mat4 operator*(float s, const Mat4& a) noexcept { return a * s; }
constexpr Mat4 Transpose(const Mat4& a) noexcept { return a.Transposed(); }
inline float Determinant(const Mat4& a) noexcept { return a.Determinant(); }
inline Mat4 Inverse(const Mat4& a) noexcept { return a.Inverse(); }

static_assert(sizeof(Mat4) == 16 * sizeof(float), "Mat4 must be exactly 64 bytes");
static_assert(std::is_trivially_copyable_v<Mat4>, "Mat4 must be trivially copyable");

} // namespace Kit

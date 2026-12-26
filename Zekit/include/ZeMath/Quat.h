/// @file Quat.h
/// @brief Unit quaternion for 3D rotations.
///
/// Storage is (x, y, z, w) with w the scalar part; default construction is identity.
/// Convention: right-handed rotation, Hamilton product; (a * b).Rotate(v) == a.Rotate(b.Rotate(v)).
/// Factories and Normalized() return unit quaternions; Rotate() also tolerates non-unit input by
/// dividing by the squared norm, so drift never turns into scaling.

#pragma once

#include "Mat3.h"
#include "Mat4.h"
#include "Vec3.h"

#include <type_traits>

namespace Kit {

struct alignas(16) Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;

    constexpr Quat() noexcept = default;
    constexpr Quat(float x_, float y_, float z_, float w_) noexcept : x(x_), y(y_), z(z_), w(w_) {}

    static constexpr Quat Identity() noexcept { return Quat(0.0f, 0.0f, 0.0f, 1.0f); }
    static constexpr Quat Zero() noexcept { return Quat(0.0f, 0.0f, 0.0f, 0.0f); }

    /// Hamilton product. (a * b).Rotate(v) == a.Rotate(b.Rotate(v)).
    friend constexpr Quat operator*(const Quat& a, const Quat& b) noexcept {
        return Quat(a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                    a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                    a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
                    a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z);
    }

    friend constexpr Quat operator-(const Quat& q) noexcept {
        return Quat(-q.x, -q.y, -q.z, -q.w);
    }

    float& operator[](int i) noexcept { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
    const float& operator[](int i) const noexcept { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }

    constexpr float NormSquared() const noexcept { return x * x + y * y + z * z + w * w; }

    /// Robust norm; extreme magnitudes are rescaled before squaring.
    inline float Norm() const noexcept {
        const float n2 = NormSquared();
        if (n2 > 1e-30f && n2 < 1e30f) return std::sqrt(n2);
        const float m = Kit::Max(Kit::Max(Kit::Abs(x), Kit::Abs(y)),
                                 Kit::Max(Kit::Abs(z), Kit::Abs(w)));
        if (!(m > 0.0f)) return 0.0f;
        if (!Kit::IsFinite(m)) return m;
        const float sx = x / m;
        const float sy = y / m;
        const float sz = z / m;
        const float sw = w / m;
        return m * std::sqrt(sx * sx + sy * sy + sz * sz + sw * sw);
    }

    /// Unit quaternion; a zero or non-finite quaternion maps to identity rather than NaN.
    /// Extreme magnitudes are rescaled before squaring.
    inline Quat Normalized() const noexcept {
        const float n2 = NormSquared();
        if (n2 > 1e-30f && n2 < 1e30f) [[likely]] {
            const float invNorm = 1.0f / std::sqrt(n2);
            return Quat(x * invNorm, y * invNorm, z * invNorm, w * invNorm);
        }
        if (!Kit::IsFinite(x) || !Kit::IsFinite(y) || !Kit::IsFinite(z) || !Kit::IsFinite(w))
            return Quat::Identity();
        const float m = Kit::Max(Kit::Max(Kit::Abs(x), Kit::Abs(y)),
                                 Kit::Max(Kit::Abs(z), Kit::Abs(w)));
        if (!(m > 0.0f)) return Quat::Identity();
        const float sx = x / m;
        const float sy = y / m;
        const float sz = z / m;
        const float sw = w / m;
        const float invNorm = 1.0f / std::sqrt(sx * sx + sy * sy + sz * sz + sw * sw);
        return Quat(sx * invNorm, sy * invNorm, sz * invNorm, sw * invNorm);
    }

    inline bool Normalize() noexcept {
        const Quat n = Normalized();
        if (!(n.x != 0.0f || n.y != 0.0f || n.z != 0.0f || n.w != 0.0f)) return false;
        *this = n;
        return true;
    }

    constexpr Quat Conjugate() const noexcept { return Quat(-x, -y, -z, w); }

    /// General inverse; for unit quaternions this is the conjugate.
    inline Quat Inverse() const noexcept {
        const float n2 = NormSquared();
        if (n2 > 1e-30f && n2 < 1e30f) [[likely]] {
            const float inv = 1.0f / n2;
            return Quat(-x * inv, -y * inv, -z * inv, w * inv);
        }
        if (!Kit::IsFinite(x) || !Kit::IsFinite(y) || !Kit::IsFinite(z) || !Kit::IsFinite(w))
            return Quat::Identity();
        const float m = Kit::Max(Kit::Max(Kit::Abs(x), Kit::Abs(y)),
                                 Kit::Max(Kit::Abs(z), Kit::Abs(w)));
        if (!(m > 0.0f)) return Quat::Identity();
        const Quat qn = Normalized();
        const float invNorm = 1.0f / Norm();
        return Quat(-qn.x * invNorm, -qn.y * invNorm, -qn.z * invNorm, qn.w * invNorm);
    }

    constexpr float Dot(const Quat& q) const noexcept { return x * q.x + y * q.y + z * q.z + w * q.w; }

    // ---- Factories -----------------------------------------------------------

    /// Right-handed rotation by radians around axis (normalized internally).
    static inline Quat FromAxisAngle(Vec3 axis, float radians) noexcept {
        axis = axis.Normalized();
        if (axis.LengthSquared() == 0.0f) return Quat::Identity();
        const float half = radians * 0.5f;
        const float s = std::sin(half);
        return Quat(axis.x * s, axis.y * s, axis.z * s, std::cos(half));
    }

    /// Euler angles in radians: x = pitch (X), y = yaw (Y), z = roll (Z).
    /// Applies Z, then X, then Y: result = Ry(yaw) * Rx(pitch) * Rz(roll), matching Unity/DirectXMath.
    static inline Quat FromEuler(Vec3 eulerRadians) noexcept {
        // Half-angle evaluation in double keeps the quaternion accurate near the gimbal-lock band
        // where the inverse extraction has to divide by a small cos(pitch).
        const double hx = static_cast<double>(eulerRadians.x) * 0.5;
        const double hy = static_cast<double>(eulerRadians.y) * 0.5;
        const double hz = static_cast<double>(eulerRadians.z) * 0.5;
        const double cx = std::cos(hx), sx = std::sin(hx);
        const double cy = std::cos(hy), sy = std::sin(hy);
        const double cz = std::cos(hz), sz = std::sin(hz);
        return Quat(static_cast<float>(cy * sx * cz + sy * cx * sz),
                    static_cast<float>(sy * cx * cz - cy * sx * sz),
                    static_cast<float>(cy * cx * sz - sy * sx * cz),
                    static_cast<float>(cy * cx * cz + sy * sx * sz));
    }

    static inline Quat FromEuler(float pitchX, float yawY, float rollZ) noexcept {
        return FromEuler(Vec3(pitchX, yawY, rollZ));
    }

    /// Extracts Rotate angle from an orthonormal (or uniformly scaled) 3x3 matrix.
    /// Columns are normalized first, so uniform scale is ignored. Reflection matrices are not supported.
    static inline Quat FromMat3(const Mat3& m) noexcept {
        Vec3 c0 = m.Column(0);
        Vec3 c1 = m.Column(1);
        Vec3 c2 = m.Column(2);
        if (c0.LengthSquared() == 0.0f || c1.LengthSquared() == 0.0f || c2.LengthSquared() == 0.0f)
            return Quat::Identity();
        c0 = c0.Normalized();
        c1 = c1.Normalized();
        c2 = c2.Normalized();

        const float trace = c0.x + c1.y + c2.z;
        Quat q;
        if (trace > 0.0f) {
            const float s = std::sqrt(trace + 1.0f) * 2.0f;
            q.w = 0.25f * s;
            q.x = (c1.z - c2.y) / s;
            q.y = (c2.x - c0.z) / s;
            q.z = (c0.y - c1.x) / s;
        } else if (c0.x > c1.y && c0.x > c2.z) {
            const float s = std::sqrt(Max(0.0f, 1.0f + c0.x - c1.y - c2.z)) * 2.0f;
            q.w = (c1.z - c2.y) / s;
            q.x = 0.25f * s;
            q.y = (c1.x + c0.y) / s;
            q.z = (c2.x + c0.z) / s;
        } else if (c1.y > c2.z) {
            const float s = std::sqrt(Max(0.0f, 1.0f + c1.y - c0.x - c2.z)) * 2.0f;
            q.w = (c2.x - c0.z) / s;
            q.x = (c1.x + c0.y) / s;
            q.y = 0.25f * s;
            q.z = (c2.y + c1.z) / s;
        } else {
            const float s = std::sqrt(Max(0.0f, 1.0f + c2.z - c0.x - c1.y)) * 2.0f;
            q.w = (c0.y - c1.x) / s;
            q.x = (c2.x + c0.z) / s;
            q.y = (c2.y + c1.z) / s;
            q.z = 0.25f * s;
        }
        return q.Normalized();
    }

    static inline Quat FromMat4(const Mat4& m) noexcept { return FromMat3(m.ToMat3()); }

    /// Shortest rotation taking direction from onto direction to. Zero vectors produce identity.
    static inline Quat FromTwoVectors(Vec3 from, Vec3 to) noexcept {
        const Vec3 a = from.Normalized();
        const Vec3 b = to.Normalized();
        if (a.LengthSquared() == 0.0f || b.LengthSquared() == 0.0f) return Quat::Identity();
        const float d = a.Dot(b);
        if (d > 1.0f - 1e-6f) return Quat::Identity();
        if (d < -1.0f + 1e-6f) {
            Vec3 tangent, bitangent;
            a.OrthonormalBasis(tangent, bitangent);
            return Quat(tangent.x, tangent.y, tangent.z, 0.0f);
        }
        const Vec3 c = a.Cross(b);
        return Quat(c.x, c.y, c.z, 1.0f + d).Normalized();
    }

    /// Orientation whose local +Z points along forward and local +Y points along up.
    /// This is the conventional object forward axis; Mat4::LookAt uses the camera convention instead.
    static inline Quat LookRotation(Vec3 forward, Vec3 up) noexcept {
        const Vec3 f = forward.Normalized();
        if (f.LengthSquared() == 0.0f) return Quat::Identity();
        Vec3 r = up.Cross(f);
        if (r.LengthSquared() < 1e-12f) {
            const Vec3 alt = Abs(f.y) < 0.999f ? Vec3::UnitY() : Vec3::UnitX();
            r = alt.Cross(f);
        }
        r = r.Normalized();
        const Vec3 u = f.Cross(r).Normalized();
        return FromMat3(Mat3::FromColumns(r, u, f));
    }

    // ---- Conversion / application -------------------------------------------

    inline Mat3 ToMat3() const noexcept {
        const Quat q = Normalized();
        const float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
        const float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
        const float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
        return Mat3::FromRows(1.0f - 2.0f * (yy + zz), 2.0f * (xy - wz),        2.0f * (xz + wy),
                              2.0f * (xy + wz),        1.0f - 2.0f * (xx + zz), 2.0f * (yz - wx),
                              2.0f * (xz - wy),        2.0f * (yz + wx),        1.0f - 2.0f * (xx + yy));
    }

    inline Mat4 ToMat4() const noexcept { return Mat4::FromMat3(ToMat3()); }

    /// Rotates a vector. Unit quaternions take a branch-predicted fast path; non-unit input is
    /// normalized first so accumulated drift never turns into scaling or catastrophic cancellation.
    inline Vec3 Rotate(const Vec3& v) const noexcept {
        const float n2 = NormSquared();
        if (!(n2 > 0.0f)) return v;
        const Vec3 u(x, y, z);
        const Vec3 t = 2.0f * u.Cross(v);
        const Vec3 r = v + t * w + u.Cross(t);
        if (Abs(n2 - 1.0f) <= 1e-6f) [[likely]] return r;
        // Re-evaluate with the normalized quaternion on the uncommon non-unit path; recovering
        // from (r - v) / n2 would lose precision for strongly scaled quaternions.
        const float invNorm = 1.0f / std::sqrt(n2);
        const Vec3 nu = u * invNorm;
        const float nw = w * invNorm;
        const Vec3 nt = 2.0f * nu.Cross(v);
        return v + nt * nw + nu.Cross(nt);
    }

    Vec3 operator*(const Vec3& v) const noexcept { return Rotate(v); }

    /// Decomposes into shortest axis-angle representation: angle in [0, pi], axis unit length.
    /// Identity returns axis (1, 0, 0), angle 0.
    inline void ToAxisAngle(Vec3& axis, float& radians) const noexcept {
        Quat q = Normalized();
        if (q.w < 0.0f) q = -q;
        const float s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
        if (s < 1e-7f) {
            axis = Vec3::UnitX();
            radians = 0.0f;
            return;
        }
        axis = Vec3(q.x, q.y, q.z) / s;
        radians = 2.0f * std::atan2(s, q.w);
    }

    /// Euler angles matching FromEuler: returns (pitchX, yawY, rollZ) in radians.
    /// Pitch is in [-pi/2, pi/2]; at gimbal lock yaw is set to 0 and roll absorbs the combined angle.
    inline Vec3 ToEuler() const noexcept {
        // Evaluate the needed rotation-matrix entries directly from the quaternion in double.
        // Near gimbal lock the yaw/roll entries are scaled by cos(pitch); rounding them in float
        // first amplifies error by 1/cos(pitch) (about 1000x at pitch ~= 89.94 degrees).
        const double qx = x, qy = y, qz = z, qw = w;
        const double n2 = qx * qx + qy * qy + qz * qz + qw * qw;
        if (!(n2 > 0.0)) return Vec3::Zero();
        const double inv = 1.0 / std::sqrt(n2);
        const double xx = qx * inv, yy = qy * inv, zz = qz * inv, ww = qw * inv;

        const double r00 = 1.0 - 2.0 * (yy * yy + zz * zz);
        const double r01 = 2.0 * (xx * yy - ww * zz);
        const double r02 = 2.0 * (xx * zz + ww * yy);
        const double r10 = 2.0 * (xx * yy + ww * zz);
        const double r11 = 1.0 - 2.0 * (xx * xx + zz * zz);
        const double r12 = 2.0 * (yy * zz - ww * xx);
        const double r22 = 1.0 - 2.0 * (xx * xx + yy * yy);

        const double r12c = Clamp(r12, -1.0, 1.0);
        const double pitch = std::asin(-r12c);
        // Only fold into gimbal lock when cos(pitch) is below ~4.5e-5; a looser threshold
        // (e.g. 0.9999) would force yaw=0 for genuinely separable orientations.
        if (std::fabs(r12) < 0.999999999) {
            return Vec3(static_cast<float>(pitch),
                        static_cast<float>(std::atan2(r02, r22)),
                        static_cast<float>(std::atan2(r10, r11)));
        }
        return Vec3(static_cast<float>(pitch), 0.0f,
                    static_cast<float>(std::atan2(-r01, r00)));
    }

    /// Rotation angle between two orientations in [0, pi]. Stable near identity and at extreme magnitudes.
    inline float AngleBetween(const Quat& q) const noexcept {
        const float n1 = NormSquared();
        const float n2 = q.NormSquared();
        if (!(n1 > 0.0f) || !(n2 > 0.0f)) return 0.0f;
        const Quat qa = Normalized();
        const Quat qb = q.Normalized();
        // Relative rotation qa^-1 * qb. Using its vector/scalar parts avoids the 1 - d^2
        // cancellation that destroys small-angle accuracy when only the dot product is used.
        const float rx = qa.w * qb.x - qa.x * qb.w - qa.y * qb.z + qa.z * qb.y;
        const float ry = qa.w * qb.y + qa.x * qb.z - qa.y * qb.w - qa.z * qb.x;
        const float rz = qa.w * qb.z - qa.x * qb.y + qa.y * qb.x - qa.z * qb.w;
        const float rw = qa.w * qb.w + qa.x * qb.x + qa.y * qb.y + qa.z * qb.z;
        const float s = std::sqrt(rx * rx + ry * ry + rz * rz);
        return 2.0f * std::atan2(s, Abs(rw));
    }

    // ---- Interpolation -------------------------------------------------------

    /// Returns q unchanged when it is already unit within tolerance, otherwise a robust
    /// normalization. Avoids two square roots per Slerp/Nlerp call on the common path.
    static inline Quat NormalizedFast(const Quat& q) noexcept {
        const float n2 = q.NormSquared();
        if (n2 > 0.0f && Abs(n2 - 1.0f) <= 1e-6f) return q;
        return q.Normalized();
    }

    /// Shortest-arc normalized linear interpolation. t is clamped to [0, 1].
    static inline Quat Nlerp(const Quat& a, const Quat& b, float t) noexcept {
        t = Saturate(t);
        const Quat qa = NormalizedFast(a);
        Quat qb = NormalizedFast(b);
        if (qa.Dot(qb) < 0.0f) qb = Quat(-qb.x, -qb.y, -qb.z, -qb.w);
        const float x = qa.x + (qb.x - qa.x) * t;
        const float y = qa.y + (qb.y - qa.y) * t;
        const float z = qa.z + (qb.z - qa.z) * t;
        const float w = qa.w + (qb.w - qa.w) * t;
        const float n2 = x * x + y * y + z * z + w * w;
        if (!(n2 > 0.0f)) return Quat::Identity();
        const float inv = 1.0f / std::sqrt(n2);
        return Quat(x * inv, y * inv, z * inv, w * inv);
    }

    /// Shortest-arc spherical interpolation. t is clamped to [0, 1].
    static inline Quat Slerp(const Quat& a, const Quat& b, float t) noexcept {
        const Quat qa = NormalizedFast(a);
        Quat qb = NormalizedFast(b);
        if (t <= 0.0f) return qa;
        if (t >= 1.0f) return qb;

        float d = qa.Dot(qb);
        if (d < 0.0f) {
            qb = Quat(-qb.x, -qb.y, -qb.z, -qb.w);
            d = -d;
        }
        if (d > 0.9995f) {
            // Nearly parallel: normalized lerp. Reuse already-normalized inputs and normalize
            // the interpolated result exactly once.
            const float x = qa.x + (qb.x - qa.x) * t;
            const float y = qa.y + (qb.y - qa.y) * t;
            const float z = qa.z + (qb.z - qa.z) * t;
            const float w = qa.w + (qb.w - qa.w) * t;
            const float n2 = x * x + y * y + z * z + w * w;
            if (!(n2 > 0.0f)) return Quat::Identity();
            const float inv = 1.0f / std::sqrt(n2);
            return Quat(x * inv, y * inv, z * inv, w * inv);
        }
        const float theta = std::acos(Clamp(d, -1.0f, 1.0f));
        const float sinTheta = std::sqrt(Max(0.0f, 1.0f - d * d));
        const float tTheta = t * theta;
        const float wb = std::sin(tTheta) / sinTheta;
        const float wa = std::cos(tTheta) - d * wb;
        // For unit inputs this combination is unit length up to float rounding; the spherical
        // branch therefore avoids an extra square root.
        return Quat(qa.x * wa + qb.x * wb,
                    qa.y * wa + qb.y * wb,
                    qa.z * wa + qb.z * wb,
                    qa.w * wa + qb.w * wb);
    }

    inline bool ApproxEquals(const Quat& q, float epsilon = 1e-5f) const noexcept {
        const bool same = ApproxEqual(x, q.x, epsilon) && ApproxEqual(y, q.y, epsilon)
                       && ApproxEqual(z, q.z, epsilon) && ApproxEqual(w, q.w, epsilon);
        if (same) return true;
        return ApproxEqual(x, -q.x, epsilon) && ApproxEqual(y, -q.y, epsilon)
            && ApproxEqual(z, -q.z, epsilon) && ApproxEqual(w, -q.w, epsilon);
    }

    inline bool IsFinite() const noexcept {
        return Kit::IsFinite(x) && Kit::IsFinite(y) && Kit::IsFinite(z) && Kit::IsFinite(w);
    }
};

constexpr Quat operator+(const Quat& a, const Quat& b) noexcept {
    return Quat(a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w);
}
constexpr Quat operator-(const Quat& a, const Quat& b) noexcept {
    return Quat(a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w);
}

constexpr Quat operator*(const Quat& q, float s) noexcept { return Quat(q.x * s, q.y * s, q.z * s, q.w * s); }
constexpr Quat operator*(float s, const Quat& q) noexcept { return q * s; }
constexpr Quat operator/(const Quat& q, float s) noexcept { return Quat(q.x / s, q.y / s, q.z / s, q.w / s); }

constexpr bool operator==(const Quat& a, const Quat& b) noexcept {
    return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
}
constexpr bool operator!=(const Quat& a, const Quat& b) noexcept { return !(a == b); }

inline Quat Slerp(const Quat& a, const Quat& b, float t) noexcept { return Quat::Slerp(a, b, t); }
inline Quat Nlerp(const Quat& a, const Quat& b, float t) noexcept { return Quat::Nlerp(a, b, t); }
inline Mat3 ToMat3(const Quat& q) noexcept { return q.ToMat3(); }
inline Mat4 ToMat4(const Quat& q) noexcept { return q.ToMat4(); }

static_assert(sizeof(Quat) == 4 * sizeof(float), "Quat must be exactly 16 bytes");
static_assert(std::is_trivially_copyable_v<Quat>, "Quat must be trivially copyable");

} // namespace Kit

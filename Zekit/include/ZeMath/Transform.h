/// @file Transform.h
/// @brief Convenience TRS transforms for 2D and 3D objects.
///
/// Both transforms use a single uniform scale so that composition and inversion stay exactly
/// representable as a TRS triple. Use Mat3/Mat4 directly when non-uniform scale, shear or
/// skew is required.

#pragma once

#include "Mat3.h"
#include "Mat4.h"
#include "Quat.h"
#include "Vec2.h"
#include "Vec3.h"

namespace Kit {

/// p' = rotation * (scale * p) + position, with a scalar uniform scale.
struct Transform2D {
    Vec2 position{};
    float rotation = 0.0f;
    float scale = 1.0f;

    constexpr Transform2D() noexcept = default;
    constexpr Transform2D(Vec2 position_, float rotation_, float scale_ = 1.0f) noexcept
        : position(position_), rotation(rotation_), scale(scale_) {}

    static constexpr Transform2D FromTRS(Vec2 position, float rotation, float scale = 1.0f) noexcept {
        return Transform2D(position, rotation, scale);
    }

    inline Mat3 ToMat3() const noexcept {
        return Mat3::Translation(position) * Mat3::RotationZ(rotation) * Mat3::Scale(Vec3(scale, scale, 1.0f));
    }

    inline Vec2 TransformPoint(Vec2 p) const noexcept {
        return (p * scale).Rotated(rotation) + position;
    }

    inline Vec2 TransformDirection(Vec2 d) const noexcept {
        return (d * scale).Rotated(rotation);
    }

    /// Exact inverse for non-zero scale; a zero scale yields identity.
    inline Transform2D Inverse() const noexcept {
        if (scale == 0.0f) return Transform2D();
        const float invScale = 1.0f / scale;
        const float invRotation = -rotation;
        const Vec2 invPosition = -(position.Rotated(invRotation) * invScale);
        return Transform2D(invPosition, invRotation, invScale);
    }

    /// Composition: (a * b) applies b first, then a. Matches Mat3 multiplication order.
    inline Transform2D operator*(const Transform2D& b) const noexcept {
        return Transform2D(TransformPoint(b.position), rotation + b.rotation, scale * b.scale);
    }

    inline bool ApproxEquals(const Transform2D& b, float epsilon = 1e-5f) const noexcept {
        return position.ApproxEquals(b.position, epsilon)
            && ApproxEqual(rotation, b.rotation, epsilon)
            && ApproxEqual(scale, b.scale, epsilon);
    }
};

/// p' = rotation * (scale * p) + position, with a scalar uniform scale.
/// rotation is expected to be unit length; factories/composition and Normalized() maintain that.
struct Transform3D {
    Vec3 position{};
    Quat rotation{};
    float scale = 1.0f;

    constexpr Transform3D() noexcept = default;
    constexpr Transform3D(Vec3 position_, Quat rotation_, float scale_ = 1.0f) noexcept
        : position(position_), rotation(rotation_), scale(scale_) {}

    static constexpr Transform3D FromTRS(Vec3 position, Quat rotation, float scale = 1.0f) noexcept {
        return Transform3D(position, rotation, scale);
    }

    inline Mat4 ToMat4() const noexcept {
        return Mat4::Translation(position) * rotation.ToMat4() * Mat4::Scale(scale);
    }

    inline Vec3 TransformPoint(const Vec3& p) const noexcept {
        return rotation.Rotate(p * scale) + position;
    }

    inline Vec3 TransformDirection(const Vec3& d) const noexcept {
        return rotation.Rotate(d * scale);
    }

    /// Exact inverse for non-zero scale; a zero scale yields identity.
    inline Transform3D Inverse() const noexcept {
        if (scale == 0.0f) return Transform3D();
        const float invScale = 1.0f / scale;
        const Quat invRotation = rotation.Inverse();
        const Vec3 invPosition = -(invRotation.Rotate(position) * invScale);
        return Transform3D(invPosition, invRotation, invScale);
    }

    /// Composition: (a * b) applies b first, then a. Matches Mat4 multiplication order.
    inline Transform3D operator*(const Transform3D& b) const noexcept {
        return Transform3D(TransformPoint(b.position),
                           (rotation * b.rotation).Normalized(),
                           scale * b.scale);
    }

    inline bool ApproxEquals(const Transform3D& b, float epsilon = 1e-5f) const noexcept {
        return position.ApproxEquals(b.position, epsilon)
            && rotation.ApproxEquals(b.rotation, epsilon)
            && ApproxEqual(scale, b.scale, epsilon);
    }
};

} // namespace Kit

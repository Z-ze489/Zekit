/// @file Scalar.h
/// @brief Scalar constants, clamping/interpolation helpers and handedness/depth enums shared by ZeMath.
///
/// All angles in ZeMath are radians unless a name explicitly says Degrees. The helpers are header-only
/// and constexpr wherever the standard library allows it, so they can be used in constant expressions.

#pragma once

#include <cmath>
#include <limits>

namespace Kit {

inline constexpr float kPi          = 3.14159265358979323846f;
inline constexpr float kTwoPi       = 6.28318530717958647692f;
inline constexpr float kHalfPi      = 1.57079632679489661923f;
inline constexpr float kQuarterPi   = 0.78539816339744830962f;
inline constexpr float kInvPi       = 0.31830988618379067154f;
inline constexpr float kDegToRad    = kPi / 180.0f;
inline constexpr float kRadToDeg    = 180.0f / kPi;
inline constexpr float kEpsilon     = std::numeric_limits<float>::epsilon();
inline constexpr float kGoldenRatio = 1.61803398874989484820f;

/// Coordinate handedness used by projection and view matrices.
/// Right: camera looks down -Z (OpenGL / Godot convention). Left: camera looks down +Z (DirectX convention).
enum class Handedness {
    Right,
    Left,
};

/// Clip-space depth range produced by projection matrices.
/// NegativeOneToOne: OpenGL / WebGL. ZeroToOne: Vulkan / D3D12 / Metal.
enum class ClipDepth {
    NegativeOneToOne,
    ZeroToOne,
};

template <typename T>
constexpr T Min(T a, T b) noexcept {
    return a < b ? a : b;
}

template <typename T>
constexpr T Max(T a, T b) noexcept {
    return a > b ? a : b;
}

template <typename T>
constexpr T Clamp(T v, T lo, T hi) noexcept {
    return v < lo ? lo : (v > hi ? hi : v);
}

constexpr float Saturate(float v) noexcept {
    return Clamp(v, 0.0f, 1.0f);
}

constexpr float Abs(float v) noexcept {
    return v < 0.0f ? -v : v;
}

constexpr float Sign(float v) noexcept {
    return v > 0.0f ? 1.0f : (v < 0.0f ? -1.0f : 0.0f);
}

constexpr float Lerp(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}

constexpr float LerpClamped(float a, float b, float t) noexcept {
    return Lerp(a, b, Saturate(t));
}

/// Inverse of Lerp. Returns 0 when the interval has zero width.
constexpr float InverseLerp(float a, float b, float v) noexcept {
    return a == b ? 0.0f : (v - a) / (b - a);
}

constexpr float Remap(float v, float inMin, float inMax, float outMin, float outMax) noexcept {
    return Lerp(outMin, outMax, InverseLerp(inMin, inMax, v));
}

/// Hermite smoothstep; clamps x to [edge0, edge1] and returns 0..1.
inline float SmoothStep(float edge0, float edge1, float x) noexcept {
    if (edge0 == edge1) return x < edge0 ? 0.0f : 1.0f;
    const float t = Saturate((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

/// Quintic smoothstep (zero first and second derivatives at both ends).
inline float SmootherStep(float edge0, float edge1, float x) noexcept {
    if (edge0 == edge1) return x < edge0 ? 0.0f : 1.0f;
    const float t = Saturate((x - edge0) / (edge1 - edge0));
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

/// Tolerance comparison with a relative term, so large magnitudes do not require a larger epsilon argument.
constexpr bool ApproxEqual(float a, float b, float epsilon = 1e-5f) noexcept {
    const float diff = Abs(a - b);
    const float scale = Max(1.0f, Max(Abs(a), Abs(b)));
    return diff <= epsilon * scale;
}

constexpr bool ApproxZero(float v, float epsilon = 1e-5f) noexcept {
    return Abs(v) <= epsilon;
}

inline bool IsFinite(float v) noexcept {
    return std::isfinite(v);
}

inline bool IsNaN(float v) noexcept {
    return std::isnan(v);
}

constexpr float DegToRad(float degrees) noexcept {
    return degrees * kDegToRad;
}

constexpr float RadToDeg(float radians) noexcept {
    return radians * kRadToDeg;
}

inline float Frac(float v) noexcept {
    return v - std::floor(v);
}

/// Wraps value into [minValue, maxValue). The range must be positive.
inline float Wrap(float value, float minValue, float maxValue) noexcept {
    const float range = maxValue - minValue;
    if (!(range > 0.0f)) return minValue;
    float r = std::fmod(value - minValue, range);
    if (r < 0.0f) r += range;
    // fmod can round up to range for tiny negative inputs.
    if (r >= range) r -= range;
    return r + minValue;
}

inline float Wrap01(float value) noexcept {
    return Wrap(value, 0.0f, 1.0f);
}

/// Triangle wave in [0, length].
inline float PingPong(float t, float length) noexcept {
    if (!(length > 0.0f)) return 0.0f;
    const float w = Wrap(t, 0.0f, 2.0f * length);
    return w <= length ? w : 2.0f * length - w;
}

/// Moves current toward target by at most maxDelta; never overshoots.
constexpr float MoveTowards(float current, float target, float maxDelta) noexcept {
    const float delta = target - current;
    if (Abs(delta) <= maxDelta) return target;
    return current + Sign(delta) * maxDelta;
}

/// Shortest signed angle from current to target in (-pi, pi].
inline float DeltaAngle(float current, float target) noexcept {
    return std::remainder(target - current, kTwoPi);
}

inline float MoveTowardsAngle(float current, float target, float maxDelta) noexcept {
    const float delta = DeltaAngle(current, target);
    if (Abs(delta) <= maxDelta) return target;
    return current + Sign(delta) * maxDelta;
}

} // namespace Kit

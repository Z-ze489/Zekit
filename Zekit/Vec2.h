#pragma once
// Vec2.h - 2D vector
#include <cmath>

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}
    explicit constexpr Vec2(float s) : x(s), y(s) {}

    float&       operator[](int i)       { return i == 0 ? x : y; }
    const float& operator[](int i) const { return i == 0 ? x : y; }

    Vec2& operator+=(Vec2 v) { x += v.x; y += v.y; return *this; }
    Vec2& operator-=(Vec2 v) { x -= v.x; y -= v.y; return *this; }
    Vec2& operator*=(float s) { x *= s; y *= s; return *this; }
    Vec2& operator/=(float s) { x /= s; y /= s; return *this; }

    Vec2 operator-() const { return Vec2(-x, -y); }
};

inline Vec2 operator+(Vec2 a, Vec2 b) { return Vec2(a.x + b.x, a.y + b.y); }
inline Vec2 operator-(Vec2 a, Vec2 b) { return Vec2(a.x - b.x, a.y - b.y); }
inline Vec2 operator*(Vec2 v, float s) { return Vec2(v.x * s, v.y * s); }
inline Vec2 operator*(float s, Vec2 v) { return Vec2(v.x * s, v.y * s); }
inline Vec2 operator/(Vec2 v, float s) { return Vec2(v.x / s, v.y / s); }

inline bool operator==(Vec2 a, Vec2 b) { return a.x == b.x && a.y == b.y; }
inline bool operator!=(Vec2 a, Vec2 b) { return !(a == b); }

inline float dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
inline float length(Vec2 v) { return std::sqrt(dot(v, v)); }
inline Vec2 normalize(Vec2 v) {
    const float len = length(v);
    return len > 0.0f ? v / len : Vec2(0.0f, 0.0f);
}
inline Vec2 mix(Vec2 a, Vec2 b, float t) { return a + (b - a) * t; }

// Rotate 90 degrees counter-clockwise
inline Vec2 perpendicular(Vec2 v) { return Vec2(-v.y, v.x); }

// 2D cross product
inline float cross2(Vec2 u, Vec2 v) { return u.x * v.y - u.y * v.x; }
inline float cross2(Vec2 o, Vec2 a, Vec2 b) { return cross2(a - o, b - o); }

constexpr float PI = 3.14159265358979323846f;

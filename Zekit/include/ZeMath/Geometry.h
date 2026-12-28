/// @file Geometry.h
/// @brief 2D/3D collision and culling primitives: circles, rects, spheres, AABBs, planes, rays, frustum.
///
/// Every intersection routine is allocation-free and returns a simple bool/classification. Distances
/// are in world units; ray direction is not required to be unit length for t parameterization, but
/// normalized directions make t a distance and are recommended for gameplay queries.
///
/// Touching boundaries count as intersecting (closed shapes). Ray queries only report hits with t >= 0.

#pragma once

#include "Mat4.h"
#include "Vec2.h"
#include "Vec3.h"

#include <cmath>
#include <limits>
#include <type_traits>

namespace Kit {

// ============================================================================
//  2D primitives
// ============================================================================

struct Rect;
struct AABB;
struct Ray;

struct Circle {
    Vec2 center{};
    float radius = 0.0f;

    constexpr Circle() noexcept = default;
    constexpr Circle(Vec2 center_, float radius_) noexcept : center(center_), radius(radius_) {}

    constexpr bool Contains(Vec2 p) const noexcept {
        return (p - center).LengthSquared() <= radius * radius;
    }

    /// Closest point of the solid disc: the point itself inside, nearest surface point outside.
    inline Vec2 ClosestPoint(Vec2 p) const noexcept {
        const Vec2 d = p - center;
        const float d2 = d.LengthSquared();
        if (d2 <= radius * radius) return p;
        if (d2 == 0.0f) return center + Vec2(radius, 0.0f);
        return center + d * (radius / std::sqrt(d2));
    }

    constexpr bool Intersects(const Circle& other) const noexcept {
        const float r = radius + other.radius;
        return (other.center - center).LengthSquared() <= r * r;
    }

    inline bool Intersects(const Rect& rect) const noexcept;
};

struct Rect {
    Vec2 min{};
    Vec2 max{};

    constexpr Rect() noexcept = default;
    constexpr Rect(Vec2 min_, Vec2 max_) noexcept : min(min_), max(max_) {}

    static constexpr Rect FromXYWH(float x, float y, float w, float h) noexcept {
        return Rect(Vec2(x, y), Vec2(x + w, y + h)).Normalized();
    }

    static constexpr Rect FromCenterSize(Vec2 center, Vec2 size) noexcept {
        const Vec2 half = size * 0.5f;
        return Rect(center - half, center + half).Normalized();
    }

    constexpr Rect Normalized() const noexcept {
        return Rect(Vec2(min.x < max.x ? min.x : max.x, min.y < max.y ? min.y : max.y),
                    Vec2(min.x > max.x ? min.x : max.x, min.y > max.y ? min.y : max.y));
    }

    constexpr bool IsValid() const noexcept { return min.x <= max.x && min.y <= max.y; }
    constexpr Vec2 Size() const noexcept { return max - min; }
    constexpr Vec2 Center() const noexcept { return (min + max) * 0.5f; }
    constexpr float Width() const noexcept { return max.x - min.x; }
    constexpr float Height() const noexcept { return max.y - min.y; }
    constexpr float Area() const noexcept { return Width() * Height(); }

    constexpr bool Contains(Vec2 p) const noexcept {
        return p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y;
    }

    constexpr bool Contains(const Rect& o) const noexcept {
        return o.min.x >= min.x && o.max.x <= max.x && o.min.y >= min.y && o.max.y <= max.y;
    }

    constexpr bool Intersects(const Rect& o) const noexcept {
        if (!IsValid() || !o.IsValid()) return false;
        return min.x <= o.max.x && max.x >= o.min.x && min.y <= o.max.y && max.y >= o.min.y;
    }

    inline bool Intersects(const Circle& c) const noexcept {
        if (!IsValid()) return false;
        return (c.center - ClosestPoint(c.center)).LengthSquared() <= c.radius * c.radius;
    }

    constexpr bool TryIntersection(const Rect& o, Rect& out) const noexcept {
        if (!Intersects(o)) return false;
        out = Rect(Vec2(min.x > o.min.x ? min.x : o.min.x, min.y > o.min.y ? min.y : o.min.y),
                   Vec2(max.x < o.max.x ? max.x : o.max.x, max.y < o.max.y ? max.y : o.max.y));
        return true;
    }

    constexpr Vec2 ClosestPoint(Vec2 p) const noexcept {
        return Vec2(Clamp(p.x, min.x, max.x), Clamp(p.y, min.y, max.y));
    }

    constexpr Rect Expanded(float amount) const noexcept {
        return Rect(min - Vec2(amount, amount), max + Vec2(amount, amount));
    }

    constexpr Rect Expanded(Vec2 amount) const noexcept {
        return Rect(min - amount, max + amount);
    }

    constexpr Rect Union(const Rect& o) const noexcept {
        return Rect(Vec2(min.x < o.min.x ? min.x : o.min.x, min.y < o.min.y ? min.y : o.min.y),
                    Vec2(max.x > o.max.x ? max.x : o.max.x, max.y > o.max.y ? max.y : o.max.y));
    }

    constexpr Rect Translated(Vec2 offset) const noexcept {
        return Rect(min + offset, max + offset);
    }

    constexpr bool ApproxEquals(const Rect& o, float epsilon = 1e-5f) const noexcept {
        return min.ApproxEquals(o.min, epsilon) && max.ApproxEquals(o.max, epsilon);
    }
};

inline bool Circle::Intersects(const Rect& rect) const noexcept {
    return rect.Intersects(*this);
}

/// 2D segment intersection. Touching endpoints and collinear overlaps count as intersections.
/// Writes the first point of the overlap (or the crossing point) to intersection when non-null.
inline bool IntersectSegments(Vec2 a, Vec2 b, Vec2 c, Vec2 d, Vec2* intersection = nullptr) noexcept {
    const double rx = static_cast<double>(b.x) - a.x;
    const double ry = static_cast<double>(b.y) - a.y;
    const double sx = static_cast<double>(d.x) - c.x;
    const double sy = static_cast<double>(d.y) - c.y;
    const double rLen2 = rx * rx + ry * ry;
    const double sLen2 = sx * sx + sy * sy;

    auto pointOnSegment = [](Vec2 p, Vec2 s0, Vec2 s1) noexcept -> bool {
        const double vx = static_cast<double>(s1.x) - s0.x;
        const double vy = static_cast<double>(s1.y) - s0.y;
        const double len2 = vx * vx + vy * vy;
        const double wx = static_cast<double>(p.x) - s0.x;
        const double wy = static_cast<double>(p.y) - s0.y;
        if (len2 == 0.0) return wx == 0.0 && wy == 0.0;
        const double t = (wx * vx + wy * vy) / len2;
        if (t < 0.0 || t > 1.0) return false;
        const double px = wx - vx * t;
        const double py = wy - vy * t;
        return px * px + py * py <= 1e-12;
    };

    if (rLen2 == 0.0) {
        if (pointOnSegment(a, c, d)) {
            if (intersection) *intersection = a;
            return true;
        }
        return false;
    }
    if (sLen2 == 0.0) {
        if (pointOnSegment(c, a, b)) {
            if (intersection) *intersection = c;
            return true;
        }
        return false;
    }

    const double qpx = static_cast<double>(c.x) - a.x;
    const double qpy = static_cast<double>(c.y) - a.y;
    const double denom = rx * sy - ry * sx;
    const double scale = std::sqrt(rLen2 * sLen2);

    if (std::abs(denom) <= 1e-12 * scale) {
        // Parallel: only an intersection when collinear. The tolerance is measured against the
        // geometric scale of the segments (geometric mean of |r| and |s|), never against the
        // absolute coordinate magnitude: two 1e7-long, 1-unit-apart horizontal segments at
        // x = 1e8 are still parallel and non-collinear.
        const double crossQP = qpx * ry - qpy * rx;
        const double dist = std::abs(crossQP) / std::sqrt(rLen2);
        if (dist > 1e-12 * std::sqrt(scale)) return false;
        const double t0 = (qpx * rx + qpy * ry) / rLen2;
        const double t1 = ((static_cast<double>(d.x) - a.x) * rx + (static_cast<double>(d.y) - a.y) * ry) / rLen2;
        const double lo = Max(0.0, t0 < t1 ? t0 : t1);
        const double hi = Min(1.0, t0 < t1 ? t1 : t0);
        if (lo > hi + 1e-12) return false;
        if (intersection) {
            const double t = Clamp(lo, 0.0, 1.0);
            *intersection = Vec2(static_cast<float>(a.x + rx * t), static_cast<float>(a.y + ry * t));
        }
        return true;
    }

    const double t = (qpx * sy - qpy * sx) / denom;
    const double u = (qpx * ry - qpy * rx) / denom;
    constexpr double kParamEps = 1e-6;
    if (t < -kParamEps || t > 1.0 + kParamEps || u < -kParamEps || u > 1.0 + kParamEps) return false;
    if (intersection) {
        const double tc = Clamp(t, 0.0, 1.0);
        *intersection = Vec2(static_cast<float>(a.x + rx * tc), static_cast<float>(a.y + ry * tc));
    }
    return true;
}

// ============================================================================
//  3D primitives
// ============================================================================

struct Sphere {
    Vec3 center{};
    float radius = 0.0f;

    constexpr Sphere() noexcept = default;
    constexpr Sphere(Vec3 center_, float radius_) noexcept : center(center_), radius(radius_) {}

    constexpr bool Contains(const Vec3& p) const noexcept {
        return (p - center).LengthSquared() <= radius * radius;
    }

    constexpr bool Contains(const Sphere& other) const noexcept {
        const float r = other.radius - radius;
        return r <= 0.0f && (other.center - center).LengthSquared() <= r * r;
    }

    /// Closest point of the solid sphere: the point itself inside, nearest surface point outside.
    inline Vec3 ClosestPoint(const Vec3& p) const noexcept {
        const Vec3 d = p - center;
        const float d2 = d.LengthSquared();
        if (d2 <= radius * radius) return p;
        if (d2 == 0.0f) return center + Vec3(radius, 0.0f, 0.0f);
        return center + d * (radius / std::sqrt(d2));
    }

    constexpr bool Intersects(const Sphere& other) const noexcept {
        const float r = radius + other.radius;
        return (other.center - center).LengthSquared() <= r * r;
    }

    inline bool Intersects(const AABB& box) const noexcept;
    inline bool Intersects(const Ray& ray, float& t) const noexcept;
};

struct Plane {
    Vec3 normal{0.0f, 1.0f, 0.0f};
    float d = 0.0f;

    constexpr Plane() noexcept = default;
    constexpr Plane(Vec3 normal_, float d_) noexcept : normal(normal_), d(d_) {}

    /// Normal is normalized; a zero normal produces an invalid plane.
    static inline Plane FromPointNormal(Vec3 point, Vec3 normal) noexcept {
        const float len = normal.Length();
        if (!(len > 0.0f)) return Plane(Vec3::Zero(), 0.0f);
        const Vec3 n = normal / len;
        return Plane(n, -n.Dot(point));
    }

    /// Plane through three points; counter-clockwise winding defines the front side.
    static inline Plane FromPoints(Vec3 a, Vec3 b, Vec3 c) noexcept {
        return FromPointNormal(a, (b - a).Cross(c - a));
    }

    constexpr bool IsValid() const noexcept { return normal.LengthSquared() > 0.0f; }

    constexpr float SignedDistance(const Vec3& p) const noexcept { return normal.Dot(p) + d; }
    constexpr bool Contains(const Vec3& p) const noexcept { return SignedDistance(p) >= 0.0f; }

    inline Vec3 Project(const Vec3& p) const noexcept { return p - normal * SignedDistance(p); }
    inline Vec3 ReflectPoint(const Vec3& p) const noexcept { return p - normal * (2.0f * SignedDistance(p)); }
    inline Vec3 ReflectDirection(const Vec3& dir) const noexcept {
        return dir - normal * (2.0f * normal.Dot(dir));
    }

    inline bool Intersects(const Sphere& s) const noexcept {
        return Abs(SignedDistance(s.center)) <= s.radius;
    }

    inline bool Intersects(const Ray& ray, float& t) const noexcept;
};

struct AABB {
    Vec3 min{};
    Vec3 max{};

    constexpr AABB() noexcept = default;
    constexpr AABB(Vec3 min_, Vec3 max_) noexcept : min(min_), max(max_) {}

    static constexpr AABB FromCenterSize(Vec3 center, Vec3 size) noexcept {
        const Vec3 half = size * 0.5f;
        return AABB(center - half, center + half).Normalized();
    }

    static constexpr AABB FromCenterExtents(Vec3 center, Vec3 extents) noexcept {
        return AABB(center - extents, center + extents).Normalized();
    }

    constexpr AABB Normalized() const noexcept {
        return AABB(Vec3(min.x < max.x ? min.x : max.x, min.y < max.y ? min.y : max.y,
                         min.z < max.z ? min.z : max.z),
                    Vec3(min.x > max.x ? min.x : max.x, min.y > max.y ? min.y : max.y,
                         min.z > max.z ? min.z : max.z));
    }

    constexpr bool IsValid() const noexcept {
        return min.x <= max.x && min.y <= max.y && min.z <= max.z;
    }
    constexpr Vec3 Size() const noexcept { return max - min; }
    constexpr Vec3 Center() const noexcept { return (min + max) * 0.5f; }
    constexpr Vec3 Extents() const noexcept { return (max - min) * 0.5f; }
    inline float Volume() const noexcept { const Vec3 s = Size(); return s.x * s.y * s.z; }

    constexpr bool Contains(const Vec3& p) const noexcept {
        return p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y
            && p.z >= min.z && p.z <= max.z;
    }

    constexpr bool Contains(const AABB& o) const noexcept {
        return o.min.x >= min.x && o.max.x <= max.x
            && o.min.y >= min.y && o.max.y <= max.y
            && o.min.z >= min.z && o.max.z <= max.z;
    }

    constexpr bool Contains(const Sphere& s) const noexcept {
        return s.center.x - s.radius >= min.x && s.center.x + s.radius <= max.x
            && s.center.y - s.radius >= min.y && s.center.y + s.radius <= max.y
            && s.center.z - s.radius >= min.z && s.center.z + s.radius <= max.z;
    }

    constexpr bool Intersects(const AABB& o) const noexcept {
        if (!IsValid() || !o.IsValid()) return false;
        return min.x <= o.max.x && max.x >= o.min.x
            && min.y <= o.max.y && max.y >= o.min.y
            && min.z <= o.max.z && max.z >= o.min.z;
    }

    constexpr Vec3 ClosestPoint(const Vec3& p) const noexcept {
        return Vec3(Clamp(p.x, min.x, max.x), Clamp(p.y, min.y, max.y), Clamp(p.z, min.z, max.z));
    }

    constexpr bool Intersects(const Sphere& s) const noexcept {
        return (s.center - ClosestPoint(s.center)).LengthSquared() <= s.radius * s.radius;
    }

    constexpr AABB Expanded(const Vec3& amount) const noexcept {
        return AABB(min - amount, max + amount);
    }

    constexpr AABB Union(const AABB& o) const noexcept {
        return AABB(Vec3(min.x < o.min.x ? min.x : o.min.x, min.y < o.min.y ? min.y : o.min.y,
                         min.z < o.min.z ? min.z : o.min.z),
                    Vec3(max.x > o.max.x ? max.x : o.max.x, max.y > o.max.y ? max.y : o.max.y,
                         max.z > o.max.z ? max.z : o.max.z));
    }

    /// Transforms all eight corners and rebuilds a conservative axis-aligned box.
    /// Intended for affine matrices; perspective transforms are supported through homogeneous divide.
    inline AABB Transformed(const Mat4& m) const noexcept {
        AABB r;
        bool first = true;
        for (int i = 0; i < 8; ++i) {
            const Vec3 corner((i & 1) ? max.x : min.x,
                              (i & 2) ? max.y : min.y,
                              (i & 4) ? max.z : min.z);
            const Vec3 p = m.TransformPoint(corner);
            if (first) {
                r.min = r.max = p;
                first = false;
            } else {
                r.min = Vec3::Min(r.min, p);
                r.max = Vec3::Max(r.max, p);
            }
        }
        return r;
    }

    inline bool Intersects(const Ray& ray, float& t) const noexcept;
    inline bool Intersects(const Ray& ray, float& tNear, float& tFar) const noexcept;

    inline bool ApproxEquals(const AABB& o, float epsilon = 1e-5f) const noexcept {
        return min.ApproxEquals(o.min, epsilon) && max.ApproxEquals(o.max, epsilon);
    }
};

inline bool Sphere::Intersects(const AABB& box) const noexcept { return box.Intersects(*this); }

struct Ray {
    Vec3 origin{};
    Vec3 direction{};

    constexpr Ray() noexcept = default;
    constexpr Ray(Vec3 origin_, Vec3 direction_) noexcept : origin(origin_), direction(direction_) {}

    static inline Ray FromPoints(Vec3 from, Vec3 to) noexcept {
        return Ray(from, (to - from).Normalized());
    }

    constexpr Vec3 At(float t) const noexcept { return origin + direction * t; }

    /// Nearest hit with t >= 0. An origin inside a sphere reports the forward exit point.
    inline bool Intersects(const Sphere& sphere, float& t) const noexcept {
        const Vec3 oc = origin - sphere.center;
        const float a = direction.LengthSquared();
        if (!(a > 0.0f)) return false;
        const float halfB = oc.Dot(direction);
        const float c = oc.LengthSquared() - sphere.radius * sphere.radius;
        const float disc = halfB * halfB - a * c;
        if (disc < 0.0f) return false;
        const float root = std::sqrt(disc);
        const float t0 = (-halfB - root) / a;
        const float t1 = (-halfB + root) / a;
        if (t1 < 0.0f) return false;
        t = t0 >= 0.0f ? t0 : t1;
        return true;
    }

    /// Intersects a plane with t >= 0. Parallel rays report no hit (false).
    inline bool Intersects(const Plane& plane, float& t) const noexcept {
        if (!plane.IsValid()) return false;
        const float denom = plane.normal.Dot(direction);
        if (Abs(denom) < 1e-8f) return false;
        const float hit = -(plane.normal.Dot(origin) + plane.d) / denom;
        if (hit < 0.0f) return false;
        t = hit;
        return true;
    }

    /// Slab intersection. Sets t to the entry distance, or 0 when the origin is inside the box.
    inline bool Intersects(const AABB& box, float& t) const noexcept {
        float tFar = 0.0f;
        if (!Intersects(box, t, tFar)) return false;
        return true;
    }

    /// Slab intersection exposing the full [tNear, tFar] overlap with the ray's forward half-line.
    inline bool Intersects(const AABB& box, float& tNear, float& tFar) const noexcept {
        if (!box.IsValid()) return false;
        float tMin = 0.0f;
        float tMax = std::numeric_limits<float>::infinity();
        for (int axis = 0; axis < 3; ++axis) {
            const float o = origin[axis];
            const float d = direction[axis];
            const float lo = box.min[axis];
            const float hi = box.max[axis];
            if (d == 0.0f) {
                if (o < lo || o > hi) return false;
                continue;
            }
            const float inv = 1.0f / d;
            float t1 = (lo - o) * inv;
            float t2 = (hi - o) * inv;
            if (t1 > t2) { const float tmp = t1; t1 = t2; t2 = tmp; }
            if (t1 > tMin) tMin = t1;
            if (t2 < tMax) tMax = t2;
            if (tMin > tMax) return false;
        }
        if (tMax < 0.0f) return false;
        tNear = tMin;
        tFar = tMax;
        return true;
    }

    /// Two-sided Möller-Trumbore triangle intersection.
    inline bool IntersectsTriangle(const Vec3& v0, const Vec3& v1, const Vec3& v2,
                                   float& t, float& u, float& v, bool cullBackFaces = false) const noexcept {
        const Vec3 edge1 = v1 - v0;
        const Vec3 edge2 = v2 - v0;
        const Vec3 pvec = direction.Cross(edge2);
        const float det = edge1.Dot(pvec);
        constexpr float kDetEps = 1e-8f;
        if (cullBackFaces) {
            if (det <= kDetEps) return false;
        } else {
            if (Abs(det) <= kDetEps) return false;
        }
        const float invDet = 1.0f / det;
        const Vec3 tvec = origin - v0;
        const float uu = tvec.Dot(pvec) * invDet;
        if (uu < 0.0f || uu > 1.0f) return false;
        const Vec3 qvec = tvec.Cross(edge1);
        const float vv = direction.Dot(qvec) * invDet;
        if (vv < 0.0f || uu + vv > 1.0f) return false;
        const float tt = edge2.Dot(qvec) * invDet;
        if (tt < 0.0f) return false;
        t = tt;
        u = uu;
        v = vv;
        return true;
    }

    inline bool IntersectsTriangle(const Vec3& v0, const Vec3& v1, const Vec3& v2, float& t,
                                   bool cullBackFaces = false) const noexcept {
        float u = 0.0f;
        float v = 0.0f;
        return IntersectsTriangle(v0, v1, v2, t, u, v, cullBackFaces);
    }
};

inline bool Sphere::Intersects(const Ray& ray, float& t) const noexcept { return ray.Intersects(*this, t); }
inline bool Plane::Intersects(const Ray& ray, float& t) const noexcept { return ray.Intersects(*this, t); }
inline bool AABB::Intersects(const Ray& ray, float& t) const noexcept { return ray.Intersects(*this, t); }
inline bool AABB::Intersects(const Ray& ray, float& tNear, float& tFar) const noexcept {
    return ray.Intersects(*this, tNear, tFar);
}

// ============================================================================
//  3D frustum culling
// ============================================================================

/// Conservative frustum-vs-volume classification.
enum class PlaneSide {
    Outside,
    Intersecting,
    Inside,
};

struct Frustum {
    // Plane order: left, right, bottom, top, near, far. Inside = positive signed distance.
    Plane planes[6];

    inline bool Contains(const Vec3& p) const noexcept {
        for (const Plane& plane : planes)
            if (plane.IsValid() && plane.SignedDistance(p) < 0.0f) return false;
        return true;
    }

    inline PlaneSide Test(const Sphere& sphere) const noexcept {
        bool intersecting = false;
        for (const Plane& plane : planes) {
            if (!plane.IsValid()) continue;
            const float dist = plane.SignedDistance(sphere.center);
            if (dist < -sphere.radius) return PlaneSide::Outside;
            if (dist < sphere.radius) intersecting = true;
        }
        return intersecting ? PlaneSide::Intersecting : PlaneSide::Inside;
    }

    inline PlaneSide Test(const AABB& box) const noexcept {
        const Vec3 center = box.Center();
        const Vec3 extents = box.Extents();
        bool intersecting = false;
        for (const Plane& plane : planes) {
            if (!plane.IsValid()) continue;
            const Vec3 positive(plane.normal.x >= 0.0f ? extents.x : -extents.x,
                                plane.normal.y >= 0.0f ? extents.y : -extents.y,
                                plane.normal.z >= 0.0f ? extents.z : -extents.z);
            if (plane.SignedDistance(center + positive) < 0.0f) return PlaneSide::Outside;
            if (plane.SignedDistance(center - positive) < 0.0f) intersecting = true;
        }
        return intersecting ? PlaneSide::Intersecting : PlaneSide::Inside;
    }

    inline bool Contains(const Sphere& sphere) const noexcept { return Test(sphere) == PlaneSide::Inside; }
    inline bool Intersects(const Sphere& sphere) const noexcept { return Test(sphere) != PlaneSide::Outside; }
    inline bool Contains(const AABB& box) const noexcept { return Test(box) == PlaneSide::Inside; }
    inline bool Intersects(const AABB& box) const noexcept { return Test(box) != PlaneSide::Outside; }

    /// Extracts the six normalized planes from a view-projection matrix (Gribb-Hartmann).
    /// depth must match the ClipDepth used to build the projection matrix.
    static inline Frustum FromViewProjection(const Mat4& vp, ClipDepth depth = ClipDepth::ZeroToOne) noexcept {
        const float* m = vp.m;
        const float r0[4] = {m[0], m[4], m[8],  m[12]};
        const float r1[4] = {m[1], m[5], m[9],  m[13]};
        const float r2[4] = {m[2], m[6], m[10], m[14]};
        const float r3[4] = {m[3], m[7], m[11], m[15]};

        Frustum f;
        f.planes[0] = MakePlane(r3[0] + r0[0], r3[1] + r0[1], r3[2] + r0[2], r3[3] + r0[3]);
        f.planes[1] = MakePlane(r3[0] - r0[0], r3[1] - r0[1], r3[2] - r0[2], r3[3] - r0[3]);
        f.planes[2] = MakePlane(r3[0] + r1[0], r3[1] + r1[1], r3[2] + r1[2], r3[3] + r1[3]);
        f.planes[3] = MakePlane(r3[0] - r1[0], r3[1] - r1[1], r3[2] - r1[2], r3[3] - r1[3]);
        if (depth == ClipDepth::ZeroToOne) {
            f.planes[4] = MakePlane(r2[0], r2[1], r2[2], r2[3]);
        } else {
            f.planes[4] = MakePlane(r3[0] + r2[0], r3[1] + r2[1], r3[2] + r2[2], r3[3] + r2[3]);
        }
        f.planes[5] = MakePlane(r3[0] - r2[0], r3[1] - r2[1], r3[2] - r2[2], r3[3] - r2[3]);
        return f;
    }

private:
    static inline Plane MakePlane(float a, float b, float c, float d) noexcept {
        const float len = std::sqrt(a * a + b * b + c * c);
        if (!(len > 0.0f)) return Plane(Vec3::Zero(), 0.0f);
        const float inv = 1.0f / len;
        return Plane(Vec3(a * inv, b * inv, c * inv), d * inv);
    }
};

static_assert(std::is_trivially_copyable_v<Rect>, "Rect must be trivially copyable");
static_assert(std::is_trivially_copyable_v<AABB>, "AABB must be trivially copyable");
static_assert(std::is_trivially_copyable_v<Ray>, "Ray must be trivially copyable");
static_assert(std::is_trivially_copyable_v<Frustum>, "Frustum must be trivially copyable");

} // namespace Kit

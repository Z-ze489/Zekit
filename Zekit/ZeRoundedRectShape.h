#pragma once
// Rounded rectangle (pure fill);
// build() emits only the 4 corner points, with rounded corners resolved in the fragment shader from the SDF parameters.
// Only a single uniform radius takes effect; per-corner radii require the polygon path.
// When calling FrameCollector::AddShape, the SDF five parameters (cx, cy, hw, hh, rad) must be passed, or corners degrade to a hard-edged rectangle.

#include "Shape.h"

#include <algorithm>
#include <cmath>
#include <vector>

class RoundedRectShape : public Shape {
public:
    // pos is the top-left corner, size is width and height;
    // radius is the uniform corner radius for all four corners (clamped to <= half the short side)
    RoundedRectShape(Vec2 pos, Vec2 size, float radius)
        : pos_(pos), size_(size)
        , rTL_(radius), rTR_(radius), rBR_(radius), rBL_(radius) {}

    // Version with independent radii for the four corners
    RoundedRectShape(Vec2 pos, Vec2 size,
        float rTL, float rTR, float rBR, float rBL)
        : pos_(pos), size_(size)
        , rTL_(rTL), rTR_(rTR), rBR_(rBR), rBL_(rBL) {}

    Geometry build() const override {
        Geometry g;
        g.mode = DrawMode::Triangles;

        const float w = std::max(size_.x, 0.0f);
        const float h = std::max(size_.y, 0.0f);
        if (w <= 0.0f || h <= 0.0f) return g;

        // Only the rectangle outline is emitted;
        // rounded corners are clipped by the SDF in the fragment shader (see file header).
        // Callers already pass the SDF five parameters, so do not tessellate the arcs here.
        const float x0 = pos_.x, y0 = pos_.y;
        const float x1 = pos_.x + w, y1 = pos_.y + h;

        const uint32_t i0 = g.addVertex(Vec2{ x0, y0 });   // Top-left
        const uint32_t i1 = g.addVertex(Vec2{ x0, y1 });   // Bottom-left
        const uint32_t i2 = g.addVertex(Vec2{ x1, y1 });   // Bottom-right
        const uint32_t i3 = g.addVertex(Vec2{ x1, y0 });   // Top-right
        g.addTriangle(i0, i1, i2);
        g.addTriangle(i0, i2, i3);
        return g;
    }

private:
    Vec2 pos_, size_;
    float rTL_, rTR_, rBR_, rBL_;
};

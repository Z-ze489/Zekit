#pragma once
// Mat4.h - 4x4 matrix
#include <cstring>

struct Mat4 {
    float m[16] = {};

    const float* data() const { return m; }
    float*       data()       { return m; }
};

// Column-major orthographic projection matrix
inline Mat4 Ortho(float left, float right, float bottom, float top,
                  float zNear, float zFar) {
    Mat4 r;
    std::memset(r.m, 0, sizeof(r.m));
    r.m[0]  = 2.0f / (right - left);
    r.m[5]  = 2.0f / (top - bottom);
    r.m[10] = -2.0f / (zFar - zNear);
    r.m[12] = -(right + left) / (right - left);
    r.m[13] = -(top + bottom) / (top - bottom);
    r.m[14] = -(zFar + zNear) / (zFar - zNear);
    r.m[15] = 1.0f;
    return r;
}

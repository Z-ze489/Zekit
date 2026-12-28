#include "pch.h"
#include "ZeFrameCollector.h"
#include "ZeImageStore.h"
#include "include/ZeLog.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>

namespace Kit {

    constexpr float kSdfPadAA = 1.5f;

    void FrameCollector::PushClip(float x, float y, float w, float h) {
        // 每层栈记录“压栈后的生效矩形”（已与下层求交），PopClip 可直接取新栈顶，O(1)。
        ClipRect raw = (w <= 0.f || h <= 0.f) ? ClipRect{ x, y, 0.f, 0.f }
                                             : ClipRect{ x, y, w, h };
        if (xfDepth_ > 0) {
            const Xf2D& m = xfStack_[xfDepth_ - 1];
            const float xs[4] = { raw.x, raw.x + raw.w, raw.x + raw.w, raw.x };
            const float ys[4] = { raw.y, raw.y, raw.y + raw.h, raw.y + raw.h };
            float minX = 0.f, maxX = 0.f, minY = 0.f, maxY = 0.f;
            for (int i = 0; i < 4; ++i) {
                const float px = m.a * xs[i] + m.b * ys[i] + m.tx;
                const float py = m.c * xs[i] + m.d * ys[i] + m.ty;
                if (i == 0) { minX = maxX = px; minY = maxY = py; }
                else {
                    if (px < minX) minX = px;
                    if (px > maxX) maxX = px;
                    if (py < minY) minY = py;
                    if (py > maxY) maxY = py;
                }
            }
            raw = ClipRect{ minX, minY, maxX - minX, maxY - minY };
        }
        if (clipStack_.empty()) {
            currentClip_ = raw;
            hasClip_ = true;
        } else {
            const ClipRect& prev = clipStack_.back();   // 下层生效矩形
            float nx = std::max(prev.x, raw.x);
            float ny = std::max(prev.y, raw.y);
            float nR = std::min(prev.x + prev.w, raw.x + raw.w);
            float nB = std::min(prev.y + prev.h, raw.y + raw.h);
            currentClip_ = { nx, ny, std::max(0.f, nR - nx), std::max(0.f, nB - ny) };
            hasClip_ = true;
        }
        clipStack_.push_back(currentClip_);
    }

    void FrameCollector::PopClip() {
        if (clipStack_.empty()) return;
        clipStack_.pop_back();

        if (clipStack_.empty()) {
            hasClip_ = false;
            currentClip_ = { 0, 0, 0, 0 };
        } else {
            // 栈顶存的就是该层的生效矩形，无需重新求交。
            currentClip_ = clipStack_.back();
            hasClip_ = true;
        }
    }

    void FrameCollector::ResetClip() {
        clipStack_.clear();
        hasClip_ = false;
        currentClip_ = { 0, 0, 0, 0 };
    }

    namespace {
        constexpr int kMaxClipVerts = 16;

        inline void ClipEdge(const UIVertex& in, const UIVertex& out,
            int axis, bool keepGreater, float bound,
            UIVertex* dst, int& n) {
            float inV  = (axis == 0) ? in.x : in.y;
            float outV = (axis == 0) ? out.x : out.y;
            bool inIn  = keepGreater ? (inV >= bound) : (inV <= bound);
            bool outIn = keepGreater ? (outV >= bound) : (outV <= bound);

            if (inIn && outIn) {
                if (n < kMaxClipVerts) dst[n++] = out;
            } else if (inIn && !outIn) {
                float t = (bound - inV) / (outV - inV);
                UIVertex p = in;
                p.x = in.x + t * (out.x - in.x);
                p.y = in.y + t * (out.y - in.y);
                p.r = in.r + t * (out.r - in.r);
                p.g = in.g + t * (out.g - in.g);
                p.b = in.b + t * (out.b - in.b);
                p.a = in.a + t * (out.a - in.a);
                p.u = in.u + t * (out.u - in.u);
                p.v = in.v + t * (out.v - in.v);
                p.cx = in.cx + t * (out.cx - in.cx);
                p.cy = in.cy + t * (out.cy - in.cy);
                p.hw = in.hw + t * (out.hw - in.hw);
                p.hh = in.hh + t * (out.hh - in.hh);
                p.rad = in.rad + t * (out.rad - in.rad);
                if (n < kMaxClipVerts) dst[n++] = p;
            } else if (!inIn && outIn) {
                float t = (bound - inV) / (outV - inV);
                UIVertex p = in;
                p.x = in.x + t * (out.x - in.x);
                p.y = in.y + t * (out.y - in.y);
                p.r = in.r + t * (out.r - in.r);
                p.g = in.g + t * (out.g - in.g);
                p.b = in.b + t * (out.b - in.b);
                p.a = in.a + t * (out.a - in.a);
                p.u = in.u + t * (out.u - in.u);
                p.v = in.v + t * (out.v - in.v);
                p.cx = in.cx + t * (out.cx - in.cx);
                p.cy = in.cy + t * (out.cy - in.cy);
                p.hw = in.hw + t * (out.hw - in.hw);
                p.hh = in.hh + t * (out.hh - in.hh);
                p.rad = in.rad + t * (out.rad - in.rad);
                if (n < kMaxClipVerts) dst[n++] = p;
                if (n < kMaxClipVerts) dst[n++] = out;
            }
        }

        int ClipPolygonToRect(const UIVertex* in, int n,
            float cx, float cy, float cw, float ch, UIVertex* out) {
            if (n < 3) return 0;
            if (n > kMaxClipVerts) n = kMaxClipVerts;

            UIVertex bufA[kMaxClipVerts];
            UIVertex bufB[kMaxClipVerts];
            for (int i = 0; i < n; ++i) bufA[i] = in[i];

            UIVertex* src = bufA;
            UIVertex* dst = bufB;
            int count = n;

            const float x0 = cx, y0 = cy, x1 = cx + cw, y1 = cy + ch;
            const int   axes[4]    = { 0,    0,    1,    1 };
            const bool  keepGt[4]  = { true, false, true, false };
            const float bounds[4]  = { x0,   x1,   y0,   y1 };

            for (int pass = 0; pass < 4; ++pass) {
                int m = 0;
                for (int i = 0; i < count; ++i)
                    ClipEdge(src[i], src[(i + 1) % count],
                        axes[pass], keepGt[pass], bounds[pass], dst, m);

                UIVertex* t = src; src = dst; dst = t;
                count = m;
                if (count < 3) return 0;
            }

            for (int i = 0; i < count; ++i) out[i] = src[i];
            return count;
        }
    }

    void FrameCollector::PushTransform(float originX, float originY,
        float scaleX, float scaleY, float rotationRadians) {
        if (scaleX == 0.f && scaleY == 0.f) { scaleX = 1.f; scaleY = 1.f; }
        const float cs = std::cos(rotationRadians);
        const float sn = std::sin(rotationRadians);
        const float a = cs * scaleX, b = -sn * scaleY;
        const float c = sn * scaleX,  d = cs * scaleY;
        Xf2D local;
        local.a = a; local.b = b; local.c = c; local.d = d;
        local.tx = originX - (a * originX + b * originY);
        local.ty = originY - (c * originX + d * originY);
        local.rotated = std::fabs(rotationRadians) > 1e-6f;
        local.translationOnly = !local.rotated && scaleX == 1.f && scaleY == 1.f;

        Xf2D out = local;
        if (xfDepth_ > 0) {
            const Xf2D& p = xfStack_[xfDepth_ - 1];
            out.a = p.a * local.a + p.b * local.c;
            out.b = p.a * local.b + p.b * local.d;
            out.c = p.c * local.a + p.d * local.c;
            out.d = p.c * local.b + p.d * local.d;
            out.tx = p.a * local.tx + p.b * local.ty + p.tx;
            out.ty = p.c * local.tx + p.d * local.ty + p.ty;
            out.rotated = p.rotated || local.rotated;
            out.translationOnly = p.translationOnly && local.translationOnly;
        }
        if (xfDepth_ < kMaxTransformDepth)
            xfStack_[xfDepth_++] = out;
    }

    void FrameCollector::PushTranslate(float dx, float dy) {
        Xf2D local;
        local.tx = dx;
        local.ty = dy;
        local.translationOnly = true;

        Xf2D out = local;
        if (xfDepth_ > 0) {
            const Xf2D& p = xfStack_[xfDepth_ - 1];
            out.a = p.a;
            out.b = p.b;
            out.c = p.c;
            out.d = p.d;
            out.tx = p.a * dx + p.b * dy + p.tx;
            out.ty = p.c * dx + p.d * dy + p.ty;
            out.rotated = p.rotated;
            out.translationOnly = p.translationOnly;
        }
        if (xfDepth_ < kMaxTransformDepth)
            xfStack_[xfDepth_++] = out;
    }

    void FrameCollector::PopTransform() {
        if (xfDepth_ > 0) --xfDepth_;
    }

    void FrameCollector::ApplyCurrentTransform(UIVertex& v) const {
        if (xfDepth_ <= 0) return;
        const Xf2D& m = xfStack_[xfDepth_ - 1];
        if (m.translationOnly) {
            // Scroll offsets: no rotation/scale, so skip the sqrt and matrix multiply.
            v.x += m.tx;
            v.y += m.ty;
            if (v.cx != 0.f || v.cy != 0.f) {
                v.cx += m.tx;
                v.cy += m.ty;
            }
            return;
        }
        const float x = m.a * v.x + m.b * v.y + m.tx;
        const float y = m.c * v.x + m.d * v.y + m.ty;
        const float s = std::sqrt(std::fabs(m.a * m.d - m.b * m.c));
        if (v.cx != 0.f || v.cy != 0.f || v.hw != 0.f || v.hh != 0.f || v.rad != 0.f) {
            const float ccx = m.a * v.cx + m.b * v.cy + m.tx;
            const float ccy = m.c * v.cx + m.d * v.cy + m.ty;
            v.cx = ccx;
            v.cy = ccy;
            v.hw *= s;
            v.hh *= s;
            v.rad *= s;
            if (m.rotated) {
                v.cx = v.cy = v.hw = v.hh = v.rad = 0.f;
            }
        }
        v.x = x;
        v.y = y;
    }

    void FrameCollector::AddRect(float x, float y, float w, float h, const Color4f& c,
        float radius) {
        if (w <= 0.f || h <= 0.f) return;

        const float ccx = x + w * 0.5f, ccy = y + h * 0.5f;
        const float hw = w * 0.5f, hh = h * 0.5f;
        float rad = (radius > 0.0f) ? radius : 0.0f;
        const float maxR = (hw < hh) ? hw : hh;
        if (rad > maxR) rad = maxR;

        const float pad = kSdfPadAA;
        const Color4f sc = OpacityScaled(c);
        const UIVertex a{ x - pad,         y - pad,         sc.r, sc.g, sc.b, sc.a, 0, 0, ccx, ccy, hw, hh, rad };
        const UIVertex b{ x - pad,         y + h + pad,     sc.r, sc.g, sc.b, sc.a, 0, 0, ccx, ccy, hw, hh, rad };
        const UIVertex d{ x + w + pad,     y + h + pad,     sc.r, sc.g, sc.b, sc.a, 0, 0, ccx, ccy, hw, hh, rad };
        const UIVertex e{ x + w + pad,     y - pad,         sc.r, sc.g, sc.b, sc.a, 0, 0, ccx, ccy, hw, hh, rad };
        AppendQuadClipped(a, b, d, e, 0, false);
    }

    void FrameCollector::AddFlatRect(float x, float y, float w, float h, const Color4f& c) {
        if (w <= 0.f || h <= 0.f || c.a <= 0.f) return;
        const Color4f sc = OpacityScaled(c);
        const UIVertex a{ x,       y,       sc.r, sc.g, sc.b, sc.a, 0, 0, 0, 0, 0, 0, 0.f };
        const UIVertex b{ x,       y + h,   sc.r, sc.g, sc.b, sc.a, 0, 0, 0, 0, 0, 0, 0.f };
        const UIVertex d{ x + w,   y + h,   sc.r, sc.g, sc.b, sc.a, 0, 0, 0, 0, 0, 0, 0.f };
        const UIVertex e{ x + w,   y,       sc.r, sc.g, sc.b, sc.a, 0, 0, 0, 0, 0, 0, 0.f };
        AppendQuadClipped(a, b, d, e, 0u, false);
    }

    void FrameCollector::AddRectUnclipped(float x, float y, float w, float h,
        const Color4f& c, float radius) {
        if (w <= 0.f || h <= 0.f) return;

        const float ccx = x + w * 0.5f, ccy = y + h * 0.5f;
        const float hw = w * 0.5f, hh = h * 0.5f;
        float rad = (radius > 0.0f) ? radius : 0.0f;
        const float maxR = (hw < hh) ? hw : hh;
        if (rad > maxR) rad = maxR;

        const float pad = kSdfPadAA;
        const Color4f sc = OpacityScaled(c);
        const UIVertex a{ x - pad,         y - pad,         sc.r, sc.g, sc.b, sc.a, 0, 0, ccx, ccy, hw, hh, rad };
        const UIVertex b{ x - pad,         y + h + pad,     sc.r, sc.g, sc.b, sc.a, 0, 0, ccx, ccy, hw, hh, rad };
        const UIVertex d{ x + w + pad,     y + h + pad,     sc.r, sc.g, sc.b, sc.a, 0, 0, ccx, ccy, hw, hh, rad };
        const UIVertex e{ x + w + pad,     y - pad,         sc.r, sc.g, sc.b, sc.a, 0, 0, ccx, ccy, hw, hh, rad };
        AppendQuad(a, b, d, e, 0, false);
    }

    bool FrameCollector::AddDashedRect(float x, float y, float w, float h, float radius,
        float width, float dashLen, float gapLen, const Color4f& color) {
        if (w <= 0.0f || h <= 0.0f || width <= 0.0f) return false;
        if (dashLen <= 0.0f || gapLen <= 0.0f) return false;
        const Color4f sc = OpacityScaled(color);

        const float half = width * 0.5f;
        const float px = x + half, py = y + half;
        const float pw = w - width,  ph = h - width;
        if (pw <= 0.0f || ph <= 0.0f) return false;

        float r = radius - half;
        if (r < 0.0f) r = 0.0f;
        r = std::min(r, std::min(pw, ph) * 0.5f);

        std::vector<float> xs, ys;
        auto pushPoint = [&](float ax, float ay) {
            if (!xs.empty() &&
                std::fabs(xs.back() - ax) < 1e-4f && std::fabs(ys.back() - ay) < 1e-4f) {
                return;
            }
            xs.push_back(ax);
            ys.push_back(ay);
            };
        auto pushArc = [&](float ccx, float ccy, float rr, float a0, float a1) {
            constexpr int kSteps = 8;
            for (int i = 1; i <= kSteps; ++i) {
                const float t = a0 + (a1 - a0) * (static_cast<float>(i) / kSteps);
                pushPoint(ccx + rr * std::cos(t), ccy + rr * std::sin(t));
            }
            };
        constexpr float kPi = 3.14159265358979f;
        constexpr float kHalfPi = kPi * 0.5f;

        pushPoint(px + r, py);
        pushPoint(px + pw - r, py);
        pushArc(px + pw - r, py + r, r, -kHalfPi, 0.0f);
        pushPoint(px + pw, py + ph - r);
        pushArc(px + pw - r, py + ph - r, r, 0.0f, kHalfPi);
        pushPoint(px + r, py + ph);
        pushArc(px + r, py + ph - r, r, kHalfPi, kPi);
        pushPoint(px, py + r);
        pushArc(px + r, py + r, r, kPi, kPi + kHalfPi);
        pushPoint(px + r, py);

        const std::size_t n = xs.size();
        if (n < 3) return false;

        std::vector<float> seg;
        seg.reserve(n - 1);
        float total = 0.0f;
        for (std::size_t i = 0; i + 1 < n; ++i) {
            const float dx = xs[i + 1] - xs[i];
            const float dy = ys[i + 1] - ys[i];
            const float len = std::sqrt(dx * dx + dy * dy);
            seg.push_back(len);
            total += len;
        }
        if (total <= 0.0f) return false;

        auto emitThickSegment = [&](float ax, float ay, float bx, float by) {
            const float dx = bx - ax, dy = by - ay;
            const float len = std::sqrt(dx * dx + dy * dy);
            if (len <= 1e-5f) return;
            const float nx = -dy / len * half;
            const float ny = dx / len * half;
            const float cr = sc.r, cg = sc.g, cb = sc.b, ca = sc.a;
            const UIVertex v0{ ax + nx, ay + ny, cr, cg, cb, ca, 0, 0, 0, 0, 0, 0, 0.f };
            const UIVertex v1{ ax - nx, ay - ny, cr, cg, cb, ca, 0, 0, 0, 0, 0, 0, 0.f };
            const UIVertex v2{ bx - nx, by - ny, cr, cg, cb, ca, 0, 0, 0, 0, 0, 0, 0.f };
            const UIVertex v3{ bx + nx, by + ny, cr, cg, cb, ca, 0, 0, 0, 0, 0, 0, 0.f };
            AppendQuadClipped(v0, v1, v2, v3, 0u, false);
            };

        constexpr int kMaxDashes = 4096;
        const float period = dashLen + gapLen;
        int drawn = 0;
        for (float s0 = 0.0f; s0 < total; s0 += period) {
            if (++drawn > kMaxDashes) break;

            const float s1 = std::min(s0 + dashLen, total);
            if (s1 <= s0) break;

            float acc = 0.0f;
            for (std::size_t i = 0; i + 1 < n; ++i) {
                const float a = acc;
                const float b = acc + seg[i];
                acc = b;
                if (b <= s0) continue;
                if (a >= s1) break;

                const float t0 = (std::max(a, s0) - a) / seg[i];
                const float t1 = (std::min(b, s1) - a) / seg[i];
                emitThickSegment(
                    xs[i] + (xs[i + 1] - xs[i]) * t0,
                    ys[i] + (ys[i + 1] - ys[i]) * t0,
                    xs[i] + (xs[i + 1] - xs[i]) * t1,
                    ys[i] + (ys[i + 1] - ys[i]) * t1);
            }
        }
        return true;
    }

    bool FrameCollector::AddGeometry(const Geometry& geo, const Color4f& color,
        float cx, float cy, float hw, float hh, float rad) {
        if (geo.vertices.empty() || geo.indices.empty()) return true;
        const Color4f sc = OpacityScaled(color);

        if (geo.mode != DrawMode::Triangles) {
            static bool warned[8] = {};
            const int m = static_cast<int>(geo.mode);
            if (m >= 0 && m < 8 && !warned[m]) {
                warned[m] = true;
                ZEKIT_LOGD("paint",
                    "AddGeometry: unsupported DrawMode (%d); only Triangles is accepted "
                    "-- primitive skipped (printed once)", m);
            }
            return false;
        }

        const bool sdfOn = (hw > 0.0f || hh > 0.0f);
        const float kx = (sdfOn && hw > 0.0f) ? (hw + kSdfPadAA) / hw : 1.0f;
        const float ky = (sdfOn && hh > 0.0f) ? (hh + kSdfPadAA) / hh : 1.0f;
        const bool needsPad = (kx != 1.0f || ky != 1.0f);
        auto mapP = [&](const Vec2& p) -> Vec2 {
            if (!needsPad) return p;
            return { cx + (p.x - cx) * kx, cy + (p.y - cy) * ky };
        };

        auto makeV = [&](const Vec2& p) -> UIVertex {
            const Vec2 q = mapP(p);
            UIVertex v{ q.x, q.y, sc.r, sc.g, sc.b, sc.a, 0.f, 0.f, cx, cy, hw, hh, rad };
            if (xfDepth_ > 0) ApplyCurrentTransform(v);
            return v;
        };

        if (hasClip_) {
            const float clx = currentClip_.x, cly = currentClip_.y;
            const float clw = currentClip_.w, clh = currentClip_.h;
            const float crx = clx + clw, cby = cly + clh;

            UIVertex tri[3];
            UIVertex clipped[kMaxClipVerts];
            verts_.reserve(verts_.size() + geo.vertices.size());

            for (size_t i = 0; i + 2 < geo.indices.size(); i += 3) {
                const UIVertex v0 = makeV(geo.vertices[geo.indices[i + 0]]);
                const UIVertex v1 = makeV(geo.vertices[geo.indices[i + 1]]);
                const UIVertex v2 = makeV(geo.vertices[geo.indices[i + 2]]);
                tri[0] = v0; tri[1] = v1; tri[2] = v2;

                const float minX = std::min({ v0.x, v1.x, v2.x });
                const float maxX = std::max({ v0.x, v1.x, v2.x });
                const float minY = std::min({ v0.y, v1.y, v2.y });
                const float maxY = std::max({ v0.y, v1.y, v2.y });

                if (maxX <= clx || minX >= crx || maxY <= cly || minY >= cby) continue;

                if (minX >= clx && maxX <= crx && minY >= cly && maxY <= cby) {
                    const uint32_t base = static_cast<uint32_t>(verts_.size());
                    verts_.push_back(v0);
                    verts_.push_back(v1);
                    verts_.push_back(v2);
                    const uint32_t start = static_cast<uint32_t>(idx_.size());
                    idx_.push_back(base);
                    idx_.push_back(base + 1);
                    idx_.push_back(base + 2);
                    RegisterBatch(0u, false, start, 3);
                    continue;
                }

                const int m = ClipPolygonToRect(tri, 3, clx, cly, clw, clh, clipped);
                if (m < 3) continue;

                const uint32_t base = static_cast<uint32_t>(verts_.size());
                for (int k = 0; k < m; ++k) verts_.push_back(clipped[k]);
                const uint32_t start = static_cast<uint32_t>(idx_.size());
                for (int k = 1; k + 1 < m; ++k) {
                    idx_.push_back(base);
                    idx_.push_back(base + static_cast<uint32_t>(k));
                    idx_.push_back(base + static_cast<uint32_t>(k + 1));
                }
                RegisterBatch(0u, false, start, static_cast<uint32_t>((m - 2) * 3));
            }
            return true;
        }

        const uint32_t base = static_cast<uint32_t>(verts_.size());
        const uint32_t start = static_cast<uint32_t>(idx_.size());

        verts_.reserve(verts_.size() + geo.vertices.size());
        for (const Vec2& p : geo.vertices) {
            verts_.push_back(makeV(p));
        }

        idx_.reserve(idx_.size() + geo.indices.size());
        for (uint32_t i : geo.indices)
            idx_.push_back(base + i);

        RegisterBatch(0u, false, start, static_cast<uint32_t>(geo.indices.size()));
        return true;
    }

    bool FrameCollector::AddShape(const Shape& shape, const Color4f& color,
        float cx, float cy, float hw, float hh, float rad) {
        const Geometry geo = shape.build();

        static const bool trace = [] {
            const char* v = std::getenv("ZEKIT_TRACE_SHAPES");
            return v && *v != '\0' && *v != '0';
            }();
        if (trace && !geo.vertices.empty()) {
            float x0 = geo.vertices[0].x, x1 = x0;
            float y0 = geo.vertices[0].y, y1 = y0;
            for (const Vec2& v : geo.vertices) {
                x0 = std::min(x0, v.x); x1 = std::max(x1, v.x);
                y0 = std::min(y0, v.y); y1 = std::max(y1, v.y);
            }
            ZEKIT_LOGD("paint",
                "shape bbox=(%.1f,%.1f)-(%.1f,%.1f) verts=%zu "
                "color=(%.3f,%.3f,%.3f,%.3f) sdf=(%.1f,%.1f,%.1f,%.1f,%.1f)",
                static_cast<double>(x0), static_cast<double>(y0),
                static_cast<double>(x1), static_cast<double>(y1), geo.vertices.size(),
                static_cast<double>(color.r), static_cast<double>(color.g),
                static_cast<double>(color.b), static_cast<double>(color.a),
                static_cast<double>(cx), static_cast<double>(cy),
                static_cast<double>(hw), static_cast<double>(hh), static_cast<double>(rad));
        }

        return AddGeometry(geo, color, cx, cy, hw, hh, rad);
    }

    bool FrameCollector::AddTriangles(const PlotVertex* verts, std::size_t count,
        float dx, float dy) {
        if (!verts || count == 0 || (count % 3) != 0) return false;

        const float op = CurrentOpacity();
        auto make = [&](const PlotVertex& v) -> UIVertex {
            UIVertex out{ v.x + dx, v.y + dy, v.r, v.g, v.b, v.a * op,
                          0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f };
            if (xfDepth_ > 0) ApplyCurrentTransform(out);
            return out;
        };

        if (!hasClip_) {
            const uint32_t base = static_cast<uint32_t>(verts_.size());
            const uint32_t start = static_cast<uint32_t>(idx_.size());
            verts_.reserve(verts_.size() + count);
            idx_.reserve(idx_.size() + count);
            for (std::size_t i = 0; i < count; ++i)
                verts_.push_back(make(verts[i]));
            for (std::size_t i = 0; i < count; ++i)
                idx_.push_back(base + static_cast<uint32_t>(i));
            RegisterBatch(0u, false, start, static_cast<uint32_t>(count));
            return true;
        }

        const float clx = currentClip_.x, cly = currentClip_.y;
        const float clw = currentClip_.w, clh = currentClip_.h;
        const float crx = clx + clw, cby = cly + clh;

        UIVertex tri[3];
        UIVertex clipped[kMaxClipVerts];
        verts_.reserve(verts_.size() + count);

        for (std::size_t i = 0; i + 2 < count; i += 3) {
            tri[0] = make(verts[i + 0]);
            tri[1] = make(verts[i + 1]);
            tri[2] = make(verts[i + 2]);

            const float minX = std::min({ tri[0].x, tri[1].x, tri[2].x });
            const float maxX = std::max({ tri[0].x, tri[1].x, tri[2].x });
            const float minY = std::min({ tri[0].y, tri[1].y, tri[2].y });
            const float maxY = std::max({ tri[0].y, tri[1].y, tri[2].y });

            if (maxX <= clx || minX >= crx || maxY <= cly || minY >= cby) continue;

            const bool inside = (minX >= clx && maxX <= crx && minY >= cly && maxY <= cby);
            const int m = inside ? 3
                                 : ClipPolygonToRect(tri, 3, clx, cly, clw, clh, clipped);
            if (m < 3) continue;

            const UIVertex* src = inside ? tri : clipped;

            const uint32_t base = static_cast<uint32_t>(verts_.size());
            const uint32_t start = static_cast<uint32_t>(idx_.size());
            for (int k = 0; k < m; ++k) verts_.push_back(src[k]);
            for (int k = 1; k + 1 < m; ++k) {
                idx_.push_back(base);
                idx_.push_back(base + static_cast<uint32_t>(k));
                idx_.push_back(base + static_cast<uint32_t>(k + 1));
            }
            RegisterBatch(0u, false, start, static_cast<uint32_t>((m - 2) * 3));
        }
        return true;
    }

    void FrameCollector::AddText(std::string_view utf8, const FontDesc& font,
        float x, float y, const Color4f& color, float letterSpacing) {
        if (!font_ || utf8.empty()) return;

        auto quads = font_->LayoutText(utf8, font, x, y, letterSpacing);
        const float alpha = OpacityScaled(color).a;
        for (const GlyphQuad& q : quads) {
            const float cr = q.isColor ? 1.0f : color.r;
            const float cg = q.isColor ? 1.0f : color.g;
            const float cb = q.isColor ? 1.0f : color.b;

            UIVertex a{ q.x,       q.y,       cr, cg, cb, alpha, q.u0, q.v0, 0.f, 0.f, 0.f, 0.f, 0.f };
            UIVertex b{ q.x,       q.y + q.h, cr, cg, cb, alpha, q.u0, q.v1, 0.f, 0.f, 0.f, 0.f, 0.f };
            UIVertex d{ q.x + q.w, q.y + q.h, cr, cg, cb, alpha, q.u1, q.v1, 0.f, 0.f, 0.f, 0.f, 0.f };
            UIVertex e{ q.x + q.w, q.y,       cr, cg, cb, alpha, q.u1, q.v0, 0.f, 0.f, 0.f, 0.f, 0.f };
            AppendQuadClipped(a, b, d, e, q.texture, q.isColor);
        }
    }

    void FrameCollector::AddTextBatch(const std::vector<DeferredText>& runs) {
        if (!font_ || runs.empty()) return;

        struct Entry {
            GlyphQuad q;
            Color4f   color;
        };
        std::vector<Entry> all;
        std::size_t rough = 0;
        for (const DeferredText& run : runs) rough += run.text.size();
        all.reserve(rough);

        for (const DeferredText& run : runs) {
            if (run.text.empty()) continue;
            auto quads = font_->LayoutText(run.text, run.font, run.x, run.y, run.letterSpacing);
            for (const GlyphQuad& q : quads) all.push_back(Entry{ q, run.color });
        }
        if (all.empty()) return;

        std::stable_sort(all.begin(), all.end(),
            [](const Entry& a, const Entry& b) { return a.q.texture < b.q.texture; });

        for (const Entry& entry : all) {
            const GlyphQuad& q = entry.q;
            const Color4f& color = entry.color;
            const float alpha = OpacityScaled(color).a;
            const float cr = q.isColor ? 1.0f : color.r;
            const float cg = q.isColor ? 1.0f : color.g;
            const float cb = q.isColor ? 1.0f : color.b;

            UIVertex a{ q.x,       q.y,       cr, cg, cb, alpha, q.u0, q.v0, 0.f, 0.f, 0.f, 0.f, 0.f };
            UIVertex b{ q.x,       q.y + q.h, cr, cg, cb, alpha, q.u0, q.v1, 0.f, 0.f, 0.f, 0.f, 0.f };
            UIVertex d{ q.x + q.w, q.y + q.h, cr, cg, cb, alpha, q.u1, q.v1, 0.f, 0.f, 0.f, 0.f, 0.f };
            UIVertex e{ q.x + q.w, q.y,       cr, cg, cb, alpha, q.u1, q.v0, 0.f, 0.f, 0.f, 0.f, 0.f };
            AppendQuadClipped(a, b, d, e, q.texture, q.isColor);
        }
    }

    TextMetrics FrameCollector::MeasureText(std::string_view utf8, const FontDesc& font,
        float letterSpacing) {
        if (!font_) return TextMetrics{};
        return font_->MeasureText(utf8, font, letterSpacing);
    }

    FrameCollector::ImageDrawRect FrameCollector::ComputeImageRect(const BackgroundImage& img,
        float x, float y, float w, float h,
        BgImageDrawMode mode, BgImageHAlign hAlign, BgImageVAlign vAlign) {
        ImageDrawRect r{};
        if (img.width <= 0 || img.height <= 0 || w <= 0.f || h <= 0.f) return r;

        const float iw = static_cast<float>(img.width);
        const float ih = static_cast<float>(img.height);

        auto alignX = [](BgImageHAlign a, float available) -> float {
            switch (a) {
            case BgImageHAlign::Left:   return 0.0f;
            case BgImageHAlign::Right:  return available;
            case BgImageHAlign::Center: return available * 0.5f;
            }
            return 0.0f;
            };
        auto alignY = [](BgImageVAlign a, float available) -> float {
            switch (a) {
            case BgImageVAlign::Top:    return 0.0f;
            case BgImageVAlign::Bottom: return available;
            case BgImageVAlign::Middle: return available * 0.5f;
            }
            return 0.0f;
            };

        switch (mode) {
        case BgImageDrawMode::Stretch:
            r = { x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f };
            break;

        case BgImageDrawMode::Fit: {
            const float s = std::min(w / iw, h / ih);
            const float dw = iw * s, dh = ih * s;
            r = { x + (w - dw) * 0.5f, y + (h - dh) * 0.5f, dw, dh, 0.0f, 0.0f, 1.0f, 1.0f };
            break;
        }

        case BgImageDrawMode::Fill: {
            const float s = std::max(w / iw, h / ih);
            const float visW = w / s;
            const float visH = h / s;
            const float u0 = (iw - visW) * 0.5f / iw;
            const float v0 = (ih - visH) * 0.5f / ih;
            r = { x, y, w, h, u0, v0, u0 + visW / iw, v0 + visH / ih };
            break;
        }

        case BgImageDrawMode::Tiled:
            r = { x, y, iw, ih, 0.0f, 0.0f, 1.0f, 1.0f };
            break;

        case BgImageDrawMode::Origin:
            r = { x + alignX(hAlign, w - iw), y + alignY(vAlign, h - ih), iw, ih,
                  0.0f, 0.0f, 1.0f, 1.0f };
            break;
        }
        return r;
    }

    bool FrameCollector::AddImage(std::string_view path,
        float x, float y, float w, float h,
        BgImageDrawMode mode, BgImageHAlign hAlign, BgImageVAlign vAlign,
        const Color4f& tint) {
        if (!images_) {
            static bool warned = false;
            if (!warned) {
                warned = true;
                ZEKIT_LOGD("paint",
                    "AddImage: no image store injected this frame (Window should call "
                    "fc.SetImageStore(...) every frame) -- image skipped (printed once)");
            }
            return false;
        }
        if (path.empty()) return false;

        const ImageHandle handle = images_->Load(path);
        if (!handle) return false;

        return AddImageHandle(handle, x, y, w, h, mode, hAlign, vAlign, tint);
    }

    bool FrameCollector::AddImageSized(std::string_view path,
        float x, float y, float w, float h,
        uint32_t targetWidth, uint32_t targetHeight,
        BgImageDrawMode mode, BgImageHAlign hAlign, BgImageVAlign vAlign,
        const Color4f& tint) {
        if (!images_) {
            static bool warned = false;
            if (!warned) {
                warned = true;
                ZEKIT_LOGD("paint",
                    "AddImageSized: no image store injected this frame (Window should call "
                    "fc.SetImageStore(...) every frame) -- image skipped (printed once)");
            }
            return false;
        }
        if (path.empty()) return false;

        const ImageHandle handle = images_->Load(path, targetWidth, targetHeight);
        if (!handle) return false;

        return AddImageHandle(handle, x, y, w, h, mode, hAlign, vAlign, tint);
    }

    bool FrameCollector::AddImageResource(int resId,
        float x, float y, float w, float h,
        BgImageDrawMode mode, BgImageHAlign hAlign, BgImageVAlign vAlign,
        const Color4f& tint) {
        if (!images_) {
            static bool warned = false;
            if (!warned) {
                warned = true;
                ZEKIT_LOGD("paint",
                    "AddImageResource: no image store injected this frame (Window should call "
                    "fc.SetImageStore(...) every frame) -- image skipped (printed once)");
            }
            return false;
        }
        if (resId <= 0) return false;

        const ImageHandle handle = images_->LoadFromResource(resId);
        if (!handle) return false;

        return AddImageHandle(handle, x, y, w, h, mode, hAlign, vAlign, tint);
    }

    bool FrameCollector::AddCoverageQuad(ImageHandle handle,
        float x, float y, float w, float h,
        float u0, float v0, float u1, float v1,
        const Color4f& color) {
        if (!images_ || handle == 0 || w <= 0.0f || h <= 0.0f) return false;
        const BackgroundImage* img = images_->Get(handle);
        if (!img || !img->handle) return false;
        const Color4f sc = OpacityScaled(color);
        const UIVertex a{ x,       y,       sc.r, sc.g, sc.b, sc.a, u0, v0, 0, 0, 0, 0, 0.f };
        const UIVertex b{ x,       y + h,   sc.r, sc.g, sc.b, sc.a, u0, v1, 0, 0, 0, 0, 0.f };
        const UIVertex c{ x + w,   y + h,   sc.r, sc.g, sc.b, sc.a, u1, v1, 0, 0, 0, 0, 0.f };
        const UIVertex d{ x + w,   y,       sc.r, sc.g, sc.b, sc.a, u1, v0, 0, 0, 0, 0, 0.f };
        return AppendQuadClipped(a, b, c, d, img->handle, false);
    }

    bool FrameCollector::AddImageHandle(ImageHandle handle,
        float x, float y, float w, float h,
        BgImageDrawMode mode, BgImageHAlign hAlign, BgImageVAlign vAlign,
        const Color4f& tint) {
        if (!images_ || handle == 0) return false;

        const BackgroundImage* img = images_->Get(handle);
        if (!img) return false;

        const ImageDrawRect first = ComputeImageRect(*img, x, y, w, h, mode, hAlign, vAlign);
        if (first.w <= 0.0f || first.h <= 0.0f) return false;

        const Color4f st = OpacityScaled(tint);
        auto emit = [&](const ImageDrawRect& r) {
            const UIVertex a{ r.x,       r.y,       st.r, st.g, st.b, st.a, r.u0, r.v0, 0, 0, 0, 0, 0.f };
            const UIVertex b{ r.x,       r.y + r.h, st.r, st.g, st.b, st.a, r.u0, r.v1, 0, 0, 0, 0, 0.f };
            const UIVertex c{ r.x + r.w, r.y + r.h, st.r, st.g, st.b, st.a, r.u1, r.v1, 0, 0, 0, 0, 0.f };
            const UIVertex d{ r.x + r.w, r.y,       st.r, st.g, st.b, st.a, r.u1, r.v0, 0, 0, 0, 0, 0.f };
            AppendQuadClipped(a, b, c, d, img->handle, true);
            };

        // ★ 背景图只画在 (x,y,w,h) 这个矩形里 —— 与 CSS background-clip 同义。
        //   为什么必须在这里统一裁、而不是靠各模式自觉：
        //   · `Origin` 不缩放、按对齐摆放（默认 Center/Middle），图比矩形大时上下左右
        //     同时越界；
        //   · 以前只有 `Tiled` 自己 PushClip，其余四种直接落笔 —— 越界部分会盖住
        //     **兄弟控件**（2026-11-15 实测：320×80 的按钮配 700×640 的图，居中后
        //     向上溢出 280px，把上面三行按钮全遮住，肉眼看到的是"五行只剩两行"）。
        //   PushClip 与外层已有裁剪域**求交**（见其实现），所以不会破坏祖先容器 /
        //   浮层的裁剪；RAII 兜住下面所有提前 return，避免裁剪栈泄漏。
        PushClip(x, y, w, h);
        struct ClipPop {
            FrameCollector* fc;
            ~ClipPop() { fc->PopClip(); }
        } clipPop{ this };
        (void)clipPop;

        if (mode != BgImageDrawMode::Tiled) {
            emit(first);
            return true;
        }

        const float stepX = first.w, stepY = first.h;
        if (stepX <= 0.0f || stepY <= 0.0f) return false;

        const int nx = static_cast<int>(std::ceil(w / stepX));
        const int ny = static_cast<int>(std::ceil(h / stepY));

        constexpr int kMaxTiles = 4096;
        if (nx <= 0 || ny <= 0 || static_cast<long long>(nx) * ny > kMaxTiles) {
            emit(first);
            return true;
        }

        // 外层已按 (x,y,w,h) PushClip，这里只负责铺块（不再嵌套裁剪）。
        for (int j = 0; j < ny; ++j) {
            for (int i = 0; i < nx; ++i) {
                ImageDrawRect r = first;
                r.x = x + static_cast<float>(i) * stepX;
                r.y = y + static_cast<float>(j) * stepY;
                emit(r);
            }
        }
        return true;
    }

    bool FrameCollector::ImageSize(std::string_view path, float& w, float& h) const {
        if (!images_) {
            static bool warned = false;
            if (!warned) {
                warned = true;
                ZEKIT_LOGD("paint",
                    "ImageSize: no image store injected this frame (Window should call "
                    "fc.SetImageStore(...) every frame) -- size unavailable (printed once)");
            }
            return false;
        }
        if (path.empty()) return false;

        int iw = 0, ih = 0;
        if (!images_->SizeOf(path, iw, ih)) return false;

        w = static_cast<float>(iw);
        h = static_cast<float>(ih);
        return true;
    }

    void FrameCollector::AppendQuadRaw(const UIVertex& a, const UIVertex& b,
        const UIVertex& c, const UIVertex& d,
        uint32_t texture, bool isColor) {
        const uint32_t base = static_cast<uint32_t>(verts_.size());
        const uint32_t start = static_cast<uint32_t>(idx_.size());

        verts_.push_back(a);
        verts_.push_back(b);
        verts_.push_back(c);
        verts_.push_back(d);
        idx_.push_back(base + 0); idx_.push_back(base + 1); idx_.push_back(base + 2);
        idx_.push_back(base + 0); idx_.push_back(base + 2); idx_.push_back(base + 3);

        RegisterBatch(texture, isColor, start, 6);
    }

    void FrameCollector::AppendQuad(const UIVertex& a0, const UIVertex& b0,
        const UIVertex& c0, const UIVertex& d0,
        uint32_t texture, bool isColor) {
        if (xfDepth_ <= 0) {
            AppendQuadRaw(a0, b0, c0, d0, texture, isColor);
            return;
        }
        UIVertex a = a0, b = b0, c = c0, d = d0;
        ApplyCurrentTransform(a);
        ApplyCurrentTransform(b);
        ApplyCurrentTransform(c);
        ApplyCurrentTransform(d);
        AppendQuadRaw(a, b, c, d, texture, isColor);
    }

    bool FrameCollector::AppendQuadClipped(const UIVertex& a0, const UIVertex& b0,
        const UIVertex& c0, const UIVertex& d0,
        uint32_t texture, bool isColor) {
        UIVertex a = a0, b = b0, c = c0, d = d0;
        if (xfDepth_ > 0) {
            ApplyCurrentTransform(a);
            ApplyCurrentTransform(b);
            ApplyCurrentTransform(c);
            ApplyCurrentTransform(d);
        }
        if (!hasClip_) {
            AppendQuadRaw(a, b, c, d, texture, isColor);
            return true;
        }

        const float cx = currentClip_.x, cy = currentClip_.y;
        const float cw = currentClip_.w, ch = currentClip_.h;
        if (cw <= 0.f || ch <= 0.f) return false;

        float minX = std::min({ a.x, b.x, c.x, d.x });
        float maxX = std::max({ a.x, b.x, c.x, d.x });
        float minY = std::min({ a.y, b.y, c.y, d.y });
        float maxY = std::max({ a.y, b.y, c.y, d.y });
        if (maxX <= cx || minX >= cx + cw || maxY <= cy || minY >= cy + ch)
            return false;

        if (minX >= cx && maxX <= cx + cw && minY >= cy && maxY <= cy + ch) {
            AppendQuadRaw(a, b, c, d, texture, isColor);
            return true;
        }

        const UIVertex quad[4] = { a, b, c, d };
        UIVertex clipped[kMaxClipVerts];
        const int m = ClipPolygonToRect(quad, 4, cx, cy, cw, ch, clipped);
        if (m < 3) return false;

        const uint32_t base = static_cast<uint32_t>(verts_.size());
        for (int k = 0; k < m; ++k) verts_.push_back(clipped[k]);
        const uint32_t start = static_cast<uint32_t>(idx_.size());
        for (int k = 1; k + 1 < m; ++k) {
            idx_.push_back(base);
            idx_.push_back(base + static_cast<uint32_t>(k));
            idx_.push_back(base + static_cast<uint32_t>(k + 1));
        }
        RegisterBatch(texture, isColor, start, static_cast<uint32_t>((m - 2) * 3));
        return true;
    }

    void FrameCollector::RegisterBatch(uint32_t texture, bool isColor,
        uint32_t indexStart, uint32_t indexCount) {
        if (!batches_.empty() && batches_.back().texture == texture
            && batches_.back().isColor == isColor) {
            batches_.back().indexCount += indexCount;
        }
        else {
            batches_.push_back({ texture, indexStart, indexCount, isColor });
        }
    }

    void FrameCollector::Clear() {
        verts_.clear(); idx_.clear(); batches_.clear();
        opacityDepth_ = 0;
        xfDepth_ = 0;
        clipStack_.clear();
        hasClip_ = false;
        currentClip_ = { 0, 0, 0, 0 };
    }
    bool FrameCollector::Empty() const { return idx_.empty(); }

    void FrameCollector::BeginCapture(Fragment& f) {
        EndCapture(f);
    }

    void FrameCollector::EndCapture(Fragment& f) {
        std::swap(f.verts, verts_);
        std::swap(f.idx, idx_);
        std::swap(f.batches, batches_);

        verts_.clear();
        idx_.clear();
        batches_.clear();
        xfDepth_ = 0;
        clipStack_.clear();
        hasClip_ = false;
        currentClip_ = { 0, 0, 0, 0 };
    }

    void FrameCollector::AppendTranslated(const FrameCollector& src, float dx, float dy) {
        if (&src == this) return;
        const uint32_t vBase = static_cast<uint32_t>(verts_.size());
        const uint32_t iBase = static_cast<uint32_t>(idx_.size());

        verts_.reserve(verts_.size() + src.Vertices().size());
        for (UIVertex v : src.Vertices()) {
            v.x += dx;
            v.y += dy;
            v.cx += dx;
            v.cy += dy;
            verts_.push_back(v);
        }
        idx_.reserve(idx_.size() + src.Indices().size());
        for (uint32_t i : src.Indices()) idx_.push_back(vBase + i);

        for (const Batch& b : src.Batches()) {
            if (b.indexCount == 0) continue;
            const uint32_t off = iBase + b.indexOffset;
            if (!batches_.empty()) {
                Batch& last = batches_.back();
                if (last.texture == b.texture && last.isColor == b.isColor &&
                    last.indexOffset + last.indexCount == off) {
                    last.indexCount += b.indexCount;
                    continue;
                }
            }
            Batch nb;
            nb.texture = b.texture;
            nb.indexOffset = off;
            nb.indexCount = b.indexCount;
            nb.isColor = b.isColor;
            batches_.push_back(nb);
        }
    }

    void FrameCollector::AppendFragment(const Fragment& f) {
        if (f.idx.empty()) return;

        const uint32_t vbase = static_cast<uint32_t>(verts_.size());
        const uint32_t ibase = static_cast<uint32_t>(idx_.size());

        const float op = CurrentOpacity();
        if (op >= 1.0f && xfDepth_ <= 0) {
            verts_.insert(verts_.end(), f.verts.begin(), f.verts.end());
        } else {
            // Cached fragments store unscaled colors; apply the active whole-widget opacity
            // on append, and transform vertices when a widget transform is active.
            const std::size_t vn = f.verts.size();
            verts_.resize(vbase + vn);
            UIVertex* dst = verts_.data() + vbase;
            for (std::size_t i = 0; i < vn; ++i) {
                UIVertex v = f.verts[i];
                v.a *= op;
                if (xfDepth_ > 0) ApplyCurrentTransform(v);
                dst[i] = v;
            }
        }

        const std::size_t n = f.idx.size();
        idx_.resize(ibase + n);
        uint32_t* dst = idx_.data() + ibase;
        const uint32_t* src = f.idx.data();
        for (std::size_t i = 0; i < n; ++i) dst[i] = src[i] + vbase;

        for (std::size_t k = 0; k < f.batches.size(); ++k) {
            const Batch& b = f.batches[k];
            if (k == 0 && !batches_.empty()
                && batches_.back().texture == b.texture
                && batches_.back().isColor == b.isColor) {
                batches_.back().indexCount += b.indexCount;
            } else {
                batches_.push_back({ b.texture, ibase + b.indexOffset, b.indexCount, b.isColor });
            }
        }
    }

    void FrameCollector::AppendFragmentTranslated(const Fragment& f, float dx, float dy, float alphaMul) {
        if (f.idx.empty()) return;

        const uint32_t vbase = static_cast<uint32_t>(verts_.size());
        const uint32_t ibase = static_cast<uint32_t>(idx_.size());

        const float op = CurrentOpacity() * alphaMul;
        const std::size_t vn = f.verts.size();
        verts_.reserve(vbase + vn);
        for (std::size_t i = 0; i < vn; ++i) {
            UIVertex v = f.verts[i];
            v.x += dx;
            v.y += dy;
            v.cx += dx;
            v.cy += dy;
            v.a *= op;
            if (xfDepth_ > 0) ApplyCurrentTransform(v);
            verts_.push_back(v);
        }

        const std::size_t n = f.idx.size();
        idx_.reserve(ibase + n);
        for (std::size_t i = 0; i < n; ++i) idx_.push_back(f.idx[i] + vbase);

        for (std::size_t k = 0; k < f.batches.size(); ++k) {
            const Batch& b = f.batches[k];
            if (b.indexCount == 0) continue;
            if (k == 0 && !batches_.empty()
                && batches_.back().texture == b.texture
                && batches_.back().isColor == b.isColor) {
                batches_.back().indexCount += b.indexCount;
            } else {
                batches_.push_back({ b.texture, ibase + b.indexOffset, b.indexCount, b.isColor });
            }
        }
    }

}

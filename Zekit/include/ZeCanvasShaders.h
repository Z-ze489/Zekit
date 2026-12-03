// ZeCanvasShaders.h: reference GLSL/HLSL shaders for external renderers;
// kVertexGlsl/kFragmentGlsl are the exact sources the GL backend uses.
// Vertex layout must match Kit::CanvasVertex (stride 13 floats); uniforms uProj, uTex (unit 0), uIsTex, uIsColor.
// Required state: premultiplied blend glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA) and GL_SCISSOR_TEST disabled.

#pragma once

namespace Kit {
namespace CanvasShaders {

    // Version lines to prepend to the shader body yourself.

    // Desktop GL 3.3 core version line; prepend it to the shader body yourself.
    inline constexpr const char* kVersionGl330 = "#version 330 core\n";
    // Desktop GL 4.6 core (what the in-library GL backend itself uses).
    inline constexpr const char* kVersionGl460 = "#version 460 core\n";
    // GLES 3.0 (Android / HarmonyOS).
    // ES must declare float precision or the fragment shader fails to compile;
    // the symptom (clear color present, no geometry) does not point at the precision line.
    inline constexpr const char* kVersionEs300 = "#version 300 es\nprecision mediump float;\n";

    // Vertex shader body, excluding the #version line.

    // Vertex shader: unpacks CanvasVertex's five attributes and applies the orthographic projection.
    // Coordinates pass through as vPos for the fragment shader's SDF; gl_FragCoord cannot be used
    // (bottom-left origin plus physical pixels would misplace things).
    inline constexpr const char* kVertexGlsl = R"(
        layout(location=0) in vec2 aPos;
        layout(location=1) in vec4 aColor;
        layout(location=2) in vec2 aUV;
        layout(location=3) in vec4 aShape;   // Rounded rectangle SDF: center (cx,cy) + half width/height (hw,hh)
        layout(location=4) in float aRad;    // Corner radius
        uniform mat4 uProj;
        out vec4 vColor;
        out vec2 vUV;
        out vec4 vShape;
        out float vRad;
        out vec2 vPos;      // Logical coordinates (top-left origin), used by the SDF to compute the local position
        void main(){
            vColor = aColor;
            vUV    = aUV;
            vShape = aShape;
            vRad   = aRad;
            vPos   = aPos;
            gl_Position = uProj * vec4(aPos, 0.0, 1.0);
        }
        )";

    // Fragment shader body (without the #version / precision lines)

    // Fragment shader: solid primitives get SDF antialiasing, textured primitives get coverage / color blending.
    // Do NOT change the three numbers: 0.5 - d/g (1-pixel transition), the half-extent clamp of vShape.zw, and the final rgb *= a (premultiply).
    // The rationale is written in the shader's own comments below.
    inline constexpr const char* kFragmentGlsl = R"(
        in vec4 vColor;
        in vec2 vUV;
        in vec4 vShape;   // (cx, cy, hw, hh)
        in float vRad;
        in vec2 vPos;     // Logical coordinates (top-left origin); after interpolation these are the local coordinates of the current fragment
        out vec4 FragColor;
        uniform sampler2D uTex;
        uniform int uIsTex;
        uniform int uIsColor;

        // Rounded rectangle signed distance field (SDF): returns the signed distance from the pixel to the rounded rectangle edge (negative = inside, positive = outside).
        // p = coordinates relative to the rectangle center, b = half width/height, r = corner radius.
        float roundedRectSDF(vec2 p, vec2 b, float r) {
            vec2 q = abs(p) - b + vec2(r);
            return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
        }

        void main(){
            if (uIsTex == 0) {
                // ---- Solid color primitives ----
                // If the primitive carries a shape description (half width/height nonzero), use the SDF for an edge coverage transition of exactly 1 pixel.
                // Normalize the SDF distance into pixels, then clamp(0.5 - px, 0, 1) for linear coverage centered on the edge;
                // do not widen the band.
                if (vShape.z > 0.0 || vShape.w > 0.0) {
                    vec2 c = vShape.xy;                       // Rectangle center (logical coordinates, top-left origin)
                    vec2 b = vShape.zw;                       // Half width/height
                    float r = clamp(vRad, 0.0, min(b.x, b.y)); // Corner radius clamped to no more than half the short side
                    // Offset of the current fragment relative to the rectangle center -- uses the logical coordinates passed from the VS, same coordinate system as the center,
                    // naturally avoiding both mismatches of gl_FragCoord: "bottom-left origin + physical pixels".
                    vec2 p = vPos - c;
                    float d = roundedRectSDF(p, b, r);
                    // Gradient uses the 2-norm (isotropic): fwidth() is |dFdx|+|dFdy|, which on a 45-degree edge is about 1.41 times the true "change per pixel" --
                    // the transition band computed that way widens and narrows with angle, so a circle is sharp on one side and blurry on the other.
                    // length(vec2(dFdx, dFdy)) is the true "distance the field travels per pixel", consistent in all directions.
                    float g = max(length(vec2(dFdx(d), dFdy(d))), 1e-6);
                    float coverage = clamp(0.5 - d / g, 0.0, 1.0);
                    FragColor = vec4(vColor.rgb, vColor.a * coverage);
                } else {
                    FragColor = vColor;   // No shape info: degrades to a hard edge
                }
            } else {
                vec4 t = texture(uTex, vUV);
                if (uIsColor == 1) {
                    FragColor = vColor * t;             // Color glyphs (emoji) / images: take as-is
                } else {
                    FragColor = vec4(vColor.rgb, vColor.a * t.r);   // Grayscale glyphs: only .r is coverage
                }
            }

            // Premultiplied alpha: the framebuffer is stored premultiplied, as required by WS_EX_LAYERED and
            // DXGI_ALPHA_MODE_PREMULTIPLIED, otherwise semi-transparent edges produce a halo. For opaque windows alpha is 1, so this is a no-op.
            FragColor.rgb *= FragColor.a;
        }
        )";


    // Vulkan (GLSL 450 -> SPIR-V) shaders;
    // parameters come from a push constant (mat4 + two ints) and a sampler in set 0/binding 0.
    // Push constant range must be 72 bytes (mat4 at 0, ints at 64/68);
    // solid batches still need a 1x1 white image bound at binding 0.

    // Vulkan version line.
    inline constexpr const char* kVersionVk450 = "#version 450\n";

    // Vulkan vertex shader (push constant block named pc; layout as above).
    inline constexpr const char* kVkVertexGlsl = R"(
        layout(push_constant) uniform Push {
            mat4 uProj;    // offset 0
            int  uIsTex;   // offset 64
            int  uIsColor; // offset 68
        } pc;

        layout(location=0) in vec2 aPos;
        layout(location=1) in vec4 aColor;
        layout(location=2) in vec2 aUV;
        layout(location=3) in vec4 aShape;
        layout(location=4) in float aRad;

        layout(location=0) out vec4 vColor;
        layout(location=1) out vec2 vUV;
        layout(location=2) out vec4 vShape;
        layout(location=3) out float vRad;
        layout(location=4) out vec2 vPos;

        void main(){
            vColor = aColor;
            vUV    = aUV;
            vShape = aShape;
            vRad   = aRad;
            vPos   = aPos;
            gl_Position = pc.uProj * vec4(aPos, 0.0, 1.0);
        }
        )";

    // Vulkan fragment shader (sampler at set 0 / binding 0).
    inline constexpr const char* kVkFragmentGlsl = R"(
        layout(push_constant) uniform Push {
            mat4 uProj;
            int  uIsTex;
            int  uIsColor;
        } pc;

        layout(set=0, binding=0) uniform sampler2D uTex;

        layout(location=0) in vec4 vColor;
        layout(location=1) in vec2 vUV;
        layout(location=2) in vec4 vShape;
        layout(location=3) in float vRad;
        layout(location=4) in vec2 vPos;

        layout(location=0) out vec4 FragColor;

        float roundedRectSDF(vec2 p, vec2 b, float r) {
            vec2 q = abs(p) - b + vec2(r);
            return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
        }

        void main(){
            if (pc.uIsTex == 0) {
                if (vShape.z > 0.0 || vShape.w > 0.0) {
                    vec2 b = vShape.zw;
                    float r = clamp(vRad, 0.0, min(b.x, b.y));
                    float d = roundedRectSDF(vPos - vShape.xy, b, r);
                    float g = max(length(vec2(dFdx(d), dFdy(d))), 1e-6);
                    FragColor = vec4(vColor.rgb, vColor.a * clamp(0.5 - d / g, 0.0, 1.0));
                } else {
                    FragColor = vColor;
                }
            } else {
                vec4 t = texture(uTex, vUV);
                FragColor = (pc.uIsColor == 1) ? vColor * t
                                               : vec4(vColor.rgb, vColor.a * t.r);
            }
            FragColor.rgb *= FragColor.a;   // Premultiply (same convention as the GL version)
        }
        )";

    // D3D12 (HLSL, SM 5.0+). Compile with D3DCompile (d3dcompiler is linked) or fxc.
    // Input layout must match: POSITION R32G32_Float@0, COLOR R32G32B32A32_Float@8, TEXCOORD0 R32G32_Float@24,
    // TEXCOORD1 R32G32B32A32_Float@32, TEXCOORD2 R32_Float@48 (stride 52, per-vertex).
    // cbuffer b0 is 80 bytes (uProj 64B + uIsTex + uIsColor + 8B pad); blend ONE/INV_SRC_ALPHA; sampler linear/clamp.

    // D3D12 vertex shader (entry point VSMain).
    inline constexpr const char* kD3dVertexHlsl = R"(
        cbuffer FrameCB : register(b0)
        {
            float4x4 uProj;
            int      uIsTex;
            int      uIsColor;
            float2   _pad;
        };

        struct VSIn
        {
            float2 pos   : POSITION;
            float4 color : COLOR;
            float2 uv    : TEXCOORD0;
            float4 shape : TEXCOORD1;   // cx, cy, hw, hh
            float  rad   : TEXCOORD2;
        };

        struct VSOut
        {
            float4 pos   : SV_Position;
            float4 color : COLOR;
            float2 uv    : TEXCOORD0;
            float4 shape : TEXCOORD1;
            float  rad   : TEXCOORD2;
            float2 lpos  : TEXCOORD3;
        };

        VSOut VSMain(VSIn i)
        {
            VSOut o;
            o.pos   = mul(uProj, float4(i.pos, 0.0, 1.0));
            o.color = i.color;
            o.uv    = i.uv;
            o.shape = i.shape;
            o.rad   = i.rad;
            o.lpos  = i.pos;
            return o;
        }
        )";

    // D3D12 pixel shader (entry point PSMain).
    inline constexpr const char* kD3dPixelHlsl = R"(
        cbuffer FrameCB : register(b0)
        {
            float4x4 uProj;
            int      uIsTex;
            int      uIsColor;
            float2   _pad;
        };

        Texture2D    uTex  : register(t0);
        SamplerState uSamp : register(s0);

        struct VSOut
        {
            float4 pos   : SV_Position;
            float4 color : COLOR;
            float2 uv    : TEXCOORD0;
            float4 shape : TEXCOORD1;
            float  rad   : TEXCOORD2;
            float2 lpos  : TEXCOORD3;
        };

        float roundedRectSDF(float2 p, float2 b, float r)
        {
            float2 q = abs(p) - b + r;
            return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
        }

        float4 PSMain(VSOut i) : SV_Target
        {
            float4 c;
            if (uIsTex == 0)
            {
                if (i.shape.z > 0.0 || i.shape.w > 0.0)
                {
                    float2 b = i.shape.zw;
                    float  r = clamp(i.rad, 0.0, min(b.x, b.y));
                    float  d = roundedRectSDF(i.lpos - i.shape.xy, b, r);
                    float  g = max(length(float2(ddx(d), ddy(d))), 1e-6);
                    c = float4(i.color.rgb, i.color.a * saturate(0.5 - d / g));
                }
                else
                {
                    c = i.color;
                }
            }
            else
            {
                float4 t = uTex.Sample(uSamp, i.uv);
                c = (uIsColor == 1) ? i.color * t
                                    : float4(i.color.rgb, i.color.a * t.r);
            }
            c.rgb *= c.a;   // Premultiply (same convention as the GL / Vulkan versions)
            return c;
        }
        )";

} // namespace CanvasShaders
} // namespace Kit


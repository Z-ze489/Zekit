/// @file ZeMath.h
/// @brief Zekit's header-only 2D/3D game math library.
///
/// Include this single header (or individual headers under ZeMath/) from any C++20 translation unit.
/// Nothing here allocates or throws, and it does not require linking Zekit, so the same code is
/// usable in game logic and tools.
///
/// Deliberately NOT included by Zekit.h: GUI internals still use a global ::Vec2, and exposing
/// Kit::Vec2 in the same namespace where that GUI code lives would shadow it. Include ZeMath.h
/// explicitly from game/tool code.
///
/// Quick example:
/// @code
///   using namespace Kit;
///   Mat4 model = Mat4::Translation({0, 1, 0}) * Mat4::RotationY(0.5f) * Mat4::Scale(2.0f);
///   Mat4 view  = Mat4::LookAt({0, 2, 5}, {0, 1, 0});
///   Mat4 proj  = Mat4::Perspective(DegToRad(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);
///   Vec3 world = model.TransformPoint({1, 0, 0});
///   Quat spin  = Quat::FromAxisAngle({0, 1, 0}, 0.5f);
///   Frustum cullingVolume = Frustum::FromViewProjection(proj * view);
/// @endcode
///
/// Conventions (kept identical across every type):
///  - Vectors are column vectors; matrices are column-major and transform as v' = M * v.
///  - Matrix multiplication A * B applies B first, then A.
///  - Angles are radians. Positive rotations follow the right-hand rule.
///  - Handedness/ClipDepth are explicit parameters with right-handed + zero-to-one defaults
///    (Vulkan/D3D12/Metal style); pass Left or NegativeOneToOne for DirectX/OpenGL projections.
///  - Vec2 is 8 bytes, Vec3 is 12 bytes, Vec4/Quat are 16 bytes (16-byte aligned), Mat4 is 64 bytes
///    (16-byte aligned). All are trivially copyable and allocation-free.
///
/// Numerical care:
///  - Determinants/inverses use double-precision intermediates; Mat4 also offers an affine fast path.
///  - Normalized() returns zero instead of NaN for zero or non-finite vectors, and rescales extreme
///    magnitudes (e.g. 1e-30 / 1e30) before squaring; Quat::Normalized() returns identity.
///  - Angles use atan2 forms that stay accurate near 0 and pi; Slerp takes the shortest arc and
///    falls back to normalized lerp for nearly parallel inputs. Euler extraction stays accurate
///    through the narrow gimbal-lock band.
///  - Quat::Rotate normalizes non-unit input on its uncommon path, so drift never scales geometry.
///  - Segment intersection uses a tolerance derived from segment geometry rather than absolute
///    world coordinates, so distant parallel segments are never reported as intersecting.
///  - Ray/box slab intersections handle axes parallel to the ray and origins inside the box; Möller-Trumbore
///    is available in two-sided and back-face-culled variants.
///
/// Performance notes:
///  - Everything is inline and free of virtual calls, RTTI, exceptions and heap allocation.
///  - Vec4/Mat4 alignment and column-major layout let compilers auto-vectorize hot transforms and
///    let the same memory be uploaded directly to GPU APIs.
///  - Mat4 x Vec4 and Mat4 x Mat4 use explicit SSE2/AVX2 paths on x86, with scalar fallbacks for
///    other targets or when ZEMATH_NO_SIMD is defined. Register-blocked double cofactors accelerate
///    Mat4::TryInverse while preserving double-precision output.

#pragma once

#include "ZeMath/Scalar.h"
#include "ZeMath/Vec2.h"
#include "ZeMath/Vec3.h"
#include "ZeMath/Vec4.h"
#include "ZeMath/Mat2.h"
#include "ZeMath/Mat3.h"
#include "ZeMath/Mat4.h"
#include "ZeMath/Quat.h"
#include "ZeMath/Geometry.h"
#include "ZeMath/Transform.h"

#pragma once
#include <simd/simd.h>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace autodromo {
using V2 = simd_float2;
using V3 = simd_float3;
using V4 = simd_float4;
using M4 = simd_float4x4;
inline M4 operator*(M4 a,M4 b) { return simd_mul(a,b); }
inline V4 operator*(M4 a,V4 b) { return simd_mul(a,b); }
constexpr float pi = std::numbers::pi_v<float>;
constexpr float tau = 2 * pi;
constexpr float degrees(float a) { return a * (pi / 180.f); }
constexpr float saturate(float x) { return std::clamp(x, 0.f, 1.f); }
constexpr float square(float x) { return x * x; }
inline V2 direction(float heading) { return {std::sin(heading), -std::cos(heading)}; }
inline V2 rightOf(V2 forward) { return {-forward.y, forward.x}; }
inline V2 horizontal(V3 a) { return {a.x, a.z}; }
inline V3 xz(V2 a, float y = 0) { return {a.x, y, a.y}; }
inline V4 vec4(V3 a, float w) { return {a.x, a.y, a.z, w}; }
inline V3 xyz(V4 a) { return {a.x,a.y,a.z}; }
inline V3 unit(V3 v, V3 fallback = {0,1,0}) {
    return simd_length_squared(v) > 1.e-12f ? simd_normalize(v) : fallback;
}
inline float damp(float current, float target, float speed, float dt) {
    return current + (target - current) * (1 - std::exp(-speed * dt));
}
inline float wrapped(float x, float period) {
    x = std::fmod(x, period);
    return x < 0 ? x + period : x;
}
inline float angleDiff(float a, float b) { return std::remainder(a - b, tau); }
inline M4 translation(V3 offset) {
    M4 m = matrix_identity_float4x4;
    m.columns[3] = vec4(offset, 1);
    return m;
}
inline M4 rotation(float angle, V3 axis) {
    return simd_matrix4x4(simd_quaternion(angle, axis));
}
inline M4 lookAt(V3 eye, V3 target, V3 up = {0, 1, 0}) {
    V3 z = unit(eye-target), x = unit(simd_cross(up, z), V3{1,0,0}), y = simd_cross(z, x);
    return simd_matrix(V4{x.x,y.x,z.x,0}, V4{x.y,y.y,z.y,0}, V4{x.z,y.z,z.z,0},
                       V4{-simd_dot(x,eye),-simd_dot(y,eye),-simd_dot(z,eye),1});
}
// Forward -Z. With Depth32Float, map near to 1, far to 0. This preserves
// separation between the asphalt and its paint as the camera looks downhill.
inline M4 reversePerspective(float fovY, float aspect, float nearZ, float farZ) {
    float y = 1.f / std::tan(fovY * .5f), q = nearZ / (farZ - nearZ);
    return simd_matrix(V4{y/aspect,0,0,0}, V4{0,y,0,0}, V4{0,0,q,-1}, V4{0,0,farZ*q,0});
}
inline M4 ortho(float halfWidth, float halfHeight, float nearZ, float farZ) {
    float q = 1.f / (nearZ - farZ);
    return simd_matrix(V4{1/halfWidth,0,0,0}, V4{0,1/halfHeight,0,0}, V4{0,0,q,0}, V4{0,0,nearZ*q,1});
}
}

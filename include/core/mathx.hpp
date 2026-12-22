#pragma once
// Minimal Unity-compatible math (left-handed, Euler order Z-X-Y like Unity).
// Pure C++ so it can be unit-tested on a desktop machine.
#include <algorithm>
#include <cmath>

namespace c2 {

constexpr float kDeg2Rad = 0.017453292519943295f;
constexpr float kRad2Deg = 57.29577951308232f;

struct Vec3 {
  float x = 0, y = 0, z = 0;
  constexpr Vec3() = default;
  constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
  Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
  Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
  Vec3 operator*(float f) const { return {x * f, y * f, z * f}; }
  Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
  Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
  bool operator==(const Vec3& o) const { return x == o.x && y == o.y && z == o.z; }
  bool operator!=(const Vec3& o) const { return !(*this == o); }
  bool isZero() const { return x == 0 && y == 0 && z == 0; }
};

struct Quat {
  float x = 0, y = 0, z = 0, w = 1;
  constexpr Quat() = default;
  constexpr Quat(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
  bool operator==(const Quat& o) const { return x == o.x && y == o.y && z == o.z && w == o.w; }
  bool operator!=(const Quat& o) const { return !(*this == o); }
  bool isIdentity() const { return x == 0 && y == 0 && z == 0 && w == 1; }
};

inline float clampf(float v, float lo, float hi) { return std::min(std::max(v, lo), hi); }
inline float clamp01(float v) { return clampf(v, 0.f, 1.f); }

inline Quat operator*(const Quat& a, const Quat& b) {
  return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
          a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z,
          a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x,
          a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

inline Vec3 operator*(const Quat& q, const Vec3& v) {
  // Rotate vector by quaternion (same maths as Unity)
  float x2 = q.x * 2, y2 = q.y * 2, z2 = q.z * 2;
  float xx = q.x * x2, yy = q.y * y2, zz = q.z * z2;
  float xy = q.x * y2, xz = q.x * z2, yz = q.y * z2;
  float wx = q.w * x2, wy = q.w * y2, wz = q.w * z2;
  return {(1 - (yy + zz)) * v.x + (xy - wz) * v.y + (xz + wy) * v.z,
          (xy + wz) * v.x + (1 - (xx + zz)) * v.y + (yz - wx) * v.z,
          (xz - wy) * v.x + (yz + wx) * v.y + (1 - (xx + yy)) * v.z};
}

inline Quat normalize(const Quat& q) {
  float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  if (n < 1e-12f) return Quat();
  return {q.x / n, q.y / n, q.z / n, q.w / n};
}

inline Quat inverse(const Quat& q) { return {-q.x, -q.y, -q.z, q.w}; }  // unit quats only

// Quaternion.Euler(x, y, z) (degrees). Unity applies Z, then X, then Y.
inline Quat euler(const Vec3& deg) {
  float hx = deg.x * kDeg2Rad * 0.5f, hy = deg.y * kDeg2Rad * 0.5f, hz = deg.z * kDeg2Rad * 0.5f;
  float sx = std::sin(hx), cx = std::cos(hx), sy = std::sin(hy), cy = std::cos(hy), sz = std::sin(hz), cz = std::cos(hz);
  return {sx * cy * cz + cx * sy * sz, cx * sy * cz - sx * cy * sz, cx * cy * sz - sx * sy * cz,
          cx * cy * cz + sx * sy * sz};
}

inline float wrap360(float a) {
  a = std::fmod(a, 360.f);
  if (a < 0) a += 360.f;
  return a;
}

// Quaternion.eulerAngles (degrees, each axis in [0, 360))
inline Vec3 eulerAngles(const Quat& qin) {
  Quat q = normalize(qin);
  float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
  float m13 = 2 * (q.x * q.z + q.y * q.w);
  float m21 = 2 * (q.x * q.y + q.z * q.w);
  float m22 = 1 - 2 * (xx + zz);
  float m23 = 2 * (q.y * q.z - q.x * q.w);
  float m31 = 2 * (q.x * q.z - q.y * q.w);
  float m33 = 1 - 2 * (xx + yy);
  float m11 = 1 - 2 * (yy + zz);
  float ex, ey, ez;
  ex = std::asin(-clampf(m23, -1.f, 1.f));
  if (std::fabs(m23) < 0.9999999f) {
    ey = std::atan2(m13, m33);
    ez = std::atan2(m21, m22);
  } else {
    ey = std::atan2(-m31, m11);
    ez = 0;
  }
  return {wrap360(ex * kRad2Deg), wrap360(ey * kRad2Deg), wrap360(ez * kRad2Deg)};
}

inline Vec3 lerpUnclamped(const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; }
inline Vec3 lerp(const Vec3& a, const Vec3& b, float t) { return lerpUnclamped(a, b, clamp01(t)); }
inline float lerpUnclamped(float a, float b, float t) { return a + (b - a) * t; }

inline float dot(const Quat& a, const Quat& b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }

// Quaternion.LerpUnclamped: normalised linear blend (what Unity does)
inline Quat quatLerpUnclamped(const Quat& a, const Quat& b, float t) {
  float s = dot(a, b) < 0 ? -1.f : 1.f;
  Quat r{a.x + (b.x * s - a.x) * t, a.y + (b.y * s - a.y) * t, a.z + (b.z * s - a.z) * t, a.w + (b.w * s - a.w) * t};
  return normalize(r);
}

inline Quat slerpUnclamped(const Quat& a, const Quat& bin, float t) {
  Quat b = bin;
  float d = dot(a, b);
  if (d < 0) { d = -d; b = {-b.x, -b.y, -b.z, -b.w}; }
  if (d > 0.9995f) return quatLerpUnclamped(a, b, t);
  float theta = std::acos(clampf(d, -1.f, 1.f));
  float sinT = std::sin(theta);
  float wa = std::sin((1 - t) * theta) / sinT, wb = std::sin(t * theta) / sinT;
  return normalize({a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb, a.w * wa + b.w * wb});
}
inline Quat slerp(const Quat& a, const Quat& b, float t) { return slerpUnclamped(a, b, clamp01(t)); }

// Mathf.LerpAngle
inline float lerpAngle(float a, float b, float t) {
  float delta = std::fmod(b - a, 360.f);
  if (delta < 0) delta += 360.f;
  if (delta > 180.f) delta -= 360.f;
  return a + delta * clamp01(t);
}

inline float easeInOutCubic01(float value) {
  value /= .5f;
  if (value < 1) return 0.5f * value * value * value;
  value -= 2;
  return 0.5f * (value * value * value + 2);
}

}  // namespace c2

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace cismon {
// Fixed storage, fixed substeps and convex SAT collisions keep the toy surface
// independent of heap pressure and of the network task.
struct JobBody {
  std::uint64_t key = 0;
  float x = 0, y = 0, vx = 0, vy = 0, angle = 0, spin = 0, radius = 13;
  int sides = 4;
};
struct UiPoint { float x, y; };
inline UiPoint bodyVertex(const JobBody& b, int i) {
  // Eight vertices describe a square with short, flat chamfered corners.
  static constexpr float px[] = { .48f, .72f, .72f, .48f, -.48f, -.72f, -.72f, -.48f };
  static constexpr float py[] = { -.72f, -.48f, .48f, .72f, .72f, .48f, -.48f, -.72f };
  const float a = b.angle + i * 6.2831853f / b.sides;
  if (b.sides != 8) return {b.x + std::cos(a) * b.radius, b.y + std::sin(a) * b.radius};
  const float c = std::cos(b.angle), s = std::sin(b.angle);
  return {b.x + (px[i] * c - py[i] * s) * b.radius,
          b.y + (px[i] * s + py[i] * c) * b.radius};
}
inline void collideBodies(JobBody& a, JobBody& b) {
  const float dx = b.x - a.x, dy = b.y - a.y;
  if (dx * dx + dy * dy >= (a.radius + b.radius) * (a.radius + b.radius)) return;
  UiPoint av[8], bv[8];
  for (int j = 0; j < a.sides; ++j) av[j] = bodyVertex(a, j);
  for (int j = 0; j < b.sides; ++j) bv[j] = bodyVertex(b, j);
  float overlap = 10000, nx = 0, ny = 1;
  for (int shape = 0; shape < 2; ++shape) {
    const auto& source = shape ? b : a;
    const auto* vertices = shape ? bv : av;
    for (int i = 0; i < source.sides; ++i) {
      const auto p = vertices[i], q = vertices[(i + 1) % source.sides];
      float ax = -(q.y - p.y), ay = q.x - p.x;
      const float length = std::sqrt(ax * ax + ay * ay);
      if (length < .001f) continue;
      ax /= length; ay /= length;
      float amin = 10000, amax = -10000, bmin = 10000, bmax = -10000;
      for (int j = 0; j < a.sides; ++j) {
        const auto v = av[j]; const float projection = v.x * ax + v.y * ay;
        amin = std::min(amin, projection); amax = std::max(amax, projection);
      }
      for (int j = 0; j < b.sides; ++j) {
        const auto v = bv[j]; const float projection = v.x * ax + v.y * ay;
        bmin = std::min(bmin, projection); bmax = std::max(bmax, projection);
      }
      const float penetration = std::min(amax, bmax) - std::max(amin, bmin);
      if (penetration <= 0) return;
      if (penetration < overlap) { overlap = penetration; nx = ax; ny = ay; }
    }
  }
  if (dx * nx + dy * ny < 0) { nx = -nx; ny = -ny; }
  const float correction = std::max(0.f, overlap - .05f) * .5f;
  a.x -= nx * correction; a.y -= ny * correction;
  b.x += nx * correction; b.y += ny * correction;
  const float closing = (b.vx - a.vx) * nx + (b.vy - a.vy) * ny;
  if (closing < 0) {
    const float impulse = -closing * .56f;
    a.vx -= nx * impulse; a.vy -= ny * impulse;
    b.vx += nx * impulse; b.vy += ny * impulse;
    a.spin *= .96f; b.spin *= .96f;
  }
}
inline void stepJobPile(JobBody* bodies, std::size_t count, float dt, float width, float height) {
  dt = std::min(dt, .05f);
  for (std::size_t i = 0; i < count; ++i) {
    auto& b = bodies[i];
    b.vy += 95 * dt;
    b.x += b.vx * dt; b.y += b.vy * dt; b.angle += b.spin * dt;
  }
  for (int iteration = 0; iteration < 3; ++iteration) {
    for (std::size_t i = 0; i < count; ++i)
      for (std::size_t j = i + 1; j < count; ++j) collideBodies(bodies[i], bodies[j]);
    for (std::size_t i = 0; i < count; ++i) {
      auto& b = bodies[i];
      if (b.x < b.radius) { b.x = b.radius; b.vx = std::abs(b.vx) * .3f; }
      if (b.x > width - b.radius) { b.x = width - b.radius; b.vx = -std::abs(b.vx) * .3f; }
      if (b.y < b.radius) { b.y = b.radius; b.vy = std::max(0.f, b.vy); }
      if (b.y > height - b.radius) {
        b.y = height - b.radius; b.vy = -std::abs(b.vy) * .12f;
        b.vx *= .9f; b.spin *= .9f;
      }
    }
  }
}
}

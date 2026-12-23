#pragma once

#include <algorithm>
#include <cmath>

namespace freckulator {

// A Freckle Sky star: position and velocity in canvas pixels.
struct SkyStar {
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float boost = 0.0f; // >0 right after an impact: keeps speed until it escapes
};

// Maps a stereo balance in [-1, 1] to an x coordinate between minX and maxX.
inline float skyStereoX(float side, float minX, float maxX) {
    const float t = std::clamp(side, -1.0f, 1.0f);
    const float center = 0.5f * (minX + maxX);
    const float half = 0.5f * (maxX - minX);
    return center + t * half;
}

// Resolves pairwise collisions between count stars.
//   mass[i]      relative mass; a heavier star is deflected less
//   impact[i]    optional accumulator receiving the impulse magnitude
//   radius       star collision radius (pairs collide below 2 * radius)
//   restitution  bounce hardness in [0, 0.99]
//   launchSpeed  minimum outward speed granted on impact (0 disables the kick)
// Returns the number of collisions that produced an impulse.
inline int resolveSkyCollisions(SkyStar* stars, const float* mass, float* impact, int count,
                                float radius, float restitution, float launchSpeed = 0.0f) {
    if (!stars || count < 2 || radius <= 0.0f) return 0;
    const float minDist = radius * 2.0f;
    const float e = std::clamp(restitution, 0.0f, 0.99f);
    int collisions = 0;

    for (int i = 0; i < count; ++i) {
        for (int j = i + 1; j < count; ++j) {
            SkyStar& a = stars[i];
            SkyStar& b = stars[j];
            float dx = b.x - a.x;
            float dy = b.y - a.y;
            float d2 = dx * dx + dy * dy;
            if (d2 >= minDist * minDist) continue;

            float d = std::sqrt(std::max(d2, 1e-6f));
            if (d < 1e-4f) {
                // Perfectly coincident: pick an arbitrary axis.
                dx = 1.0f;
                dy = 0.0f;
                d = 1.0f;
            }
            const float nx = dx / d;
            const float ny = dy / d;

            const float invA = 1.0f / std::max(0.05f, mass ? mass[i] : 1.0f);
            const float invB = 1.0f / std::max(0.05f, mass ? mass[j] : 1.0f);
            const float invSum = invA + invB;

            // Positional separation, split by inverse mass.
            const float overlap = minDist - d;
            a.x -= nx * overlap * (invA / invSum);
            a.y -= ny * overlap * (invA / invSum);
            b.x += nx * overlap * (invB / invSum);
            b.y += ny * overlap * (invB / invSum);

            // Impulse only while the pair is closing.
            const float rvx = b.vx - a.vx;
            const float rvy = b.vy - a.vy;
            const float vn = rvx * nx + rvy * ny;
            if (vn >= 0.0f) continue;

            const float impulse = -(1.0f + e) * vn / invSum;
            a.vx -= nx * impulse * invA;
            a.vy -= ny * impulse * invA;
            b.vx += nx * impulse * invB;
            b.vy += ny * impulse * invB;

            // Kick the pair apart fast enough to break the other's gravity.
            if (launchSpeed > 0.0f) {
                const float postVn = (b.vx - a.vx) * nx + (b.vy - a.vy) * ny;
                const float deficit = launchSpeed - postVn;
                if (deficit > 0.0f) {
                    const float extra = deficit / invSum;
                    a.vx -= nx * extra * invA;
                    a.vy -= ny * extra * invA;
                    b.vx += nx * extra * invB;
                    b.vy += ny * extra * invB;
                }
                a.boost = 1.0f;
                b.boost = 1.0f;
            }
            if (impact) {
                impact[i] += impulse;
                impact[j] += impulse;
            }
            ++collisions;
        }
    }
    return collisions;
}

} // namespace freckulator

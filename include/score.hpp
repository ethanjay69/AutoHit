#pragma once

#include <algorithm>
#include <cmath>
#include <random>

// Plain scoring logic with no game types, so it can be tested on a computer.
namespace Score {
    constexpr int Perfect = 115;

    template <class Rng>
    bool Chance(Rng& rng, float percent) {
        return std::uniform_real_distribution<float>(0, 100)(rng) < percent;
    }

       // How many points below 115 a hit should land: mostly small misses, sometimes rough cuts.
    template <class Rng>
    int RollDeficit(Rng& rng, float lowScoreChance) {
        if (Chance(rng, lowScoreChance))
            return std::uniform_int_distribution<int>(13, 25)(rng); // rough cut, ~90-102
        return std::uniform_int_distribution<int>(0, 5)(rng);       // good cut, 110-115
    }

    // Spread a total deficit over the three score buckets, proportional to their maxes.
    inline void SplitDeficit(int maxA, int& a, int maxB, int& b, int maxC, int& c, int deficit) {
        int totalMax = std::max(1, maxA + maxB + maxC);
        a = std::max(0, maxA - (deficit * maxA) / totalMax);
        b = std::max(0, maxB - (deficit * maxB) / totalMax);
        c = std::max(0, maxC - (deficit * maxC) / totalMax);
    }

// Distance from point p to the line between a and b (the saber blade).
template <class V>
float DistanceToBlade(V const& p, V const& a, V const& b) {
    float abx = b.x - a.x, aby = b.y - a.y, abz = b.z - a.z;
    float apx = p.x - a.x, apy = p.y - a.y, apz = p.z - a.z;
    float length = abx * abx + aby * aby + abz * abz;
    float t = length > 0 ? std::clamp((apx * abx + apy * aby + apz * abz) / length, 0.0f, 1.0f) : 0.0f;
    float dx = apx - t * abx, dy = apy - t * aby, dz = apz - t * abz;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

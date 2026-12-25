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

    // How many points below 115 a hit should land.
    template <class Rng>
    int RollDeficit(Rng& rng, float lowScoreChance) {
        bool low = Chance(rng, lowScoreChance);
        int score = low ? std::uniform_int_distribution<int>(103, 109)(rng) : std::uniform_int_distribution<int>(110, Perfect)(rng);
        return Perfect - score;
    }

    // The points come off the 15 "how close to the center" points.
    constexpr int CenterPoints(int maxCenter, int deficit) {
        return std::max(0, maxCenter - deficit);
    }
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

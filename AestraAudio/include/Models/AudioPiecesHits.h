// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace Aestra {
namespace Audio {
namespace AudioPieces {

/// How readily Slice by Drum hits hears a hit: Low takes only the clear ones, High takes ghost notes too.
enum class HitSensitivity { Low, Medium, High };

/**
 * @brief Where the drum hits are in a recording (CE-4): a cut just before each one.
 *
 * Reads the level in 2.5 ms hops. A hit is a hop whose peak rises sharply over the quietest of the hops just
 * before it, and comes close enough to the recording's loudest moment to matter (Low 12 dB, Medium 24, High 48); hits
 * closer than 60 ms count once (a flam, a snare's rattle). Each cut lands at the start of the hop before the rise, so
 * the attack stays whole in its piece; the panel then moves it to a zero crossing as it does every cut. A hit right at
 * the start needs no cut.
 * @p mono(frame) returns one value per frame (the caller mixes the channels). Pure, so the tests share it.
 */
template <typename Mono>
std::vector<uint64_t> hitCuts(uint64_t frames, double rate, HitSensitivity sensitivity, Mono&& mono) {
    std::vector<uint64_t> cuts;
    if (frames == 0 || !(rate > 0.0))
        return cuts;
    // How far a hit must jump, and how close to the recording's loudest moment it must reach: the floor follows
    // the recording, so a quiet take slices the same as a loud one.
    struct Rule {
        double riseDb, belowPeakDb;
    };
    const Rule rule = sensitivity == HitSensitivity::Low    ? Rule{12.0, 12.0}
                      : sensitivity == HitSensitivity::High ? Rule{5.0, 48.0}
                                                            : Rule{8.0, 24.0};
    const uint64_t hop = std::max<uint64_t>(1, static_cast<uint64_t>(rate * 0.0025));
    const uint64_t minGap = static_cast<uint64_t>(rate * 0.060);
    const size_t hops = static_cast<size_t>((frames + hop - 1) / hop);
    std::vector<double> levelDb(hops, -120.0);
    for (size_t h = 0; h < hops; ++h) {
        float peak = 0.0f;
        const uint64_t end = std::min(frames, (h + 1) * hop);
        for (uint64_t f = h * hop; f < end; ++f)
            peak = std::max(peak, std::fabs(mono(f)));
        levelDb[h] = peak > 1.0e-6f ? 20.0 * std::log10(static_cast<double>(peak)) : -120.0;
    }
    const double floorDb = *std::max_element(levelDb.begin(), levelDb.end()) - rule.belowPeakDb;
    constexpr size_t kLookBack = 4; // 10 ms
    uint64_t lastHit = 0;
    bool any = false;
    for (size_t h = 1; h < hops; ++h) {
        double before = levelDb[h - 1];
        for (size_t b = 2; b <= kLookBack && b <= h; ++b)
            before = std::min(before, levelDb[h - b]);
        if (levelDb[h] < floorDb || levelDb[h] - before < rule.riseDb)
            continue;
        const uint64_t at = (h - 1) * hop; // the hop before the rise: the attack stays whole
        if (any && at < lastHit + minGap)
            continue;
        any = true;
        lastHit = at;
        if (at >= minGap && at < frames)
            cuts.push_back(at);
    }
    return cuts;
}

} // namespace AudioPieces
} // namespace Audio
} // namespace Aestra

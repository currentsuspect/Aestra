// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Plugin/IValuesBesideParameters.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Aestra {
namespace Audio {
namespace Plugins {

/// The EQ nodes a person adds (slots 7 to 24) as plain numbers. They are not parameters (FD-24), so undo reads and
/// writes them here (IValuesBesideParameters). One place holds the order, for both directions.
struct EQBandValues {
    static constexpr size_t kPerBand = 16;

    template <typename Eq> static std::vector<float> read(const Eq& eq) {
        std::vector<float> v;
        v.reserve((Eq::kMaxDynamicBands - Eq::kLegacyBandCount) * kPerBand);
        for (uint32_t slot = Eq::kLegacyBandCount; slot < Eq::kMaxDynamicBands; ++slot) {
            const auto b = eq.getDynamicBandSlotSnapshot(slot);
            v.insert(v.end(), {b.enabled ? 1.0f : 0.0f, static_cast<float>(b.type), static_cast<float>(b.stereoMode),
                               b.frequencyNorm, b.gainNorm, b.qOrSlopeNorm, b.dynamicEnabled ? 1.0f : 0.0f,
                               b.targetGainNorm, b.thresholdNorm, b.kneeNorm, b.attackNorm, b.releaseNorm,
                               b.sidechainLinked ? 1.0f : 0.0f, static_cast<float>(b.sidechainType),
                               b.sidechainFrequencyNorm, b.sidechainQNorm});
        }
        return v;
    }

    /// Writes only the nodes that differ: the others keep ringing undisturbed.
    template <typename Eq> static void write(Eq& eq, const std::vector<float>& values) {
        const std::vector<float> now = read(eq);
        if (values.size() != now.size()) return;
        for (uint32_t slot = Eq::kLegacyBandCount; slot < Eq::kMaxDynamicBands; ++slot) {
            const size_t at = (slot - Eq::kLegacyBandCount) * kPerBand;
            bool same = true;
            for (size_t i = at; i < at + kPerBand; ++i) same = same && values[i] == now[i];
            if (same) continue;
            const float* f = values.data() + at;
            auto b = Eq::dynamicBandSlotDefaults(slot);
            b.enabled = f[0] > 0.5f;
            b.type = static_cast<decltype(b.type)>(static_cast<int>(f[1]));
            b.stereoMode = static_cast<decltype(b.stereoMode)>(static_cast<int>(f[2]));
            b.frequencyNorm = f[3];
            b.gainNorm = f[4];
            b.qOrSlopeNorm = f[5];
            b.dynamicEnabled = f[6] > 0.5f;
            b.targetGainNorm = f[7];
            b.thresholdNorm = f[8];
            b.kneeNorm = f[9];
            b.attackNorm = f[10];
            b.releaseNorm = f[11];
            b.sidechainLinked = f[12] > 0.5f;
            b.sidechainType = static_cast<decltype(b.sidechainType)>(static_cast<int>(f[13]));
            b.sidechainFrequencyNorm = f[14];
            b.sidechainQNorm = f[15];
            eq.setDynamicBandSlot(slot, b);
        }
    }
};

} // namespace Plugins
} // namespace Audio
} // namespace Aestra

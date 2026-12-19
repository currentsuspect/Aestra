// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Maps the timeline's 128-bit domain ids (AestraUUID: lane id, clip id) onto the 64-bit ids the SelectionModel
// stores (Selection System Spec 2.1). Pure, so a table test can drive it: the per-process `low` counter alone is
// not identity across loaded projects, so both halves are mixed; a valid uuid never maps to 0 (0 is the model's
// "no id"), and the invalid uuid maps to 0.

#include <cstdint>

namespace Aestra {

inline uint64_t selectionIdFromUuid(uint64_t low, uint64_t high) {
    if (low == 0 && high == 0) return 0;
    uint64_t z = low ^ (high + 0x9E3779B97F4A7C15ULL + (low << 6) + (low >> 2));
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    z ^= z >> 31;
    return z == 0 ? 1 : z;
}

} // namespace Aestra

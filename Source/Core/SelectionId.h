// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Maps the timeline's 128-bit domain ids (AestraUUID: lane id, clip id) onto the 64-bit ids the SelectionModel
// stores (Selection System Spec 2.1). Pure, so a table test can drive it: the per-process `low` counter alone is
// not identity across loaded projects, so both halves are mixed; a valid uuid never maps to 0 (0 is the model's
// "no id"), and the invalid uuid maps to 0.

#include <cstdint>
#include <string_view>

namespace Aestra {

inline uint64_t selectionIdFromUuid(uint64_t low, uint64_t high) {
    if (low == 0 && high == 0) return 0;
    uint64_t z = low ^ (high + 0x9E3779B97F4A7C15ULL + (low << 6) + (low >> 2));
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    z ^= z >> 31;
    return z == 0 ? 1 : z;
}

/// A domain id that is a string (a file path, a version id): FNV-1a over the bytes, seeded by `kind` so two kinds of
/// row in one surface (a version and a snapshot) never share an id for the same text. Never 0.
inline uint64_t selectionIdFromString(std::string_view text, uint64_t kind = 0) {
    uint64_t h = 0xCBF29CE484222325ULL ^ (kind * 0x9E3779B97F4A7C15ULL);
    for (const unsigned char c : text) h = (h ^ c) * 0x100000001B3ULL;
    return h == 0 ? 1 : h;
}

} // namespace Aestra

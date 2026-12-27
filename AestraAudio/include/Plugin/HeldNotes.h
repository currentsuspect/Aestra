// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <bitset>
#include <cstddef>
#include <cstdint>

namespace Aestra {
namespace Audio {

/// The notes a hosted plugin was told to start and not yet to end. Stop says "all notes off" as a MIDI controller, which
/// VST3 has no event for and a CLAP plugin need not take, so the host ends each held note itself. Without it a note held
/// at Stop sounded on (Vital, Surge). Audio thread only; nothing allocates.
class HeldNotes {
public:
    void note(uint8_t channel, uint8_t key, bool starts) noexcept { m_held[index(channel, key)] = starts; }

    /// All Sound Off (120) or All Notes Off (123).
    static bool endsAll(const uint8_t* data) noexcept {
        return (data[0] & 0xF0) == 0xB0 && (data[1] == 120 || data[1] == 123);
    }

    /// Calls @p end(key) for every note held on @p channel; each one it returns true for is no longer held.
    template <typename End> void endAll(uint8_t channel, End&& end) noexcept {
        for (int key = 0; key < 128; ++key) {
            const size_t at = index(channel, static_cast<uint8_t>(key));
            if (m_held[at] && end(static_cast<uint8_t>(key))) m_held[at] = false;
        }
    }

private:
    static size_t index(uint8_t channel, uint8_t key) noexcept {
        return static_cast<size_t>(channel & 0x0F) * 128 + (key & 0x7F);
    }
    std::bitset<16 * 128> m_held;
};

} // namespace Audio
} // namespace Aestra

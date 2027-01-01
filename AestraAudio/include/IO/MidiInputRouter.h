// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <array>
#include <cstdint>

namespace Aestra {
namespace Audio {

/**
 * @brief Sends one controller's messages to the right instrument while the selected instrument changes under it.
 *
 * A key, a pedal and a wheel are held things: they were pressed on one instrument and are let go later, perhaps after
 * the user selected another. Sending each message to whatever is selected at that moment leaves the first instrument
 * with a note, a pedal or a bend that never ends. So:
 *  - a note-off goes to the instrument that got the note-on;
 *  - when the selection changes, the instrument left behind gets its pedal up and its wheels back at rest, and the new
 *    one gets the pedal and wheels where they really are.
 *
 * One per open port (two keyboards can hold the same key). Not thread-safe: the owner serializes calls. No allocation.
 * Sink: (unitId, status, data1, data2).
 */
class MidiInputRouter {
public:
    /// @p status, @p data1, @p data2 as MidiInputService::translateMessage returns them. @p target 0 = none selected.
    template <typename Sink>
    void handle(uint8_t status, uint8_t data1, uint8_t data2, uint64_t target, Sink&& sink) {
        const uint8_t kind = status & 0xF0;
        const uint8_t ch = status & 0x0F;
        const uint8_t key = data1 & 0x7F;
        follow(ch, target, sink);

        if (kind == 0x90) {
            uint64_t& holder = m_noteUnit[ch][key];
            if (holder != 0 && holder != target)
                sink(holder, offStatus(ch), key, uint8_t{0});
            holder = target;
        } else if (kind == 0x80) {
            uint64_t& holder = m_noteUnit[ch][key];
            const uint64_t unit = holder != 0 ? holder : target;
            holder = 0;
            if (unit != 0)
                sink(unit, status, data1, data2);
            return;
        } else if (kind == 0xE0) {
            m_channels[ch].bend = static_cast<uint16_t>(data1 | (data2 << 7));
        } else if (kind == 0xB0 && data1 == kModWheel) {
            m_channels[ch].mod = data2;
        } else if (kind == 0xB0 && data1 == kSustainPedal) {
            m_channels[ch].pedal = data2;
        }
        if (target != 0)
            sink(target, status, data1, data2);
    }

    /// Let go of everything this controller holds: it was unplugged, or input is stopping.
    template <typename Sink> void releaseAll(Sink&& sink) {
        for (uint8_t ch = 0; ch < 16; ++ch) {
            for (uint8_t key = 0; key < 128; ++key) {
                if (m_noteUnit[ch][key] != 0)
                    sink(m_noteUnit[ch][key], offStatus(ch), key, uint8_t{0});
                m_noteUnit[ch][key] = 0;
            }
            rest(ch, sink);
            m_channels[ch] = Channel{};
        }
    }

private:
    static constexpr uint8_t kModWheel = 1;
    static constexpr uint8_t kSustainPedal = 64;
    static constexpr uint16_t kBendCentre = 8192;

    struct Channel {
        uint64_t unit{0}; ///< who the pedal and wheels were last sent to
        uint16_t bend{kBendCentre};
        uint8_t mod{0};
        uint8_t pedal{0};
    };

    static uint8_t offStatus(uint8_t ch) { return static_cast<uint8_t>(0x80 | ch); }

    template <typename Sink> void rest(uint8_t ch, Sink&& sink) {
        const Channel& c = m_channels[ch];
        if (c.unit == 0)
            return;
        const auto cc = static_cast<uint8_t>(0xB0 | ch);
        if (c.pedal != 0)
            sink(c.unit, cc, kSustainPedal, uint8_t{0});
        if (c.mod != 0)
            sink(c.unit, cc, kModWheel, uint8_t{0});
        if (c.bend != kBendCentre)
            sink(c.unit, static_cast<uint8_t>(0xE0 | ch), uint8_t{0}, uint8_t{64});
    }

    template <typename Sink> void follow(uint8_t ch, uint64_t target, Sink&& sink) {
        Channel& c = m_channels[ch];
        if (c.unit == target)
            return;
        rest(ch, sink);
        c.unit = target;
        if (target == 0)
            return;
        const auto cc = static_cast<uint8_t>(0xB0 | ch);
        if (c.pedal != 0)
            sink(target, cc, kSustainPedal, c.pedal);
        if (c.mod != 0)
            sink(target, cc, kModWheel, c.mod);
        if (c.bend != kBendCentre)
            sink(target, static_cast<uint8_t>(0xE0 | ch), static_cast<uint8_t>(c.bend & 0x7F),
                 static_cast<uint8_t>(c.bend >> 7));
    }

    std::array<std::array<uint64_t, 128>, 16> m_noteUnit{};
    std::array<Channel, 16> m_channels{};
};

} // namespace Audio
} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// A synth's own window can play notes from the computer keyboard, and Vital's sometimes misses the key coming up: the note
// then sounded until Stop (owner, 26 Dec 2026; 2 of 8 taps on a slow screen, with nothing taking the keyboard from it).
// Aestra never saw that note, so it could not end it. This watches the keys while the plugin's window has the keyboard.
// Once every key and mouse button is up, nothing typed has a reason to sound, and the plugin is told so. Three times,
// because a window that is behind can start the note after the first. It waits while Aestra itself holds a note there.
// No X11 and no plugin format in here, so a test can drive it.

#include <atomic>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace AestraHelper {

class TypedNoteGuard {
public:
    /// Window thread. @p pluginHasKeyboard: the keyboard focus is inside the plugin's window.
    void watch(double seconds, bool keyDown, bool buttonDown, bool pluginHasKeyboard) {
        if (keyDown && pluginHasKeyboard) {
            m_typed = true;
            m_upSince = -1.0;
            m_told = 0;
            m_release.store(false, std::memory_order_release); // a key is held again: its note must not be cut
            return;
        }
        if (keyDown || buttonDown) { // something is held: it must not be cut, and what was not sent yet waits for it
            m_upSince = -1.0;
            if (m_release.exchange(false, std::memory_order_acq_rel)) {
                m_typed = true;
                --m_told;
            }
            return;
        }
        if (!m_typed) return;
        if (m_upSince < 0.0) m_upSince = seconds;
        static constexpr double kTellAfter[] = {0.15, 0.8, 2.5};
        if (seconds - m_upSince < kTellAfter[m_told]) return;
        m_release.store(true, std::memory_order_release);
        if (++m_told == 3) m_typed = false;
    }

    /// Audio thread, before each block. @p midi holds {offset u32, size u8, data[3]} records. Puts the releases first, so
    /// a note starting in this block is not cut. Never allocates: without room it waits for the next block.
    void apply(std::vector<uint8_t>& midi) {
        if (m_held.none() && m_release.load(std::memory_order_acquire) && midi.size() + kBytes <= midi.capacity() &&
            m_release.exchange(false, std::memory_order_acq_rel)) {
            midi.insert(midi.begin(), kBytes, uint8_t{0});
            for (size_t key = 0; key < 128; ++key) put(midi, key, 0x80, static_cast<uint8_t>(key));
            put(midi, 128, 0xB0, 123);
        }
        for (size_t at = 0; at + 8 <= midi.size(); at += 8) {
            const uint8_t kind = midi[at + 5] & 0xF0, channel = midi[at + 5] & 0x0F, data = midi[at + 6] & 0x7F;
            const size_t note = static_cast<size_t>(channel) * 128 + data;
            if (kind == 0x90) m_held[note] = midi[at + 7] != 0;
            else if (kind == 0x80) m_held[note] = false;
            else if (kind == 0xB0 && (data == 120 || data == 123))
                for (size_t key = 0; key < 128; ++key) m_held[static_cast<size_t>(channel) * 128 + key] = false;
        }
    }

private:
    static constexpr size_t kBytes = 129 * 8;
    static void put(std::vector<uint8_t>& midi, size_t index, uint8_t status, uint8_t data) {
        midi[index * 8 + 4] = 3;
        midi[index * 8 + 5] = status;
        midi[index * 8 + 6] = data;
    }
    bool m_typed = false;
    double m_upSince = -1.0;
    int m_told = 0;
    std::atomic<bool> m_release{false};
    std::bitset<16 * 128> m_held; // audio thread only
};

} // namespace AestraHelper

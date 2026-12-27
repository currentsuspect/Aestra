// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// TypedNoteGuardTest — a note a synth's own window started from the computer keyboard ends once every key is up.
//
// Vital's window sometimes misses the key coming up and the note sounded until Stop (owner, 26 Dec 2026). The guard must
// end it, and must not cut anything else: a note Aestra holds, a key still down, a knob or on-screen key under the mouse.
#include "TypedNoteGuard.h"

#include <iostream>
#include <string>
#include <vector>

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << "\n";
    if (!ok) ++g_failures;
}
using Block = std::vector<uint8_t>;
void add(Block& b, uint32_t offset, uint8_t status, uint8_t d1, uint8_t d2) {
    const uint8_t record[8] = {static_cast<uint8_t>(offset), 0, 0, 0, 3, status, d1, d2};
    b.insert(b.end(), record, record + 8);
}
/// One block through the guard: whether it carried the releases.
bool released(AestraHelper::TypedNoteGuard& guard, Block block = {}) {
    const size_t before = block.size();
    block.reserve(8192);
    guard.apply(block);
    return block.size() > before;
}
struct Tap {
    AestraHelper::TypedNoteGuard guard;
    Tap() {
        guard.watch(1.0, true, false, true);
        guard.watch(1.1, false, false, false);
    }
};
} // namespace

int main() {
    {
        Tap t;
        check(!released(t.guard), "nothing is sent the moment the key comes up");
        t.guard.watch(1.3, false, false, false);
        Block block;
        block.reserve(8192);
        add(block, 5, 0x90, 60, 100);
        t.guard.apply(block);
        bool everyKey = block.size() == 130 * 8;
        for (size_t key = 0; everyKey && key < 128; ++key) everyKey = block[key * 8 + 5] == 0x80 && block[key * 8 + 6] == key;
        check(everyKey && block[128 * 8 + 5] == 0xB0 && block[128 * 8 + 6] == 123, "then every note is let go");
        check(everyKey && block[129 * 8 + 5] == 0x90 && block[129 * 8] == 5, "before a note that starts in the same block");
        check(!released(t.guard), "once, not in every block");
    }
    {
        Tap t;
        int times = 0;
        for (int i = 0; i < 100; ++i) {
            t.guard.watch(1.1 + i * 0.05, false, false, false);
            times += released(t.guard);
        }
        check(times == 3, "three times in all, for a window that starts the note late (" + std::to_string(times) + ")");
    }
    {
        Tap t;
        Block on, off;
        add(on, 0, 0x90, 48, 90);
        add(off, 0, 0x80, 48, 0);
        released(t.guard, on);
        t.guard.watch(1.3, false, false, false);
        check(!released(t.guard), "a note Aestra holds is not cut");
        released(t.guard, off);
        check(released(t.guard), "the release comes when Aestra's note has ended");
    }
    {
        Tap t;
        t.guard.watch(1.3, false, false, false);
        t.guard.watch(1.31, true, false, true);
        check(!released(t.guard), "a key pressed again before the release was sent is not cut");
    }
    {
        Tap t;
        t.guard.watch(1.3, false, true, false);
        t.guard.watch(5.0, false, true, false);
        check(!released(t.guard), "nothing while a mouse button is down");
    }
    {
        // The last release waits behind a note Aestra holds; meanwhile a key on the synth's screen is held with the mouse.
        Tap t;
        Block on, off;
        add(on, 0, 0x90, 48, 90);
        add(off, 0, 0x80, 48, 0);
        released(t.guard, on);
        for (const double at : {1.3, 2.0, 4.0}) t.guard.watch(at, false, false, false);
        t.guard.watch(4.1, false, true, false);
        released(t.guard, off);
        check(!released(t.guard), "the last release too is held back by a mouse button");
        t.guard.watch(4.5, false, false, false);
        t.guard.watch(7.1, false, false, false);
        check(released(t.guard) && !released(t.guard), "and sent once the button is up");
    }
    {
        AestraHelper::TypedNoteGuard guard;
        guard.watch(1.0, true, false, false);
        guard.watch(1.1, false, false, false);
        guard.watch(9.0, false, false, false);
        check(!released(guard), "keys typed into Aestra, not the plugin, send nothing");
    }
    {
        Tap t;
        t.guard.watch(1.3, false, false, false);
        Block tight;
        const auto room = tight.capacity();
        t.guard.apply(tight);
        check(tight.empty() && tight.capacity() == room, "without room it waits and does not allocate");
        check(released(t.guard), "and goes in the next block that has room");
    }
    std::cout << (g_failures ? "TypedNoteGuardTest FAILED\n" : "TypedNoteGuardTest passed\n");
    return g_failures ? 1 : 0;
}

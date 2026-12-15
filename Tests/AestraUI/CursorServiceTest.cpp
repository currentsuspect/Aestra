// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// CursorServiceTest — pins the NUICursorService state machine (cursor
// unification phase 1). A fake host records the exact call sequence so the
// invariants that make the "infinite drag" magic reliable are enforced:
//   * begin: hide THEN grab
//   * end: warp THEN show THEN ungrab (cursor never renders at the drifted
//     pre-warp position; grab released only after the warp landed)
//   * cancel: show + ungrab, NO warp (safe fallback when focus is gone)
//   * GrabOrigin policy restores the stored begin position
//   * begin-while-captured recovers (cancel + fresh begin) instead of wedging

#include "../../AestraUI/Platform/NUICursorService.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

using namespace AestraUI;

namespace {

int g_failures = 0;

#define CHECK(cond)                                                            \
    do {                                                                       \
        if (!(cond)) {                                                         \
            std::fprintf(stderr, "FAIL (line %d): %s\n", __LINE__, #cond);     \
            ++g_failures;                                                      \
        }                                                                      \
    } while (0)

struct FakeHost : NUICursorHost {
    std::vector<std::string> calls;
    void hostHideCursor() override { calls.push_back("hide"); }
    void hostShowCursor() override { calls.push_back("show"); }
    bool hostWarpCursor(int x, int y) override {
        calls.push_back("warp:" + std::to_string(x) + "," + std::to_string(y));
        return false; // like SDL: whether the warp landed is known only from its echo
    }
    void hostSetPointerGrab(bool g) override { calls.push_back(g ? "grab" : "ungrab"); }
};

void testBeginEndOrdering() {
    FakeHost host;
    NUICursorService svc(host);
    CHECK(!svc.isCaptured());

    svc.beginDragCapture(NUICursorRestorePolicy::KnobCenter, 10, 20);
    CHECK(svc.isCaptured());
    CHECK((host.calls == std::vector<std::string>{"hide", "grab"}));

    svc.endDragCapture(100, 200);
    CHECK(!svc.isCaptured());
    CHECK((host.calls ==
           std::vector<std::string>{"hide", "grab", "warp:100,200", "show", "ungrab"}));
    std::puts("  begin/end ordering: ok");
}

void testGrabOriginPolicy() {
    FakeHost host;
    NUICursorService svc(host);
    svc.beginDragCapture(NUICursorRestorePolicy::GrabOrigin, 33, 44);
    svc.endDragCapture(999, 999); // args must be ignored for GrabOrigin
    CHECK((host.calls ==
           std::vector<std::string>{"hide", "grab", "warp:33,44", "show", "ungrab"}));
    std::puts("  grab-origin policy: ok");
}

void testCancelDoesNotWarp() {
    FakeHost host;
    NUICursorService svc(host);
    svc.beginDragCapture(NUICursorRestorePolicy::KnobCenter, 1, 2);
    svc.cancelDragCapture();
    CHECK(!svc.isCaptured());
    CHECK((host.calls == std::vector<std::string>{"hide", "grab", "show", "ungrab"}));

    // end/cancel when idle are no-ops
    svc.endDragCapture(5, 5);
    svc.cancelDragCapture();
    CHECK((host.calls == std::vector<std::string>{"hide", "grab", "show", "ungrab"}));
    std::puts("  cancel semantics: ok");
}

void testBeginWhileCapturedRecovers() {
    FakeHost host;
    NUICursorService svc(host);
    svc.beginDragCapture(NUICursorRestorePolicy::KnobCenter, 1, 1);
    // Lost release event; a second begin must cancel (show+ungrab, no warp)
    // then start cleanly.
    svc.beginDragCapture(NUICursorRestorePolicy::GrabOrigin, 7, 8);
    CHECK(svc.isCaptured());
    CHECK((host.calls == std::vector<std::string>{"hide", "grab",       // first
                                                  "show", "ungrab",     // recovery cancel
                                                  "hide", "grab"}));    // second
    svc.endDragCapture(0, 0);
    CHECK((host.calls.back() == "ungrab"));
    CHECK((host.calls[host.calls.size() - 3] == "warp:7,8")); // GrabOrigin of second begin
    std::puts("  begin-while-captured recovery: ok");
}

void testReentrantBeginRefused() {
    struct EvilHost : NUICursorHost {
        NUICursorService* svc = nullptr;
        bool reentrantResult = true;
        std::vector<std::string> calls;
        void hostHideCursor() override { calls.push_back("hide"); }
        void hostShowCursor() override {
            calls.push_back("show");
            // Fires during end/cancel transition: a begin here must be REFUSED
            // so the old capture fully reaches idle first.
            if (svc) reentrantResult = svc->beginDragCapture(NUICursorRestorePolicy::KnobCenter, 5, 5);
        }
        bool hostWarpCursor(int x, int y) override {
            calls.push_back("warp:" + std::to_string(x) + "," + std::to_string(y));
            return false;
        }
        void hostSetPointerGrab(bool g) override { calls.push_back(g ? "grab" : "ungrab"); }
    };
    EvilHost host;
    NUICursorService svc(host);
    host.svc = &svc;
    CHECK(svc.beginDragCapture(NUICursorRestorePolicy::KnobCenter, 1, 1));
    svc.endDragCapture(9, 9);
    CHECK(host.reentrantResult == false); // the mid-transition begin was refused
    CHECK(!svc.isCaptured());             // and the service ended at idle
    // Full, uncorrupted end sequence despite the reentrant attempt.
    CHECK((host.calls == std::vector<std::string>{"hide", "grab", "warp:9,9", "show", "ungrab"}));
    // After the transition completes, a fresh begin works again.
    host.svc = nullptr;
    CHECK(svc.beginDragCapture(NUICursorRestorePolicy::GrabOrigin, 2, 2));
    CHECK(svc.isCaptured());
    std::puts("  reentrant-begin refused: ok");
}

void testFeedMotionDeltaAndRecenter() {
    FakeHost host;
    NUICursorService svc(host);
    svc.beginDragCapture(NUICursorRestorePolicy::KnobCenter, 100, 100);
    host.calls.clear();

    // Physical pointer moves 100,100 -> 100,90 (up 10). Delta is measured from
    // the anchor; the service recenters back to the anchor.
    auto d1 = svc.feedPhysicalMotion(100, 90);
    CHECK(d1.dx == 0 && d1.dy == -10);
    CHECK((host.calls == std::vector<std::string>{"warp:100,100"})); // recentered

    // The recenter warp's own synthetic event (lands on the anchor) is a zero
    // delta and does NOT recenter again.
    auto dSynthetic = svc.feedPhysicalMotion(100, 100);
    CHECK(dSynthetic.dx == 0 && dSynthetic.dy == 0);
    CHECK((host.calls == std::vector<std::string>{"warp:100,100"})); // unchanged

    // Next real motion is again measured from the anchor (pointer was pinned
    // there) — so a second up-10 gives the same delta regardless of how far
    // the drag has travelled. This is what defeats window-edge saturation.
    auto d2 = svc.feedPhysicalMotion(100, 90);
    CHECK(d2.dx == 0 && d2.dy == -10);
    CHECK((host.calls == std::vector<std::string>{"warp:100,100", "warp:100,100"}));

    // Zero motion neither deltas nor warps (no spam while idle).
    auto d3 = svc.feedPhysicalMotion(100, 100);
    // (100,100 == anchor but m_expectRecenterEvent was cleared by dSynthetic and
    // re-set by d2; this lands as the d2 recenter's synthetic -> zero, no warp.)
    CHECK(d3.dx == 0 && d3.dy == 0);
    CHECK(host.calls.size() == 2);

    // After capture ends, motion is ignored.
    svc.endDragCapture(100, 100);
    auto d4 = svc.feedPhysicalMotion(50, 50);
    CHECK(d4.dx == 0 && d4.dy == 0);
    std::puts("  feed-motion delta + recenter: ok");
}

// A warp the platform ignores (native Wayland: a warp without a pointer lock does nothing). The pointer keeps moving; each
// reading must be measured from the previous reading, not from the anchor the service asked for. Measuring from the anchor
// made the reported motion grow with every event (1, 2, 3, 4 for a steady 1 px per event), so the value ran away from the hand.
void testSilentWarpDoesNotAccelerate() {
    struct SilentHost : NUICursorHost {
        int warps = 0;
        void hostHideCursor() override {}
        void hostShowCursor() override {}
        bool hostWarpCursor(int, int) override { // asked for, never lands
            ++warps;
            return false;
        }
        void hostSetPointerGrab(bool) override {}
    } host;
    NUICursorService svc(host);
    svc.beginDragCapture(NUICursorRestorePolicy::KnobCenter, 100, 100);

    int total = 0;
    int largest = 0;
    for (int y = 99; y >= 96; --y) { // the pointer drifts up 1 px per event: 4 px in all
        const auto d = svc.feedPhysicalMotion(100, y);
        total += -d.dy;
        largest = std::max(largest, -d.dy);
    }
    CHECK(host.warps > 0);          // premise: the service did ask for recenter warps
    CHECK(largest == 1);            // each step is the 1 px the pointer moved
    CHECK(total == 4);              // and the total is the real travel
    std::puts("  silent warp does not accelerate: ok");
}

// Win32: SetCursorPos lands at once, but its WM_MOUSEMOVE echo reports wherever the pointer is when the message is
// retrieved. If the hand moves before then, the echo is the anchor plus that motion, not the anchor. Measured from the
// pre-warp reading, steady motion then reported almost nothing (each reading minus the last) and the motion was lost
// (CodeRabbit on #1504). A host that confirms the landing makes the anchor the reference at once.
void testConfirmedWarpMeasuresFromTheAnchor() {
    struct Win32LikeHost : NUICursorHost {
        int warps = 0;
        void hostHideCursor() override {}
        void hostShowCursor() override {}
        bool hostWarpCursor(int, int) override {
            ++warps;
            return true; // the platform says the pointer is at the anchor now
        }
        void hostSetPointerGrab(bool) override {}
    } host;
    NUICursorService svc(host);
    svc.beginDragCapture(NUICursorRestorePolicy::KnobCenter, 100, 100);

    // A steady 3 px per reading upward. Every reading after a recenter is the anchor plus the 3 px moved since,
    // including the warp's own echo, which never sits exactly on the anchor.
    int total = 0;
    bool eachIsThree = true;
    for (int i = 0; i < 4; ++i) {
        const auto d = svc.feedPhysicalMotion(100, 97);
        total += -d.dy;
        eachIsThree = eachIsThree && d.dy == -3 && d.dx == 0;
    }
    CHECK(host.warps == 4);   // premise: each reading recentered
    CHECK(eachIsThree);       // each reading is the 3 px the hand moved since the warp
    CHECK(total == 12);       // nothing lost
    // An echo that does sit on the anchor is no motion and asks for no warp.
    const auto still = svc.feedPhysicalMotion(100, 100);
    CHECK(still.dx == 0 && still.dy == 0 && host.warps == 4);
    std::puts("  confirmed warp measures from the anchor: ok");
}

// Native relative mode (SDL lock): deltas arrive as deltas. They must not pass through the recenter-echo
// filter — with an anchor of (100,100), a -4 then +4 hand motion reported -4,0 through the absolute path
// because the return to the anchor looked like a warp echo (CodeRabbit, #1570).
void testRelativeMotionBypassesEchoFilter() {
    FakeHost host;
    NUICursorService svc(host);
    svc.beginDragCapture(NUICursorRestorePolicy::KnobCenter, 100, 100);
    host.calls.clear();

    const auto d1 = svc.feedRelativeMotion(0, -4);
    CHECK(d1.dx == 0 && d1.dy == -4);
    const auto d2 = svc.feedRelativeMotion(0, 4);
    CHECK(d2.dx == 0 && d2.dy == 4);  // back to the anchor is real motion here, not an echo
    const auto d3 = svc.feedRelativeMotion(3, 0);
    CHECK(d3.dx == 3 && d3.dy == 0);
    CHECK(host.calls.empty());  // no recenter warps on the relative path

    svc.endDragCapture(100, 100);
    const auto d4 = svc.feedRelativeMotion(5, 5);
    CHECK(d4.dx == 0 && d4.dy == 0);  // ignored once the capture has ended
    std::puts("  relative motion bypasses echo filter: ok");
}

} // namespace

int main() {
    std::puts("CursorServiceTest:");
    testBeginEndOrdering();
    testGrabOriginPolicy();
    testCancelDoesNotWarp();
    testBeginWhileCapturedRecovers();
    testReentrantBeginRefused();
    testFeedMotionDeltaAndRecenter();
    testSilentWarpDoesNotAccelerate();
    testConfirmedWarpMeasuresFromTheAnchor();
    testRelativeMotionBypassesEchoFilter();
    if (g_failures == 0) {
        std::puts("CursorServiceTest: PASS");
        return 0;
    }
    std::fprintf(stderr, "CursorServiceTest: FAILED (%d checks)\n", g_failures);
    return 1;
}

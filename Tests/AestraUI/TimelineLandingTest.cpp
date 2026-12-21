// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// How a clip arrives on the timeline (TimelineLanding.h), and how the drag manager tells the drag chip a drag ended.
#include "../../Source/Components/TimelineLanding.h"
#include "../../AestraUI/Core/NUIDragDrop.h"

#include <cmath>
#include <iostream>
#include <memory>

using namespace AestraUI;
namespace TL = Aestra::Audio::TimelineLanding;

namespace {
int g_failures = 0;
void check(bool ok, const char* what) {
    std::cout << (ok ? "  ok   " : "  FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

struct Target : IDropTarget {
    bool takes = true, shows = true;
    DropFeedback feedback = DropFeedback::Copy;
    DropFeedback onDragEnter(const DragData&, const NUIPoint&) override { return feedback; }
    DropFeedback onDragOver(const DragData&, const NUIPoint&) override { return feedback; }
    void onDragLeave() override {}
    DropResult onDrop(const DragData&, const NUIPoint&) override { DropResult r; r.accepted = takes; return r; }
    NUIRect getDropBounds() const override { return {100.0f, 0.0f, 100.0f, 100.0f}; }
    bool drawsLandingPreview() const override { return shows; }
};
} // namespace

int main() {
    std::cout << "[1] width\n";
    check(TL::widthFor(8.0, 20.0f) == 160.0f, "a known length is drawn at that length");
    check(TL::widthFor(0.0, 20.0f) == TL::kUnknownWidth, "an unknown one takes the stand-in width");
    check(TL::widthFor(0.01, 2.0f) == TL::kMinWidth, "a one-shot at a far zoom still shows");
    check(TL::widthFor(std::nan(""), 20.0f) == TL::kUnknownWidth, "a bad length is an unknown one");

    std::cout << "[2] glide\n";
    float x = 0.0f;
    int frames = 0;
    while (x != 100.0f && frames < 1000) { x = TL::glide(x, 100.0f, 1.0f / 60.0f); ++frames; }
    check(x == 100.0f && frames < 20, "arrives exactly, in under a third of a second");
    const float once = TL::glide(0.0f, 100.0f, 1.0f / 30.0f), twice = TL::glide(TL::glide(0.0f, 100.0f, 1.0f / 60.0f), 100.0f, 1.0f / 60.0f);
    check(std::abs(once - twice) < 0.01f, "the same at 30 and 60 frames a second");

    std::cout << "[3] the light on a landed clip\n";
    check(TL::settleLight(0.0f) == TL::kSettleStrength && TL::settleLight(TL::kSettleSeconds) == 0.0f, "full, then gone");
    check(TL::settleLight(0.05f) > TL::settleLight(0.15f), "only ever fades");

    std::cout << "[4] who draws the thing in hand, and how the drag ended\n";
    auto& drag = NUIDragDropManager::getInstance();
    auto target = std::make_shared<Target>();
    drag.registerDropTarget(target);
    DragData sound;
    sound.type = DragDataType::File;
    const NUIPoint start{10.0f, 10.0f}, over{150.0f, 50.0f}, away{400.0f, 400.0f};
    drag.beginDrag(sound, start, nullptr);
    drag.updateDrag(away);
    check(!drag.targetShowsLanding(), "over nothing: the pointer carries it");
    drag.updateDrag(over);
    check(drag.targetShowsLanding(), "over a target that draws the landing: the target does");
    target->feedback = DropFeedback::Invalid;
    drag.updateDrag({151.0f, 50.0f});
    check(!drag.targetShowsLanding(), "where that target refuses it: the pointer carries it again");
    target->feedback = DropFeedback::Copy;
    drag.endDrag(over);
    check(drag.lastDropAccepted(), "taken");
    drag.beginDrag(sound, start, nullptr);
    drag.updateDrag(away);
    drag.endDrag(away);
    check(!drag.lastDropAccepted(), "released over nothing: not taken");
    drag.beginDrag(sound, start, nullptr);
    drag.updateDrag(over);
    drag.endDrag(over);
    drag.beginDrag(sound, start, nullptr);
    drag.updateDrag(over);
    drag.cancelDrag();
    check(!drag.lastDropAccepted(), "Esc after a good drop: not taken");
    drag.unregisterDropTarget(target.get());

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}

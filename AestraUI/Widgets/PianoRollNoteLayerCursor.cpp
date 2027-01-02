// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Which cursor the note layer shows (split from PianoRollNoteLayer.cpp).

#include "NUIPianoRollWidgets.h"
#include "PianoRollGhostCompare.h"
#include "../Platform/NUIPlatformBridge.h"

namespace AestraUI {

NUICursorStyle PianoRollNoteLayer::toolCursor() const {
    // The cursor names the active tool over empty grid (SPEC 3 §3.4).
    switch (tool_) {
    case GlobalTool::Pencil:
        return NUICursorStyle::Pencil;
    case GlobalTool::Eraser:
        return NUICursorStyle::Eraser;
    default:
        return NUICursorStyle::Arrow;
    }
}

// Every cursor this layer sets goes through here. While any popup (menu, dropdown, picker) is open and no gesture
// is running, the pointer belongs to the popup, not to the grid: the grid shows the arrow instead of the pencil,
// eraser or edge handle it would otherwise draw under a menu it cannot see.
void PianoRollNoteLayer::applyCursor(NUICursorStyle style) {
    if (!platformBridge_) return;
    const bool popupOwnsPointer = state_ == State::None && NUIComponent::isAnyPopupOpen();
    platformBridge_->setCursorStyle(popupOwnsPointer ? NUICursorStyle::Arrow : style);
}

// A menu that opens on top of a pointer already over the grid sends the grid no further moves, so nothing else would
// take the pencil back: hand it back on the next frame.
void PianoRollNoteLayer::onUpdate(double deltaTime) {
    NUIComponent::onUpdate(deltaTime);
    scrollAtEdge(deltaTime);
    if (pointerInside_ && state_ == State::None && NUIComponent::isAnyPopupOpen()) {
        applyCursor(NUICursorStyle::Arrow);
        pointerInside_ = false;
    }
    if (platformBridge_) resolveHover(platformBridge_->altHeld());
}

void PianoRollNoteLayer::rememberDrag(const NUIMouseEvent& event) {
    // A press near an edge is no reason to scroll: only once the pointer has been pulled somewhere.
    constexpr float kPulled = 4.0f;
    if (lastDrag_ || std::abs(event.position.x - dragStartPos_.x) >= kPulled || std::abs(event.position.y - dragStartPos_.y) >= kPulled)
        lastDrag_ = event;
}

void PianoRollNoteLayer::scrollAtEdge(double deltaTime) {
    // No button down: let go, or the window lost the keyboard mid-drag and the release will never come.
    if (state_ == State::None || !isPointerButtonHeld()) lastDrag_.reset();
    if (!lastDrag_) return;
    const auto b = getBounds();
    // -1..1: how close to the near or the far edge, 0 away from both.
    const auto pull = [](float fromNear, float fromFar) {
        if (fromNear < kEdgeThreshold) return -std::clamp(1.0f - fromNear / kEdgeThreshold, 0.0f, 1.0f);
        return fromFar < kEdgeThreshold ? std::clamp(1.0f - fromFar / kEdgeThreshold, 0.0f, 1.0f) : 0.0f;
    };
    const NUIPoint at = lastDrag_->position;
    const float step = kMaxScrollSpeed * static_cast<float>(std::clamp(deltaTime, 0.0, 0.05)); // a slow frame does not leap
    const float dx = pull(at.x - b.x, b.right() - at.x) * step, dy = pull(at.y - b.y, b.bottom() - at.y) * step;
    auto* view = dynamic_cast<PianoRollView*>(getParent());
    if (!view || (dx == 0.0f && dy == 0.0f)) return;
    const float beforeX = scrollX_, beforeY = scrollY_;
    // The view knows how far it scrolls and hands the result back. Held here to the pattern's own length, a pattern
    // that fits on screen sent the view to bar 1 in the middle of a drag (owner, 30 Dec 2026).
    view->applyEdgeAutoScroll(scrollX_ + dx, scrollY_ + dy);
    if (scrollX_ == beforeX && scrollY_ == beforeY) return;
    const NUIMouseEvent held = *lastDrag_;
    onMouseEvent(held); // what is being dragged stays under the pointer
    view->repaint();
}

std::optional<std::pair<uint64_t, uint64_t>> PianoRollNoteLayer::ghostToOpen(const NUIMouseEvent& event) {
    if (!(event.modifiers & NUIModifiers::Alt) || !onGhostNoteOpened_) return std::nullopt;
    const auto b = getBounds();
    const float localX = event.position.x - b.x + scrollX_, localY = event.position.y - b.y + scrollY_;
    if (findNoteAt(localX, localY) != -1) return std::nullopt; // your own note on top is cloned, as always
    return ghostNoteAt(ghostPatterns_, showOtherPatterns_, localX, localY, pixelsPerBeat_, keyHeight_);
}

void PianoRollNoteLayer::rememberHover(const NUIMouseEvent& event) {
    hoverPos_ = event.position;
    hoverAlt_ = static_cast<bool>(event.modifiers & NUIModifiers::Alt);
    hoverView_ = hoverView();
    if (platformBridge_) hoverScreenPos_ = platformBridge_->getCursorPosition();
}

std::array<float, 6> PianoRollNoteLayer::hoverView() const {
    uint32_t where = static_cast<uint32_t>(notes_.size()); // the arrow keys move a note under a pointer at rest
    for (const auto& note : notes_)
        where = where * 31u + static_cast<uint32_t>(note.pitch) + static_cast<uint32_t>(std::hash<double>{}(note.startBeat * 7.0 + note.durationBeats));
    return {scrollX_, scrollY_, pixelsPerBeat_, keyHeight_, showOtherPatterns_ ? 1.0f : 0.0f, static_cast<float>(where & 0xFFFFFFu)};
}

void PianoRollNoteLayer::pointerIsHere(const NUIMouseEvent& event) {
    pointerInside_ = true;
    if (!event.released) return;
    rememberHover(event); // a drag ends somewhere else than it began
    hoverAlt_.reset();
}

// Alt says what a click would do, and it is pressed with the pointer at rest: no move comes to say so.
void PianoRollNoteLayer::resolveHover(bool alt) {
    if (!pointerInside_ || state_ != State::None || (hoverAlt_ == alt && hoverView_ == hoverView())) return;
    if (platformBridge_) { // moved without a word to the grid: the pointer is over a window on top of it
        const NUIPoint now = platformBridge_->getCursorPosition();
        if (now.x != hoverScreenPos_.x || now.y != hoverScreenPos_.y) return;
    }
    NUIMouseEvent move;
    move.type = NUIMouseEventType::Move;
    move.position = hoverPos_;
    move.modifiers = alt ? NUIModifiers::Alt : NUIModifiers::None;
    onMouseEvent(move);
}

} // namespace AestraUI

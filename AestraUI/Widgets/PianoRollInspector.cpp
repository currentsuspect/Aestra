// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "PianoRollInspector.h"

#include "NUIPianoRollWidgets.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "HistorySheet.h"
#include "PaletteDraw.h"
#include "PianoRollLook.h"
#include "PluginEditorKit.h"
#include "../Graphics/NUIDepth.h"

#include <algorithm>
#include <cmath>

namespace AestraUI {

namespace {
constexpr float kPad = 16.0f;
constexpr float kBarH = 6.0f;
constexpr float kIdeaPitch = 56.0f, kIdeaGap = 8.0f; // from one idea card to the next, and the space between them
constexpr float kIdeaFoot = 34.0f;                   // under the last one: what Tab does, and the card's edge
} // namespace

PianoRollInspector::Summary PianoRollInspector::summarize() const {
    Summary s;
    auto layer = layer_.lock();
    if (!layer) return s;
    double first = 0.0, last = 0.0, velocitySum = 0.0, chanceSum = 0.0;
    float v0 = 0.0f, c0 = 1.0f;
    int r0 = 1;
    for (const auto& n : layer->getNotes()) {
        if (!n.selected || n.isDeleted) continue;
        if (s.count == 0) {
            first = last = n.startBeat;
            v0 = n.velocity;
            c0 = n.chance;
            r0 = n.ratchet;
            s.ratchet = n.ratchet;
        }
        ++s.count;
        first = std::min(first, n.startBeat);
        last = std::max(last, n.startBeat);
        velocitySum += n.velocity;
        chanceSum += n.chance;
        // Velocity is shown in MIDI steps, so differences under one step are not "mixed".
        if (std::abs(n.velocity - v0) * 127.0f >= 0.5f) s.velocityMixed = true;
        if (std::abs(n.chance - c0) >= 0.005f) s.chanceMixed = true;
        if (n.ratchet != r0) s.ratchet = 0;
    }
    if (s.count > 0) {
        s.velocity = static_cast<float>(velocitySum / s.count);
        s.chance = static_cast<float>(chanceSum / s.count);
        s.firstBar = static_cast<int>(first / beatsPerBar_) + 1;
        s.lastBar = static_cast<int>(last / beatsPerBar_) + 1;
    }
    return s;
}

// Layout, top to bottom (board A + C): SELECTION (11), the count (18), the bars (12), then Velocity, Chance and
// Ratchet, each a 12 px label row over its control.
NUIRect PianoRollInspector::velocityBar() const {
    const auto b = getBounds();
    return NUIRect(b.x + kPad, b.y + kPad + 90.0f + 18.0f, b.width - 2.0f * kPad, kBarH);
}
NUIRect PianoRollInspector::chanceBar() const {
    const auto v = velocityBar();
    return NUIRect(v.x, v.y + 36.0f, v.width, kBarH);
}
NUIRect PianoRollInspector::ratchetButton(int hits) const {
    const auto c = chanceBar();
    const float w = c.width / 4.0f; // the cells drawSegmented draws: no gap that takes no click
    const int i = std::clamp(hits, 1, 4) - 1;
    return NUIRect(c.x + static_cast<float>(i) * w, c.y + 30.0f + 18.0f, w, 28.0f);
}

NUIRect PianoRollInspector::ideaButton(int index) const {
    const auto r = ratchetButton(1);
    const auto b = getBounds();
    // Under the ratchet row: a rule, the section title, then a card per idea (board A + C), lower ones where the window is low.
    const float top = r.bottom() + 24.0f + 30.0f;
    const float count = ideas_ ? std::max(1.0f, static_cast<float>(ideas_->size())) : 1.0f;
    const float pitch = std::clamp((b.bottom() - kIdeaFoot - top + kIdeaGap) / count, 36.0f, kIdeaPitch);
    return NUIRect(b.x + kPad, top + static_cast<float>(index) * pitch, b.width - 2.0f * kPad, pitch - kIdeaGap);
}

float PianoRollInspector::barValueAt(const NUIRect& bar, float x) const {
    return bar.width <= 0.0f ? 0.0f : std::clamp((x - bar.x) / bar.width, 0.0f, 1.0f);
}

void PianoRollInspector::applyToSelection(Drag what, float value) {
    auto layer = layer_.lock();
    if (!layer) return;
    const auto& notes = layer->getNotes();
    for (size_t i = 0; i < notes.size(); ++i) {
        if (!notes[i].selected || notes[i].isDeleted) continue;
        layer->setLaneValue(static_cast<int>(i), what == Drag::Velocity ? NoteLaneField::Velocity : NoteLaneField::Chance,
                            value);
    }
    repaint();
}

void PianoRollInspector::setRatchet(int hits) {
    auto layer = layer_.lock();
    if (!layer || summarize().count == 0) return;
    const auto before = layer->getNotes();
    const auto& notes = layer->getNotes();
    for (size_t i = 0; i < notes.size(); ++i)
        if (notes[i].selected && !notes[i].isDeleted)
            layer->setLaneValue(static_cast<int>(i), NoteLaneField::Ratchet, static_cast<float>(hits));
    layer->pushExternalEdit(before, "Ratchet"); // one undo step
    repaint();
}

void PianoRollInspector::onUpdate(double deltaTime) {
    NUIComponent::onUpdate(deltaTime);
    // Repaint only when what the inspector shows has changed: the selection or its values.
    const Summary s = summarize();
    if (!(s == lastShown_)) {
        if (s.count == 0) hideRemoteTooltip(this); // Escape let the notes go with the pointer still on Velocity
        lastShown_ = s;
        repaint();
    }
}

bool PianoRollInspector::onMouseEvent(const NUIMouseEvent& event) {
    const auto b = getBounds();
    if (!b.contains(event.position) && drag_ == Drag::None) return false;
    auto layer = layer_.lock();
    const auto grow = [](NUIRect r) { return NUIRect(r.x - 11.0f, r.y - 6.0f, r.width + 22.0f, r.height + 12.0f); }; // with its cap
    if (event.button == NUIMouseButton::None && drag_ == Drag::None) {
        std::vector<Hint> hints;
        if (layer && summarize().count > 0) {
            hints.push_back({grow(velocityBar()), "Velocity\nHow hard the picked notes play"});
            hints.push_back({grow(chanceBar()), "Chance\nHow often they play at all"});
            for (int hits = 1; hits <= 4; ++hits) hints.push_back({ratchetButton(hits), "Ratchet\nSplits a note into this many quick hits"});
        }
        showHints(event, hints);
    }

    if (event.pressed && event.button == NUIMouseButton::Left && ideas_ && museMode_ != MuseMode::Off) {
        for (int i = 0; i < static_cast<int>(ideas_->size()); ++i)
            if (ideaButton(i).contains(event.position)) {
                if (onIdeaClicked_) onIdeaClicked_(i);
                return true;
            }
    }
    if (event.pressed && event.button == NUIMouseButton::Left && layer && summarize().count > 0) {
        for (int hits = 1; hits <= 4; ++hits) {
            if (ratchetButton(hits).contains(event.position)) {
                setRatchet(hits);
                return true;
            }
        }
        const Drag what = grow(velocityBar()).contains(event.position) ? Drag::Velocity
                          : grow(chanceBar()).contains(event.position) ? Drag::Chance
                                                                       : Drag::None;
        if (what != Drag::None) {
            drag_ = what;
            dragBefore_ = layer->getNotes();
            applyToSelection(what, barValueAt(what == Drag::Velocity ? velocityBar() : chanceBar(), event.position.x));
            return true;
        }
    }
    if (drag_ != Drag::None) {
        if (event.released) {
            if (layer) layer->pushExternalEdit(dragBefore_, drag_ == Drag::Velocity ? "Velocity" : "Chance");
            drag_ = Drag::None;
            dragBefore_.clear();
            return true;
        }
        applyToSelection(drag_, barValueAt(drag_ == Drag::Velocity ? velocityBar() : chanceBar(), event.position.x));
        return true;
    }
    // Only a press on the column is the column's: a move or release passing over it belongs to whatever drag is under
    // way (a loop zone dragged off the ruler, a note dragged right), which must keep tracking.
    return event.pressed;
}

void PianoRollInspector::onRender(NUIRenderer& renderer) {
    if (!isVisible()) return;
    auto& theme = NUIThemeManager::getInstance();
    const auto b = getBounds();
    const auto primary = theme.getColor("textPrimary");
    const auto secondary = theme.getColor("textSecondary");
    const auto muted = theme.getColor("textMuted");
    const auto bed = theme.getColor("backgroundPrimary");
    const auto card = theme.getColor("backgroundSecondary"); // the wells below are cards on the bed, not cuts in a grey slab
    const auto raised = theme.getColor("surfaceRaised");
    renderer.fillRect(b, Skin::dark() ? card : bed);
    renderer.drawLine(NUIPoint(b.x + 0.5f, b.y), NUIPoint(b.x + 0.5f, b.bottom()), 1.0f, theme.getColor("border"));

    auto layer = layer_.lock();
    const NUIColor unit = layer ? layer->getNoteColor() : theme.getColor("accentPrimary");
    const Summary s = summarize();
    const bool any = s.count > 0;
    const float x = b.x + kPad;
    float y = b.y + kPad;

    renderer.drawText(Skin::label("SELECTION"), NUIPoint(x, y), 11.0f, muted);
    y += 20.0f;
    const std::string count = !any ? std::string("Nothing selected")
                                   : std::to_string(s.count) + (s.count == 1 ? " note" : " notes");
    renderer.drawText(count, NUIPoint(x, y), 18.0f, any ? primary : muted);
    y += 28.0f;
    const std::string where = !any ? std::string("Click a note or drag a box")
                              : s.firstBar == s.lastBar ? "Bar " + std::to_string(s.firstBar)
                                                        : "Bars " + std::to_string(s.firstBar) + "\xE2\x80\x93" + std::to_string(s.lastBar);
    renderer.drawText(where, NUIPoint(x, y), 12.0f, secondary);

    // A value row: the label left, the value right, the bar under them.
    const auto valueRow = [&](const NUIRect& bar, const char* label, const std::string& value, float fill) {
        const float ly = bar.y - 18.0f;
        renderer.drawText(label, NUIPoint(bar.x, ly), 12.0f, secondary);
        const float vw = renderer.measureText(value, 12.0f).width;
        renderer.drawText(value, NUIPoint(bar.right() - vw, ly), 12.0f, any ? primary : muted);
        // The same slot and cap as every slider in Aestra.
        Depth::sliderSlot(renderer, bar, any ? std::clamp(fill, 0.0f, 1.0f) : 0.0f, 0.0f, any);
        if (any) Depth::sliderCap(renderer, {bar.x + bar.width * std::clamp(fill, 0.0f, 1.0f), bar.y + bar.height * 0.5f});
    };
    const std::string velocity = !any ? std::string("\xE2\x80\x93")
                                 : s.velocityMixed ? std::string("Mixed")
                                                   : std::to_string(static_cast<int>(std::lround(s.velocity * 127.0f)));
    valueRow(velocityBar(), "Velocity", velocity, s.velocity);
    const std::string chance = !any ? std::string("\xE2\x80\x93")
                               : s.chanceMixed ? std::string("Mixed")
                                               : std::to_string(static_cast<int>(std::lround(s.chance * 100.0f))) + "%";
    valueRow(chanceBar(), "Chance", chance, s.chance);

    renderer.drawText("Ratchet", NUIPoint(x, ratchetButton(1).y - 18.0f), 12.0f, secondary);
    {
        static const std::string kHits[] = {"\xC3\x97" "1", "\xC3\x97" "2", "\xC3\x97" "3", "\xC3\x97" "4"};
        const NUIRect first = ratchetButton(1), last = ratchetButton(4);
        EditorKit::drawSegmented(renderer, {first.x, first.y, last.right() - first.x, first.height}, kHits, 4,
                                 any && s.ratchet > 0 ? s.ratchet - 1 : -1, -1, !any);
    }

    // Muse, on a card of its own under the selection. An idea is a key you press, with a picture of its notes on it.
    const auto violet = theme.getColor("accentText");
    const auto museDot = Skin::dark() ? NUIColor::fromHex(0x7c4dff) : violet; // Muse is the violet dot (FD-68), in the new look too
    const float cardTop = ratchetButton(1).bottom() + 14.0f;
    const int ideaCount = ideas_ && museMode_ != MuseMode::Off ? static_cast<int>(ideas_->size()) : 0;
    const float textWidth = b.width - 2.0f * kPad;
    const auto listening = ideaCount > 0 && !listeningTo_.empty()
                               ? HistorySheet::wrapParagraph(renderer, "Listening to " + listeningTo_, textWidth, 12.0f)
                               : std::vector<std::string>{};
    const float cardBottom = ideaCount > 0 ? ideaButton(ideaCount - 1).bottom() + 38.0f + 17.0f * static_cast<float>(listening.size())
                                       : cardTop + 88.0f;
    renderer.fillRoundedRect({b.x + 8.0f, cardTop, b.width - 16.0f, std::min(cardBottom, b.bottom() - 8.0f) - cardTop},
                             Depth::Radius::medium, Skin::dark() ? theme.getColor("surfaceTertiary") : card);
    const float titleY = cardTop + 11.0f;
    renderer.fillCircle({x + 4.0f, titleY + 8.0f}, 4.0f, museMode_ == MuseMode::Off ? muted : museDot);
    renderer.drawText("Muse", NUIPoint(x + 15.0f, titleY), 14.0f, primary);
    const std::string side = museMode_ == MuseMode::Off ? "Off" : ideaCount == 0 ? "Listening" : ideas_->front().notes.empty() || ideas_->front().notes.front().startBeat >= beatsPerBar_ ? "What comes next" : "To start with";
    renderer.drawText(side, NUIPoint(b.right() - kPad - renderer.measureText(side, 12.0f).width, titleY + 1.0f), 12.0f, muted);
    if (ideaCount == 0) {
        const char* say = museMode_ == MuseMode::Off ? "Turn Muse on in the toolbar to get ideas while you write."
                                                     : "Pause for a moment and an idea shows as a dot on the ruler.";
        float ly = titleY + 28.0f;
        for (const auto& line : HistorySheet::wrapParagraph(renderer, say, textWidth, 12.0f)) {
            renderer.drawText(line, NUIPoint(x, ly), 12.0f, secondary);
            ly += 17.0f;
        }
        return;
    }
    for (int i = 0; i < ideaCount; ++i) {
        const auto& idea = (*ideas_)[static_cast<size_t>(i)];
        const NUIRect r = ideaButton(i);
        const bool on = i == previewed_;
        Depth::ObjectLook look;
        look.base = on ? theme.getColor("selected") : raised;
        look.held = on;
        Depth::object(renderer, r, Depth::Radius::medium, look);
        const NUIRect well(r.right() - 70.0f, r.y + 7.0f, 63.0f, r.height - 14.0f);
        Depth::bed(renderer, well, Depth::Radius::small, bed);
        if (!idea.notes.empty()) {
            int low = 127, high = 0;
            for (const auto& n : idea.notes) low = std::min(low, n.pitch), high = std::max(high, n.pitch);
            const double start = std::floor(idea.notes.front().startBeat / beatsPerBar_ + 1e-6) * beatsPerBar_;
            const double bar = idea.lengthBeats > 0.0 ? idea.lengthBeats : beatsPerBar_;
            const float rowH = std::min(5.0f, (well.height - 8.0f) / static_cast<float>(high - low + 1));
            const float midY = well.y + well.height * 0.5f, mid = static_cast<float>(low + high) * 0.5f;
            for (const auto& n : idea.notes) {
                const float nx = well.x + 3.0f + static_cast<float>((n.startBeat - start) / bar) * (well.width - 6.0f);
                const float nw = std::max(2.0f, static_cast<float>(n.durationBeats / bar) * (well.width - 6.0f) - 1.0f);
                renderer.fillRect({nx, midY + (mid - static_cast<float>(n.pitch)) * rowH - rowH * 0.5f,
                                   std::min(nw, well.right() - 2.0f - nx), std::max(2.0f, rowH - 1.0f)}, violet);
            }
        }
        auto lines = HistorySheet::wrapParagraph(renderer, idea.label, well.x - r.x - 18.0f, 12.0f);
        if (lines.size() > 2) lines.resize(2);
        float ly = r.y + (r.height - 16.0f * static_cast<float>(lines.size())) * 0.5f;
        for (const auto& line : lines) {
            renderer.drawText(line, NUIPoint(r.x + 10.0f, ly), 12.0f, on ? theme.getColor("selectedText") : primary);
            ly += 16.0f;
        }
    }
    float footY = ideaButton(ideaCount - 1).bottom() + 10.0f;
    const float keyW = renderer.measureText("Tab", 10.0f).width + 10.0f;
    PaletteDraw::keyCap(renderer, "Tab", x + keyW, footY + 8.0f, raised, primary);
    renderer.drawText(previewed_ < 0 ? "plays the first one" : "keeps it, Esc closes", NUIPoint(x + keyW + 8.0f, footY), 12.0f, secondary);
    footY += 21.0f;
    for (const auto& line : listening) {
        if (footY + 16.0f > b.bottom() - 8.0f) break; // a low window has no room for it
        renderer.drawText(line, NUIPoint(x, footY), 12.0f, muted);
        footY += 17.0f;
    }
}

} // namespace AestraUI

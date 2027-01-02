// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "TimelineClipPaint.h"
#include "TextFit.h"

#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Widgets/TrackColorPalette.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <cmath>

namespace Aestra {
namespace Audio {
namespace ClipPaint {

namespace {
// Design Spec, Clip (locked): the name and the waveform are drawn dark on a clip in every theme, because track
// colours do not change with the theme (the kit's textOnTrack, #12100e).
const AestraUI::NUIColor kOnDark(243.0f / 255.0f, 239.0f / 255.0f, 235.0f / 255.0f, 1.0f);
const AestraUI::NUIColor kTextOnTrack(18.0f / 255.0f, 16.0f / 255.0f, 14.0f / 255.0f, 1.0f);

AestraUI::NUIColor timelineBed() { return AestraUI::NUIThemeManager::getInstance().getCurrentTheme().timelineBed; }
} // namespace

AestraUI::NUIColor identityFromARGB(uint32_t argb) {
    argb = AestraUI::trackPaintARGB(argb);
    const float a = ((argb >> 24) & 0xFF) / 255.0f;
    const AestraUI::NUIColor color(((argb >> 16) & 0xFF) / 255.0f, ((argb >> 8) & 0xFF) / 255.0f,
                                   (argb & 0xFF) / 255.0f, a > 0.0f ? a : 1.0f);
    const float mx = std::max({color.r, color.g, color.b});
    const float mn = std::min({color.r, color.g, color.b});
    if (mx - mn < 0.06f) {
        return AestraUI::NUIColor::fromARGB(AestraUI::paletteIndexToARGB(-1));
    }
    return color.withAlpha(1.0f);
}

AestraUI::NUIColor laneIdentity(TrackManager* trackManager, const PlaylistLane& lane) {
    if (const auto* track = trackManager && lane.soundUnit != 0 ? trackManager->getTrack(lane.trackId) : nullptr) // a sound wears its track's colour
        if (const auto* head = trackManager->getPlaylistModel().getLane(track->primaryLaneId()); head && head->soundUnit == 0) return laneIdentity(trackManager, *head);
    if (!trackManager || !AestraUI::isUnsetTrackColor(lane.colorRGBA)) return identityFromARGB(lane.colorRGBA);
    // The channel's slot is its position in the mixer, as the strips and the Arsenal's route chips count it.
    int channelIndex = -1;
    uint32_t channelArgb = 0;
    size_t slot = static_cast<size_t>(std::max(0, lane.index));
    if (const uint32_t channelId = trackManager->resolveLaneChannelId(lane.id); channelId != 0) {
        for (size_t i = 0; i < trackManager->getChannelCount(); ++i) {
            const auto* channel = trackManager->getChannel(i);
            if (!channel || channel->getChannelId() != channelId) continue;
            channelIndex = channel->getTrackColorIndex();
            channelArgb = channel->getColor();
            slot = i;
            break;
        }
    }
    return identityFromARGB(AestraUI::laneIdentityARGB(lane.colorRGBA, channelIndex, channelArgb, slot));
}

AestraUI::NUIColor headerBandColor(const AestraUI::NUIColor& identity) {
    return identity.withAlpha(1.0f);
}

AestraUI::NUIColor headerLabelInk(float alpha) {
    return kTextOnTrack.withAlpha(alpha);
}

AestraUI::NUIRect paintedRect(const AestraUI::NUIRect& visible) {
    return {visible.x + 1.0f, visible.y, std::max(0.0f, visible.width - 1.0f), visible.height};
}

void paintBody(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& visible, const AestraUI::NUIColor& identity,
               bool selected) {
    if (AestraUI::Skin::on() && AestraUI::NUIThemeManager::getInstance().getCurrentTheme().mode == 0) {
        // The new look: a solid deep shade of the track's own colour, never a wash over the bed.
        const AestraUI::NUIColor bed = timelineBed();
        const float k = selected ? 0.34f : 0.26f;
        renderer.fillRect(paintedRect(visible), AestraUI::NUIColor(bed.r + (identity.r - bed.r) * k, bed.g + (identity.g - bed.g) * k,
                                                                   bed.b + (identity.b - bed.b) * k, 1.0f));
        renderer.fillRect({visible.x, visible.y, 1.0f, visible.height}, bed);
        return;
    }
    renderer.fillRect(paintedRect(visible), AestraUI::clipBodyTone(identity, selected,
                                               AestraUI::NUIThemeManager::getInstance().getCurrentTheme().mode == 1));
    // Split clips meet at a 1px seam of the bed, so butted clips never merge into one slab.
    renderer.fillRect({visible.x, visible.y, 1.0f, visible.height}, timelineBed());
}

AestraUI::NUIRect menuSlot(const AestraUI::NUIRect& visible) {
    if (!showsHeaderBand(visible) || visible.width <= 40.0f) return {visible.x, visible.y, 0.0f, 0.0f};
    const float side = headerBandHeight(visible.height);
    return {std::round(paintedRect(visible).x), std::round(visible.y), side, side};
}

namespace {
constexpr float kChainWidth = 13.0f;
constexpr float kChainHeight = 7.0f;

// Two links, one through the other.
void paintChain(AestraUI::NUIRenderer& renderer, float x, float y) {
    const AestraUI::NUIColor ink = headerLabelInk(0.8f);
    renderer.strokeRoundedRect({x, y + 1.0f, 7.0f, 5.0f}, 2.5f, 1.0f, ink);
    renderer.strokeRoundedRect({x + 6.0f, y + 1.0f, 7.0f, 5.0f}, 2.5f, 1.0f, ink);
}
} // namespace

AestraUI::NUIRect stackNumberSlot(const AestraUI::NUIRect& visible, float right) {
    const float height = headerBandHeight(visible.height) - 2.0f;
    const float x = std::round(right - 3.0f - kStackNumberWidth);
    const AestraUI::NUIRect menu = menuSlot(visible);
    if (menu.width <= 0.0f || x < menu.right() + 1.0f) return {};
    return {x, std::round(visible.y) + 1.0f, kStackNumberWidth, height};
}

void paintStackNumber(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& slot, size_t count) {
    if (slot.width <= 0.0f) return;
    renderer.fillRoundedRect(slot, slot.height * 0.5f, kTextOnTrack);
    renderer.drawTextCentered(count > 9 ? "9+" : std::to_string(count), slot, 9.0f, kOnDark);
}

void paintTwin(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& visible, const AestraUI::NUIColor& identity) {
    renderer.strokeRect(paintedRect(visible), 1.0f, AestraUI::NUIColor::lerp(identity, AestraUI::NUIColor(1.0f, 1.0f, 1.0f, 1.0f), 0.2f).withAlpha(0.6f));
}

void paintHeaderBand(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& visible,
                     const AestraUI::NUIColor& identity, const std::string& label, float fontSize,
                     float labelRight, bool chained) {
    const float bandHeight = headerBandHeight(visible.height);
    const AestraUI::NUIRect painted = paintedRect(visible);
    const AestraUI::NUIRect band(painted.x, painted.y, painted.width, bandHeight);
    renderer.fillRect(band, headerBandColor(identity));
    const float slot = menuSlot(visible).width;
    float x = band.x + (slot > 0.0f ? slot + 2.0f : 4.0f);
    if (chained && slot > 0.0f && x + kChainWidth + 2.0f <= std::min(band.right(), labelRight)) {
        paintChain(renderer, std::round(x), std::round(band.y + (band.height - kChainHeight) * 0.5f));
        x += kChainWidth + 3.0f;
    }
    if (label.empty()) return;
    const std::string shown = AestraUI::ellipsizeEnd(renderer, label, fontSize, std::min(band.right(), labelRight) - 4.0f - x);
    // A name cut to nothing but its dots, or a letter and dots, says nothing: a narrow clip goes without.
    if (shown.empty() || (shown != label && label.compare(0, 2, shown, 0, 2) != 0)) return;
    renderer.drawText(shown, AestraUI::NUIPoint(x, renderer.calculateTextY(band, fontSize)),
                      fontSize, headerLabelInk());
}

void paintMenuGlyph(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& slot, bool hot, bool pointed) {
    if (slot.width <= 0.0f) return;
    if (pointed) renderer.fillRect(slot, kTextOnTrack.withAlpha(0.18f));
    // Three 1 px lines, 7 px wide, 3 px apart, snapped to whole pixels and centred in the slot: crisp at every
    // band height, never touching the band's edges.
    const float cx = std::round(slot.x + slot.width * 0.5f);
    const float cy = std::round(slot.y + slot.height * 0.5f);
    const AestraUI::NUIColor ink = headerLabelInk(pointed ? 0.95f : (hot ? 0.8f : 0.55f));
    for (int i = -1; i <= 1; ++i) {
        renderer.fillRect({cx - 3.0f, cy + static_cast<float>(i) * 3.0f - 0.5f, 7.0f, 1.0f}, ink);
    }
}

void paintRepeatLine(AestraUI::NUIRenderer& renderer, float x, float top, float bottom,
                     const AestraUI::NUIColor& ink) {
    constexpr float kDash = 3.0f;
    constexpr float kGap = 3.0f;
    for (float y = top; y < bottom; y += kDash + kGap) {
        renderer.drawLine({x, y}, {x, std::min(bottom, y + kDash)}, 1.0f, ink);
    }
}

void paintMiniPianoRoll(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& visible,
                        const AestraUI::NUIRect& full, float bandHeight, float pixelsPerBeat,
                        const std::vector<MidiNote>& notes, double patternLengthBeats, double sourceOffsetBeats,
                        double clipDurationBeats, const AestraUI::NUIColor& ink) {
    if (!(pixelsPerBeat > 0.0f)) return;
    const float noteAreaY = full.y + bandHeight + 3.0f;
    const float noteAreaHeight = std::max(4.0f, full.bottom() - 3.0f - noteAreaY);
    int minPitch = 127;
    int maxPitch = 0;
    double reach = std::max(0.0, patternLengthBeats);
    for (const auto& n : notes) {
        minPitch = std::min(minPitch, n.pitch);
        maxPitch = std::max(maxPitch, n.pitch);
        reach = std::max(reach, n.startBeat + n.durationBeats);
    }
    const int pitchRange = std::max(1, maxPitch - minPitch);
    const float rowHeight = std::floor(std::clamp(noteAreaHeight / static_cast<float>(pitchRange + 1), 1.0f, 2.0f)); // whole pixels: a part of one blurs
    const double ppb = pixelsPerBeat;

    // Clip-relative beats of the on-screen part; the pattern starts at -sourceOffset in the same frame.
    const double fromBeat = (visible.x - full.x) / ppb;
    const double toBeat = (visible.right() - full.x) / ppb;
    const bool repeating = patternLengthBeats > 0.0;
    const PatternRepeat::Range repeats =
        PatternRepeat::inWindow(patternLengthBeats, sourceOffsetBeats, sourceOffsetBeats + clipDurationBeats,
                                -sourceOffsetBeats, fromBeat, toBeat, reach);
    for (int64_t r = repeats.first; r <= repeats.last; ++r) {
        const double repeatOffset = repeating ? static_cast<double>(r) * patternLengthBeats : 0.0;
        for (const auto& n : notes) {
            if (repeating && n.startBeat >= patternLengthBeats) continue; // wraps before it: never plays
            const double inClip = repeatOffset + noteBeatInClip(n.startBeat, sourceOffsetBeats);
            if (inClip + n.durationBeats <= 0.0 || inClip >= clipDurationBeats) continue;
            const double start = std::max(0.0, inClip);
            const double end = std::min(clipDurationBeats, inClip + n.durationBeats);
            float x = full.x + static_cast<float>(start * ppb);
            float right = full.x + static_cast<float>(end * ppb) - 1.0f;
            x = std::max(x, visible.x + 1.0f);
            right = std::min(right, visible.right());
            if (right <= x) right = x + 1.0f;
            if (x >= visible.right()) continue;
            const float t = maxPitch > minPitch ? static_cast<float>(n.pitch - minPitch) / pitchRange : 0.5f;
            const float y = std::round(noteAreaY + (noteAreaHeight - rowHeight) * (1.0f - t));
            renderer.fillRect(AestraUI::NUIRect(x, y, right - x, rowHeight), ink.withAlpha(0.95f));
        }
    }

    // Lines closer than a few pixels would fill the clip with dashes; the notes already show the rhythm then.
    constexpr double kMinLineSpacingPx = 4.0;
    if (!repeating || patternLengthBeats * ppb < kMinLineSpacingPx) return;
    for (double beat : repeatLinesInClip(patternLengthBeats, sourceOffsetBeats, clipDurationBeats, fromBeat, toBeat)) {
        const float x = full.x + static_cast<float>(beat * ppb);
        if (x > visible.x && x < visible.right()) {
            paintRepeatLine(renderer, std::round(x) + 0.5f, visible.y + bandHeight, visible.bottom(), ink.withAlpha(0.55f));
        }
    }
}

void paintSelection(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& visible) {
    // Selected: a 1px textPrimary outline inside the clip's edge (a stroke is centred on its path, hence the 0.5).
    const AestraUI::NUIRect inside{visible.x + 0.5f, visible.y + 0.5f, std::max(0.0f, visible.width - 1.0f),
                                   std::max(0.0f, visible.height - 1.0f)};
    renderer.strokeRect(inside, 1.0f, AestraUI::NUIThemeManager::getInstance().getCurrentTheme().textPrimary);
}

void paintMuted(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& visible) {
    // Muted: the clip drops to 38% opacity, i.e. seen through 62% of the bed it sits on.
    renderer.fillRect(visible, timelineBed().withAlpha(0.62f));
}

} // namespace ClipPaint
} // namespace Audio
} // namespace Aestra

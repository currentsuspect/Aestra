// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// What the Record button would record if it were pressed now, in words, for its tooltip (FD-114). An armed track (R)
// takes its audio input; notes go to the selected sound, on the timeline; both can happen in one take.

#include "Core/InputSelection.h"
#include "Models/TrackManager.h"

#include <string>
#include <vector>

namespace Aestra::Audio {

inline std::string recordInputName(int selection, int inputs) {
    if (selection == InputSelection::kAuto) return "all inputs";
    if (!InputSelection::isStereoPair(selection)) return "input " + std::to_string(selection + 1);
    const int left = InputSelection::pairLeft(selection);
    if (left + 1 >= inputs) return "input " + std::to_string(left + 1) + " (" + std::to_string(left + 2) + " not connected)";
    return "inputs " + std::to_string(left + 1) + "+" + std::to_string(left + 2);
}

/// `sound` is the one selected in Arsenal, or null.
inline std::string recordHint(TrackManager& tm, const UnitInfo* sound) {
    std::vector<std::string> audio;
    std::string deaf; // armed, but hears nothing
    for (const Track* track : tm.getTracks()) {
        if (!track->armed) continue;
        const auto* channel = tm.getChannelById(track->channelId);
        const int input = channel ? channel->getInputChannelIndex() : InputSelection::kNone;
        if (InputSelection::isHeard(input, tm.getInputChannelCount())) {
            audio.push_back(track->name + " from " + recordInputName(input, tm.getInputChannelCount()));
        } else {
            deaf = track->name;
        }
    }
    const bool notes = !tm.isPatternMode() && sound && sound->plugin;

    if (!audio.empty()) {
        const std::string what = audio.size() == 1 ? audio.front() : std::to_string(audio.size()) + " tracks";
        return "Record " + what + (notes ? ", and notes on " + sound->name : "");
    }
    if (notes) return "Record notes on " + sound->name + (deaf.empty() ? "" : "; " + deaf + " has no input");
    if (!deaf.empty()) return "Record: " + deaf + " has no input to record";
    if (tm.isPatternMode()) return "Record: go to the timeline to record notes, or press R on a track for audio";
    if (sound) return "Record: " + sound->name + " is empty; load a sound, or press R on a track for audio";
    return "Record: pick a sound in Arsenal, or press R on a track for audio";
}

} // namespace Aestra::Audio

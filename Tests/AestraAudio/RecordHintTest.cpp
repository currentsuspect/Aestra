// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// RecordHintTest — the Record button says what it would record before it is pressed (FD-114).
#include "Models/RecordHint.h"
#include "Plugin/SamplerPlugin.h"

#include <iostream>
#include <memory>
#include <string>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void says(const std::string& got, const std::string& want) {
    const bool ok = got == want;
    std::cout << (ok ? "  PASS " : "  FAIL ") << got << (ok ? "" : "   (wanted: " + want + ")") << "\n";
    if (!ok) ++g_failures;
}
Track* armed(TrackManager& tm, const std::string& name, int input) {
    auto* channel = tm.addChannel(name);
    channel->setInputChannelIndex(input);
    const auto id = tm.createTrack(tm.getPlaylistModel().createLane(name), name, channel->getChannelId());
    tm.setTrackArmed(id, true);
    return tm.getTrack(id);
}
} // namespace

int main() {
    UnitInfo empty;
    empty.name = "Sampler 1";
    UnitInfo synth;
    synth.name = "Dexed";
    synth.plugin = std::make_shared<Plugins::SamplerPlugin>();

    const auto song = [] {
        auto tm = std::make_shared<TrackManager>();
        tm->setInputChannelCount(4);
        return tm;
    };
    auto tm = song();
    says(recordHint(*tm, &synth), "Record notes on Dexed");
    says(recordHint(*tm, &empty), "Record: Sampler 1 is empty; load a sound, or press R on a track for audio");
    says(recordHint(*tm, nullptr), "Record: pick a sound in Arsenal, or press R on a track for audio");

    armed(*tm, "Vocal", 0);
    says(recordHint(*tm, nullptr), "Record Vocal from input 1");
    says(recordHint(*tm, &empty), "Record Vocal from input 1");
    says(recordHint(*tm, &synth), "Record Vocal from input 1, and notes on Dexed");
    armed(*tm, "Guitar", InputSelection::stereoPair(1));
    says(recordHint(*tm, nullptr), "Record 2 tracks");

    tm = song();
    armed(*tm, "Guitar", InputSelection::stereoPair(1));
    says(recordHint(*tm, nullptr), "Record Guitar from inputs 2+3");
    tm->setInputChannelCount(2);
    says(recordHint(*tm, nullptr), "Record Guitar from input 2"); // input 3 is not there: it is heard on both sides
    tm = song();
    armed(*tm, "Room", InputSelection::kAuto);
    says(recordHint(*tm, nullptr), "Record Room from all inputs");
    tm = song();
    armed(*tm, "Vocal", InputSelection::kNone);
    says(recordHint(*tm, nullptr), "Record: Vocal has no input to record");
    says(recordHint(*tm, &synth), "Record notes on Dexed; Vocal has no input");
    tm = song();
    armed(*tm, "Vocal", 7); // another interface was plugged in when this was chosen
    says(recordHint(*tm, nullptr), "Record: Vocal has no input to record");

    std::cout << (g_failures ? "[FAIL] RecordHintTest\n" : "[PASS] RecordHintTest\n");
    return g_failures ? 1 : 0;
}

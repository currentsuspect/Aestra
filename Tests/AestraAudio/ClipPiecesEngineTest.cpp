// © 2026 Aestra Studios — All Rights Reserved.
// ClipPiecesEngineTest: the clip editor's pieces through the real model (CE-1).
//  - the runtime snapshot plays a sliced clip as one segment per piece, reversed pieces from the reversed copy;
//  - pieces survive a project save/load round trip;
//  - SetAudioPiecesCommand undoes and redoes, and every copy of the clip follows the pattern;
//  - rendered names never stack ("Kick Reversed Reversed").

#include "AudioPiecesJson.h"
#include "Commands/RenderedName.h"
#include "Commands/SetAudioPiecesCommand.h"
#include "Models/PatternManager.h"
#include "Models/PlaylistModel.h"
#include "Models/SourceManager.h"
#include "Models/TrackManager.h"

#include <iostream>
#include <memory>
#include <string>

using namespace Aestra;
using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::cerr << "[FAIL] " << what << '\n';
        ++g_failures;
    }
}

constexpr uint64_t kFrames = 48000; // one second at 48 kHz: two beats at 120 BPM

std::shared_ptr<AudioBufferData> rampBuffer() {
    auto b = std::make_shared<AudioBufferData>();
    b->sampleRate = 48000;
    b->numChannels = 2;
    b->numFrames = kFrames;
    b->interleavedData.resize(kFrames * 2);
    for (uint64_t f = 0; f < kFrames; ++f)
        b->interleavedData[f * 2] = b->interleavedData[f * 2 + 1] = static_cast<float>(f) / kFrames;
    return b;
}

PatternID audioPattern(PatternManager& patterns, ClipSourceID source) {
    AudioSlicePayload payload;
    payload.audioSourceId = source;
    payload.durationSeconds = 1.0;
    AudioSlice whole;
    whole.lengthSamples = kFrames;
    payload.slices.push_back(whole);
    return patterns.createAudioPattern("Vox chop", 2.0, payload);
}

AudioPieceList swappedFirstReversed() {
    AudioPieceList l = AudioPieces::sliceAt({24000}, kFrames);
    std::swap(l.pieces[0], l.pieces[1]); // [24000+24000][0+24000]
    l.pieces[0].reversed = true;
    l.pieces[1].gainDb = -6.0f;
    return l;
}
} // namespace

int main() {
    // --- Runtime snapshot -------------------------------------------------------------------------------
    {
        SourceManager sources;
        const ClipSourceID sid = sources.getOrCreateSource("/virtual/vox.wav", "vox");
        ClipSource* source = sources.getSource(sid);
        source->setBuffer(rampBuffer());
        PatternManager patterns;
        const PatternID pid = audioPattern(patterns, sid);
        PlaylistModel playlist;
        playlist.setProjectSampleRate(48000.0);
        playlist.setBPM(120.0);
        const auto lane = playlist.createLane("Vox");
        playlist.addClipFromPattern(lane, pid, 0.0, 2.0);
        playlist.addClipFromPattern(lane, pid, 4.0, 2.0); // a second copy of the same clip

        auto before = playlist.buildRuntimeSnapshot(patterns, sources);
        check(before && before->lanes.size() == 1 && before->lanes[0].clips.size() == 2,
              "unsliced: one runtime clip per timeline clip");

        patterns.applyPatch(
            pid, [](PatternSource& p) { std::get<AudioSlicePayload>(p.payload).pieces = swappedFirstReversed(); });
        auto missing = playlist.buildRuntimeSnapshot(patterns, sources);
        check(missing && missing->lanes[0].clips.size() == 2,
              "without its reversed copy a reversed piece stays silent, never plays forwards");

        source->ensureReversedVariant();
        const auto rev = source->getReversedBuffer();
        check(rev && rev->numFrames == kFrames, "the reversed copy covers the whole source");
        if (rev)
            check(rev->sampleAt(0) == static_cast<float>(kFrames - 1) / kFrames,
                  "the reversed copy starts at the old end");

        auto snap = playlist.buildRuntimeSnapshot(patterns, sources);
        const auto& clips = snap->lanes[0].clips;
        check(clips.size() == 4, "two copies x two pieces = four runtime clips, got " + std::to_string(clips.size()));
        if (clips.size() == 4) {
            check(clips[0].startTime == 0 && clips[0].duration == 24000, "piece 1 starts with the clip");
            check(clips[0].audioData == rev.get() && clips[0].sourceStart == 0,
                  "a reversed [24000,48000) reads the reversed copy from its start");
            check(clips[1].startTime == 24000 && clips[1].sourceStart == 0 &&
                      clips[1].audioData == source->getRawBuffer(),
                  "piece 2 follows, forwards from the source's start");
            check(clips[1].gainLinear < 0.51f && clips[1].gainLinear > 0.49f, "piece gain is applied");
            check(clips[2].startTime == 96000, "the second copy plays the same pieces at its own place");
        }
    }

    // --- Save / load --------------------------------------------------------------------------------------
    {
        const AudioPieceList list = swappedFirstReversed();
        JSON pattern = JSON::object();
        pattern.set("pieces", audioPiecesToJson(list));
        const AudioPieceList back = audioPiecesFromJson(pattern, kFrames);
        check(back == list, "pieces round-trip through project JSON");
        check(audioPiecesToJson(AudioPieceList{}).isNull(), "no pieces writes nothing (old projects unchanged)");
        check(!audioPiecesFromJson(JSON::object(), kFrames).active(), "a pattern without pieces loads unsliced");
        JSON bad = JSON::object();
        JSON pj = JSON::object();
        JSON items = JSON::array();
        JSON past = JSON::object();
        past.set("start", JSON(40000.0));
        past.set("length", JSON(20000.0));
        items.push(past);
        pj.set("pieces", items);
        bad.set("pieces", pj);
        check(!audioPiecesFromJson(bad, kFrames).active(), "a piece past the source's end is dropped");
    }

    // --- Undo / redo ------------------------------------------------------------------------------------
    {
        TrackManager tm;
        auto& sources = tm.getSourceManager();
        const ClipSourceID sid = sources.getOrCreateSource("/virtual/vox2.wav", "vox2");
        sources.getSource(sid)->setBuffer(rampBuffer());
        const PatternID pid = audioPattern(tm.getPatternManager(), sid);
        const auto piecesNow = [&]() {
            return std::get<AudioSlicePayload>(tm.getPatternManager().getPattern(pid)->payload).pieces;
        };

        const AudioPieceList sliced = AudioPieces::sliceAt(AudioPieces::evenCuts(kFrames, 8), kFrames);
        SetAudioPiecesCommand slice(tm, pid, piecesNow(), sliced, "Slice into 8");
        slice.execute();
        check(piecesNow() == sliced, "execute writes the pieces");
        AudioPieceList reversed = sliced;
        reversed.pieces[2].reversed = true;
        SetAudioPiecesCommand rev(tm, pid, piecesNow(), reversed, "Reverse piece");
        rev.execute();
        rev.undo();
        check(piecesNow() == sliced, "undo restores the list before the edit");
        slice.undo();
        check(!piecesNow().active(), "undoing the slice gives the untouched clip back");
        slice.redo();
        rev.redo();
        check(piecesNow() == reversed, "redo replays both edits");
        check(rev.getName() == "Reverse piece", "the edit is named for the undo menu");
        check(tm.isModified(), "an edit marks the project modified");
    }

    // --- Names ------------------------------------------------------------------------------------------
    {
        check(renderedName("Kick", "Reversed", true) == "Kick Reversed", "first reverse adds the suffix");
        check(renderedName("Kick Reversed", "Reversed", true) == "Kick", "reversing back drops it");
        check(renderedName("Kick Reversed Reversed", "Reversed", true) == "Kick Reversed",
              "old stacked names clean up");
        check(renderedName("Kick Committed", "Committed", false) == "Kick Committed", "commit never stacks");
        check(renderedName("Reversed", "Reversed", true) == "Reversed Reversed", "a bare suffix is a base name");
        check(renderedName("", "Reversed", true) == "Reversed", "empty base gives just the suffix");
    }

    if (g_failures == 0)
        std::cout << "ClipPiecesEngineTest: all checks passed\n";
    return g_failures == 0 ? 0 : 1;
}

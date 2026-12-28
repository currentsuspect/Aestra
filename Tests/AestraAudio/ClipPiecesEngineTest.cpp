// © 2026 Aestra Studios — All Rights Reserved.
// ClipPiecesEngineTest: the clip editor's pieces through the real model (CE-1).
//  - the runtime snapshot plays a sliced clip as one segment per piece, reversed pieces from the reversed copy;
//  - pieces survive a project save/load round trip;
//  - SetAudioPiecesCommand undoes and redoes, and every copy of the clip follows the pattern;
//  - rendered names never stack ("Kick Reversed Reversed").

#include "AudioPiecesJson.h"
#include "Commands/RenderedName.h"
#include "Commands/SendPiecesToArsenalCommand.h"
#include "Models/AudioPiecesRender.h"
#include "Models/ClipRenderService.h"
#include "Commands/SetAudioPiecesCommand.h"
#include "Core/ClipRenderKernel.h"
#include "Models/AudioPiecesRuntime.h"
#include "Models/PatternManager.h"
#include "Models/PlaylistModel.h"
#include "Models/SourceManager.h"
#include "Models/TrackManager.h"

#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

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

        JSON malformed = JSON::object();
        JSON mp = JSON::object();
        mp.set("pieces", JSON("not-an-array"));
        malformed.set("pieces", mp);
        std::string piecesError;
        check(!audioPiecesFromJson(malformed, kFrames, &piecesError).active() && !piecesError.empty(),
              "malformed pieces data is an error, not a silent unsliced clip");
        piecesError.clear();
        check(!audioPiecesFromJson(JSON::object(), kFrames, &piecesError).active() && piecesError.empty(),
              "absent pieces data stays the legacy default, without an error");

        JSON big = JSON::object();
        JSON bp = JSON::object();
        JSON bigItems = JSON::array();
        for (int i = 0; i < 4097; ++i) {
            JSON e = JSON::object();
            e.set("start", JSON(0.0));
            e.set("length", JSON(10.0));
            bigItems.push(e);
        }
        bp.set("pieces", bigItems);
        big.set("pieces", bp);
        piecesError.clear();
        check(!audioPiecesFromJson(big, kFrames, &piecesError).active() && !piecesError.empty(),
              "more pieces than the limit is rejected, not truncated");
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

    // --- Send to Arsenal (CE-3): one pad per piece, one undo step ----------------------------------------
    {
        TrackManager tm;
        auto& units = tm.getUnitManager();
        const auto dir = std::filesystem::temp_directory_path() / "aestra-ce3-send-test";
        std::filesystem::create_directories(dir);
        std::vector<SendPiecesToArsenalCommand::Pad> pads;
        const AudioPieceList list = AudioPieces::sliceAt(AudioPieces::evenCuts(kFrames, 3), kFrames);
        for (size_t i = 0; i < list.pieces.size(); ++i) {
            AudioPieceList one = list;
            one.pieces = {list.pieces[i]};
            auto r = AudioPieces::renderPieces(*rampBuffer(), one, 1.0, 0.0, 1.0f, UINT64_MAX / 4);
            AudioBufferData out;
            out.sampleRate = r.sampleRate;
            out.numChannels = 2;
            out.numFrames = r.frames;
            out.interleavedData = std::move(r.stereo);
            const std::string name = "vox " + std::to_string(i + 1);
            const std::string path = ClipRenderService::writeRenderedFile(out, dir.string(), name);
            check(!path.empty(), "a piece renders to its own file");
            pads.push_back({name, path});
        }
        const size_t before = units.getAllUnitIDs().size();
        SendPiecesToArsenalCommand send(units, pads);
        send.execute();
        const auto ids = send.unitIds();
        check(ids.size() == 3 && units.getAllUnitIDs().size() == before + 3, "three pieces make three pads");
        if (ids.size() == 3) {
            const auto* pad = units.getUnit(ids[1]);
            check(pad && pad->name == "vox 2" && pad->audioClipPath == pads[1].path,
                  "a pad is named for its piece and plays its file");
        }
        send.undo();
        check(units.getAllUnitIDs().size() == before, "one undo takes every pad back");
        send.redo();
        check(units.getAllUnitIDs().size() == before + 3, "redo brings them back");
        std::filesystem::remove_all(dir);
    }

    // --- Offset clips and anchored fades --------------------------------------------------------------
    {
        SourceManager sources;
        const ClipSourceID sid = sources.getOrCreateSource("/virtual/vox3.wav", "vox3");
        ClipSource* source = sources.getSource(sid);
        source->setBuffer(rampBuffer());

        ClipRuntimeInfo base;
        base.audioData = const_cast<AudioBufferData*>(source->getRawBuffer());
        base.sharedAudioData = source->getSharedBuffer();
        base.startTime = 96000;
        base.duration = kFrames;
        base.sourceStart = 12000; // a split's second half, a quarter of the way through its source
        base.sourceSampleRate = 48000;
        base.sourceChannels = 2;
        base.fadeInSamples = 24000;
        base.fadeOutSamples = 24000;
        const AudioPieceList quarters = AudioPieces::sliceAt(AudioPieces::evenCuts(kFrames, 4), kFrames);

        std::vector<ClipRuntimeInfo> segs;
        AudioPiecesRuntime::appendSegments(base, quarters, *source, 48000.0, segs);
        check(segs.size() == 3, "offset clip: the skipped quarter does not play, got " + std::to_string(segs.size()));
        if (segs.size() == 3) {
            check(segs[0].startTime == 96000 && segs[0].sourceStart == 12000 && segs[0].duration == 12000,
                  "offset clip: playback starts a quarter in instead of replaying piece one");
            check(segs[0].fadeInSamples == 24000 && segs[0].fadeInOffsetSamples == 0 &&
                      segs[0].sliceFadeInSamples == 96,
                  "offset clip: the fade-in starts whole, the slice fade rides on top");
            check(segs[1].fadeInSamples == 24000 && segs[1].fadeInOffsetSamples == 12000,
                  "offset clip: the fade-in carries across the piece boundary");
            check(segs[1].fadeOutSamples == 0, "offset clip: the fade-out has not begun by the second piece");
            check(segs[2].fadeInSamples == 0, "offset clip: the fade-in is done by the third piece");
            check(segs[2].fadeOutSamples == 24000 && segs[2].fadeOutOffsetSamples == 12000,
                  "offset clip: the fade-out is already under way on the third piece");

            const auto state0 = ClipRenderKernel::makeClipRenderState(segs[0], 48000.0);
            std::vector<double> dest(12000 * 2, 0.0);
            ClipRenderKernel::renderClipInto(state0, segs[0].startTime, segs[0].getEndTime(), dest.data(), 48000,
                                             Interpolators::InterpolationQuality::Cubic);
            const double at6000 = dest[6000 * 2];
            check(std::fabs(at6000 - 0.09375) < 1e-4,
                  "offset clip: 6000 samples in, the anchored fade-in gives 0.25 x the source (0.375), got " +
                      std::to_string(at6000));
        }
    }

    // A reversed piece prefers the reversed copy of the anti-aliased variant when it is ready.
    {
        SourceManager sources;
        const ClipSourceID sid = sources.getOrCreateSource("/virtual/vox4.wav", "vox4");
        ClipSource* source = sources.getSource(sid);
        source->setBuffer(rampBuffer());
        source->ensureReversedVariant();
        auto filtered = std::make_shared<AudioBufferData>();
        filtered->sampleRate = 48000;
        filtered->numChannels = 2;
        filtered->numFrames = kFrames;
        filtered->interleavedData.assign(kFrames * 2, 0.25f);
        source->setFilteredVariant(filtered, 48000, source->getContentRevision(), 1);
        source->ensureReversedFilteredVariant(48000);
        const auto revFiltered = source->getReversedFilteredBufferFor(48000);
        check(revFiltered && revFiltered != source->getReversedBuffer(), "the reversed filtered copy exists");

        ClipRuntimeInfo base;
        base.audioData = const_cast<AudioBufferData*>(source->getRawBuffer());
        base.sharedAudioData = source->getSharedBuffer();
        base.startTime = 0;
        base.duration = kFrames;
        base.sourceSampleRate = 48000;
        base.sourceChannels = 2;
        std::vector<ClipRuntimeInfo> segs;
        AudioPiecesRuntime::appendSegments(base, swappedFirstReversed(), *source, 48000.0, segs);
        check(segs.size() == 2 && segs[0].audioData == revFiltered.get(),
              "a reversed piece plays the anti-aliased reversed copy");
        check(segs.size() == 2 && segs[1].audioData == source->getRawBuffer(),
              "a forward piece still plays the source copy");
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
        check(renderedName("", "Committed", false) == "Committed", "an unnamed clip committed once is named");
        check(renderedName("Committed", "Committed", false) == "Committed",
              "committing an unnamed clip never stacks");
        check(renderedName("Committed Committed", "Committed", false) == "Committed",
              "stacked bare commits clean up");
    }

    if (g_failures == 0)
        std::cout << "ClipPiecesEngineTest: all checks passed\n";
    return g_failures == 0 ? 0 : 1;
}

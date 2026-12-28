// © 2026 Aestra Studios — All Rights Reserved.
// AudioPiecesEditTest: the clip editor's piece actions and the Play clip render (CE-2).

#include "Models/AudioPiecesEdit.h"
#include "Models/AudioPiecesHits.h"

#include "Models/AudioPiecesRender.h"
#include "Playback/PreviewEngine.h"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace Aestra::Audio;
using namespace Aestra::Audio::AudioPieces;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::cerr << "[FAIL] " << what << '\n';
        ++g_failures;
    }
}

/// A mono ramp: frame f holds f / 1000, so any frame read back says where it came from.
AudioBufferData ramp(uint64_t frames, uint32_t rate = 1000) {
    AudioBufferData b;
    b.sampleRate = rate;
    b.numChannels = 1;
    b.numFrames = frames;
    b.interleavedData.resize(frames);
    for (uint64_t f = 0; f < frames; ++f)
        b.interleavedData[f] = static_cast<float>(f) / 1000.0f;
    return b;
}

float left(const RenderedPieces& r, uint64_t frame) {
    return r.stereo[frame * 2];
}
bool near(float a, float b) {
    return std::fabs(a - b) < 1.0e-4f;
}

void testActions() {
    AudioPieceList list = sliceAt(evenCuts(400, 4), 400); // [0,100) [100,200) [200,300) [300,400)
    check(reversePiece(list, 1) && list.pieces[1].reversed, "reverse flips the piece");
    check(reversePiece(list, 1) && !list.pieces[1].reversed, "reverse twice is forwards again");
    check(!reversePiece(list, 9), "reverse out of range changes nothing");

    check(duplicatePiece(list, 2) && list.pieces.size() == 5 && list.pieces[3] == list.pieces[2],
          "duplicate plays a copy right after the piece");
    check(removePiece(list, 3) && list.pieces.size() == 4, "remove takes the piece out");

    AudioPieceList one = sliceAt({}, 400);
    check(!removePiece(one, 0) && one.pieces.size() == 1, "the last piece stays (empty would replay the source)");

    size_t at = nudgePiece(list, 0, +1);
    check(at == 1 && list.pieces[1].start == 0 && list.pieces[0].start == 100, "nudge right swaps with the next");
    at = nudgePiece(list, at, -1);
    check(at == 0 && list.pieces[0].start == 0, "nudge left swaps back");
    check(nudgePiece(list, 0, -1) == 0, "nudge past the start stays put");

    AudioPieceList shuffled = list;
    check(shufflePieces(shuffled, 7) && shuffled.pieces != list.pieces, "shuffle always changes the order");
    check(shuffled.cuts == list.cuts, "shuffle never moves a slice line");

    shuffled.pieces[0].gainDb = -6.0f;
    const uint64_t gainedStart = shuffled.pieces[0].start;
    reversePiece(shuffled, 1);
    check(sourceOrder(shuffled, 400), "back to source order changes a shuffled list");
    bool ordered = shuffled.pieces.size() == 4;
    for (size_t i = 0; ordered && i < 4; ++i)
        ordered = shuffled.pieces[i].start == i * 100 && !shuffled.pieces[i].reversed;
    check(ordered, "source order is forwards, one piece per stretch");
    check(shuffled.pieces[gainedStart / 100].gainDb == -6.0f, "source order keeps each stretch's gain");
    check(!sourceOrder(shuffled, 400), "source order twice changes nothing (no empty undo step)");

    AudioPieceList unsliced;
    ensurePieces(unsliced, 400);
    check(unsliced.pieces.size() == 1 && unsliced.pieces[0].length == 400, "an unsliced clip acts as one piece");
}

void testGridAndCutPlacement() {
    // 48 kHz at 120 BPM: half a second a beat. Doubling the speed consumes twice the source a beat.
    check(std::fabs(sourceFramesPerBeat(48000.0, 120.0, 1.0, 0.0) - 24000.0) < 1e-6, "frames per beat");
    check(std::fabs(sourceFramesPerBeat(48000.0, 120.0, 2.0, 0.0) - 48000.0) < 1e-6, "speed scales the grid");
    check(std::fabs(sourceFramesPerBeat(48000.0, 120.0, 1.0, 12.0) - 48000.0) < 1e-3, "pitch scales the grid");

    // A sine-free signal that crosses zero at frame 103 only.
    const auto signal = [](uint64_t f) { return f < 103 ? -1.0f : 1.0f; };
    check(placeCut(98, 0.0, false, 1000.0, 400, signal) == 98, "no snap, no zero-cross: the frame as clicked");
    check(placeCut(98, 50.0, false, 1000.0, 400, signal) == 100, "snap moves to the grid");
    check(placeCut(98, 50.0, true, 1000.0, 400, signal) == 103, "zero-cross then moves to the crossing within 5 ms");
    check(placeCut(98, 0.0, true, 1000.0, 400, [](uint64_t) { return 1.0f; }) == 98,
          "no crossing nearby: the cut stays where it was");
}

void testRender() {
    const AudioBufferData src = ramp(400);
    AudioPieceList list = sliceAt(evenCuts(400, 4), 400, 0.0f);

    RenderedPieces r = renderPieces(src, list, 1.0, 0.0, 1.0f, 400);
    check(r.frames == 400 && r.sampleRate == 1000, "four pieces fill the clip");
    check(near(left(r, 150), 0.150f) && near(r.stereo[150 * 2 + 1], 0.150f),
          "source order plays the source, mono to both sides");

    movePiece(list, 3, 0); // 300.. first
    r = renderPieces(src, list, 1.0, 0.0, 1.0f, 400);
    check(near(left(r, 0), 0.300f) && near(left(r, 100), 0.000f), "a moved piece plays first");

    reversePiece(list, 0);
    r = renderPieces(src, list, 1.0, 0.0, 1.0f, 400);
    check(near(left(r, 0), 0.399f) && near(left(r, 99), 0.300f), "a reversed piece plays its stretch backwards");

    list = sliceAt(evenCuts(400, 4), 400, 0.0f);
    list.pieces[0].gainDb = -6.0206f;
    r = renderPieces(src, list, 1.0, 0.0, 1.0f, 400);
    check(near(left(r, 50), 0.025f), "a piece's gain applies");

    list = sliceAt({}, 400, 0.0f);
    list.pieces[0].pitchSemitones = 12.0f;
    r = renderPieces(src, list, 1.0, 0.0, 1.0f, 400);
    check(r.frames == 200 && near(left(r, 50), 0.100f), "up an octave plays twice as fast, in half the time");

    r = renderPieces(src, sliceAt({}, 400, 0.0f), 1.0, 0.0, 1.0f, 250);
    check(r.frames == 250, "the clip's length cuts the last piece short");

    r = renderPieces(src, AudioPieceList{}, 1.0, 0.0, 1.0f, 400, 100);
    check(r.frames == 300 && near(left(r, 0), 0.100f), "an unsliced, split clip plays the source from its skip");

    list = sliceAt(evenCuts(400, 2), 400, 10.0f); // 10 ms = 10 frames at 1 kHz
    r = renderPieces(src, list, 1.0, 0.0, 1.0f, 400);
    check(left(r, 200) < 0.05f && near(left(r, 250), 0.250f), "slice fades open each piece from silence");

    check(renderPieces(src, list, 1.0, 0.0, 1.0f, 0).frames == 0, "a zero-length clip renders nothing");
}
void testGeometry() {
    AudioPieceList list = sliceAt(evenCuts(400, 4), 400);
    movePiece(list, 3, 0);
    list.pieces[1].pitchSemitones = 12.0f; // plays in half the time
    const auto spans = playSpans(list, 400, 1000.0, 1.0, 0.0);
    check(spans.size() == 4 && spans[0].piece == 0 && spans[1].start == 100 && spans[1].length == 50 &&
              spans[2].start == 150,
          "play spans follow the order and each piece's speed");
    // A 350-frame axis on a 350 px strip: one pixel a frame.
    check(pieceAtX(spans, 350, 350.0f, 10.0f) == 0, "x over the first span picks piece 0");
    check(pieceAtX(spans, 350, 350.0f, 120.0f) == 1, "x over the pitched piece picks it");
    check(pieceAtX(spans, 500, 500.0f, 400.0f) == -1, "x past the last piece picks nothing");
    check(pieceAtX(spans, 350, 0.0f, 10.0f) == -1, "a zero-width strip picks nothing");

    // Drag: the nearest gap between pieces (350 frames on 350 px; gaps at 0, 100, 150, 250, 350).
    check(slotAtX(spans, 350, 350.0f, 5.0f) == 0, "a drop at the very start lands first");
    check(slotAtX(spans, 350, 350.0f, 140.0f) == 2, "a drop near a gap lands in it");
    check(slotAtX(spans, 350, 350.0f, 400.0f) == 4, "a drop past the end lands last");
    AudioPieceList dragged = list;
    check(movePiece(dragged, 0, slotAtX(spans, 350, 350.0f, 260.0f)) == 2 && dragged.pieces[2] == list.pieces[0],
          "dragging the first piece to the gap after the third puts it third");
    check(frameAtX(400, 200.0f, 50.0f) == 100, "x maps onto the source");
    check(frameAtX(400, 200.0f, 999.0f) == 400, "x past the strip clamps to the end");
    uint64_t found = 0;
    check(cutNear(list.cuts, 400, 200.0f, 52.0f, 4.0f, found) && found == 100, "a click near a line finds it");
    check(!cutNear(list.cuts, 400, 200.0f, 75.0f, 4.0f, found), "a click between lines finds none");
}
/// Slice by drum hits (CE-4): a cut just before each hit, as many hits as the sensitivity hears.
void testHits() {
    const double rate = 48000.0;
    std::vector<float> mono(48000, 0.0f); // one second
    const auto hit = [&](uint64_t at, float level) {
        for (uint64_t i = 0; i < 4800 && at + i < mono.size(); ++i) // a 100 ms decaying burst
            mono[at + i] += level * std::exp(-static_cast<float>(i) / 600.0f) * ((i % 7) < 3 ? 1.0f : -1.0f);
    };
    hit(0, 0.9f);         // at the very start: needs no cut
    hit(12000, 0.9f);     // 0.25 s, loud
    hit(24000, 0.08f);    // 0.50 s, -22 dBFS: a medium hit
    hit(30000, 0.008f);   // 0.625 s, -42 dBFS: a ghost note
    hit(36000, 0.9f);     // 0.75 s, loud, with a flam 20 ms later
    hit(36960, 0.9f);
    const auto at = [&](uint64_t f) { return mono[f]; };
    const auto low = hitCuts(mono.size(), rate, HitSensitivity::Low, at);
    const auto med = hitCuts(mono.size(), rate, HitSensitivity::Medium, at);
    const auto high = hitCuts(mono.size(), rate, HitSensitivity::High, at);
    check(low.size() == 2, "Low hears the two clear hits, got " + std::to_string(low.size()));
    check(med.size() == 3, "Medium adds the medium hit, got " + std::to_string(med.size()));
    check(high.size() == 4, "High adds the ghost note, got " + std::to_string(high.size()));
    bool before = !low.empty();
    for (uint64_t c : low)
        before = before && ((c <= 12000 && c + 240 >= 12000) || (c <= 36000 && c + 240 >= 36000));
    check(before, "each cut lands within 5 ms before its hit, keeping the attack whole");
    check(hitCuts(48000, rate, HitSensitivity::High, [](uint64_t) { return 0.0f; }).empty(), "silence has no hits");

    // CE-4 review: an isolated hit 30 ms in (inside the 60 ms flam window, but with nothing before it) still gets its cut.
    std::vector<float> early(48000, 0.0f);
    for (uint64_t i = 0; i < 4800; ++i)
        early[1440 + i] = 0.9f * std::exp(-static_cast<float>(i) / 600.0f) * ((i % 7) < 3 ? 1.0f : -1.0f);
    const auto earlyCuts = hitCuts(early.size(), rate, HitSensitivity::Medium, [&](uint64_t f) { return early[f]; });
    check(earlyCuts.size() == 1 && earlyCuts[0] > 0 && earlyCuts[0] <= 1440,
          "an isolated hit 30 ms in is cut just before it");

    // A hit's cut moves back to a zero crossing, never forward past the onset into the attack.
    std::vector<float> rise(1000, 0.01f); // quiet and positive, then the attack at 600, crossing zero at 601
    for (size_t i = 600; i < rise.size(); ++i)
        rise[i] = (i == 600) ? 0.9f : -0.9f;
    const auto atRise = [&](uint64_t f) { return rise[f]; };
    check(zeroCrossBefore(590, 240, atRise) == 590, "with no crossing before it, the cut stays put");
    rise[500] = -0.01f; // a crossing 90 frames before the cut
    check(zeroCrossBefore(590, 240, atRise) == 501, "the cut moves back to the crossing before it");
    check(zeroCrossBefore(590, 240, atRise) <= 590, "and never forward");
}

/// Play clip loops: a looping buffer is still sounding long after its end; a one-shot one has stopped.
void testPreviewLoop() {
    for (bool loop : {true, false}) {
        PreviewEngine engine;
        engine.setOutputSampleRate(48000.0);
        auto buffer = std::make_shared<AudioBuffer>();
        buffer->channels = 2;
        buffer->sampleRate = 48000;
        buffer->numFrames = 480; // 10 ms
        buffer->data.assign(480 * 2, 0.25f);
        check(engine.playBuffer(buffer, "clip", 0.0f, 0.0, loop) == PreviewResult::Success, "a buffer plays at once");
        std::vector<float> out(256 * 2, 0.0f);
        float lastPeak = 0.0f;
        for (int block = 0; block < 40; ++block) { // 40 x 256 frames = 213 ms, twenty rounds of the buffer
            std::fill(out.begin(), out.end(), 0.0f);
            engine.processRealtime(out.data(), 256, 2);
            lastPeak = 0.0f;
            for (float v : out)
                lastPeak = std::max(lastPeak, std::fabs(v));
        }
        if (loop)
            check(engine.isPlaying() && lastPeak > 0.1f, "a looping buffer keeps sounding past its end");
        else
            check(lastPeak == 0.0f && !engine.isPlaying(), "a one-shot buffer ends: silent and no longer playing");
    }
}
/// A stop supersedes a seek queued before it: the seek must not clear the stop and start the take
/// again once the block that carries it runs (a waveform click, then closing the card).
void testPreviewStopCancelsQueuedSeek() {
    PreviewEngine engine;
    engine.setOutputSampleRate(48000.0);
    auto buffer = std::make_shared<AudioBuffer>();
    buffer->channels = 2;
    buffer->sampleRate = 48000;
    buffer->numFrames = 48000; // a full second: nowhere near EOF inside the blocks below
    buffer->data.assign(48000 * 2, 0.25f);
    check(engine.playBuffer(buffer, "take", 0.0f, 0.0, false) == PreviewResult::Success, "the take plays at once");
    engine.seek(0.5);
    engine.stop();
    std::vector<float> out(256 * 2, 0.0f);
    for (int block = 0; block < 20; ++block) { // 20 x 256 = 107 ms: the 50 ms fade has long completed
        std::fill(out.begin(), out.end(), 0.0f);
        engine.processRealtime(out.data(), 256, 2);
    }
    check(!engine.isPlaying(), "a queued seek does not resurrect a stopped take");
}
/// A completion queued by a finished take must never fire against the preview that replaced it, and a
/// take that ends normally completes exactly once.
void testPreviewCompletionFiresOnceForTheFinishedTake() {
    PreviewEngine engine;
    engine.setOutputSampleRate(48000.0);
    std::vector<std::string> completed;
    engine.setOnComplete([&completed](const std::string& path) { completed.push_back(path); });
    const auto makeBuffer = [](uint32_t frames) {
        auto buffer = std::make_shared<AudioBuffer>();
        buffer->channels = 2;
        buffer->sampleRate = 48000;
        buffer->numFrames = frames;
        buffer->data.assign(static_cast<size_t>(frames) * 2, 0.25f);
        return buffer;
    };
    const auto runUntilStopped = [&engine](int maxBlocks) {
        std::vector<float> out(256 * 2, 0.0f);
        for (int block = 0; block < maxBlocks && engine.isPlaying(); ++block) {
            std::fill(out.begin(), out.end(), 0.0f);
            engine.processRealtime(out.data(), 256, 2);
        }
    };

    check(engine.playBuffer(makeBuffer(480), "take-a", 0.0f, 0.0, false) == PreviewResult::Success, "take A plays at once");
    runUntilStopped(40);
    check(!engine.isPlaying(), "take A has ended");

    // B replaces A before A's queued completion is handled: the stale completion must not stop B or fire.
    check(engine.playBuffer(makeBuffer(48000), "take-b", 0.0f, 0.0, false) == PreviewResult::Success, "take B plays at once");
    engine.handleDeferredCompletion();
    check(completed.empty() && engine.isPlaying(), "a stale completion does not fire against the replacement preview");

    runUntilStopped(400);
    check(!engine.isPlaying(), "take B has ended");
    engine.handleDeferredCompletion();
    check(completed.size() == 1 && completed[0] == "take-b", "take B completes exactly once, under its own name");
}
} // namespace

int main() {
    testActions();
    testGridAndCutPlacement();
    testRender();
    testGeometry();
    testPreviewLoop();
    testPreviewStopCancelsQueuedSeek();
    testPreviewCompletionFiresOnceForTheFinishedTake();
    testHits();
    if (g_failures == 0)
        std::cout << "AudioPiecesEditTest: all checks passed\n";
    return g_failures == 0 ? 0 : 1;
}

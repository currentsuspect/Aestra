// © 2026 Aestra Studios — All Rights Reserved.
// AudioPiecesTest: the clip editor's non-destructive slice model (AudioPieces.h).

#include "Models/AudioPieces.h"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::cerr << "[FAIL] " << what << '\n';
        ++g_failures;
    }
}
std::string describe(const AudioPieceList& l) {
    std::string s;
    for (const auto& p : l.pieces)
        s += "[" + std::to_string(p.start) + "+" + std::to_string(p.length) + (p.reversed ? "R" : "") + "]";
    return s;
}
} // namespace

int main() {
    const uint64_t N = 8000;

    // Even slicing: pieces in source order covering the whole source.
    {
        AudioPieceList l = AudioPieces::sliceAt(AudioPieces::evenCuts(N, 4), N);
        check(l.cuts == std::vector<uint64_t>({2000, 4000, 6000}), "even cuts at quarters");
        check(describe(l) == "[0+2000][2000+2000][4000+2000][6000+2000]", "even pieces: " + describe(l));
        check(l.active(), "a sliced list is active");
        check(!AudioPieceList{}.active(), "an empty list plays the source as before");
    }

    // Grid cuts and snapping.
    {
        check(AudioPieces::gridCuts(N, 3000.0) == std::vector<uint64_t>({3000, 6000}), "grid cuts every step");
        check(AudioPieces::snapToGrid(3400, 1000.0) == 3000, "snap rounds to the nearest step");
        check(AudioPieces::snapToGrid(3600, 1000.0) == 4000, "snap rounds up past half");
        check(AudioPieces::snapToGrid(3600, 0.0) == 3600, "snap off leaves the frame");
    }

    // Cutting keeps the order, and a reversed piece splits with its halves swapped.
    {
        AudioPieceList l = AudioPieces::sliceAt({4000}, N);
        std::swap(l.pieces[0], l.pieces[1]); // [4000+4000][0+4000]
        l.pieces[1].reversed = true;
        l.pieces[1].gainDb = -6.0f;
        check(AudioPieces::cutAt(l, 1000, N), "a cut inside a piece changes the list");
        check(describe(l) == "[4000+4000][1000+3000R][0+1000R]",
              "a reversed piece still plays the same audio after a cut: " + describe(l));
        check(l.pieces[1].gainDb == -6.0f && l.pieces[2].gainDb == -6.0f, "both halves keep the piece's gain");
        check(!AudioPieces::cutAt(l, 1000, N), "cutting on an existing line changes nothing");
        check(!AudioPieces::cutAt(l, 0, N) && !AudioPieces::cutAt(l, N, N), "cuts at the ends change nothing");
    }

    // Removing a line joins only pieces that still play on as one stretch.
    {
        AudioPieceList l = AudioPieces::sliceAt({2000, 4000}, N);
        check(AudioPieces::removeCut(l, 2000), "removing an existing line");
        check(describe(l) == "[0+4000][4000+4000]", "neighbours in order join: " + describe(l));

        AudioPieceList moved = AudioPieces::sliceAt({2000, 4000}, N);
        std::swap(moved.pieces[0], moved.pieces[1]); // [2000+2000][0+2000][4000+4000]
        AudioPieces::removeCut(moved, 2000);
        check(describe(moved) == "[2000+2000][0+2000][4000+4000]", "moved-apart pieces never move: " + describe(moved));

        AudioPieceList rev = AudioPieces::sliceAt({2000}, N);
        AudioPieces::cutAt(rev, 1000, N); // [0+1000][1000+1000][2000+6000]
        std::swap(rev.pieces[0], rev.pieces[1]);
        rev.pieces[0].reversed = rev.pieces[1].reversed = true; // [1000+1000R][0+1000R]: the reverse of [0,2000)
        AudioPieces::removeCut(rev, 1000);
        check(describe(rev) == "[0+2000R][2000+6000]", "a reversed stretch joins back: " + describe(rev));
        check(!AudioPieces::removeCut(rev, 1234), "removing a line that is not there changes nothing");
    }

    // Moving a piece.
    {
        AudioPieceList l = AudioPieces::sliceAt(AudioPieces::evenCuts(N, 4), N);
        const size_t to = AudioPieces::movePiece(l, 0, 3);
        check(to == 2 && describe(l) == "[2000+2000][4000+2000][0+2000][6000+2000]",
              "drag first before last: " + describe(l));
        check(AudioPieces::movePiece(l, 1, 1) == 1 && AudioPieces::movePiece(l, 1, 2) == 1,
              "dropping in place is a no-op");
        AudioPieces::movePiece(l, 3, 0);
        check(describe(l) == "[6000+2000][2000+2000][4000+2000][0+2000]", "drag last to the front: " + describe(l));
    }

    // Zero crossing: a sine at 100 frames per cycle crosses at multiples of 50.
    {
        constexpr double kPi = 3.14159265358979323846;
        const auto sine = [kPi](uint64_t f) {
            return static_cast<float>(std::sin(2.0 * kPi * (static_cast<double>(f) + 0.5) / 100.0));
        };
        const uint64_t z = AudioPieces::nearestZeroCrossing(1040, 30, N, sine);
        check(z == 1050, "the cut moves to the nearest crossing, got " + std::to_string(z));
        const auto flat = [](uint64_t) { return 0.5f; };
        check(AudioPieces::nearestZeroCrossing(1040, 30, N, flat) == 1040, "no crossing in reach leaves the cut");
    }

    // Layout: what the engine plays.
    {
        AudioPieceList l = AudioPieces::sliceAt({4000}, N);
        std::swap(l.pieces[0], l.pieces[1]);
        l.pieces[0].reversed = true;        // [4000+4000R]
        l.pieces[1].pitchSemitones = 12.0f; // [0+4000] an octave up: plays in half the time
        l.pieces[1].gainDb = -6.0f;
        const auto segs = AudioPieces::layout(l, N, 48000.0, 48000.0, 1000, 100000, 1.0, 0.0, 1.0f);
        check(segs.size() == 2, "two segments");
        if (segs.size() == 2) {
            check(segs[0].startTime == 1000 && segs[0].duration == 4000, "first piece starts at the clip");
            check(segs[0].reversed && segs[0].sourceStart == 0,
                  "a reversed [4000,8000) reads the reversed buffer from 0, got " +
                      std::to_string(segs[0].sourceStart));
            check(segs[1].startTime == 5000 && segs[1].duration == 2000, "an octave up plays in half the time");
            check(segs[1].sourceStart == 0 && !segs[1].reversed, "forward piece reads the source at its start");
            check(std::fabs(segs[1].gainLinear - 0.501f) < 0.01f, "piece gain multiplies in");
            check(segs[1].pitchSemitones == 12.0f, "piece pitch adds to the clip's");
        }
        const auto cut = AudioPieces::layout(l, N, 48000.0, 48000.0, 0, 5000, 1.0, 0.0, 1.0f);
        check(cut.size() == 2 && cut[1].duration == 1000, "the clip's end cuts the last piece short");
        const auto rates =
            AudioPieces::layout(AudioPieces::sliceAt({}, 4800), 4800, 48000.0, 96000.0, 0, 1u << 30, 1.0, 0.0, 1.0f);
        check(rates.size() == 1 && rates[0].duration == 9600, "source-to-project rate scales the length");
        check(AudioPieces::playLength(l, 48000.0, 48000.0, 1.0, 0.0) == 6000, "play length sums the pieces");
        AudioPieceList odd;
        odd.pieces = {{0, 4001}, {4001, 4001}};
        check(AudioPieces::playLength(odd, 48000.0, 48000.0, 2.0, 0.0) == 4002,
              "play length rounds per piece, like layout (2001 + 2001)");
    }

    // The first cut on an untouched clip materializes the implicit whole-source piece.
    {
        AudioPieceList l;
        check(AudioPieces::cutAt(l, 4000, N), "the first cut lands on an untouched clip");
        check(describe(l) == "[0+4000][4000+4000]", "the implicit source piece is materialized: " + describe(l));
        check(l.active(), "the cut survives as an active list");
    }

    // Laying out a clip that starts part-way through its pieces skips the front (a split clip).
    {
        AudioPieceList l = AudioPieces::sliceAt({4000}, N);
        const auto segs = AudioPieces::layout(l, N, 48000.0, 48000.0, 0, N, 1.0, 0.0, 1.0f, 6000);
        check(segs.size() == 1 && segs[0].sourceStart == 6000 && segs[0].duration == 2000,
              "a 6000-sample skip lands mid-piece");
    }

    // The piece limit is one number everywhere: slicing clamps to it.
    {
        const AudioPieceList many = AudioPieces::sliceAt(AudioPieces::evenCuts(48000, 6000), 48000);
        check(many.pieces.size() == kMaxAudioPieces, "slicing clamps to the piece limit");
    }

    if (g_failures == 0)
        std::cout << "AudioPiecesTest: all checks passed\n";
    return g_failures == 0 ? 0 : 1;
}

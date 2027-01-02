// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// TimeStretchTest: making a recording longer or shorter keeps what made it sound the way it did. A hit is as sharp as it was and
// lands where it should, a held note stays as clean as it was, and nothing is heard that was not there.

#include "DSP/TimeStretch.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <iostream>
#include <string>
#include <chrono>
#include <limits>
#include <thread>
#include <utility>
#include <vector>

using Aestra::Audio::stretchKeepingPitch;
using Sound = std::vector<std::vector<float>>;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << std::endl;
    if (!ok) ++g_failures;
}

constexpr double kRate = 48000.0;
constexpr double kPi = 3.14159265358979323846;
constexpr double kLength = 2.2;
constexpr double kHitEvery = 0.4;
constexpr double kFirstHit = 0.2;
constexpr int kHits = 5;

size_t at(double seconds) { return static_cast<size_t>(std::llround(seconds * kRate)); }

Sound silence(double seconds) { return Sound(2, std::vector<float>(at(seconds), 0.0f)); }

void addTone(Sound& to, double hz, float gain) {
    for (auto& channel : to)
        for (size_t i = 0; i < channel.size(); ++i)
            channel[i] += gain * static_cast<float>(std::sin(2.0 * kPi * hz * static_cast<double>(i) / kRate));
}

// Snares: noise that starts at once and dies away.
void addHits(Sound& to, float gain) {
    unsigned seed = 7;
    for (int hit = 0; hit < kHits; ++hit)
        for (size_t i = 0; i < at(0.15); ++i) {
            seed = seed * 1664525u + 1013904223u;
            const float noise = static_cast<float>(seed >> 8) / 8388608.0f - 1.0f;
            const float v = gain * noise * static_cast<float>(std::exp(-static_cast<double>(i) / (0.03 * kRate)));
            const size_t f = at(kFirstHit + hit * kHitEvery) + i;
            for (auto& channel : to)
                if (f < channel.size()) channel[f] += v;
        }
}

Sound stretched(const Sound& in, double ratio) {
    return stretchKeepingPitch(in, static_cast<size_t>(std::llround(static_cast<double>(in[0].size()) * ratio)), kRate);
}

double energy(const std::vector<float>& x, long from, long count) {
    double sum = 0.0;
    for (long i = std::max(0L, from); i < std::min(static_cast<long>(x.size()), from + count); ++i)
        sum += static_cast<double>(x[static_cast<size_t>(i)]) * x[static_cast<size_t>(i)];
    return sum;
}

// How much of a hit's first 5 ms is inside the 5 ms where it should be, against the 20 ms before: a smeared hit starts early.
double sharpnessDb(const std::vector<float>& x, double seconds) {
    const long start = static_cast<long>(at(seconds)), ms = static_cast<long>(kRate / 1000.0);
    return 10.0 * std::log10((energy(x, start, 5 * ms) + 1e-9) / (energy(x, start - 24 * ms, 20 * ms) / 4.0 + 1e-9));
}

// What is left of a tone when the best fitting sine is taken out, in short pieces so a slow drift of phase is not counted.
double dirtDb(const std::vector<float>& x, double hz) {
    double left = 0.0, all = 0.0;
    const size_t piece = at(0.05);
    for (size_t from = at(0.2); from + piece < x.size() - at(0.2); from += piece) {
        double ss = 0.0, cc = 0.0, sc = 0.0, xs = 0.0, xc = 0.0, xx = 0.0;
        for (size_t i = from; i < from + piece; ++i) {
            const double p = 2.0 * kPi * hz * static_cast<double>(i) / kRate, s = std::sin(p), c = std::cos(p), v = x[i];
            ss += s * s, cc += c * c, sc += s * c, xs += v * s, xc += v * c, xx += v * v;
        }
        const double det = ss * cc - sc * sc, a = (xs * cc - xc * sc) / det, b = (xc * ss - xs * sc) / det;
        left += xx - a * xs - b * xc;
        all += xx;
    }
    return 10.0 * std::log10(std::max(left, 1e-12) / all);
}

// The deepest hole in a held sound against its own middle, from just after its start to its last moment. The recording takes over
// from the stretched sound at both ends; two waves that do not line up cancel there.
double deepestHoleDb(const std::vector<float>& x, double hz) {
    const long window = std::lround(std::ceil(0.012 * hz) / hz * kRate), size = static_cast<long>(x.size());
    const long middle = std::lround(std::round(0.2 * hz) / hz * kRate);
    const double usual = energy(x, static_cast<long>(at(0.25)), middle) / static_cast<double>(middle);
    if (!(usual > 1e-6) || !std::isfinite(usual)) return -200.0; // nothing there at all is the deepest hole
    double hole = 0.0;
    for (long from = static_cast<long>(at(0.012)); from + window < size; from += 96)
        hole = std::min(hole, 10.0 * std::log10((energy(x, from, window) / static_cast<double>(window) + 1e-12) / usual));
    return hole;
}
void stopsInTheMiddle() {
    // One held note is one piece, however long: closing the app must not wait for all of it.
    const Sound held(1, [] {
        std::vector<float> x(at(10.0));
        for (size_t i = 0; i < x.size(); ++i) x[i] = 0.3f * static_cast<float>(std::sin(2.0 * kPi * 220.0 * static_cast<double>(i) / kRate));
        return x;
    }());
    using Clock = std::chrono::steady_clock;
    // Measured from the moment the stop is given, not from when it was meant to be: a sleeping thread wakes late on a busy
    // machine (on the macOS nightly by tens of milliseconds), and that lateness is the machine's, not the stretcher's.
    struct Run {
        bool gaveUp = false, stoppedFirst = false;
        double took = 0.0, afterStop = 0.0;
    };
    const auto runStoppedAfter = [&](double stopAfter) {
        std::atomic<bool> closing{false};
        std::atomic<Clock::rep> stoppedAt{0};
        std::thread closer([&] {
            if (stopAfter <= 0.0) return;
            std::this_thread::sleep_for(std::chrono::duration<double>(stopAfter));
            stoppedAt = Clock::now().time_since_epoch().count();
            closing = true;
        });
        const auto from = Clock::now();
        const Sound out = stretchKeepingPitch(held, at(12.5), kRate, &closing);
        const auto to = Clock::now();
        closer.join();
        Run run;
        run.gaveUp = out.empty();
        run.took = std::chrono::duration<double>(to - from).count();
        if (stopAfter > 0.0) {
            const Clock::time_point stop{Clock::duration{stoppedAt.load()}};
            run.stoppedFirst = stop < to;
            run.afterStop = std::chrono::duration<double>(to - stop).count();
        } else {
            check(out.size() == 1 && out[0].size() == at(12.5), "left alone, it stretches the whole note");
        }
        return run;
    };
    // The quicker of two whole runs: a stop meant for the middle of the note must not come after a quick run has finished.
    const double whole = std::min(runStoppedAfter(0.0).took, runStoppedAfter(0.0).took);
    double latest = 0.0;
    bool always = true;
    int judged = 0;
    for (const double part : {0.2, 0.35, 0.5}) {
        const Run run = runStoppedAfter(whole * part);
        if (!run.stoppedFirst) continue; // finished before the stop came: that run says nothing about stopping
        ++judged;
        always = always && run.gaveUp;
        latest = std::max(latest, run.afterStop);
    }
    std::cout << "  a 10 s note takes " << whole << " s; told to stop, it stops within " << latest << " s (" << judged
              << " of 3 stops came in time to count)" << std::endl;
    check(judged > 0, "a stop comes while the note is still being stretched");
    check(always && latest < whole * 0.2 + 0.05, "it stops in the middle of a long note");
}

// ThreadSanitizer makes this some 50 times slower and looks for one thing, two threads on the same memory. Only the stop flag
// has that, so there only it is run; how the result sounds is measured in every other build.
#if defined(__SANITIZE_THREAD__)
constexpr bool kThreadsOnly = true;
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
constexpr bool kThreadsOnly = true;
#else
constexpr bool kThreadsOnly = false;
#endif
#else
constexpr bool kThreadsOnly = false;
#endif
} // namespace

int main() {
    if (kThreadsOnly) {
        stopsInTheMiddle();
        std::cout << (g_failures ? "FAILED" : "TimeStretchTest: the stop flag passed") << std::endl;
        return g_failures ? 1 : 0;
    }
    Sound drums = silence(kLength);
    addHits(drums, 0.7f);
    Sound groove = drums; // the same hits over a held note
    addTone(groove, 220.0, 0.1f);
    Sound note = silence(kLength);
    addTone(note, 440.0, 0.3f);

    for (const double ratio : {1.25, 0.8, 1.6}) {
        const std::string by = " (" + std::to_string(ratio).substr(0, 4) + " times as long)";
        const Sound out = stretched(drums, ratio), mixed = stretched(groove, ratio);
        check(out.size() == 2 && out[0].size() == static_cast<size_t>(std::llround(kLength * kRate * ratio)), "exactly as long as asked" + by);
        double sharpest = 1000.0, kept = 1000.0, most = 0.0, mixedKept = 1000.0;
        for (int hit = 0; hit < kHits; ++hit) {
            const double was = kFirstHit + hit * kHitEvery, is = was * ratio;
            const long ms5 = static_cast<long>(kRate * 0.005);
            sharpest = std::min(sharpest, sharpnessDb(out[0], is));
            const double before = energy(drums[0], static_cast<long>(at(was)), ms5);
            const double level = energy(out[0], static_cast<long>(at(is)), ms5) / before;
            kept = std::min(kept, level);
            most = std::max(most, level);
            mixedKept = std::min(mixedKept, energy(mixed[0], static_cast<long>(at(is)), ms5) / energy(groove[0], static_cast<long>(at(was)), ms5));
        }
        std::cout << "  hits" << by << ": " << sharpest << " dB over what is before them, " << 100.0 * kept << " to " << 100.0 * most
                  << " % of their first 5 ms, " << 100.0 * mixedKept << " % over a note" << std::endl;
        check(sharpest > 30.0, "every hit starts when it should, with nothing of it before" + by);
        check(kept > 0.8 && most < 1.25, "and as hard as it was recorded" + by);
        check(mixedKept > 0.75, "also over a held note" + by);

        const Sound held = stretched(note, ratio);
        const double dirt = dirtDb(held[0], 440.0);
        std::cout << "  note" << by << ": " << dirt << " dB of anything else" << std::endl;
        check(dirt < -40.0, "a held note stays clean and in tune" + by);
        // The first samples used to jump: a tick at the start of every stretched loop.
        double jump = 0.0, usual = 0.0;
        for (size_t i = 1; i < held[0].size(); ++i) {
            const double step = std::abs(static_cast<double>(held[0][i]) - held[0][i - 1]);
            (i < at(0.01) ? jump : usual) = std::max(i < at(0.01) ? jump : usual, step);
        }
        check(std::abs(held[0][0]) < 0.02 && jump < usual * 1.2, "and begins without a tick" + by);
        double apart = 0.0;
        for (size_t i = 0; i < mixed[0].size(); ++i) apart = std::max(apart, std::abs(static_cast<double>(mixed[0][i]) - mixed[1][i]));
        std::cout << "  sides differ by " << apart << std::endl;
        check(apart < 1.0e-4, "two equal sides stay equal" + by);
    }

    for (const double ratio : {0.667, 1.25}) {
        double deepest = 0.0, sum = 0.0;
        int count = 0;
        for (const int harmonics : {1, 8})
            for (double hz = 82.4; hz < 900.0; hz *= 1.3, ++count) {
                Sound held = silence(1.0);
                for (int h = 1; h <= harmonics; ++h) addTone(held, hz * h, 0.25f / static_cast<float>(h));
                const double hole = deepestHoleDb(stretched(held, ratio)[0], hz);
                deepest = std::min(deepest, hole);
                sum += hole;
            }
        std::cout << "  held notes (" << ratio << "): deepest hole " << deepest << " dB, usually " << sum / count << " dB" << std::endl;
        check(deepest > -2.25 && sum / count > -1.5, "no hole where the recording and the stretched sound meet");
    }

    check(stretched(groove, 1.25) == stretched(groove, 1.25), "the same recording always gives the same sound");
    check(stretched(groove, 1.0) == groove, "a recording that is already the right length is left alone");

    // A loop ends where its recording ends: a sine that closes on zero still does, so the loop point does not tick.
    Sound looped = silence(kLength);
    addTone(looped, 110.0, 0.3f);
    for (auto& channel : looped)
        for (size_t i = 0; i < channel.size(); ++i) channel[i] *= i < at(kLength / 2.0) ? 1.0f : 3.0f; // begins again halfway
    for (const double ratio : {1.25, 0.8}) {
        const Sound out = stretched(looped, ratio);
        const float last = std::abs(out[0].back());
        std::cout << "  the loop's last sample: " << last << std::endl;
        check(last < 0.02f, "a loop that ends on zero still does (" + std::to_string(ratio).substr(0, 4) + ")");
    }

    Sound oneSided = drums;
    std::fill(oneSided[0].begin(), oneSided[0].end(), 0.0f);
    const Sound right = stretched(oneSided, 1.25);
    check(energy(right[0], 0, static_cast<long>(right[0].size())) < 1e-6 && right[1].size() == right[0].size() &&
              energy(right[1], 0, static_cast<long>(right[1].size())) > 0.5 * energy(drums[0], 0, static_cast<long>(drums[0].size())),
          "a sound on one side only stays on that side");

    const Sound quiet = stretched(silence(1.0), 1.5);
    check(quiet.size() == 2 && energy(quiet[0], 0, static_cast<long>(quiet[0].size())) < 1e-9, "silence stays silent");
    Sound broken = note;
    broken[0][20000] = std::nanf("");
    const Sound mended = stretched(broken, 1.25);
    check(mended.size() == 2 && std::all_of(mended[0].begin(), mended[0].end(), [](float v) { return std::isfinite(v); }),
          "a broken sample in a recording does not come out as one");
    const Sound sameLength = stretched(broken, 1.0);
    check(sameLength.size() == 2 && sameLength[0][20000] == 0.0f && sameLength[0][20001] == note[0][20001],
          "nor when the length stays the same");
    Sound infinite = drums;
    infinite[0][at(0.3)] = std::numeric_limits<float>::infinity();
    const Sound hits = stretched(infinite, 1.25), clean = stretched(drums, 1.25);
    double apart = 0.0;
    for (size_t i = 0; i < hits[1].size(); ++i) apart = std::max(apart, static_cast<double>(std::abs(hits[1][i] - clean[1][i])));
    std::cout << "  one infinite sample moves the other side by " << apart << std::endl;
    const auto finite = [](const std::vector<float>& side) { return std::all_of(side.begin(), side.end(), [](float v) { return std::isfinite(v); }); };
    check(finite(hits[0]) && finite(hits[1]), "an infinite sample does not come out as one");
    check(apart < 0.05, "and the hits around it are still found");
    for (const size_t frames : {size_t{1}, size_t{10}, size_t{300}, size_t{3000}}) {
        const Sound tiny(1, std::vector<float>(frames, 0.1f));
        const Sound out = stretchKeepingPitch(tiny, frames * 2, kRate);
        check(out.empty() || out[0].size() == frames * 2, "a very short sound is stretched or refused (" + std::to_string(frames) + ")");
    }
    check(stretchKeepingPitch({}, 100, kRate).empty() && stretchKeepingPitch(note, 0, kRate).empty(), "nothing in, nothing out");
    std::atomic<bool> stop{true};
    check(stretchKeepingPitch(note, at(3.0), kRate, &stop).empty(), "it gives up when it is told to");
    check(stretchKeepingPitch(note, note[0].size(), kRate, &stop).empty(), "also with nothing to stretch");
    stopsInTheMiddle();

    std::cout << (g_failures ? "FAILED" : "TimeStretchTest: all checks passed") << std::endl;
    return g_failures ? 1 : 0;
}

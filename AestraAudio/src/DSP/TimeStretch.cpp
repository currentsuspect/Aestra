// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "DSP/TimeStretch.h"

#include "signalsmith-linear/fft.h"
#include "signalsmith-stretch/signalsmith-stretch.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>

namespace Aestra {
namespace Audio {

namespace {
using Channel = std::vector<float>;
using Sound = std::vector<Channel>;

constexpr double kPi = 3.14159265358979323846;
constexpr long kSeed = 0x5eed; // fixed: the same project must export the same audio

// Taking the sound apart.
constexpr double kSplitWindow = 0.04;   // seconds, rounded up to a power of two
constexpr double kSplitAcrossTime = 0.2; // what rings is steady for this long
constexpr double kSplitAcrossHz = 500.0; // a hit is this wide
// Finding the hits.
constexpr double kEnvelopeStep = 0.0015;
constexpr float kOnsetRiseDb = 9.0f;
constexpr double kOnsetGap = 0.03;
constexpr double kBeforeOnset = 0.003; // a piece begins this long before its hit, so the hit itself is never faded
// Laying the hits out again.
constexpr double kHitHead = 0.09; // copied as it was
constexpr double kGrain = 0.012;
constexpr double kGrainSearch = 0.004;
constexpr double kSameHit = 0.015;
constexpr double kHitFade = 0.003;
// Stretching what rings.
constexpr double kToneBlock = 0.12, kShortestBlock = 0.03;
constexpr double kShortestTone = 0.10;
constexpr double kToneHead = 0.03, kToneHeadFade = 0.015;
constexpr double kJoinSearch = 0.0065; // half a period of the lowest notes, so their waves can be laid on top of each other
constexpr double kLoopEnd = 0.01; // the last moments are the recording too, so a loop still meets its own beginning
constexpr double kToneFadeIn = 0.003, kToneFadeOut = 0.025; // in before the hit is there: a slower one softens it

long samples(double seconds, double rate) { return std::max(1L, static_cast<long>(seconds * rate)); }

// The middle one of a moving window of values. Kept in order all the time: one value in and one out is a short shuffle, where
// finding each median from nothing took a third of the whole stretch.
class MovingMedian {
public:
    void clear() { m_sorted.clear(); }
    void add(float value) { m_sorted.insert(std::upper_bound(m_sorted.begin(), m_sorted.end(), value), value); }
    void remove(float value) { m_sorted.erase(std::lower_bound(m_sorted.begin(), m_sorted.end(), value)); }
    float middle() const { return m_sorted[m_sorted.size() / 2]; }

private:
    Channel m_sorted;
};

bool stopped(const std::atomic<bool>* stop) { return stop && stop->load(std::memory_order_relaxed); }

// What rings: bins that stay as loud over time, against bins that are loud together at one moment (Fitzgerald's median
// filter). What is left when it is subtracted from the recording is the hits, so nothing is lost between the two.
// Works through a ring of frames: a whole song's spectrogram would be hundreds of megabytes.
Sound ringingPart(const Sound& in, double rate, const std::atomic<bool>* stop) {
    size_t size = 64;
    while (static_cast<double>(size) < rate * kSplitWindow) size <<= 1;
    const size_t hop = size / 4, bins = size / 2, channels = in.size();
    const long length = static_cast<long>(in[0].size());
    const long frames = length / static_cast<long>(hop) + 5;
    const long aroundTime = std::max(3, static_cast<int>(kSplitAcrossTime * rate / static_cast<double>(hop))) / 2;
    const long aroundHz = std::max(3, static_cast<int>(kSplitAcrossHz * static_cast<double>(size) / rate)) / 2;
    const size_t ring = static_cast<size_t>(2 * aroundTime + 1);

    Channel window(size);
    for (size_t i = 0; i < size; ++i)
        window[i] = static_cast<float>(std::sqrt(0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(size))));

    signalsmith::linear::RealFFT<float> fft(size);
    std::vector<std::vector<std::complex<float>>> spectra(ring * channels, std::vector<std::complex<float>>(bins));
    std::vector<Channel> loudness(ring, Channel(bins));
    Channel time(size), mask(bins);
    std::vector<MovingMedian> steadyAt(bins);
    MovingMedian suddenAt;
    std::vector<std::complex<float>> masked(bins);
    Sound out(channels, Channel(static_cast<size_t>(length), 0.0f));
    const auto startOf = [&](long frame) { return frame * static_cast<long>(hop) - static_cast<long>(size - hop); };

    long analysed = 0;
    for (long frame = 0; frame < frames && !stopped(stop); ++frame) {
        for (; analysed < std::min(frames, frame + aroundTime + 1); ++analysed) {
            const size_t slot = static_cast<size_t>(analysed) % ring;
            if (analysed >= static_cast<long>(ring))
                for (size_t b = 0; b < bins; ++b) steadyAt[b].remove(loudness[slot][b]);
            std::fill(loudness[slot].begin(), loudness[slot].end(), 0.0f);
            for (size_t c = 0; c < channels; ++c) {
                for (size_t i = 0; i < size; ++i) {
                    const long at = startOf(analysed) + static_cast<long>(i);
                    time[i] = at >= 0 && at < length ? in[c][static_cast<size_t>(at)] * window[i] : 0.0f;
                }
                auto& spectrum = spectra[slot * channels + c];
                fft.fft(time.data(), spectrum.data());
                for (size_t b = 0; b < bins; ++b) loudness[slot][b] += std::sqrt(std::norm(spectrum[b]));
            }
            for (size_t b = 0; b < bins; ++b) {
                float& loud = loudness[slot][b];
                if (!std::isfinite(loud)) loud = 0.0f; // a broken sample in the recording: it has no place in an order
                steadyAt[b].add(loud);
            }
        }
        const size_t slot = static_cast<size_t>(frame) % ring;
        const Channel& now = loudness[slot];
        // Near the end nothing new comes in, and what is too old still has to go.
        if (frame + aroundTime >= frames && frame > aroundTime)
            for (size_t b = 0; b < bins; ++b) steadyAt[b].remove(loudness[static_cast<size_t>(frame - aroundTime - 1) % ring][b]);
        suddenAt.clear();
        const long top = static_cast<long>(bins);
        for (long b = 0; b < std::min(top, aroundHz); ++b) suddenAt.add(now[static_cast<size_t>(b)]);
        for (long b = 0; b < top; ++b) {
            if (b + aroundHz < top) suddenAt.add(now[static_cast<size_t>(b + aroundHz)]);
            if (b > aroundHz) suddenAt.remove(now[static_cast<size_t>(b - aroundHz - 1)]);
            const float steady = steadyAt[static_cast<size_t>(b)].middle(), sudden = suddenAt.middle();
            mask[static_cast<size_t>(b)] = steady * steady / (steady * steady + sudden * sudden + 1.0e-20f);
        }
        const float scale = 0.5f / static_cast<float>(size);
        for (size_t c = 0; c < channels; ++c) {
            const auto& spectrum = spectra[slot * channels + c];
            for (size_t b = 0; b < bins; ++b) masked[b] = spectrum[b] * mask[b];
            fft.ifft(masked.data(), time.data());
            for (size_t i = 0; i < size; ++i) {
                const long at = startOf(frame) + static_cast<long>(i);
                if (at >= 0 && at < length) out[c][static_cast<size_t>(at)] += time[i] * window[i] * scale;
            }
        }
    }
    return out;
}

// Where something starts: a rise in level against the few milliseconds before it.
std::vector<long> onsetsIn(const Sound& in, double rate) {
    const size_t step = static_cast<size_t>(samples(kEnvelopeStep, rate));
    const size_t count = in[0].size() / step;
    Channel level(count), rise(count, 0.0f);
    float loudest = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        double sum = 0.0;
        for (const Channel& channel : in)
            for (size_t k = i * step; k < (i + 1) * step; ++k) sum += static_cast<double>(channel[k]) * channel[k];
        level[i] = static_cast<float>(std::sqrt(sum / static_cast<double>(step * in.size())));
        loudest = std::max(loudest, level[i]);
    }
    const float floor = loudest * 0.01f;
    for (size_t i = 0; i < count; ++i) {
        float before = 0.0f;
        int heard = 0;
        for (size_t back = 2; back <= 8 && back <= i; ++back, ++heard) before += level[i - back];
        if (heard > 0) before /= static_cast<float>(heard);
        const float now = i + 1 < count ? std::max(level[i], level[i + 1]) : level[i];
        if (now > floor * 2.0f) rise[i] = 20.0f * std::log10((now + floor) / (before + floor));
    }
    std::vector<long> onsets;
    const long gap = static_cast<long>(kOnsetGap / kEnvelopeStep), end = static_cast<long>(count);
    for (long i = 0; i < end; ++i) {
        const float mine = rise[static_cast<size_t>(i)];
        if (mine < kOnsetRiseDb) continue;
        bool strongest = true;
        for (long other = std::max(0L, i - gap); other <= std::min(end - 1, i + gap) && strongest; ++other) {
            const float theirs = rise[static_cast<size_t>(other)];
            strongest = theirs < mine || (theirs == mine && other >= i);
        }
        if (strongest) onsets.push_back(i * static_cast<long>(step));
    }
    return onsets;
}

// Where the piece that begins at @p start goes. Its hit is what has to land right, not the moment before it that comes along.
long newPlaceOf(long start, long length, long outLength, double rate) {
    if (start <= 0) return 0;
    if (start >= length) return outLength;
    const long before = samples(kBeforeOnset, rate);
    const double ratio = static_cast<double>(outLength) / static_cast<double>(length);
    return std::clamp(std::lround(static_cast<double>(start + before) * ratio) - before, 0L, outLength);
}

// The hits: each one copied and moved to its new time. What follows it is filled in with short grains, each picked to carry on
// from the one before, so a snare's tail gets longer without a second attack in it.
void addHits(const Sound& in, const std::vector<long>& strong, Sound& out, double rate, const std::atomic<bool>* stop) {
    const long length = static_cast<long>(in[0].size()), outLength = static_cast<long>(out[0].size());
    std::vector<long> starts{0};
    for (long onset : onsetsIn(in, rate)) {
        // The same hit, found in the whole recording a moment earlier or later: both halves of it have to move together, or
        // they no longer add up to the hit that was recorded.
        const auto next = std::lower_bound(strong.begin(), strong.end(), onset - samples(kSameHit, rate));
        if (next != strong.end() && *next <= onset + samples(kSameHit, rate)) onset = *next;
        const long start = std::max(0L, onset - samples(kBeforeOnset, rate));
        if (start > starts.back() + samples(0.01, rate)) starts.push_back(start);
    }
    starts.push_back(length);

    Channel mono(static_cast<size_t>(length), 0.0f); // the grains are matched on every channel together
    for (const Channel& channel : in)
        for (size_t i = 0; i < channel.size(); ++i) mono[i] += channel[i];

    const long half = std::max(4L, static_cast<long>(rate * kGrain) / 2), grain = half * 2;
    const long fade = samples(kHitFade, rate), search = samples(kGrainSearch, rate);
    Channel window(static_cast<size_t>(grain));
    for (long i = 0; i < grain; ++i)
        window[static_cast<size_t>(i)] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * kPi * (static_cast<double>(i) + 0.5) / static_cast<double>(grain)));
    const auto monoAt = [&](long i) { return i >= 0 && i < length ? mono[static_cast<size_t>(i)] : 0.0f; };

    for (size_t s = 0; s + 1 < starts.size() && !stopped(stop); ++s) {
        const long from = starts[s], to = starts[s + 1];
        const long outFrom = newPlaceOf(from, length, outLength, rate);
        const long outCount = newPlaceOf(to, length, outLength, rate) - outFrom;
        if (outCount <= 0) continue;
        const double had = static_cast<double>(to - from), wanted = static_cast<double>(outCount);
        const double head = std::min({rate * kHitHead, had * 0.75, wanted * 0.75});
        const double pace = (had - head) / std::max(1.0, wanted - head);
        const bool first = s == 0, last = s + 2 == starts.size();
        const long made = outCount + (last ? 0 : fade);
        Sound piece(in.size(), Channel(static_cast<size_t>(made), 0.0f));
        long previous = 0;
        for (long at = -half; at < made && !stopped(stop); at += half) {
            const double centre = static_cast<double>(at + half);
            long pick = from + std::lround(centre <= head ? centre : head + (centre - head) * pace) - half;
            pick = std::max(std::min(pick, to - grain), from - half);
            if (last && at > -half && at + grain >= made) {
                pick = std::max(from - half, to - (made - at)); // ends as the recording ends
            } else if (at > -half && centre > head) {
                const long carryOn = previous + half;
                long best = pick;
                double bestMatch = -1.0e9;
                for (long d = -search; d <= search; d += 2) {
                    const long candidate = pick + d;
                    if (candidate + grain > to || candidate < from - half) continue;
                    double match = 0.0, energy = 1.0e-9;
                    for (long k = 0; k < half; k += 2) {
                        const double b = monoAt(candidate + k);
                        match += monoAt(carryOn + k) * b;
                        energy += b * b;
                    }
                    match /= std::sqrt(energy);
                    if (match > bestMatch) {
                        bestMatch = match;
                        best = candidate;
                    }
                }
                pick = best;
            }
            for (size_t c = 0; c < in.size(); ++c)
                for (long k = std::max({0L, -at, from - pick}); k < std::min({grain, made - at, length - pick}); ++k)
                    piece[c][static_cast<size_t>(at + k)] += window[static_cast<size_t>(k)] * in[c][static_cast<size_t>(pick + k)];
            previous = pick;
        }
        for (size_t c = 0; c < in.size(); ++c)
            for (long k = 0; k < std::min(made, outLength - outFrom); ++k) {
                float gain = 1.0f;
                if (!first && k < fade) gain = static_cast<float>(k) / static_cast<float>(fade);
                if (k >= outCount) gain *= 1.0f - static_cast<float>(k - outCount) / static_cast<float>(fade);
                out[c][static_cast<size_t>(outFrom + k)] += gain * piece[c][static_cast<size_t>(k)];
            }
    }
}

// The library stretches a whole piece in one call, seconds for a long one. It asks for its input block by block, which is
// where it can be stopped.
struct Stopped {};
struct WatchedInput {
    const Sound& sound;
    const std::atomic<bool>* stop;
    const Channel& operator[](int channel) const {
        if (stopped(stop)) throw Stopped{};
        return sound[static_cast<size_t>(channel)];
    }
};

// One steady stretch of tone. False when there is too little of it for the window, or when stopped.
bool stretchTone(const Sound& in, Sound& out, double rate, double blockSeconds, const std::atomic<bool>* stop) {
    if (in[0].size() > INT32_MAX || out[0].size() > INT32_MAX) return false;
    signalsmith::stretch::SignalsmithStretch<float> stretcher(kSeed);
    const int block = std::max(64, static_cast<int>(rate * blockSeconds));
    stretcher.configure(static_cast<int>(in.size()), block, block / 4);
    try {
        return stretcher.exact(WatchedInput{in, stop}, static_cast<int>(in[0].size()), out, static_cast<int>(out[0].size()));
    } catch (const Stopped&) {
        return false;
    }
}

// Going from the recording to the stretched sound, or back: how alike the two are over the join. Two waves that do not line
// up cancel a little halfway through, and the note would dip there.
struct Join {
    double alike = 1.0;
    // What to multiply the mix by, so that it is as loud as the two it is made of. @p recorded: the recording's share.
    float level(float recorded) const {
        const double a = recorded, b = 1.0 - a;
        return static_cast<float>(1.0 / std::sqrt(std::max(0.12, a * a + b * b + 2.0 * a * b * alike)));
    }
};

Join compare(const Sound& recording, long from, const Sound& stretched, long at, long count) {
    double both = 0.0, one = 1.0e-12, other = 1.0e-12;
    for (size_t c = 0; c < recording.size(); ++c)
        for (long i = 0; i < count; ++i) {
            const long k = from + i, m = at + i;
            if (k < 0 || m < 0 || k >= static_cast<long>(recording[c].size()) || m >= static_cast<long>(stretched[c].size())) continue;
            const double a = recording[c][static_cast<size_t>(k)], b = stretched[c][static_cast<size_t>(m)];
            both += a * b, one += a * a, other += b * b;
        }
    return {both / std::sqrt(one * other)};
}

// What rings, begun again at every strong start in the recording: a long window would otherwise spread each new chord back
// over the one before it.
bool addRinging(const Sound& in, const std::vector<long>& onsets, Sound& out, double rate, const std::atomic<bool>* stop) {
    const long length = static_cast<long>(in[0].size()), outLength = static_cast<long>(out[0].size());
    const long shortest = samples(kShortestTone, rate);
    std::vector<long> starts{0};
    for (const long onset : onsets) {
        const long start = std::max(0L, onset - samples(kBeforeOnset, rate));
        if (start >= starts.back() + shortest && start + shortest < length) starts.push_back(start);
    }
    starts.push_back(length);

    for (size_t s = 0; s + 1 < starts.size() && !stopped(stop); ++s) {
        const long from = starts[s], had = starts[s + 1] - from;
        const bool first = s == 0, last = s + 2 == starts.size();
        const long outFrom = newPlaceOf(from, length, outLength, rate), outTo = newPlaceOf(starts[s + 1], length, outLength, rate);
        const long room = std::max(1L, outTo - outFrom);
        const long fadeIn = std::min(samples(kToneFadeIn, rate), room), fadeOut = std::min(samples(kToneFadeOut, rate), room);
        const long made = outTo - outFrom + (last ? 0 : fadeOut);
        if (made <= 0) continue;
        // The piece goes on a little under the next one. What it goes on with is its own end mirrored, never the next start.
        const long head = std::min(samples(kToneHead, rate), had / 2), headFade = samples(kToneHeadFade, rate), end = samples(kLoopEnd, rate);
        const bool endsRecorded = last && had > head + 2 * headFade + end;
        // Room to slide the stretched sound under the recording. A short last piece has none: it must end where it ends.
        const long slide = last && !endsRecorded ? 0 : std::min(samples(kJoinSearch, rate), head);
        const long stretchedTo = made + slide;
        const long needed = std::max(1L, std::lround(static_cast<double>(stretchedTo) * static_cast<double>(had) / static_cast<double>(room)));
        Sound piece(in.size(), Channel(static_cast<size_t>(needed))), longer(in.size(), Channel(static_cast<size_t>(stretchedTo)));
        for (size_t c = 0; c < in.size(); ++c)
            for (long i = 0; i < needed; ++i) {
                const long turn = i % (2 * had), k = turn < had ? turn : 2 * had - 1 - turn;
                piece[c][static_cast<size_t>(i)] = in[c][static_cast<size_t>(from + k)];
            }
        const double seconds = static_cast<double>(had) / rate;
        if (!stretchTone(piece, longer, rate, std::min(kToneBlock, std::max(kShortestBlock, seconds * 0.5)), stop) &&
            !stretchTone(piece, longer, rate, kShortestBlock * 0.25, stop))
            return false;

        // Where the stretched sound lies best under the recording it takes over from.
        long shift = 0;
        Join start = compare(in, from + head, longer, head, headFade);
        for (long by = -slide; by <= slide; ++by) {
            const Join here = compare(in, from + head, longer, head + by, headFade);
            if (here.alike > start.alike + 1.0e-6) start = here, shift = by;
        }
        const Join finish = endsRecorded ? compare(in, length - end - headFade, longer, made - end - headFade + shift, headFade) : Join{};
        for (size_t c = 0; c < in.size(); ++c)
            for (long i = 0; i < std::min(made, outLength - outFrom); ++i) {
                float value = longer[c][static_cast<size_t>(std::clamp(i + shift, 0L, stretchedTo - 1))];
                if (i < head + headFade && from + i < length) {
                    const float recorded = i < head ? 1.0f : 1.0f - static_cast<float>(i - head) / static_cast<float>(headFade);
                    value = (value + recorded * (in[c][static_cast<size_t>(from + i)] - value)) * start.level(recorded);
                }
                const long left = made - 1 - i;
                if (endsRecorded && left < end + headFade) {
                    const float recorded = left < end ? 1.0f : 1.0f - static_cast<float>(left - end) / static_cast<float>(headFade);
                    value = (value + recorded * (in[c][static_cast<size_t>(length - 1 - left)] - value)) * finish.level(recorded);
                }
                double gain = 1.0;
                if (!first && i < fadeIn) gain = std::sin(kPi / 2.0 * (static_cast<double>(i) + 0.5) / static_cast<double>(fadeIn));
                if (!last && i >= made - fadeOut)
                    gain *= std::cos(kPi / 2.0 * (static_cast<double>(i - (made - fadeOut)) + 0.5) / static_cast<double>(fadeOut));
                out[c][static_cast<size_t>(outFrom + i)] += static_cast<float>(gain) * value;
            }
    }
    return true;
}
} // namespace

std::vector<std::vector<float>> stretchKeepingPitch(const std::vector<std::vector<float>>& recording, std::size_t outFrames,
                                                    double sampleRate, const std::atomic<bool>* stop) {
    if (recording.empty() || recording[0].empty() || outFrames == 0 || !(sampleRate > 0.0) || stopped(stop)) return {};
    bool broken = false;
    for (const Channel& channel : recording) {
        if (channel.size() != recording[0].size()) return {};
        broken = broken || !std::all_of(channel.begin(), channel.end(), [](float v) { return std::isfinite(v); });
    }
    // One broken sample would reach everything measured around it, so it is silenced first. Copied only when there is one.
    Sound cleaned;
    if (broken) {
        cleaned = recording;
        for (Channel& channel : cleaned)
            for (float& value : channel)
                if (!std::isfinite(value)) value = 0.0f;
    }
    const Sound& in = broken ? cleaned : recording;
    if (outFrames == in[0].size()) return in;

    Sound out(in.size(), Channel(outFrames, 0.0f));
    Sound tone = ringingPart(in, sampleRate, stop);
    const std::vector<long> onsets = onsetsIn(in, sampleRate);
    if (!addRinging(tone, onsets, out, sampleRate, stop)) return {};
    for (size_t c = 0; c < in.size(); ++c) // the rest of the recording, in the same memory
        for (size_t i = 0; i < in[c].size(); ++i) tone[c][i] = in[c][i] - tone[c][i];
    addHits(tone, onsets, out, sampleRate, stop);
    if (stopped(stop)) return {};
    for (Channel& channel : out)
        for (float& value : channel)
            if (!std::isfinite(value)) value = 0.0f;
    return out;
}

} // namespace Audio
} // namespace Aestra

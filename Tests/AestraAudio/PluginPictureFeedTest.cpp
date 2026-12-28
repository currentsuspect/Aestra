// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PluginPictureFeedTest — what an open plugin editor is given to draw is the sound that really went in and came out.
//
// The chain processes in place, so the input must be taken before process() writes over it. A closed editor must
// cost nothing and hold nothing. A read the audio thread may have run over must be refused, never returned torn.

#include "Plugin/AestraFilter.h"
#include "Plugin/AestraVerb.h"
#include "Plugin/EffectChain.h"
#include "Plugin/PluginPictureFeed.h"

#include <atomic>
#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace Aestra::Audio;
using Feed = PluginPictureFeed;

namespace {

int g_failures = 0;

void check(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << "\n";
    if (!ok) ++g_failures;
}

// A block whose left is its frame number and right the negative of it, starting at @p first.
struct Block {
    std::vector<float> left, right;
    float* lanes[2];
    Block(uint64_t first, uint32_t frames) : left(frames), right(frames), lanes{left.data(), right.data()} {
        for (uint32_t i = 0; i < frames; ++i) {
            left[i] = static_cast<float>(first + i);
            right[i] = -left[i];
        }
    }
};

void push(Feed& feed, uint64_t first, uint32_t frames) {
    Block in(first, frames), out(first + 100000, frames);
    if (feed.captureInput(in.lanes, 2, frames)) feed.captureOutput(out.lanes, 2, frames);
}

void testOnlyWhileOpen() {
    Feed feed;
    push(feed, 0, 256);
    check(feed.position() == 0, "nothing is captured with no editor open");
    feed.open();
    push(feed, 0, 256);
    check(feed.position() == 256, "an open editor gets the block");
    feed.open(); // a second editor on the same plugin
    feed.close();
    push(feed, 256, 256);
    check(feed.position() == 512, "closing one of two editors keeps the feed running");
    feed.close();
    push(feed, 512, 256);
    check(feed.position() == 512, "closing the last one stops it");
}

void testLanesAndOrderAcrossTheWrap() {
    Feed feed;
    feed.open();
    uint64_t at = 0;
    while (at < Feed::kFrames * 3ull + 300) {
        push(feed, at, 700);
        at += 700;
    }
    std::vector<float> lane(5000);
    bool ordered = true;
    const float base[] = {0.0f, 0.0f, 100000.0f, 100000.0f}, sign[] = {1.0f, -1.0f, 1.0f, -1.0f};
    for (uint32_t l = 0; l < Feed::kLanes; ++l) {
        if (!feed.read(static_cast<Feed::Lane>(l), at, 5000, lane.data())) ordered = false;
        for (uint32_t i = 0; i < 5000; ++i)
            if (lane[i] != sign[l] * (base[l] + static_cast<float>(at - 5000 + i))) ordered = false;
    }
    check(ordered, "the newest frames come back in order, each side in its own lane, across the wrap");
    check(!feed.read(Feed::InLeft, at + 1, 10, lane.data()), "a read past the newest frame is refused");
    check(!feed.read(Feed::InLeft, at - Feed::kFrames, 10, lane.data()), "a read of frames already replaced is refused");
}

void testLongBlockKeepsItsEnd() {
    Feed feed;
    feed.open();
    push(feed, 0, Feed::kMaxCapture + 1000);
    float last = 0.0f;
    check(feed.position() == Feed::kMaxCapture && feed.read(Feed::InLeft, feed.position(), 1, &last) &&
              last == static_cast<float>(Feed::kMaxCapture + 999),
          "a block longer than the feed takes at once keeps its newest frames");
}

// The real path: a filter that removes almost everything, processed in place by the chain and by its snapshot.
void testTheChainCapturesBothSides() {
    auto filter = std::make_shared<Plugins::AestraFilter>();
    filter->initialize(48000.0, 512);
    filter->activate();
    EffectChain chain;
    chain.prepare(48000.0, 512);
    chain.insertPlugin(0, filter);
    filter->setParameter(Plugins::AestraFilter::kCutoff, 0.0f);
    Feed* feed = filter->pictureFeed();
    check(feed != nullptr, "a built-in plugin has a feed");
    if (!feed) return;
    feed->open();
    double phase = 0.0;
    std::vector<float> l(512), r(512), sent;
    for (int b = 0; b < 40; ++b) {
        for (int i = 0; i < 512; ++i, phase += 6.283185307 * 5000.0 / 48000.0)
            l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] = 0.5f * static_cast<float>(std::sin(phase));
        sent = l;
        float* io[2] = {l.data(), r.data()};
        chain.process(io, 2, 512);
    }
    std::vector<float> in(512), out(512);
    const bool held = feed->read(Feed::InLeft, feed->position(), 512, in.data()) &&
                      feed->read(Feed::OutLeft, feed->position(), 512, out.data());
    check(held && in == sent, "the input is what arrived, not what the plugin wrote over it");
    float loudest = 0.0f;
    for (float v : out) loudest = std::max(loudest, std::abs(v));
    check(held && out == l && loudest < 0.05f, "the output is what the plugin made");
    feed->close();
}

// One thread writes blocks while another reads. Every accepted read must be a run of consecutive frames.
void testReadsAreNeverTorn() {
    Feed feed;
    feed.open();
    std::atomic<bool> done{false};
    std::thread audio([&] {
        // Frame numbers stay exact in a float up to 2^24.
        for (uint64_t at = 0; at + 512 < (1ull << 23); at += 512) push(feed, at, 512);
        done.store(true);
    });
    std::vector<float> lane(4096);
    uint64_t accepted = 0, torn = 0;
    while (!done.load()) {
        const uint64_t end = feed.position();
        if (!feed.read(Feed::InLeft, end, 4096, lane.data())) continue;
        ++accepted;
        for (uint32_t i = 0; i < 4096; ++i)
            if (lane[i] != static_cast<float>(end - 4096 + i)) {
                ++torn;
                break;
            }
    }
    audio.join();
    check(accepted > 0 && torn == 0, "no accepted read is torn (" + std::to_string(accepted) + " reads)");
}

} // namespace

int main() {
    testOnlyWhileOpen();
    testLanesAndOrderAcrossTheWrap();
    testLongBlockKeepsItsEnd();
    testTheChainCapturesBothSides();
    testReadsAreNeverTorn();
    if (g_failures) std::cout << g_failures << " check(s) failed\n";
    return g_failures ? 1 : 0;
}

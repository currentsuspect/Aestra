// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// SandboxAudioThreadTest — an audio block is answered while the helper's main thread is busy with its window.
//
// Measured on the real RF-16VU: with its editor open and the machine busy, 19% of blocks missed their 5.8 ms deadline
// (2.7% on an idle machine), against 0.7% / 0.4% with the editor closed. The helper ran the editor's drawing and the audio
// on one thread, so a repaint delayed the next block, and a late block plays dry, which for a compressor is a click.
// TESTPAINT <ms> keeps the helper's main thread busy after its reply, as a repaint would; the block sent right after
// must come back long before the paint ends.

#include "Plugin/OutOfProcessPluginInstance.h"
#include "Plugin/PluginFactory.h"
#include "Plugin/PluginHostTestHooks.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/thread_policy.h>
#include <pthread.h>
#endif

using namespace Aestra::Audio;

namespace {
int g_failures = 0;

void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << std::endl;
    if (!condition) {
        ++g_failures;
    }
}

PluginInfo echoInfo() {
    PluginInfo info;
    info.id = "__aestra_test_echo__";
    info.name = info.id;
    info.vendor = "Aestra Test";
    info.version = "1";
    info.category = "Effect";
    info.format = PluginFormat::VST3;
    info.type = PluginType::Effect;
    info.path = "/tmp/aestra-test-plugin.vst3";
    info.numAudioInputs = 2;
    info.numAudioOutputs = 2;
    return info;
}

std::string blockCommand(uint32_t frames) {
    std::vector<float> samples(static_cast<size_t>(frames) * 2, 0.25f);
    static const char* digits = "0123456789ABCDEF";
    std::string hex;
    const auto* bytes = reinterpret_cast<const unsigned char*>(samples.data());
    for (size_t i = 0; i < samples.size() * sizeof(float); ++i) {
        hex.push_back(digits[bytes[i] >> 4]);
        hex.push_back(digits[bytes[i] & 15]);
    }
    return "PROCESS 2 " + std::to_string(frames) + " " + hex;
}

double timedMs(OutOfProcessPluginInstance& instance, const std::string& command, std::string& reply) {
    const auto start = std::chrono::steady_clock::now();
    reply = instance.sendRawCommandForTest(command);
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !std::filesystem::exists(argv[1])) {
        std::cout << "AestraPluginHost not given or not found; skipping.\n";
        return 77;
    }
    OutOfProcessPluginFactory factory(argv[1]);
    PluginInstancePtr created;
    factory.createPluginAsync(echoInfo(), [&](PluginInstancePtr instance) { created = std::move(instance); });
    if (!created || !created->initialize(48000.0, 256)) {
        std::cerr << "could not start the echo plugin\n";
        return 1;
    }
    created->activate();
    auto& instance = *static_cast<OutOfProcessPluginInstance*>(created.get());
    const std::string block = blockCommand(64);
    std::string reply;

    // Premise: with nothing else going on, a block comes straight back.
    const double idleMs = timedMs(instance, block, reply);
    check(reply.rfind("OK", 0) == 0, "premise: an idle helper answers a block");
    check(idleMs < 200.0, "premise: and does it quickly");

    // The case: the helper's main thread is busy for 600 ms right after it replies. The block must land inside that window:
    // a PING sent straight after it is answered only by the main thread, so a PING that is held back proves the main thread
    // was still busy when the block came back. If this process stalled past the window, the overlap is not proven: try again,
    // and fail rather than pass if it never overlaps.
    bool overlapped = false;
    double busyMs = 0.0, pingMs = 0.0;
    for (int attempt = 0; attempt < 3 && !overlapped; ++attempt) {
        if (instance.sendRawCommandForTest("TESTPAINT 600") != "OK") break;
        busyMs = timedMs(instance, block, reply);
        std::string pong;
        pingMs = timedMs(instance, "PING", pong); // waits for the rest of the busy period
        overlapped = reply.rfind("OK", 0) == 0 && pingMs > 100.0;
    }
    check(overlapped, "the block was sent while the main thread was busy (a PING after it waited " + std::to_string(pingMs) + " ms)");
    check(reply.rfind("OK", 0) == 0, "a block sent while the main thread is busy is still answered");
    check(busyMs < 200.0, "and long before the busy period ends (took " + std::to_string(busyMs) + " ms)");

    // Afterwards everything is back to normal, in order (the PING above already waited out the busy period).
    check(instance.sendRawCommandForTest("PING").rfind("OK", 0) == 0, "an ordinary command works after the busy period");
    check(timedMs(instance, block, reply) < 200.0 && reply.rfind("OK", 0) == 0, "and so does the next block");

    // PROBE (not for merge): how fast is each path on this machine?
    {
        const auto stats = [](const char* what, std::vector<double> v) {
            std::sort(v.begin(), v.end());
            std::cout << "PROBE " << what << ": n=" << v.size() << " median " << v[v.size() / 2] << " ms, p90 "
                      << v[v.size() * 9 / 10] << " ms, max " << v.back() << " ms" << std::endl;
        };
        std::vector<double> ping, blocks, beside;
        std::string r;
        for (int i = 0; i < 200; ++i) ping.push_back(timedMs(instance, "PING", r));
        for (int i = 0; i < 200; ++i) blocks.push_back(timedMs(instance, block, r));
        for (int i = 0; i < 50; ++i) {
            const auto s0 = std::chrono::steady_clock::now();
            (void)instance.sendBesideAudioForTest("PING");
            beside.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s0).count());
        }
        stats("PING (main thread)", ping);
        stats("PROCESS 64 raw (pipe thread)", blocks);
        stats("PING beside audio (LATER+RESULT)", beside);
        const auto play = [&](const char* what, bool knobs, bool rt, const auto& open) {
            std::atomic<bool> done{false};
            const uint64_t before = instance.helperBlockCount(), dry0 = instance.dryBlockCount(), unsent0 = instance.unsentBlockCount();
            std::thread ui([&] { open(); done = true; });
            uint64_t sent = 0;
            std::vector<double> late;
            std::thread audio([&] {
#ifdef __APPLE__
                if (rt) {
                    mach_timebase_info_data_t tb{};
                    mach_timebase_info(&tb);
                    const auto ticks = [&](double ms) { return static_cast<uint32_t>(ms * 1e6 * tb.denom / tb.numer); };
                    thread_time_constraint_policy_data_t policy{ticks(5.333), ticks(1.0), ticks(5.333), 1};
                    const kern_return_t kr = thread_policy_set(pthread_mach_thread_np(pthread_self()), THREAD_TIME_CONSTRAINT_POLICY,
                                      reinterpret_cast<thread_policy_t>(&policy), THREAD_TIME_CONSTRAINT_POLICY_COUNT);
                    if (kr != KERN_SUCCESS) std::cout << "PROBE time constraint refused " << kr << std::endl;
                }
#endif
                float buffer[4][256] = {};
                const float* in[2] = {buffer[0], buffer[1]};
                float* out[2] = {buffer[2], buffer[3]};
                auto next = std::chrono::steady_clock::now();
                for (; !done; ++sent) {
                    if (knobs) instance.setParameter(1, static_cast<float>(sent % 100) / 100.0f);
                    instance.process(in, out, 2, 2, 256);
                    next += std::chrono::microseconds(5333);
                    std::this_thread::sleep_until(next);
                    late.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - next).count());
                }
            });
            ui.join();
            audio.join();
            std::sort(late.begin(), late.end());
            std::cout << "PROBE " << what << (rt ? " [test thread RT]" : "") << ": came back " << instance.helperBlockCount() - before
                      << " of " << sent << ", dry " << instance.dryBlockCount() - dry0 << ", unsent "
                      << instance.unsentBlockCount() - unsent0 << ", wake late p50 " << late[late.size() / 2] << " p90 "
                      << late[late.size() * 9 / 10] << " max " << late.back() << " ms" << std::endl;
        };
        for (const bool rt : {false, true}) {
            play("idle, knobs", true, rt, [] { std::this_thread::sleep_for(std::chrono::milliseconds(600)); });
            play("idle, knobs", true, rt, [] { std::this_thread::sleep_for(std::chrono::milliseconds(600)); });
            play("beside TESTBUSY, knobs", true, rt, [&] { (void)instance.sendBesideAudioForTest("TESTBUSY 600"); });
            play("old way TESTBUSY, knobs", true, rt, [&] { (void)instance.sendRawCommandForTest("TESTBUSY 600"); });
        }
        check(false, "PROBE: always fails so ctest prints the output");
    }

    // Opening the plugin's window keeps the main thread busy too, and there the app itself waits for the answer. It used to
    // hold the pipe while it waited, so a playing plugin went silent for as long as its window took to open (half a second to
    // almost two, on real plugins). Real-time blocks go on arriving here, with a knob moving, as automation would.
    {
        const auto playedDuring = [&](const auto& open) {
            std::atomic<bool> done{false};
            const uint64_t before = instance.helperBlockCount();
            std::thread ui([&] {
                open();
                done = true;
            });
            float buffer[4][256] = {};
            const float* in[2] = {buffer[0], buffer[1]};
            float* out[2] = {buffer[2], buffer[3]};
            auto next = std::chrono::steady_clock::now();
            uint64_t sent = 0;
            for (; !done; ++sent) {
                instance.setParameter(1, static_cast<float>(sent % 100) / 100.0f);
                instance.process(in, out, 2, 2, 256);
                next += std::chrono::microseconds(5333);
#ifdef _WIN32
                // A sleep there lasts up to 15.6 ms, so blocks came three at a time; a sound card asks for them evenly.
                while (std::chrono::steady_clock::now() < next) std::this_thread::yield();
#else
                std::this_thread::sleep_until(next);
#endif
            }
            ui.join();
            return std::pair<uint64_t, uint64_t>{instance.helperBlockCount() - before, sent};
        };
        std::string answer;
        const auto [held, heldOf] = playedDuring([&] { instance.sendRawCommandForTest("TESTBUSY 600"); });
        const auto [played, of] = playedDuring([&] { answer = instance.sendBesideAudioForTest("TESTBUSY 600"); });
        std::cout << "blocks that came back: " << held << " of " << heldOf << " the old way, " << played << " of " << of << " now\n";
        check(heldOf > 60 && held * 4 < heldOf, "premise: a command that is waited for holds the blocks back");
        check(answer == "OK TESTBUSY", "the question's own answer still arrives (got \"" + answer + "\")");
        check(of > 60 && played * 10 > of * 8, "the plugin plays on while its window opens");
        check(instance.sendRawCommandForTest("PING").rfind("OK", 0) == 0 && !instance.isCrashed(), "and the conversation stays in step");
    }

    // A plugin that takes longer to restart than a block is given: the plugin is not taken for hung, the block is played late.
    // And the app's window, which reads knobs all the time, does not wait for it either.
    {
        instance.sendRawCommandForTest("LATER TESTHOLD 900"); // its answer is not waited for
        std::this_thread::sleep_for(std::chrono::milliseconds(50)); // the plugin is held, and what it played before is ready
        float buffer[4][256] = {};
        const float* in[2] = {buffer[0], buffer[1]};
        float* out[2] = {buffer[2], buffer[3]};
        instance.process(in, out, 2, 2, 256); // takes the last block from before: it is counted when it is taken
        const uint64_t before = instance.helperBlockCount();
        std::vector<double> asked; // how long the app waited for a knob's value, while the plugin was held
        uint64_t during = 0;
        const auto start = std::chrono::steady_clock::now();
        for (;;) {
            const auto from = std::chrono::steady_clock::now();
            if (from - start > std::chrono::milliseconds(1300)) break;
            instance.process(in, out, 2, 2, 256);
            const auto ask = std::chrono::steady_clock::now();
            (void)instance.getParameterApproximate(1);
            if (from - start < std::chrono::milliseconds(700)) {
                asked.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - ask).count());
                during = instance.helperBlockCount() - before;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        std::sort(asked.begin(), asked.end());
        const double typical = asked.empty() ? 1e9 : asked[asked.size() / 2];
        check(during == 0, "premise: no block gets through while the plugin restarts (" + std::to_string(during) + ")");
        check(!instance.isCrashed(), "a plugin that takes 900 ms to restart is not taken for crashed");
        check(instance.helperBlockCount() > before, "and plays on afterwards");
        check(typical < 60.0, "asking about a knob meanwhile takes about its 20 ms (" + std::to_string(typical) + " ms)");
    }

    if (g_failures > 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "sandbox audio thread passed\n";
    return 0;
}

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#ifdef AESTRA_ENABLE_TEST_HOOKS

// Test-only: the fake CLAP plugin the sandbox helper can be told to "load" (the #244 note-conversion tests). It lives in
// its own header so the helper's main file stays small; nothing here ships in a release build.

#include "ClapAbiMirror.h"
#include "Plugin/ClapNoteConversion.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

namespace AestraHelper {
// A fake CLAP plugin used by the #244 headless tests. It advertises a
// configurable note-input dialect and records every event actually delivered
// through process.in_events, so a test can drive the REAL ClapModule::process
// conversion boundary and assert exactly what dialect/payload the plugin received.
namespace FakeClap {

using namespace AestraHelper::ClapAbi;
namespace ClapNote = Aestra::Audio::ClapNote;

struct Recorded {
    uint16_t type{0}; // kClapEventNoteOn / kClapEventNoteOff / kClapEventMidi
    uint32_t time{0};
    int16_t portIndex{0};
    int16_t channel{0};
    int16_t key{0};
    double velocity{0.0};
    uint8_t midi[3]{0, 0, 0};
    uint32_t block{0}; ///< which process() call brought it
};

struct State {
    bool exposeNotePorts{true};
    uint32_t supportedDialects{ClapNote::kDialectMidi};
    uint32_t preferredDialect{0};
    std::vector<Recorded> events;
    uint32_t blocks{0};
    uint32_t blocksWithInput{0};
    uint32_t activations{0}; ///< and its latency: 100 samples more each time it is activated
};
inline State g_state;

/// TESTASK TIMER: the plugin keeps a timer that rebuilds its sound (as Riverflux's do), and asks for a callback in each block.
struct Rebuild {
    std::atomic<bool> on{false}, inTimer{false}, inBlock{false};
    std::atomic<uint32_t> timers{0}, callbacks{0}, met{0}, wrongThread{0};
    std::thread::id mainThread;
    const ClapHost* host{nullptr};
};
inline Rebuild g_rebuild;
inline void onTimer(const ClapPlugin*, uint32_t) {
    g_rebuild.inTimer = true;
    if (g_rebuild.inBlock) ++g_rebuild.met;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    g_rebuild.inTimer = false;
    ++g_rebuild.timers;
}
inline ClapPluginTimerSupport g_timerSupport = {onTimer};

inline uint32_t notePortsCount(const ClapPlugin*, bool isInput) { return isInput ? 1u : 0u; }

inline bool notePortsGet(const ClapPlugin*, uint32_t index, bool isInput, ClapNotePortInfo* info) {
    if (!isInput || index != 0 || !info) {
        return false;
    }
    *info = {};
    info->id = 0;
    info->supportedDialects = g_state.supportedDialects;
    info->preferredDialect = g_state.preferredDialect;
    std::snprintf(info->name, sizeof(info->name), "%s", "fake-note-in");
    return true;
}

inline ClapPluginNotePorts g_notePorts = {notePortsCount, notePortsGet};

inline bool init(const ClapPlugin*) { return true; }
inline void destroy(const ClapPlugin*) {}
inline bool activate(const ClapPlugin*, double, uint32_t, uint32_t) {
    ++g_state.activations;
    return true;
}
inline uint32_t latencyGet(const ClapPlugin*) { return g_state.activations * 100; }
inline ClapPluginLatency g_latency = {latencyGet};
inline void deactivate(const ClapPlugin*) {}
inline bool startProcessing(const ClapPlugin*) { return true; }
inline void stopProcessing(const ClapPlugin*) {}
inline void reset(const ClapPlugin*) {}

inline ClapProcessStatus process(const ClapPlugin*, const ClapProcess* proc) {
    if (g_rebuild.on) {
        g_rebuild.inBlock = true;
        if (g_rebuild.inTimer) ++g_rebuild.met;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        g_rebuild.inBlock = false;
        g_rebuild.host->requestCallback(g_rebuild.host);
    }
    ++g_state.blocks;
    if (proc && proc->audioInputsCount > 0 && proc->audioInputs[0].data32[0][0] != 0.0f) ++g_state.blocksWithInput;
    if (proc && proc->inEvents && proc->inEvents->size && proc->inEvents->get) {
        const uint32_t n = proc->inEvents->size(proc->inEvents);
        for (uint32_t i = 0; i < n; ++i) {
            const ClapEventHeader* h = proc->inEvents->get(proc->inEvents, i);
            if (!h) {
                continue;
            }
            Recorded rec{};
            rec.type = h->type;
            rec.time = h->time;
            rec.block = g_state.blocks;
            if (h->type == kClapEventNoteOn || h->type == kClapEventNoteOff) {
                const auto* note = reinterpret_cast<const ClapEventNote*>(h);
                rec.portIndex = note->portIndex;
                rec.channel = note->channel;
                rec.key = note->key;
                rec.velocity = note->velocity;
            } else if (h->type == kClapEventNoteExpression) {
                const auto* pan = reinterpret_cast<const ClapEventNoteExpression*>(h);
                rec.portIndex = pan->portIndex;
                rec.channel = pan->channel;
                rec.key = pan->key;
                rec.velocity = pan->value; // reported in the velocity field
            } else if (h->type == kClapEventMidi) {
                const auto* midi = reinterpret_cast<const ClapEventMidi*>(h);
                rec.portIndex = static_cast<int16_t>(midi->portIndex);
                std::memcpy(rec.midi, midi->data, 3);
            }
            g_state.events.push_back(rec);
        }
    }
    return kClapProcessError + 1; // CLAP_PROCESS_CONTINUE (non-error)
}

inline const void* getExtension(const ClapPlugin*, const char* id) {
    if (g_state.exposeNotePorts && id && std::strcmp(id, kClapExtNotePorts) == 0) {
        return &g_notePorts;
    }
    if (id && std::strcmp(id, kClapExtLatency) == 0) return &g_latency;
    if (id && std::strcmp(id, kClapExtTimerSupport) == 0) return &g_timerSupport;
    return nullptr;
}

inline void onMainThread(const ClapPlugin*) {
    ++g_rebuild.callbacks;
    if (std::this_thread::get_id() != g_rebuild.mainThread) ++g_rebuild.wrongThread;
}

inline ClapPluginDescriptor g_descriptor = {};
inline ClapPlugin g_plugin = {&g_descriptor, nullptr,        init,
                       destroy,       activate,       deactivate,
                       startProcessing, stopProcessing, reset,
                       process,       getExtension,   onMainThread};

} // namespace FakeClap
} // namespace AestraHelper

#endif // AESTRA_ENABLE_TEST_HOOKS

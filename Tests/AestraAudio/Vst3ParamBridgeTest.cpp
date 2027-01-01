// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// V82-H4/H5: the road a parameter value takes to a VST3 processor. A value set on the controller alone is never heard,
// so the host queues it and hands it to process() as IParameterChanges; the plugin window's own edits take the same
// road; and what the processor reports comes back for the controller to show.

#include "Plugin/Vst3ParamBridge.h"

#include <atomic>
#include <thread>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::cout << "[FAIL] " << what << "\n";
        ++g_failures;
    }
}
} // namespace

int main() {
    // A newer value for the same parameter replaces the waiting one; distinct parameters keep their order.
    {
        ParamBridge bridge;
        bridge.push(7, 0.1);
        bridge.push(9, 0.5);
        bridge.push(7, 0.9);
        check(bridge.pendingCount() == 2, "same parameter coalesces");
        ParamChange out[8];
        const size_t n = bridge.drain(out, 8);
        check(n == 2 && out[0].id == 7 && out[0].value == 0.9 && out[1].id == 9, "drain returns latest values in order");
        check(bridge.drain(out, 8) == 0, "drained values are gone");
    }

    // More waiting than one block can carry: the rest stay for the next block, nothing is lost.
    {
        ParamBridge bridge;
        for (uint32_t i = 0; i < 5; ++i) bridge.push(i, i * 0.1);
        ParamChange out[3];
        check(bridge.drain(out, 3) == 3 && out[2].id == 2, "a full block takes its share");
        check(bridge.drain(out, 3) == 2 && out[0].id == 3 && out[1].id == 4, "the remainder comes next block");
    }

    // The IParameterChanges handed to process() carries exactly the drained values, at sample 0.
    {
        HostParameterChanges changes;
        const ParamChange values[2] = {{11, 0.25}, {12, 0.75}};
        changes.fill(values, 2);
        check(changes.getParameterCount() == 2, "two queues");
        auto* q = changes.getParameterData(1);
        Steinberg::int32 offset = -1;
        Steinberg::Vst::ParamValue value = 0;
        check(q && q->getParameterId() == 12 && q->getPointCount() == 1 && q->getPoint(0, offset, value) == Steinberg::kResultOk &&
                  offset == 0 && value == 0.75,
              "the queue holds the value at offset 0");
        check(changes.getParameterData(2) == nullptr, "no queue past the count");
        changes.fill(values, 0);
        check(changes.getParameterCount() == 0, "refilling with nothing empties it");
        Steinberg::int32 index = 0;
        check(changes.addParameterData(5, index) == nullptr, "the plugin cannot add to the host's changes");
    }

    // What the processor reports: one queue per parameter, newest point kept, collected after the block.
    {
        OutputParameterChanges out;
        Steinberg::int32 index = -1;
        auto* a = out.addParameterData(21, index);
        check(a && index == 0, "first reported parameter gets a queue");
        a->addPoint(10, 0.3, index);
        auto* again = out.addParameterData(21, index);
        check(again == a && index == 0, "the same parameter reuses its queue");
        again->addPoint(40, 0.6, index);
        out.addParameterData(22, index)->addPoint(0, 0.1, index);
        ParamChange got[4];
        const size_t n = out.collect(got, 4);
        check(n == 2 && got[0].id == 21 && got[0].value == 0.6 && got[1].id == 22, "collect returns the latest per parameter");
        out.clear();
        check(out.getParameterCount() == 0, "clear starts the next block empty");
    }

    // Edits made in the plugin window reach the processor's queue and the listener.
    {
        ParamBridge bridge;
        std::vector<ParamChange> heard;
        int stateDirty = 0;
        HostComponentHandler handler(bridge, [&](uint32_t id, double v) { heard.push_back({id, v}); }, [&] { ++stateDirty; });
        handler.beginEdit(3);
        handler.performEdit(3, 0.42);
        handler.endEdit(3);
        ParamChange out[2];
        check(bridge.drain(out, 2) == 1 && out[0].id == 3 && out[0].value == 0.42, "a window edit is queued for the processor");
        check(heard.size() == 1 && heard[0].id == 3 && heard[0].value == 0.42, "and reported to the listener");

        handler.restartComponent(Steinberg::Vst::kParamValuesChanged | Steinberg::Vst::kLatencyChanged);
        check((handler.takeRestartFlags() & Steinberg::Vst::kParamValuesChanged) != 0, "restart flags are remembered");
        check(handler.takeRestartFlags() == 0, "and taken once");

        // A change with no knob to name, like a preset chosen in the window: the song has to hear of it (AUD-08).
        check(stateDirty == 1, "new parameter values say the state changed");
        handler.restartComponent(Steinberg::Vst::kLatencyChanged);
        check(stateDirty == 1, "a new latency does not");
        void* found = nullptr;
        check(handler.queryInterface(Steinberg::Vst::IComponentHandler2::iid, &found) == Steinberg::kResultOk && found,
              "the plugin can find setDirty()");
        if (found) static_cast<Steinberg::Vst::IComponentHandler2*>(found)->setDirty(true);
        check(stateDirty == 2, "setDirty() says it too");
    }

    // What the processor reports while nobody drains (the editor is closed) fills the queue. A value pushed into a full
    // queue must not be lost: the controller has to end up with the newest value of every parameter, or it stays stale.
    {
        auto bridge = std::make_unique<LockFreeParamBridge>();
        bridge->reserve(4);
        for (int i = 0; i < 5000; ++i) bridge->push(1, i / 5000.0); // far past the queue's capacity
        bridge->push(2, 0.25);
        bridge->push(2, 0.75); // the newest value of parameter 2 arrives while the queue is full
        // Some draining frees room; a later value for 2 must still win over anything queued before it.
        std::vector<ParamChange> applied;
        ParamChange out[kMaxParamChangesPerBlock];
        size_t n = bridge->drain(out, kMaxParamChangesPerBlock);
        for (size_t i = 0; i < n; ++i) applied.push_back(out[i]);
        bridge->push(2, 0.5);
        while ((n = bridge->drain(out, kMaxParamChangesPerBlock)) > 0)
            for (size_t i = 0; i < n; ++i) applied.push_back(out[i]);
        double last1 = -1, last2 = -1;
        for (const auto& c : applied) (c.id == 1 ? last1 : last2) = c.value;
        check(last2 == 0.5, "the newest value of a parameter survives a full queue (got " + std::to_string(last2) + ")");
        check(last1 == 4999 / 5000.0, "and so does the newest value of the parameter that filled it (got " +
                                           std::to_string(last1) + ")");
        check(bridge->dropped() == 0, "nothing is dropped when the table has room for every parameter");
    }

    // Producer (audio thread) and consumer (main thread) at once, the queue overflowing all the time: when the producer
    // stops, one more drain must leave every parameter on the last value pushed for it (no report lost to the race).
    {
        auto bridge = std::make_unique<LockFreeParamBridge>();
        constexpr uint32_t kIds = 8;
        constexpr int kPushes = 200000;
        bridge->reserve(kIds);
        std::vector<double> seen(kIds, -1.0);
        std::atomic<bool> done{false};
        std::thread producer([&] {
            for (int i = 0; i < kPushes; ++i) bridge->push(static_cast<uint32_t>(i % kIds), static_cast<double>(i));
            done.store(true, std::memory_order_release);
        });
        ParamChange out[kMaxParamChangesPerBlock];
        while (!done.load(std::memory_order_acquire)) {
            const size_t n = bridge->drain(out, kMaxParamChangesPerBlock);
            for (size_t i = 0; i < n; ++i) seen[out[i].id] = out[i].value;
        }
        producer.join();
        size_t n;
        while ((n = bridge->drain(out, kMaxParamChangesPerBlock)) > 0)
            for (size_t i = 0; i < n; ++i) seen[out[i].id] = out[i].value;
        bool allLast = true;
        for (uint32_t id = 0; id < kIds; ++id) allLast = allLast && seen[id] == static_cast<double>(kPushes - kIds + id);
        check(allLast, "with a producer and consumer racing, every parameter ends on its last pushed value");
    }

    if (g_failures == 0) std::cout << "Vst3ParamBridgeTest passed\n";
    return g_failures == 0 ? 0 : 1;
}

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// V82-H4/H5: the road a parameter value takes to a VST3 processor. A value set on the controller alone is never heard,
// so the host queues it and hands it to process() as IParameterChanges; the plugin window's own edits take the same
// road; and what the processor reports comes back for the controller to show.

#include "Plugin/Vst3ControllerMap.h"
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

// A plugin that names a parameter (1000 + controller) for the pedal, the wheels and pressure on the first channel only.
struct FakeMidiController final : Steinberg::Vst::IEditController, Steinberg::Vst::IMidiMapping {
    using R = Steinberg::tresult;
    using P = Steinberg::Vst::ParamID;
    using V = Steinberg::Vst::ParamValue;
    R PLUGIN_API getMidiControllerAssignment(Steinberg::int32 bus, Steinberg::int16 channel,
                                             Steinberg::Vst::CtrlNumber controller, P& id) override {
        using namespace Steinberg::Vst;
        if (bus != 0 || channel != 0) return Steinberg::kResultFalse;
        if (controller != kCtrlSustainOnOff && controller != kCtrlModWheel && controller != kPitchBend && controller != kAfterTouch)
            return Steinberg::kResultFalse;
        id = 1000u + static_cast<P>(controller);
        return Steinberg::kResultTrue;
    }
    R PLUGIN_API queryInterface(const Steinberg::TUID iid, void** obj) override {
        if (Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::Vst::IMidiMapping::iid)) {
            *obj = static_cast<Steinberg::Vst::IMidiMapping*>(this);
            return Steinberg::kResultOk;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; } // lives on the test's stack
    Steinberg::uint32 PLUGIN_API release() override { return 1; }
    // The rest of a controller, which the map never touches.
    R PLUGIN_API initialize(Steinberg::FUnknown*) override { return Steinberg::kResultOk; }
    R PLUGIN_API terminate() override { return Steinberg::kResultOk; }
    R PLUGIN_API setComponentState(Steinberg::IBStream*) override { return Steinberg::kResultOk; }
    R PLUGIN_API setState(Steinberg::IBStream*) override { return Steinberg::kResultOk; }
    R PLUGIN_API getState(Steinberg::IBStream*) override { return Steinberg::kResultOk; }
    Steinberg::int32 PLUGIN_API getParameterCount() override { return 0; }
    R PLUGIN_API getParameterInfo(Steinberg::int32, Steinberg::Vst::ParameterInfo&) override { return Steinberg::kResultFalse; }
    R PLUGIN_API getParamStringByValue(P, V, Steinberg::Vst::String128) override { return Steinberg::kResultFalse; }
    R PLUGIN_API getParamValueByString(P, Steinberg::Vst::TChar*, V&) override { return Steinberg::kResultFalse; }
    V PLUGIN_API normalizedParamToPlain(P, V v) override { return v; }
    V PLUGIN_API plainParamToNormalized(P, V v) override { return v; }
    V PLUGIN_API getParamNormalized(P) override { return 0; }
    R PLUGIN_API setParamNormalized(P, V) override { return Steinberg::kResultOk; }
    R PLUGIN_API setComponentHandler(Steinberg::Vst::IComponentHandler*) override { return Steinberg::kResultOk; }
    Steinberg::IPlugView* PLUGIN_API createView(Steinberg::FIDString) override { return nullptr; }
};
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
        HostComponentHandler handler(bridge, [&](uint32_t id, double v) { heard.push_back({id, v}); });
        handler.beginEdit(3);
        handler.performEdit(3, 0.42);
        handler.endEdit(3);
        ParamChange out[2];
        check(bridge.drain(out, 2) == 1 && out[0].id == 3 && out[0].value == 0.42, "a window edit is queued for the processor");
        check(heard.size() == 1 && heard[0].id == 3 && heard[0].value == 0.42, "and reported to the listener");

        handler.restartComponent(Steinberg::Vst::kParamValuesChanged | Steinberg::Vst::kLatencyChanged);
        check((handler.takeRestartFlags() & Steinberg::Vst::kParamValuesChanged) != 0, "restart flags are remembered");
        check(handler.takeRestartFlags() == 0, "and taken once");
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

    // Controllers: the pedal and the wheels reach a VST3 plugin as the parameters it names for them.
    {
        FakeMidiController plugin;
        auto map = std::make_unique<Vst3ControllerMap>();
        MidiBuffer midi;
        const uint8_t pedal[3] = {0xB0, 64, 127}, bendRest[3] = {0xE0, 0, 64}, bendTop[3] = {0xE0, 127, 127},
                      unknown[3] = {0xB0, 20, 5}, otherChannel[3] = {0xB3, 64, 127}, pressure[2] = {0xD0, 127};
        midi.addEvent(0, pedal, 3);
        midi.addEvent(0, unknown, 3);
        midi.addEvent(0, otherChannel, 3);
        midi.addEvent(0, bendTop, 3);
        midi.addEvent(0, pressure, 2);
        midi.addEvent(0, bendRest, 3); // the newest wheel position wins
        ParamChange out[kMaxParamChangesPerBlock] = {{7, 0.25}};
        check(map->append(midi, out, 1, kMaxParamChangesPerBlock) == 1, "before it asks, controllers map to nothing");
        map->build(&plugin);
        const size_t n = map->append(midi, out, 1, kMaxParamChangesPerBlock);
        check(n == 4 && out[0].id == 7 && out[0].value == 0.25, "a waiting parameter value is kept (" + std::to_string(n) + ")");
        check(n == 4 && out[1].id == 1064 && out[1].value == 1.0, "the pedal moves the plugin's pedal parameter");
        check(n == 4 && out[2].id == 1129 && out[2].value == 0.5, "a wheel at rest is exactly the middle");
        check(n == 4 && out[3].id == 1128 && out[3].value == 1.0, "channel pressure arrives");
        check(map->append(midi, out, 1, 2) == 2, "it never writes past the room it was given");
    }

    if (g_failures == 0) std::cout << "Vst3ParamBridgeTest passed\n";
    return g_failures == 0 ? 0 : 1;
}

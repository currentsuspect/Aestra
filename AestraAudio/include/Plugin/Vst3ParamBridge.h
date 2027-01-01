// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// V82-H4/H5: how parameter values travel between the host, a VST3 controller (the half with the editor) and its
// processor (the half that makes sound). VST3 keeps them apart on purpose: setting a value on the controller does not
// reach the processor, so a host that only calls IEditController::setParamNormalized() hears nothing change. The values
// have to be handed to process() as IParameterChanges, and anything the plugin's own window changes arrives through
// IComponentHandler::performEdit and has to take the same road.
//
//  * ParamBridge          values waiting to go to the processor (any thread pushes; the audio thread drains, never blocks)
//  * HostParameterChanges the pending values as the IParameterChanges handed to process(), fixed capacity, no allocation
//  * OutputParameterChanges what the processor reports back (meters, its own automation), read by the host after process()
//  * HostComponentHandler the controller's side: edits made in the plugin window become pending values

#include "AestraThreading.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <cstring>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {

constexpr size_t kMaxParamChangesPerBlock = 128;

/// One value for one parameter, normalized 0..1.
struct ParamChange {
    uint32_t id = 0;
    double value = 0.0;
};

/// Values the processor reports back, hand to the controller. Single producer (the audio thread), single consumer
/// (the main thread, pumpControllerSync). Bounded, preallocated, no lock and no allocation on `push()`, so the audio
/// thread never waits for editor work.
///
/// The queue fills while nobody drains (the plugin's window is closed). A value that does not fit is not dropped: it
/// goes to a latest-value table, one slot per parameter, sized at load by `reserve()`. While a parameter has a value
/// waiting there, its later values go there too, and the table is read only once the queue is empty, so the
/// controller always ends with the newest value of every parameter (the guarantee the old locked bridge gave).
class LockFreeParamBridge {
public:
    LockFreeParamBridge() { reserve(0); }

    /// Size the latest-value table for @p paramCount parameters. Main thread, before audio runs (it allocates).
    void reserve(size_t paramCount) {
        size_t cap = 64;
        while (cap < paramCount * 2) cap <<= 1;
        m_slots = std::make_unique<Slot[]>(cap);
        m_mask = cap - 1;
    }

    void push(uint32_t id, double value) {
        Slot* slot = find(id);
        if (slot && slot->dirty.load(std::memory_order_acquire)) { // newer than anything still queued for it
            store(*slot, value);
            return;
        }
        if (m_queue.push(ParamChange{id, value})) return;
        if (!slot) slot = claim(id);
        if (!slot) { // more distinct parameters than reserve() was told about
            m_dropped.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        store(*slot, value);
    }

    size_t drain(ParamChange* out, size_t max) {
        ParamChange scratch[kMaxParamChangesPerBlock];
        size_t n = 0;
        ParamChange item;
        const size_t cap = max < kMaxParamChangesPerBlock ? max : kMaxParamChangesPerBlock;
        // Look at the table before emptying the queue. Whatever was queued for a parameter before its table value is then
        // read below, before that value. Looked at afterwards, a value could be taken while an older one for the same
        // parameter had just been queued, and the older one was applied last.
        for (size_t i = 0; i <= m_mask; ++i) m_slots[i].seen = m_slots[i].dirty.load(std::memory_order_acquire);
        while (n < cap && m_queue.pop(item)) scratch[n++] = item;
        size_t m = 0;
        auto put = [&](const ParamChange& c) {
            for (size_t j = 0; j < m; ++j)
                if (out[j].id == c.id) {
                    out[j].value = c.value; // only the latest matters
                    return true;
                }
            if (m == max) return false;
            out[m++] = c;
            return true;
        };
        for (size_t i = 0; i < n; ++i) put(scratch[i]);
        if (n < cap) { // the queue is empty: everything older is applied, now the values that did not fit
            for (size_t i = 0; i <= m_mask; ++i) {
                Slot& slot = m_slots[i];
                if (!slot.seen) continue; // waiting since the look above; anything newer waits for the next call
                const uint32_t id = slot.id.load(std::memory_order_acquire);
                bool room = false;
                for (size_t j = 0; j < m && !room; ++j) room = out[j].id == id;
                if (!room && m == max) break; // the rest next call
                // Clear and take in one step: a value published after this exchange stays dirty for the next drain,
                // and one published before it is acquired here, so a concurrent report is never lost.
                if (!slot.dirty.exchange(false, std::memory_order_acq_rel)) continue;
                double value;
                const uint64_t bits = slot.bits.load(std::memory_order_acquire);
                std::memcpy(&value, &bits, sizeof value);
                put(ParamChange{id, value});
            }
        }
        return m;
    }

    /// Values lost because more distinct parameters overflowed than reserve() made room for (0 when sized right).
    size_t dropped() const { return m_dropped.load(std::memory_order_relaxed); }

private:
    static constexpr uint32_t kEmpty = 0xFFFFFFFFu;
    struct Slot {
        std::atomic<uint32_t> id{kEmpty};
        std::atomic<uint64_t> bits{0};
        std::atomic<bool> dirty{false};
        bool seen = false; ///< the consumer's own
    };
    static size_t hash(uint32_t id) { return static_cast<size_t>(id * 2654435761u); }
    Slot* find(uint32_t id) const { // producer and consumer
        for (size_t i = 0, h = hash(id); i <= m_mask; ++i) {
            Slot& slot = m_slots[(h + i) & m_mask];
            const uint32_t at = slot.id.load(std::memory_order_acquire);
            if (at == id) return &slot;
            if (at == kEmpty) return nullptr;
        }
        return nullptr;
    }
    Slot* claim(uint32_t id) { // producer only, so no two claims race
        for (size_t i = 0, h = hash(id); i <= m_mask; ++i) {
            Slot& slot = m_slots[(h + i) & m_mask];
            const uint32_t at = slot.id.load(std::memory_order_relaxed);
            if (at == id) return &slot;
            if (at == kEmpty) {
                slot.id.store(id, std::memory_order_release);
                return &slot;
            }
        }
        return nullptr;
    }
    static void store(Slot& slot, double value) {
        uint64_t bits;
        std::memcpy(&bits, &value, sizeof bits);
        slot.bits.store(bits, std::memory_order_release);
        slot.dirty.store(true, std::memory_order_release); // after the value: a reader that sees dirty sees the value
    }

    Aestra::LockFreeRingBuffer<ParamChange, 4096> m_queue;
    std::unique_ptr<Slot[]> m_slots;
    size_t m_mask = 0;
    std::atomic<size_t> m_dropped{0};
};

class ParamBridge {
public:
    /// Queue a value for the processor. A newer value for the same parameter replaces the waiting one (only the latest
    /// matters inside one block). Called from the UI, the plugin's window thread, or the helper's command thread.
    void push(uint32_t id, double value) {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& pending : m_pending) {
            if (pending.id == id) {
                pending.value = value;
                return;
            }
        }
        m_pending.push_back({id, value});
    }

    /// Take up to @p max waiting values into @p out for this block; the audio thread never waits for the lock (if a
    /// producer holds it the values simply go in the next block). Values beyond @p max stay for the next block.
    size_t drain(ParamChange* out, size_t max) {
        std::unique_lock<std::mutex> lock(m_mutex, std::try_to_lock);
        if (!lock.owns_lock() || m_pending.empty()) return 0;
        const size_t n = std::min(max, m_pending.size());
        for (size_t i = 0; i < n; ++i) out[i] = m_pending[i];
        m_pending.erase(m_pending.begin(), m_pending.begin() + static_cast<std::ptrdiff_t>(n));
        return n;
    }

    size_t pendingCount() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_pending.size();
    }

private:
    mutable std::mutex m_mutex;
    std::vector<ParamChange> m_pending;
};

namespace detail {
/// A queue with the one point a host ever needs to send (or the last the plugin sent).
class SinglePointQueue final : public Steinberg::Vst::IParamValueQueue {
public:
    Steinberg::Vst::ParamID id = 0;
    Steinberg::int32 offset = 0;
    Steinberg::Vst::ParamValue value = 0.0;

    Steinberg::Vst::ParamID PLUGIN_API getParameterId() override { return id; }
    Steinberg::int32 PLUGIN_API getPointCount() override { return 1; }
    Steinberg::tresult PLUGIN_API getPoint(Steinberg::int32 index, Steinberg::int32& sampleOffset,
                                           Steinberg::Vst::ParamValue& v) override {
        if (index != 0) return Steinberg::kResultFalse;
        sampleOffset = offset;
        v = value;
        return Steinberg::kResultOk;
    }
    Steinberg::tresult PLUGIN_API addPoint(Steinberg::int32 sampleOffset, Steinberg::Vst::ParamValue v,
                                           Steinberg::int32& index) override {
        offset = sampleOffset; // keeps only the newest point: enough for what the host gets back
        value = v;
        index = 0;
        return Steinberg::kResultOk;
    }
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID, void** obj) override {
        if (obj) *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; }  // owned by the list, which lives on the stack
    Steinberg::uint32 PLUGIN_API release() override { return 1; }
};
} // namespace detail

/// The values the host sends the processor this block.
class HostParameterChanges final : public Steinberg::Vst::IParameterChanges {
public:
    void fill(const ParamChange* values, size_t n) {
        m_count = static_cast<Steinberg::int32>(std::min(n, m_queues.size()));
        for (Steinberg::int32 i = 0; i < m_count; ++i) {
            m_queues[static_cast<size_t>(i)].id = values[i].id;
            m_queues[static_cast<size_t>(i)].offset = 0;
            m_queues[static_cast<size_t>(i)].value = values[i].value;
        }
    }
    Steinberg::int32 PLUGIN_API getParameterCount() override { return m_count; }
    Steinberg::Vst::IParamValueQueue* PLUGIN_API getParameterData(Steinberg::int32 index) override {
        return (index >= 0 && index < m_count) ? &m_queues[static_cast<size_t>(index)] : nullptr;
    }
    Steinberg::Vst::IParamValueQueue* PLUGIN_API addParameterData(const Steinberg::Vst::ParamID&,
                                                                  Steinberg::int32& index) override {
        index = -1; // the host fills this one; the plugin has no business adding to it
        return nullptr;
    }
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID, void** obj) override {
        if (obj) *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; }
    Steinberg::uint32 PLUGIN_API release() override { return 1; }

private:
    std::array<detail::SinglePointQueue, kMaxParamChangesPerBlock> m_queues;
    Steinberg::int32 m_count = 0;
};

/// What the processor reports during process(): its own parameter moves, for the controller (and so the window) to show.
class OutputParameterChanges final : public Steinberg::Vst::IParameterChanges {
public:
    Steinberg::int32 PLUGIN_API getParameterCount() override { return m_count; }
    Steinberg::Vst::IParamValueQueue* PLUGIN_API getParameterData(Steinberg::int32 index) override {
        return (index >= 0 && index < m_count) ? &m_queues[static_cast<size_t>(index)] : nullptr;
    }
    Steinberg::Vst::IParamValueQueue* PLUGIN_API addParameterData(const Steinberg::Vst::ParamID& id,
                                                                  Steinberg::int32& index) override {
        for (Steinberg::int32 i = 0; i < m_count; ++i) {
            if (m_queues[static_cast<size_t>(i)].id == id) {
                index = i;
                return &m_queues[static_cast<size_t>(i)];
            }
        }
        if (m_count >= static_cast<Steinberg::int32>(m_queues.size())) return nullptr;
        index = m_count++;
        m_queues[static_cast<size_t>(index)].id = id;
        return &m_queues[static_cast<size_t>(index)];
    }
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID, void** obj) override {
        if (obj) *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; }
    Steinberg::uint32 PLUGIN_API release() override { return 1; }

    void clear() { m_count = 0; }
    /// (id, last value) pairs the plugin reported.
    size_t collect(ParamChange* out, size_t max) const {
        const size_t n = std::min(max, static_cast<size_t>(m_count));
        for (size_t i = 0; i < n; ++i) out[i] = {m_queues[i].id, m_queues[i].value};
        return n;
    }

private:
    std::array<detail::SinglePointQueue, kMaxParamChangesPerBlock> m_queues;
    Steinberg::int32 m_count = 0;
};

/// The controller's host: what the plugin's own window tells us. performEdit() is the user moving a knob: it goes to
/// the processor through the bridge, and to whoever wants to hear about it (the app, for automation recording).
/// A change that names no knob (a preset chosen in the window) comes as setDirty() or kParamValuesChanged: @p onStateDirty.
class HostComponentHandler final : public Steinberg::Vst::IComponentHandler, public Steinberg::Vst::IComponentHandler2 {
public:
    using EditCallback = std::function<void(uint32_t id, double normalized)>;

    HostComponentHandler(ParamBridge& bridge, EditCallback onEdit, std::function<void()> onStateDirty = {})
        : m_bridge(bridge), m_onEdit(std::move(onEdit)), m_onStateDirty(std::move(onStateDirty)) {}

    Steinberg::tresult PLUGIN_API beginEdit(Steinberg::Vst::ParamID) override { return Steinberg::kResultOk; }
    Steinberg::tresult PLUGIN_API performEdit(Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue value) override {
        m_bridge.push(id, value);
        if (m_onEdit) m_onEdit(id, value);
        return Steinberg::kResultOk;
    }
    Steinberg::tresult PLUGIN_API endEdit(Steinberg::Vst::ParamID) override { return Steinberg::kResultOk; }
    Steinberg::tresult PLUGIN_API restartComponent(Steinberg::int32 flags) override {
        m_restartFlags.fetch_or(flags, std::memory_order_acq_rel);
        if ((flags & Steinberg::Vst::kParamValuesChanged) && m_onStateDirty) m_onStateDirty();
        return Steinberg::kResultOk;
    }
    Steinberg::tresult PLUGIN_API setDirty(Steinberg::TBool state) override {
        if (state && m_onStateDirty) m_onStateDirty();
        return Steinberg::kResultOk;
    }
    Steinberg::tresult PLUGIN_API requestOpenEditor(Steinberg::FIDString) override { return Steinberg::kNotImplemented; }
    Steinberg::tresult PLUGIN_API startGroupEdit() override { return Steinberg::kResultOk; } // one edit at a time, as before
    Steinberg::tresult PLUGIN_API finishGroupEdit() override { return Steinberg::kResultOk; }
    /// Flags a plugin raised through restartComponent() since the last call (kLatencyChanged, kParamValuesChanged...).
    Steinberg::int32 takeRestartFlags() { return m_restartFlags.exchange(0, std::memory_order_acq_rel); }

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID iid, void** obj) override {
        if (!obj) return Steinberg::kInvalidArgument;
        if (Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::FUnknown::iid) ||
            Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::Vst::IComponentHandler::iid)) {
            *obj = static_cast<Steinberg::Vst::IComponentHandler*>(this);
            return Steinberg::kResultOk;
        }
        if (Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::Vst::IComponentHandler2::iid)) {
            *obj = static_cast<Steinberg::Vst::IComponentHandler2*>(this);
            return Steinberg::kResultOk;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; } // owned by the plugin instance
    Steinberg::uint32 PLUGIN_API release() override { return 1; }

private:
    ParamBridge& m_bridge;
    EditCallback m_onEdit;
    std::function<void()> m_onStateDirty;
    std::atomic<Steinberg::int32> m_restartFlags{0};
};

} // namespace Audio
} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The audio-thread side of the sandbox hand-over.
//
// The helper process runs the plugin one chunk behind the engine: a chunk goes over in
// one callback and its result plays in the next. Three things keep that delay constant:
//   - the helper always gets chunks of one size (the callback size, learned here), cut
//     from an input FIFO, so a callback the engine splits (a loop wrap) or the first
//     callback after an insert no longer drops or truncates audio;
//   - every chunk carries its position on the input timeline, and a callback plays the
//     wet frames for exactly "its own position minus one chunk": silence before the first
//     chunk, the input dry when the helper has nothing for it, never wet audio that is late;
//   - after a stall the input backlog is cut back to one chunk, so the helper works on the
//     newest audio. Counting frames instead (a FIFO primed with one chunk of silence) left a
//     missed deadline as a permanent extra chunk of delay (#1229).
// getLatencySamples() reports that chunk, which is what PDC must compensate.
#include "OutOfProcessPluginInstance.h"

#include "Plugin/MidiSlice.h"
#include "Plugin/OfflineRenderMode.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <thread>
#include <vector>

namespace Aestra {
namespace Audio {

namespace {
constexpr uint32_t kMaxOutputChannels = 32;
} // namespace

void OutOfProcessPluginInstance::process(const float* const* inputs, float** outputs, uint32_t numInputChannels,
                                         uint32_t numOutputChannels, uint32_t numFrames, const MidiBuffer* midiInput,
                                         MidiBuffer* midiOutput) {
    if (midiOutput) {
        midiOutput->clear();
    }

    // Still restoring its sound: a render waits for it, live audio passes through. Counted in before the check, so the restore can
    // tell when no block is using the hand-off buffers it may have to replace.
    struct InProcess {
        std::atomic<uint32_t>& calls;
        explicit InProcess(std::atomic<uint32_t>& c) : calls(c) { calls.fetch_add(1); }
        ~InProcess() { calls.fetch_sub(1); }
    };
    if (OfflineRenderMode::active() && m_restoring.load(std::memory_order_acquire)) waitForRestore();
    const InProcess inProcess(m_processCalls);
    if (m_restoreInBackground.load()) {
        passThrough(inputs, outputs, numInputChannels, numOutputChannels, numFrames);
        return;
    }

    // A render starting or ending changes what this plugin's hand-off means: its FIFOs, timeline and queued MIDI belong to the
    // other mode, and the plugin may still be ringing. Left alone, live audio leaks into the first samples of a bounce (a click
    // that differs each time) and the render's tail leaks into live playback afterwards (crackle).
    if (const uint32_t epoch = OfflineRenderMode::epoch(); epoch != m_seenRenderEpoch) {
        m_seenRenderEpoch = epoch;
        flushForRenderBoundary(OfflineRenderMode::active());
    }

    // An offline render (export, bounce, freeze) uses much larger blocks than the plugin was prepared for (the exporter renders 4096
    // frames, the plugin was initialised for the device's few hundred), and a block over the plugin's maximum is passed straight
    // through: silence for an instrument, dry for an effect, so a bounce lost every sandboxed plugin's audio. Offline, such a block
    // is cut into slices of the plugin's own chunk size and each slice is processed in turn, which is what playback does. The slice
    // is the chunk the plugin already uses live, so the delay it reports for delay compensation stays the one it applies here.
    if (OfflineRenderMode::active() && m_maxBlockSize > 0 && numFrames > m_maxBlockSize && !m_crashed.load(std::memory_order_acquire)) {
        const uint32_t learned = m_chunkFrames.load(std::memory_order_relaxed);
        const bool instrument = m_info.type == PluginType::Instrument; // renders with no hand-off delay: any slice size will do
        const uint32_t slice = (!instrument && learned > 0) ? std::min(learned, m_maxBlockSize) : m_maxBlockSize;
        std::array<const float*, kMaxOutputChannels> inSlice{};
        std::array<float*, kMaxOutputChannels> outSlice{};
        const uint32_t inCount = std::min<uint32_t>(numInputChannels, kMaxOutputChannels);
        const uint32_t outCount = std::min<uint32_t>(numOutputChannels, kMaxOutputChannels);
        for (uint32_t start = 0; start < numFrames; start += slice) {
            const uint32_t frames = std::min(slice, numFrames - start);
            for (uint32_t c = 0; c < inCount; ++c) inSlice[c] = (inputs && inputs[c]) ? inputs[c] + start : nullptr;
            for (uint32_t c = 0; c < outCount; ++c) outSlice[c] = (outputs && outputs[c]) ? outputs[c] + start : nullptr;
            MidiBuffer sliceMidi;
            if (midiInput) splitMidiForSlice(*midiInput, start, frames, sliceMidi);
            m_sliceOffset = start; // the slice's own playhead (step 3), not the block's
            process(inputs ? inSlice.data() : nullptr, outSlice.data(), inCount, outCount, frames, midiInput ? &sliceMidi : nullptr,
                    nullptr);
        }
        m_sliceOffset = 0;
        // Channels past the transport's are never processed by the slices: silence them, as the unsliced path does.
        for (uint32_t c = outCount; outputs && c < numOutputChannels; ++c) {
            if (outputs[c]) std::fill(outputs[c], outputs[c] + numFrames, 0.0f);
        }
        return;
    }

    if (m_crashed.load(std::memory_order_acquire) || m_maxBlockSize == 0 || numFrames > m_maxBlockSize) {
        passThrough(inputs, outputs, numInputChannels, numOutputChannels, numFrames);
        return;
    }

    // In a render an instrument has no hand-off delay: each block waits for its own answer, and delay compensation covers insert
    // effects only, so an instrument's chunk of delay was in every bounce and nothing took it out (a blank start, a pop when
    // looped). Its chunk is this call's block and its output is read at the same position. An effect keeps the one-chunk delay in
    // a render too, because delay compensation lines the other tracks up against the latency it reports.
    const bool renderOnGrid = OfflineRenderMode::active() && m_info.type == PluginType::Instrument;

    // The chunk grows to the largest callback seen (and PDC hears about the new size). Not from a render on the grid: that
    // chunk is the render's, and live latency must stay what live playback set.
    const uint32_t previousChunk = m_chunkFrames.load(std::memory_order_relaxed);
    if (!renderOnGrid && numFrames > previousChunk) {
        m_chunkFrames.store(numFrames, std::memory_order_release);
    }
    const uint32_t chunk = renderOnGrid ? numFrames : std::max(previousChunk, numFrames);

    // 1. A finished chunk joins the output, at its place on the timeline. A gap (a result the
    //    helper could not hand over) restarts the output there.
    const auto takeFinishedChunk = [&] {
        while (PluginHandOff::Slot* const result = m_ready.claimPosted()) {
            if (m_outFifo.frames() == 0 || result->start != m_outStart + m_outFifo.frames()) {
                m_outFifo.clear();
                m_outStart = result->start;
            }
            m_outFifo.pushInterleaved(result->audio.data(), std::min(result->frames, m_maxBlockSize));
            result->release();
            m_helperBlocks.fetch_add(1, std::memory_order_relaxed);
        }
    };
    takeFinishedChunk();
    bool sentChunk = false;

    // 2. This callback's input and MIDI join the input FIFO.
    const uint64_t callbackStart = m_inFifoEnd;
    const size_t queued = m_inFifo.pushPlanar(inputs, numInputChannels, numFrames);
    m_inFifoEnd += queued;
    if (midiInput) {
        for (size_t i = 0; i < midiInput->getEventCount(); ++i) {
            const auto& event = midiInput->getEvent(i);
            if (event.size != 3) {
                continue;
            }
            const uint32_t offset = std::min<uint32_t>(event.sampleOffset, numFrames > 0 ? numFrames - 1 : 0);
            if (!m_midiQueue.push(callbackStart + offset, event.data)) {
                m_midiDrops.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }

    // 3. What has come in goes to the helper when it can take them, at most one chunk of it: the newest. More than a chunk
    //    waiting means the helper fell behind and the older frames' time has passed (they played dry). Their MIDI is kept and
    //    lands at the start of what does go. Everything is sent, not whole chunks only: callbacks need not all be the chunk's
    //    size (PipeWire resampling 48 kHz to 44.1 kHz delivers 411 and 412 frames in turn), and fixed chunks then drift against
    //    the callbacks, so every callback wanted frames that had not gone yet: a short silence in every block, a pulsing crackle.
    //    Sent this way, each callback's frames come back by the next one, which the one-chunk delay (the largest callback) covers.
    if (chunk > 0 && m_inFifo.frames() > 0) { // nothing before the first frames (a 0-frame callback)
        sentChunk = sendWaitingFrames(chunk);
        if (!sentChunk) m_unsentBlocks.fetch_add(1, std::memory_order_relaxed);
    }
    if (queued < numFrames) {
        m_unsentBlocks.fetch_add(1, std::memory_order_relaxed); // the helper fell a whole FIFO behind
    }

    // 3b. An offline render (a bounce, a freeze, an export) runs flat out, far faster than the helper can follow, so with the
    //     hand-off above nearly every block would play dry or go unsent and be baked into the audio. Offline, the chunk just
    //     handed over is waited for and taken at once: the same one-chunk delay (so delay compensation lines up), but exact.
    //     Never on the live audio thread: only the exporter sets this, around a render on its own thread.
    if (sentChunk && OfflineRenderMode::active()) {
        const auto giveUpAt = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (m_finishedSerial.load(std::memory_order_acquire) < m_sentSerial && // this chunk, not one sent before the render
               !m_crashed.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < giveUpAt) {
            std::this_thread::yield();
        }
        takeFinishedChunk();
    }

    // 4. Play the wet frames for one chunk ago. Late ones are skipped. Before the first chunk
    //    there is nothing yet (silence); with no wet frame at all, the helper missed its
    //    deadline and the input plays dry for this callback.
    const int64_t want = static_cast<int64_t>(callbackStart) - static_cast<int64_t>(renderOnGrid ? 0 : chunk);
    if (m_outFifo.frames() > 0 && static_cast<int64_t>(m_outStart) < want) {
        const uint64_t late = std::min<uint64_t>(m_outFifo.frames(), static_cast<uint64_t>(want) - m_outStart);
        m_outFifo.discard(late);
        m_outStart += late;
    }
    const int64_t wetFrom = m_outFifo.frames() > 0 ? static_cast<int64_t>(m_outStart) - want : numFrames;
    const uint32_t lead = static_cast<uint32_t>(std::clamp<int64_t>(wetFrom, 0, numFrames));
    const uint32_t wet = static_cast<uint32_t>(std::min<size_t>(m_outFifo.frames(), numFrames - lead));
    if (wet == 0 && want + static_cast<int64_t>(numFrames) > 0) {
        m_dryBlocks.fetch_add(1, std::memory_order_relaxed);
        passThrough(inputs, outputs, numInputChannels, numOutputChannels, numFrames);
        return;
    }
    // Silence around the wet frames: before the first chunk, or where the chunk grew.
    std::array<float*, kMaxOutputChannels> at{};
    const uint32_t channels = std::min(numOutputChannels, kMaxOutputChannels);
    for (uint32_t c = 0; c < numOutputChannels; ++c) {
        if (!outputs || !outputs[c]) {
            continue;
        }
        if (c >= channels) {
            std::fill(outputs[c], outputs[c] + numFrames, 0.0f);
            continue;
        }
        std::fill(outputs[c], outputs[c] + lead, 0.0f);
        std::fill(outputs[c] + lead + wet, outputs[c] + numFrames, 0.0f);
        at[c] = outputs[c] + lead;
    }
    m_outFifo.popPlanar(at.data(), channels, wet); // channels past the transport's are silenced
    m_outStart += wet;
}

void OutOfProcessPluginInstance::flushForRenderBoundary(bool startingRender) {
    // A chunk may be with the helper. A render can wait for it; the live callback must not, and at the end of a render nothing is in
    // flight (each offline block waited for its answer).
    if (startingRender) {
        const auto giveUpAt = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        // The worker frees the pending slot before it calls the helper, so "pending and ready both empty" can still mean a live
        // chunk is with the helper; its result would then satisfy the render's first wait and land in the bounce. m_workerBusy
        // covers that call too, and is set before the slot is freed: asked last, it cannot be missed.
        while ((!m_pending.empty() || m_workerBusy.load(std::memory_order_acquire)) &&
               !m_crashed.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < giveUpAt) {
            std::this_thread::yield();
        }
    }
    while (PluginHandOff::Slot* const stale = m_ready.claimPosted()) stale->release(); // finished chunks of the other mode are dropped
    m_inFifo.reset(static_cast<size_t>(std::max<uint32_t>(1, m_maxBlockSize)) * 3, m_transportChannels);
    m_outFifo.reset(static_cast<size_t>(std::max<uint32_t>(1, m_maxBlockSize)) * 3, m_transportChannels);
    m_midiQueue.clear();
    m_inFifoEnd = 0;
    m_outStart = 0;
    // All Sound Off on every channel: notes still ringing from the other mode must not run into this one.
    for (uint8_t channel = 0; channel < 16; ++channel) {
        const uint8_t soundOff[3] = {static_cast<uint8_t>(0xB0 | channel), 120, 0};
        m_midiQueue.push(0, soundOff);
    }
}

bool OutOfProcessPluginInstance::sendWaitingFrames(uint32_t chunk) {
    // A callback split in two (a loop wrap renders up to the loop end, then from the loop start): the second part joins the
    // first when the helper has not started on it, so both come back by the next callback. Only when it follows exactly, and
    // fits the block size the plugin was prepared for.
    if (PluginHandOff::Slot* const newest = m_pending.reopenNewest()) {
        const auto add = static_cast<uint32_t>(m_inFifo.frames());
        const uint64_t newStart = m_inFifoEnd - add;
        const bool joins = false && newStart == newest->start + newest->frames && newest->frames + add <= m_maxBlockSize; // REPRO: wrap hand-off broken
        if (joins) {
            m_inFifo.popInterleaved(newest->audio.data() + static_cast<size_t>(newest->frames) * m_transportChannels, add);
            // Offsets stay relative to the chunk's start; the events taken are only the new frames' (earlier ones already went).
            newest->midiBytes += m_midiQueue.takeChunk(newest->start, newStart + add, newest->midi.data() + newest->midiBytes,
                                                       newest->midi.size() - newest->midiBytes);
            newest->frames += add;
        }
        newest->post();
        wakeWorker(); // also when nothing joined: the worker may have looked while the slot was open here
        return joins; // a second chunk is never queued behind one the helper has not started on: it would come back too late
    }
    // The worker has started on the newest chunk, or is done with it, so the other slot is free: there is nothing to wait for.
    PluginHandOff::Slot* const slot = m_pending.claimFree();
    if (!slot) return false;
    if (m_inFifo.frames() > chunk) {
        m_inFifo.discard(m_inFifo.frames() - chunk);
    }
    slot->frames = static_cast<uint32_t>(m_inFifo.frames());
    slot->start = m_inFifoEnd - slot->frames;
    slot->serial = ++m_sentSerial;
    m_inFifo.popInterleaved(slot->audio.data(), slot->frames);
    slot->midiBytes = m_midiQueue.takeChunk(slot->start, slot->start + slot->frames, slot->midi.data(), slot->midi.size());
    slot->transport = HostTransportClock::current().advancedBy(m_sliceOffset);
    slot->post();
    wakeWorker();
    return true;
}

bool OutOfProcessPluginInstance::publishResult(const std::vector<float>& interleaved, uint32_t frames) {
    const size_t samples = static_cast<size_t>(frames) * m_transportChannels;
    bool published = false;
    if (PluginHandOff::Slot* const slot = m_ready.claimFree()) {
        std::copy_n(interleaved.data(), std::min(samples, interleaved.size()), slot->audio.data());
        slot->start = m_workerStart;
        slot->frames = frames;
        slot->serial = m_workerSerial;
        slot->post();
        published = true;
    } else if (PluginHandOff::Slot* const newest = m_ready.reopenNewest()) {
        // Two results wait to be played: this one joins the newer when it follows it on the timeline and fits. Otherwise it is lost.
        const size_t at = static_cast<size_t>(newest->frames) * m_transportChannels;
        published = m_workerStart == newest->start + newest->frames && at + samples <= newest->audio.size() && samples <= interleaved.size();
        if (published) {
            std::copy_n(interleaved.data(), samples, newest->audio.data() + at);
            newest->frames += frames;
            newest->serial = m_workerSerial;
        }
        newest->post();
    }
    m_finishedSerial.store(m_workerSerial, std::memory_order_release); // last: a render that sees it finds the result readable
    return published;
}

// The hand-off buffers and timeline, before the first block or when the plugin is prepared again (the worker is stopped).
void OutOfProcessPluginInstance::resetHandOff(double sampleRate, uint32_t maxBlockSize) {
    m_sampleRate = sampleRate;
    m_maxBlockSize = maxBlockSize;
    const size_t capacity = static_cast<size_t>(std::max<uint32_t>(1, maxBlockSize)) * m_transportChannels;
    m_pending.reset(capacity, MidiBuffer::kMaxEvents * 8);
    m_ready.reset(capacity, 0);
    m_workerInput.assign(capacity, 0.0f);
    m_workerOutput.assign(capacity, 0.0f);
    m_workerMidiData.assign(MidiBuffer::kMaxEvents * 8, 0);
    // Room for a chunk in flight plus two callbacks either side (see process()).
    m_inFifo.reset(static_cast<size_t>(std::max<uint32_t>(1, maxBlockSize)) * 3, m_transportChannels);
    m_outFifo.reset(static_cast<size_t>(std::max<uint32_t>(1, maxBlockSize)) * 3, m_transportChannels);
    m_midiQueue.clear();
    m_inFifoEnd = 0;
    m_chunkFrames.store(0, std::memory_order_release);
    m_outStart = 0;
}

} // namespace Audio
} // namespace Aestra

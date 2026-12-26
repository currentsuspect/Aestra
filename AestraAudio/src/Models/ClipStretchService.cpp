// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Models/ClipStretchService.h"

#include "Models/PatternManager.h"
#include "Models/PlaylistModel.h"
#include "Models/SourceManager.h"
#include "signalsmith-stretch/signalsmith-stretch.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace Aestra {
namespace Audio {

namespace {
constexpr double kBlockSeconds = 0.05; // short blocks keep drum attacks tight; nothing is transposed here
constexpr long kSeed = 0x5eed;         // fixed: the same project must export the same audio
} // namespace

std::shared_ptr<AudioBufferData> stretchedInTime(const AudioBufferData& source, double stretch) {
    if (!source.isValid() || !(stretch > 0.0) || !std::isfinite(stretch))
        return nullptr;
    const size_t channels = source.numChannels;
    const size_t frames = static_cast<size_t>(source.numFrames);
    const size_t outFrames = static_cast<size_t>(std::llround(static_cast<double>(frames) / stretch));
    if (outFrames == 0 || frames > INT32_MAX || outFrames > INT32_MAX)
        return nullptr;

    std::vector<std::vector<float>> in(channels, std::vector<float>(frames)), out(channels, std::vector<float>(outFrames));
    std::vector<float> frame(channels);
    for (size_t f = 0; f < frames; ++f) {
        source.copyFloats(f * channels, channels, frame.data());
        for (size_t c = 0; c < channels; ++c) in[c][f] = frame[c];
    }
    signalsmith::stretch::SignalsmithStretch<float> stretcher(kSeed);
    const int block = std::max(256, static_cast<int>(source.sampleRate * kBlockSeconds));
    stretcher.configure(static_cast<int>(channels), block, block / 4);
    if (!stretcher.exact(in, static_cast<int>(frames), out, static_cast<int>(outFrames)))
        return nullptr;

    auto made = std::make_shared<AudioBufferData>();
    made->sampleRate = source.sampleRate;
    made->numChannels = source.numChannels;
    made->numFrames = outFrames;
    made->interleavedData.resize(outFrames * channels);
    for (size_t c = 0; c < channels; ++c)
        for (size_t f = 0; f < outFrames; ++f)
            made->interleavedData[f * channels + c] = std::isfinite(out[c][f]) ? out[c][f] : 0.0f;
    return made;
}

ClipStretchService::~ClipStretchService() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_quit = true;
    }
    m_wake.notify_all();
    if (m_worker.joinable())
        m_worker.join();
}

void ClipStretchService::update(const PlaylistModel& playlist, const PatternManager& patterns, SourceManager& sources) {
    std::vector<Job> done;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        done.swap(m_done);
    }
    for (Job& job : done) {
        ClipSource* source = sources.getSource(job.source);
        if (source && source->getContentRevision() == job.revision)
            source->addStretchedCopy(std::move(job.made));
    }

    struct Need {
        std::vector<float> stretches;
        bool reversed = false;
    };
    std::map<uint64_t, Need> needs;
    playlist.forEachClip([&](const ClipInstance& clip) {
        if (!clip.edits.followTempo || clip.edits.tempoStretch == 1.0f)
            return;
        const PatternSource* pattern = patterns.getPattern(clip.patternId);
        const auto* audio = pattern ? std::get_if<AudioSlicePayload>(&pattern->payload) : nullptr;
        if (!audio)
            return;
        Need& need = needs[audio->audioSourceId.value];
        if (std::find(need.stretches.begin(), need.stretches.end(), clip.edits.tempoStretch) == need.stretches.end())
            need.stretches.push_back(clip.edits.tempoStretch);
        for (const AudioPiece& piece : audio->pieces.pieces) need.reversed = need.reversed || piece.reversed;
    });

    const uint32_t songRate = static_cast<uint32_t>(std::max(0.0, playlist.getProjectSampleRate()));
    std::vector<Job> wanted;
    for (const ClipSourceID id : sources.getAllSourceIDs()) {
        ClipSource* source = sources.getSource(id);
        if (!source)
            continue;
        const auto found = needs.find(id.value);
        const Need need = found == needs.end() ? Need{} : found->second;
        source->keepStretchedCopies(need.stretches);
        // Stretch what the clip would have played: the anti-aliased copy when there is one.
        std::shared_ptr<const AudioBufferData> from = source->getFilteredBufferFor(songRate);
        if (!from)
            from = source->getSharedBuffer();
        if (!from || !from->isValid())
            continue;
        for (const float stretch : need.stretches) {
            const auto* have = source->getStretchedCopy(stretch);
            if (have && have->from == from && (!need.reversed || have->reversed))
                continue;
            Job job;
            job.source = id;
            job.revision = source->getContentRevision();
            job.stretch = stretch;
            job.reversedToo = need.reversed;
            job.from = from;
            wanted.push_back(std::move(job));
        }
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    const auto pending = [this](const Job& job) {
        return (m_running && m_running->is(job) && m_running->reversedToo >= job.reversedToo) ||
               std::any_of(m_done.begin(), m_done.end(), [&](const Job& d) { return d.is(job); });
    };
    wanted.erase(std::remove_if(wanted.begin(), wanted.end(), pending), wanted.end());
    m_wanted = std::move(wanted);
    if (m_wanted.empty())
        return;
    if (!m_worker.joinable())
        m_worker = std::thread(&ClipStretchService::work, this);
    m_wake.notify_one();
}

void ClipStretchService::waitIdle() {
    std::unique_lock<std::mutex> lock(m_mutex);
    m_idle.wait(lock, [this] { return m_quit || (m_wanted.empty() && !m_running); });
}

void ClipStretchService::work() {
    std::unique_lock<std::mutex> lock(m_mutex);
    for (;;) {
        m_wake.wait(lock, [this] { return m_quit || !m_wanted.empty(); });
        if (m_quit)
            return;
        m_running = std::make_unique<Job>(std::move(m_wanted.front()));
        m_wanted.erase(m_wanted.begin());
        Job job = *m_running;
        lock.unlock();

        // The copy says it was recorded at rate / stretch. Read at the clip's own speed (which includes the stretch) it
        // then lands on the right moment AND the right pitch, so nothing that places, trims or slices a clip has to
        // know the audio was swapped.
        const uint32_t rate = static_cast<uint32_t>(std::lround(job.from->sampleRate / static_cast<double>(job.stretch)));
        auto made = rate > 0 ? stretchedInTime(*job.from, static_cast<double>(job.from->sampleRate) / rate) : nullptr;
        job.made.stretch = job.stretch;
        job.made.from = job.from;
        if (made) {
            made->sampleRate = rate;
            job.made.speed = static_cast<float>(static_cast<double>(job.from->sampleRate) / rate);
            if (job.reversedToo)
                job.made.reversed = ClipSource::reversedCopyOf(*made);
        }
        job.made.audio = std::move(made); // null = too short to stretch; recorded so it is not asked for again

        lock.lock();
        m_running.reset();
        m_done.push_back(std::move(job));
        m_idle.notify_all();
        lock.unlock();
        if (m_onReady)
            m_onReady();
        lock.lock();
    }
}

} // namespace Audio
} // namespace Aestra

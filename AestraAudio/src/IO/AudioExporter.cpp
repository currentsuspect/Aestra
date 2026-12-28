// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "Plugin/OfflineRenderMode.h"
#include "AudioExporter.h"
#include "Core/ManualRenderLease.h"
#include "AudioGraphBuilder.h"
#include "AestraFile.h"
#include "AestraLog.h"
#include "Analysis/AudioAnalysis.h"

#include <fstream>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <limits>
#include <random>
#include <mutex>

namespace Aestra {
namespace Audio {

static constexpr uint32_t RENDER_BLOCK_FRAMES = 4096;
/// The engine reads automation once per block. At 4096 frames that is every 85 ms, so an export moved in slow steps behind
/// what playback did; a song with automation is rendered in blocks as short as playback's.
static constexpr uint32_t AUTOMATED_BLOCK_FRAMES = 256;

static bool hasAutomation(TrackManager& trackManager) {
    auto& playlist = trackManager.getPlaylistModel();
    for (const auto& id : playlist.getLaneIDs())
        if (const auto* lane = playlist.getLane(id))
            for (const auto& curve : lane->automationCurves)
                if (!curve.muted && !curve.getPoints().empty()) return true;
    return false;
}

AudioExporter::AudioExporter(AudioEngine& engine, TrackManager& trackManager)
    : m_engine(engine)
    , m_trackManager(trackManager)
{
}

AudioExporter::Result AudioExporter::bounceToWav(AudioEngine& engine, TrackManager& trackManager,
                                                  double startBeat, double endBeat,
                                                  const std::string& outputPath, int32_t trackId) {
    // Validate beat range
    if (!std::isfinite(startBeat) || !std::isfinite(endBeat)) {
        AudioExporter::Result invalid;
        invalid.outputPath = outputPath;
        invalid.errorMessage = "Invalid beat range: non-finite beat input";
        return invalid;
    }
    if (endBeat <= startBeat) {
        AudioExporter::Result invalid;
        invalid.outputPath = outputPath;
        invalid.errorMessage = "Invalid beat range: endBeat must be greater than startBeat";
        return invalid;
    }

    // Isolated track bounce: delegate to engine's bounceRangeToWav which uses
    // AudioRenderer::renderBlock + processArsenalUnits (no master stage).
    if (trackId >= 0) {
        Result result;
        result.outputPath = outputPath;
        trackManager.buildAndShareSlotMap();
        if (auto slotMap = trackManager.getChannelSlotMapShared()) {
            engine.setChannelSlotMap(slotMap);
        } else {
            result.errorMessage = "Isolated track bounce failed: missing channel slot map";
            return result;
        }
        bool ok = engine.bounceRangeToWav(startBeat, endBeat, outputPath, trackId);
        if (!ok) {
            result.errorMessage = "Isolated track bounce failed";
            return result;
        }
        result.success = true;
        const double bpm = std::max(static_cast<double>(engine.getBPM()), 1.0);
        result.durationSeconds = (endBeat - startBeat) * 60.0 / bpm;
        result.framesRendered = static_cast<uint64_t>(
            std::ceil(result.durationSeconds * static_cast<double>(engine.getSampleRate())));
        return result;
    }

    AudioExporter exporter(engine, trackManager);
    Config config;
    config.outputPath = outputPath;
    config.startBeat = startBeat;
    config.endBeat = endBeat;
    config.scope = RenderScope::FullSong;
    config.sampleRate = engine.getSampleRate();
    config.bitDepth = BitDepth::Float_32;
    config.numChannels = 2;
    config.tailSeconds = 0.0;
    return exporter.render(config);
}

double AudioExporter::loudnessGainDb(double measuredLufs, double truePeakDbtp, double targetLufs, double ceilingDbtp,
                                     bool& limited) {
    limited = false;
    if (!std::isfinite(measuredLufs) || measuredLufs <= AudioAnalysis::kSilenceDb + 1.0) return 0.0; // nothing to measure
    double gain = targetLufs - measuredLufs;
    if (std::isfinite(truePeakDbtp) && truePeakDbtp > AudioAnalysis::kSilenceDb + 1.0 && truePeakDbtp + gain > ceilingDbtp) {
        gain = ceilingDbtp - truePeakDbtp;
        limited = true;
    }
    return gain;
}

AudioExporter::Result AudioExporter::render(const Config& config) {
    if (config.targetLoudness) {
        // Loudness target: render the range to memory, measure it, apply one gain, then deliver it as the
        // plain render would have (file or block sink). The render itself is the same render.
        Config inner = config;
        inner.targetLoudness = false;
        RenderedAudio audio;
        Result result = renderToBuffer(inner, audio);
        result.outputPath = config.outputPath;
        if (!result.success) return result;
        const auto analysis = analyzeAudio(audio.interleaved, audio.numChannels, audio.sampleRate);
        bool limited = false;
        const double gainDb = loudnessGainDb(analysis.integratedLufs, analysis.truePeakDbtp, config.loudnessTargetLufs,
                                             config.truePeakCeilingdBTP, limited);
        const float gain = static_cast<float>(std::pow(10.0, gainDb / 20.0));
        if (gain != 1.0f)
            for (float& s : audio.interleaved) s *= gain;
        result.loudnessApplied = true;
        result.measuredLufs = analysis.integratedLufs;
        result.loudnessGainDb = gainDb;
        result.loudnessLimitedByPeak = limited;
        result.finalLufs = analysis.integratedLufs > AudioAnalysis::kSilenceDb + 1.0 ? analysis.integratedLufs + gainDb
                                                                                  : analysis.integratedLufs;
        result.peakDb += gainDb;
        result.maxTruePeakdBTP = static_cast<float>(analysis.truePeakDbtp + gainDb);
        Log::info("[Export] Loudness: measured " + std::to_string(analysis.integratedLufs) + " LUFS, gain " +
                  std::to_string(gainDb) + " dB" + (limited ? " (held by the true-peak ceiling)" : ""));

        const uint32_t channels = std::max(1u, audio.numChannels);
        bool ok = true;
        if (config.blockSink) {
            for (uint64_t f = 0; ok && f < audio.frames; f += RENDER_BLOCK_FRAMES) {
                const auto n = static_cast<uint32_t>(std::min<uint64_t>(RENDER_BLOCK_FRAMES, audio.frames - f));
                ok = config.blockSink(audio.interleaved.data() + f * channels, n, channels);
            }
        } else {
            std::ofstream file(config.outputPath, std::ios::binary);
            ok = file && writeWavHeader(file, config, audio.frames);
            for (uint64_t f = 0; ok && f < audio.frames; f += RENDER_BLOCK_FRAMES) {
                const size_t n = static_cast<size_t>(std::min<uint64_t>(RENDER_BLOCK_FRAMES, audio.frames - f));
                const float* block = audio.interleaved.data() + f * channels;
                switch (config.bitDepth) {
                    case BitDepth::PCM_16: ok = writeSamples<int16_t>(file, block, n, channels); break;
                    case BitDepth::PCM_24: ok = writeSamples<int32_t>(file, block, n, channels); break;
                    case BitDepth::Float_32: ok = writeSamples<float>(file, block, n, channels); break;
                }
            }
            if (ok) {
                file.flush();
                ok = file && Aestra::fsyncPath(config.outputPath);
            }
            file.close();
            if (!ok) std::remove(config.outputPath.c_str());
        }
        if (!ok) {
            result.success = false;
            result.errorMessage = config.blockSink ? "Render stopped by the block sink" : "Failed to write audio data";
        }
        return result;
    }

    // The render below drives processBlock by hand: a live device callback stands down for it.
    ManualRenderLease lease(m_engine);
    Result result;
    result.outputPath = config.outputPath;

    if (config.outputPath.empty() && !config.blockSink) {
        result.errorMessage = "No output path specified";
        return result;
    }
    if (config.sampleRate == 0) {
        result.errorMessage = "Invalid sample rate";
        return result;
    }
    if (config.numChannels == 0 || config.numChannels > 64) {
        result.errorMessage = "Invalid channel count";
        return result;
    }

    // Keep-length samplers play pre-rendered copies; an offline render must never fall back
    // to resampling (the file would not match what the producer set), so wait for them.
    if (!m_trackManager.prewarmSamplerKeepLength(true)) {
        result.errorMessage = "Keep-length sampler renders did not finish in time";
        return result;
    }

    // The same for clips that follow the tempo: until its stretched copy is made, one plays with its pitch moved.
    m_trackManager.waitForClipStretches();

    const bool captureChannel = config.captureMixerChannelId != TrackOutputTap::kNoChannel;
    if (captureChannel && config.numChannels != 2) {
        result.errorMessage = "A track-output render needs stereo output";
        return result;
    }

    // Compute render duration from actual playlist
    double startBeat = 0.0;
    double durationBeats = computeRenderDurationBeats(config, startBeat);
    if (durationBeats <= 0.0) {
        switch (config.scope) {
            case RenderScope::FullSong:
                result.errorMessage = "Nothing to render (empty timeline)";
                break;
            case RenderScope::LoopRegion:
                result.errorMessage = "Nothing to render (invalid or empty loop region)";
                break;
            case RenderScope::Selection:
                result.errorMessage = "Nothing to render (no selection range)";
                break;
        }
        return result;
    }

    // Add tail
    double tailBeats = 0.0;
    if (config.tailSeconds > 0.0) {
        double bpm = m_engine.getBPM();
        if (bpm > 0.0) {
            double secondsPerBeat = 60.0 / bpm;
            tailBeats = config.tailSeconds / secondsPerBeat;
        }
    }
    durationBeats += tailBeats;

    // Convert beats to samples
    double bpm = m_engine.getBPM();
    double sampleRate = static_cast<double>(config.sampleRate);
    if (bpm <= 0.0) bpm = 120.0;
    double samplesPerBeat = (sampleRate * 60.0) / bpm;
    uint64_t startSample = static_cast<uint64_t>(startBeat * samplesPerBeat);
    uint64_t totalFrames = static_cast<uint64_t>(durationBeats * samplesPerBeat);

    if (totalFrames == 0) {
        result.errorMessage = "Nothing to render (zero frames)";
        return result;
    }
    // The RIFF/WAV limits, the file and its header only exist for a file render;
    // a block sink (V8-W4) renders the same blocks and keeps them in memory.
    std::ofstream file;
    if (!config.blockSink) {
        int bitsPerSample = static_cast<int>(config.bitDepth);
        uint64_t blockAlign64 = static_cast<uint64_t>(config.numChannels) * static_cast<uint64_t>(bitsPerSample / 8);
        if (blockAlign64 == 0 || blockAlign64 > std::numeric_limits<uint16_t>::max() ||
            totalFrames > std::numeric_limits<uint32_t>::max() / blockAlign64 ||
            36ull + totalFrames * blockAlign64 > std::numeric_limits<uint32_t>::max()) {
            result.errorMessage = "WAV export is too large for RIFF/WAV; use a shorter range or lower format settings";
            return result;
        }

        // Open output file
        file.open(config.outputPath, std::ios::binary);
        if (!file) {
            result.errorMessage = "Cannot open output file: " + config.outputPath;
            return result;
        }

        // Write placeholder WAV header
        if (!writeWavHeader(file, config, totalFrames)) {
            result.errorMessage = "Failed to write WAV header";
            return result;
        }
    }

    // Setup render state
    m_isRendering.store(true, std::memory_order_release);
    m_cancelled.store(false, std::memory_order_release);
    m_peakLevel.store(0.0f, std::memory_order_release);
    m_lastProgressTime = std::chrono::steady_clock::now();
    m_progressInterval = config.progressInterval;

    struct RenderGuard {
        AudioExporter& exporter;
        explicit RenderGuard(AudioExporter& e) : exporter(e) {}
        ~RenderGuard() { exporter.m_isRendering.store(false, std::memory_order_release); }
    } guard(*this);

    Log::info("[Export] Starting render: " + config.outputPath);
    Log::info("[Export] Duration: " + std::to_string(durationBeats) + " beats (" +
              std::to_string(static_cast<double>(totalFrames) / sampleRate) + "s), " +
              "SampleRate: " + std::to_string(config.sampleRate) + ", " +
              "BitDepth: " + bitDepthToString(config.bitDepth));

    // Pre-allocate render buffer — always stereo (processBlock renders 2ch)
    m_renderBufferF.resize(static_cast<size_t>(RENDER_BLOCK_FRAMES) * 2u);
    m_exportDither.setSeed(static_cast<uint32_t>(startSample) ^
                           (static_cast<uint32_t>(config.sampleRate) * 0x9E3779B9u) ^
                           static_cast<uint32_t>(config.bitDepth));

    // Save original engine state
    uint32_t originalSampleRate = m_engine.getSampleRate();
    bool wasPlaying = m_engine.isTransportPlaying();
    uint64_t savedSamplePos = m_engine.getGlobalSamplePos();

    // Preview ducking is a monitoring convenience and must never attenuate an
    // offline render: an audible browser preview during export was measured to
    // duck the exported file by the full configured attenuation
    // (RealtimeExportParityTest, Export_Immune_To_Preview_Ducking).
    const float wasPreviewDuckDb = m_engine.getPreviewDuckingAttenuationDb();
    // The transport loop is a playback convenience: an export renders its range
    // once. Left on, rendering past the loop end (the tail) wrapped back to the
    // loop start and played the arrangement again (#992).
    const bool wasLoopEnabled = m_engine.isLoopEnabled();
    // Pattern mode forces a loop over [0, pattern length) regardless of the transport loop (#996).
    const bool wasPatternMode = m_engine.isPatternPlaybackMode();
    const double wasPatternLength = m_engine.getPatternLengthBeats();
    // Offline export should follow the exact live engine path to avoid render-path
    // mismatches between playback and export.
    const bool wasMetronomeEnabled = m_engine.isMetronomeEnabled();
    const bool wasAuditionEnabled = m_engine.isAuditionModeEnabled();

    // Every setting this render parks is restored on scope exit, including when
    // the render loop unwinds: updateProgress() is a caller callback and may
    // throw, and OfflineRenderGuard alone restored only offlineRenderActive,
    // which would have left the engine on the export rate with the loop off.
    struct EngineStateGuard {
        AudioExporter& self;
        uint32_t savedSampleRate;
        uint64_t savedSamplePos;
        float savedPreviewDuckDb;
        bool savedLoopEnabled;
        bool savedPatternMode;
        double savedPatternLength;
        bool savedMetronomeEnabled;
        bool savedAuditionEnabled;
        bool wasPlaying;
        bool clearPatternSchedule = false; // the render scheduled the timeline (Config::scheduleTimelinePatterns)
        ~EngineStateGuard() {
            self.m_engine.trackOutputTap().disarm();
            self.m_engine.setOfflineRenderActive(false);
            OfflineRenderMode::setActive(false); // sandboxed plugins go back to the real-time hand-off
            // A note still releasing at the range end must not ring into whatever plays next.
            self.m_engine.resetCachedSamplerVoicesRt();
            self.m_engine.setTransportPlaying(false);
            if (clearPatternSchedule) {
                // Take the timeline out again so the next Play starts clean (#1397).
                self.m_trackManager.getPatternPlaybackEngine().clearScheduledInstances();
            }
            const bool rateChanged = self.m_engine.getSampleRate() != savedSampleRate;
            self.m_engine.setSampleRate(savedSampleRate);
            if (rateChanged) self.m_engine.preparePluginsOf(self.m_trackManager);
            self.m_trackManager.setOutputSampleRate(static_cast<double>(savedSampleRate));
            self.m_engine.setGraph(AudioGraphBuilder::buildFromTrackManager(self.m_trackManager));
            self.m_engine.setMetronomeEnabled(savedMetronomeEnabled);
            self.m_engine.setAuditionModeEnabled(savedAuditionEnabled);
            self.m_engine.setLoopEnabled(savedLoopEnabled);
            self.m_engine.setPatternPlaybackMode(savedPatternMode, savedPatternLength);
            // Restore the configured duck depth only; live playback re-smooths the
            // duck gain naturally from the current preview state.
            self.m_engine.setPreviewDuckingAttenuationDb(savedPreviewDuckDb);
            self.m_engine.setGlobalSamplePos(savedSamplePos);
            if (wasPlaying) {
                self.m_engine.setTransportPlaying(true);
            }
        }
    } engineStateGuard{*this, originalSampleRate, savedSamplePos, wasPreviewDuckDb,
                       wasLoopEnabled, wasPatternMode, wasPatternLength, wasMetronomeEnabled, wasAuditionEnabled, wasPlaying};

    // Stop transport for safe offline rendering
    if (wasPlaying) {
        m_engine.setTransportPlaying(false);
        for (int i = 0; i < 20 && m_engine.isTransportPlaying(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }

    m_engine.setSampleRate(config.sampleRate);
    // The plugins too: one still set up for the live rate plays the file at the wrong pitch.
    if (config.sampleRate != originalSampleRate) m_engine.preparePluginsOf(m_trackManager);
    m_trackManager.setOutputSampleRate(sampleRate);
    // Clip start/end samples in AudioGraph are derived from timeline beats at
    // graph-build time. Rebuild after changing the project/output rate or a
    // 48 -> 96 kHz export retains 48 kHz clip bounds and renders silence over
    // the second half of every clip.
    m_engine.setGraph(AudioGraphBuilder::buildFromTrackManager(m_trackManager));

    m_engine.setLoopEnabled(false);
    // The Arsenal leaves the engine in pattern mode; a song export must render the song, not that loop (#996).
    m_engine.setPatternPlaybackMode(false, wasPatternLength);
    m_engine.setMetronomeEnabled(false);
    m_engine.setAuditionModeEnabled(false);
    m_engine.setPreviewDuckingAttenuationDb(0.0f);
    m_engine.resetPreviewDuckForOfflineRender();
    m_engine.setGlobalSamplePos(startSample);
    // Sampler voices ringing from live playback or an earlier render would be mixed into this one.
    m_engine.resetCachedSamplerVoicesRt();
    // Pattern clips reach their instruments through the pattern scheduler, which only Play fills (#1397): put the
    // timeline in for the range this render covers. Not while playing: the live schedule is the one playback
    // resumes with when the guard restores the transport.
    if (config.scheduleTimelinePatterns && !wasPlaying) {
        m_trackManager.getPatternPlaybackEngine().clearScheduledInstances();
        m_trackManager.scheduleTimelineForOfflineRender(startBeat * 60.0 / bpm);
        engineStateGuard.clearPatternSchedule = true;
    }
    if (config.beforeFirstBlock)
        config.beforeFirstBlock();
    m_engine.setTransportPlaying(true);

    // Offline render: track/send gains render snapped to target from frame 0
    // (parity with a warmed live engine and isolated bounces, #745). Restored
    // by engineStateGuard on every exit path.
    m_engine.setOfflineRenderActive(true);
    // The same for inserts: one switched or mixed while stopped must not fade in over the start of the file.
    for (size_t i = 0; i < m_trackManager.getChannelCount(); ++i) {
        if (auto* channel = m_trackManager.getChannel(i)) channel->getEffectChain().restartBlends();
    }
    if (auto* master = m_trackManager.getMasterChannel()) master->getEffectChain().restartBlends();
    // A sandboxed plugin must wait for its helper on every block while rendering: the real-time hand-off drops late blocks and
    // plays them dry, which a render bakes into the audio (OfflineRenderMode.h). Cleared with the engine's flag, on every exit path.
    OfflineRenderMode::setActive(true);
    if (captureChannel) {
        m_engine.trackOutputTap().arm(config.captureMixerChannelId, RENDER_BLOCK_FRAMES, config.captureAfterFader);
    }

    // Zero the render buffer before the first block so stale DSP state from
    // prior playback cannot bleed into the export render.
    std::fill(m_renderBufferF.begin(), m_renderBufferF.end(), 0.0f);

    // Phase 2: clear the engine's true-peak max-hold so the export reading
    // reflects only this render pass, not stale peaks from prior playback.
    m_engine.clearTruePeakHold();

    // Render loop
    uint64_t framesRemaining = totalFrames;
    result.framesRendered = 0;

    // The tail exists to render effect decay past the range end. It must not
    // also render arrangement audio: with the loop off the transport advances
    // linearly, so a clip starting after the range end would be fed into the
    // tail and the export would contain audio the range never asked for (#992).
    // Past the range end the graph is rebuilt without clips, which silences the
    // sources while the mixer topology and effect chains keep processing.
    const uint64_t rangeEndSample = startSample + (tailBeats > 0.0 ? static_cast<uint64_t>(
        (durationBeats - tailBeats) * samplesPerBeat) : totalFrames);
    bool sourcesSilenced = false;

    // Beat-one notes are queued before the first block, so they land on their own frame (#1442).
    m_engine.primeOfflineStart();

    const uint32_t longestBlock = hasAutomation(m_trackManager) ? AUTOMATED_BLOCK_FRAMES : RENDER_BLOCK_FRAMES;
    while (framesRemaining > 0 && !shouldCancel()) {
        const uint64_t position = m_engine.getGlobalSamplePos();
        // Clamp the block so it stops exactly at the range end. Without this the
        // swap happens a whole block late and a clip starting at the boundary
        // bleeds up to RENDER_BLOCK_FRAMES of audio into the tail.
        uint64_t blockLimit = std::min<uint64_t>(longestBlock, framesRemaining);
        if (!sourcesSilenced && position < rangeEndSample) {
            blockLimit = std::min<uint64_t>(blockLimit, rangeEndSample - position);
        } else if (!sourcesSilenced) {
            m_engine.setGraph(AudioGraphBuilder::buildFromTrackManager(m_trackManager, /*includeClips=*/false));
            sourcesSilenced = true;
        }
        uint32_t framesThisBlock = static_cast<uint32_t>(blockLimit);

        // Master bounce: use full live engine path with master stage
        m_engine.trackOutputTap().clearBlock();
        m_engine.processBlock(m_renderBufferF.data(), nullptr, framesThisBlock, 0.0);
        m_engine.performNonRealtimeMaintenance();
        if (captureChannel) {
            // The channel's own output replaces the master mix as this block's audio;
            // a channel that did not render this block (no such channel) is silence.
            const auto& tap = m_engine.trackOutputTap();
            const size_t samples = static_cast<size_t>(framesThisBlock) * 2u;
            if (tap.frames() == framesThisBlock) {
                std::copy(tap.block(), tap.block() + samples, m_renderBufferF.begin());
            } else {
                std::fill_n(m_renderBufferF.begin(), samples, 0.0f);
            }
        }

        // Track peak level
        float blockPeak = calculatePeakDb(m_renderBufferF.data(), framesThisBlock, config.numChannels);
        m_peakLevel.store(std::max(m_peakLevel.load(std::memory_order_relaxed), blockPeak),
                          std::memory_order_relaxed);

        // Deliver the block: to the caller's sink (memory render), or quantised
        // into the file.
        bool writeOk = false;
        if (config.blockSink) {
            writeOk = config.blockSink(m_renderBufferF.data(), framesThisBlock, config.numChannels);
        } else
        switch (config.bitDepth) {
            case BitDepth::PCM_16:
                writeOk = writeSamples<int16_t>(file, m_renderBufferF.data(), framesThisBlock, config.numChannels);
                break;
            case BitDepth::PCM_24:
                writeOk = writeSamples<int32_t>(file, m_renderBufferF.data(), framesThisBlock, config.numChannels);
                break;
            case BitDepth::Float_32:
                writeOk = writeSamples<float>(file, m_renderBufferF.data(), framesThisBlock, config.numChannels);
                break;
        }

        if (!writeOk) {
            result.errorMessage = config.blockSink ? "Render stopped by the block sink" : "Failed to write audio data";
            break;
        }

        // Advance position
        framesRemaining -= framesThisBlock;
        result.framesRendered += framesThisBlock;

        // Update progress
        float progress = static_cast<float>(result.framesRendered) / static_cast<float>(totalFrames);
        updateProgress(progress);
    }

    // Engine state is restored by engineStateGuard when this scope exits.

    // Check if render completed successfully
    if (framesRemaining == 0 && result.framesRendered > 0) {
        result.success = true;
    }

    if (!result.success) {
        if (shouldCancel()) {
            result.errorMessage = "Render cancelled by user";
        } else if (!config.blockSink || result.errorMessage.empty()) {
            // A sink that stopped the render has already said so; a file render
            // keeps its established generic message.
            result.errorMessage = "Render failed during audio processing";
        }
    }

    if (result.errorMessage.empty()) {
      if (!config.blockSink) {
        // Rewrite WAV header with actual frame count
        file.seekp(0, std::ios::beg);
        writeWavHeader(file, config, result.framesRendered);
        file.flush();
        if (!file || !Aestra::fsyncPath(config.outputPath)) {
            result.errorMessage = "Failed to sync exported WAV to disk";
            result.success = false;
            file.close();
            std::remove(config.outputPath.c_str());
            updateProgress(1.0f);
            return result;
        }
        file.close();
#ifndef _WIN32
        if (!Aestra::fsyncParentDirectory(config.outputPath)) {
            Log::warning("[Export] Failed to sync exported WAV directory; keeping completed export");
        }
#endif
      }

        result.success = true;
        result.durationSeconds = static_cast<double>(result.framesRendered) / config.sampleRate;
        float peak = m_peakLevel.load(std::memory_order_relaxed);
        result.peakDb = peak > 0.0f ? 20.0 * std::log10(peak) : -96.0;

        // Phase 2: capture true-peak metrics measured during the export
        // (engine's meter ran throughout processBlock).
        result.maxTruePeakdBTP = m_engine.getMaxTruePeakdBTP();

        if (config.validateTruePeak && result.maxTruePeakdBTP > config.truePeakCeilingdBTP) {
            result.truePeakCeilingExceeded = true;
            const std::string msg =
                "[Export] True peak " + std::to_string(result.maxTruePeakdBTP) +
                " dBTP exceeds ceiling " + std::to_string(config.truePeakCeilingdBTP) + " dBTP";
            if (config.failOnTruePeakExceeded) {
                Log::error(msg + " \u2014 export aborted");
                result.errorMessage = msg;
                result.success = false;
                if (!config.blockSink) {
                    std::remove(config.outputPath.c_str());
                }
            } else {
                Log::warning(msg);
            }
        }

        if (result.success) {
            Log::info("[Export] Render complete: " + std::to_string(result.framesRendered) +
                      " frames, peak: " + std::to_string(result.peakDb) + " dB, true peak: " +
                      std::to_string(result.maxTruePeakdBTP) + " dBTP");
        }
    } else if (!config.blockSink) {
        file.close();
        std::remove(config.outputPath.c_str());
    }

    updateProgress(1.0f);
    return result;
}

AudioExporter::Result AudioExporter::renderToBuffer(Config config, RenderedAudio& out) {
    out = RenderedAudio{};
    out.sampleRate = config.sampleRate;
    out.numChannels = config.numChannels;
    config.blockSink = [&out](const float* interleaved, uint32_t frames, uint32_t channels) {
        out.interleaved.insert(out.interleaved.end(), interleaved,
                               interleaved + static_cast<size_t>(frames) * channels);
        return true;
    };
    Result result = render(config);
    out.frames = result.framesRendered;
    return result;
}

double AudioExporter::computeRenderDurationBeats(const Config& config, double& outStartBeat) {
    auto& playlist = m_trackManager.getPlaylistModel();
    double totalBeats = playlist.getTotalDurationBeats();

    switch (config.scope) {
        case RenderScope::FullSong:
            if (config.endBeat > config.startBeat) {
                outStartBeat = std::max(0.0, config.startBeat);
                const double boundedEndBeat =
                    (totalBeats > 0.0) ? std::min(config.endBeat, totalBeats)
                                       : config.endBeat;
                const double duration = boundedEndBeat - outStartBeat;
                return duration > 0.0 ? duration : 0.0;
            }
            outStartBeat = 0.0;
            return totalBeats > 0.0 ? totalBeats : 0.0;

        case RenderScope::LoopRegion: {
            double loopStart = m_engine.getLoopStartBeat();
            double loopEnd = m_engine.getLoopEndBeat();
            if (loopEnd > loopStart) {
                outStartBeat = loopStart;
                return loopEnd - loopStart;
            }
            return 0.0;
        }

        case RenderScope::Selection: {
            double bpm = m_engine.getBPM();
            if (bpm <= 0.0) bpm = 120.0;
            double secondsPerBeat = 60.0 / bpm;
            outStartBeat = config.startTimeSeconds / secondsPerBeat;
            double endBeat = config.endTimeSeconds / secondsPerBeat;
            double dur = endBeat - outStartBeat;
            return dur > 0.0 ? dur : 0.0;
        }
    }
    return 0.0;
}

bool AudioExporter::writeWavHeader(std::ofstream& file, const Config& config, uint64_t totalFrames) {
    if (!file) return false;

    int bitsPerSample = static_cast<int>(config.bitDepth);
    int bytesPerSample = bitsPerSample / 8;

    uint64_t byteRate64 = static_cast<uint64_t>(config.sampleRate) * config.numChannels * bytesPerSample;
    uint64_t blockAlign64 = static_cast<uint64_t>(config.numChannels) * bytesPerSample;
    if (config.numChannels == 0 || blockAlign64 == 0 ||
        blockAlign64 > std::numeric_limits<uint16_t>::max() ||
        byteRate64 > std::numeric_limits<uint32_t>::max() ||
        totalFrames > std::numeric_limits<uint64_t>::max() / blockAlign64) {
        return false;
    }

    uint64_t dataSize64 = totalFrames * blockAlign64;
    if (dataSize64 > std::numeric_limits<uint32_t>::max() ||
        36ull + dataSize64 > std::numeric_limits<uint32_t>::max()) {
        return false;
    }

    uint32_t byteRate = static_cast<uint32_t>(byteRate64);
    uint16_t blockAlign = static_cast<uint16_t>(blockAlign64);
    uint32_t dataSize = static_cast<uint32_t>(dataSize64);
    uint32_t fileSize = 36 + dataSize;

    uint16_t audioFormat = (config.bitDepth == BitDepth::Float_32) ? 3 : 1;

    file.write("RIFF", 4);
    file.write(reinterpret_cast<const char*>(&fileSize), 4);
    file.write("WAVE", 4);

    file.write("fmt ", 4);
    uint32_t fmtSize = 16;
    file.write(reinterpret_cast<const char*>(&fmtSize), 4);
    file.write(reinterpret_cast<const char*>(&audioFormat), 2);

    uint16_t numChannels = static_cast<uint16_t>(config.numChannels);
    file.write(reinterpret_cast<const char*>(&numChannels), 2);
    file.write(reinterpret_cast<const char*>(&config.sampleRate), 4);
    file.write(reinterpret_cast<const char*>(&byteRate), 4);
    file.write(reinterpret_cast<const char*>(&blockAlign), 2);
    file.write(reinterpret_cast<const char*>(&bitsPerSample), 2);

    file.write("data", 4);
    file.write(reinterpret_cast<const char*>(&dataSize), 4);

    return file.good();
}

template<typename SampleType>
bool AudioExporter::writeSamples(std::ofstream& file, const float* buffer,
                                  size_t frames, uint32_t channels) {
    if constexpr (std::is_same_v<SampleType, float>) {
        file.write(reinterpret_cast<const char*>(buffer),
                   frames * channels * sizeof(float));
    } else if constexpr (std::is_same_v<SampleType, int16_t>) {
        std::vector<int16_t> converted(frames * channels);
        for (size_t i = 0; i < frames * channels; ++i) {
            converted[i] = ExportQuantization::quantizePcm16Dithered(buffer[i], m_exportDither);
        }
        file.write(reinterpret_cast<const char*>(converted.data()),
                   converted.size() * sizeof(int16_t));
    } else if constexpr (std::is_same_v<SampleType, int32_t>) {
        std::vector<uint8_t> converted(frames * channels * 3);
        for (size_t i = 0; i < frames * channels; ++i) {
            const int32_t packed24 = ExportQuantization::quantizePcm24Dithered(buffer[i], m_exportDither);
            ExportQuantization::storePcm24LittleEndian(packed24, converted.data() + i * 3);
        }
        file.write(reinterpret_cast<const char*>(converted.data()), converted.size());
    }

    return file.good();
}

void AudioExporter::updateProgress(float percent) {
    auto now = std::chrono::steady_clock::now();
    auto elapsed = now - m_lastProgressTime;
    if (elapsed >= m_progressInterval) {
        m_lastProgressTime = now;
        if (m_progressCallback) {
            m_progressCallback(percent);
        }
    }
}

bool AudioExporter::shouldCancel() {
    if (m_cancelCheck) {
        return m_cancelCheck();
    }
    return m_cancelled.load(std::memory_order_acquire);
}

float AudioExporter::calculatePeakDb(const float* buffer, size_t frames, uint32_t channels) {
    float peak = 0.0f;
    for (size_t i = 0; i < frames * channels; ++i) {
        peak = std::max(peak, std::abs(buffer[i]));
    }
    return peak;
}

std::string AudioExporter::getDefaultExportName(const std::string& projectPath) {
    if (projectPath.empty()) {
        return "Aestra_Export.wav";
    }
    std::filesystem::path path(projectPath);
    std::string stem = path.stem().string();
    return stem + "_Export.wav";
}

std::vector<AudioExporter::BitDepth> AudioExporter::getSupportedBitDepths() {
    return {BitDepth::PCM_16, BitDepth::PCM_24, BitDepth::Float_32};
}

std::string AudioExporter::bitDepthToString(BitDepth depth) {
    switch (depth) {
        case BitDepth::PCM_16: return "16-bit PCM";
        case BitDepth::PCM_24: return "24-bit PCM";
        case BitDepth::Float_32: return "32-bit Float";
        default: return "Unknown";
    }
}

} // namespace Audio
} // namespace Aestra

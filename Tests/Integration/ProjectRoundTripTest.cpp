// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "../../Source/Core/AutosavePatience.h"
#include "../../Source/Core/PluginSaveNotice.h"
#include "../../Source/Core/ProjectSerializer.h"
#include "../AestraCore/include/AestraLog.h"
#include "../Support/TestTempDirectory.h"
#include "Commands/TrimClipCommand.h"
#include "Core/JournalCodec.h"
#include "Models/ClipSource.h"
#include "Models/PatternSource.h"
#include "Models/TrackManager.h"
#include "Plugin/PluginHost.h"

#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace {

// Minimal PCM 16-bit mono WAV writer (enough to satisfy SourceManager file loading).
bool writeMinimalWavMono16(const std::filesystem::path& path, int sampleRate, int numSamples) {
    if (sampleRate <= 0 || numSamples <= 0)
        return false;

    const int numChannels = 1;
    const int bitsPerSample = 16;
    const int bytesPerSample = bitsPerSample / 8;
    const int blockAlign = numChannels * bytesPerSample;
    const int byteRate = sampleRate * blockAlign;
    const std::uint32_t dataSize = static_cast<std::uint32_t>(numSamples * blockAlign);

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        return false;

    auto writeU32 = [&](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    auto writeU16 = [&](std::uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };

    // RIFF header
    out.write("RIFF", 4);
    writeU32(36u + dataSize);
    out.write("WAVE", 4);

    // fmt chunk
    out.write("fmt ", 4);
    writeU32(16); // PCM
    writeU16(1);  // audio format = PCM
    writeU16(numChannels);
    writeU32(static_cast<std::uint32_t>(sampleRate));
    writeU32(static_cast<std::uint32_t>(byteRate));
    writeU16(static_cast<std::uint16_t>(blockAlign));
    writeU16(static_cast<std::uint16_t>(bitsPerSample));

    // data chunk
    out.write("data", 4);
    writeU32(dataSize);

    // Samples: simple ramp (non-zero)
    for (int i = 0; i < numSamples; ++i) {
        std::int16_t s = static_cast<std::int16_t>((i % 200) * 100);
        out.write(reinterpret_cast<const char*>(&s), sizeof(s));
    }

    return true;
}

void require(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        std::exit(1);
    }
}

using Aestra::Audio::IPluginInstance;
using Aestra::Audio::MidiBuffer;
using Aestra::Audio::PluginFormat;
using Aestra::Audio::PluginInfo;
using Aestra::Audio::PluginParameter;
using Aestra::Audio::PluginType;

class RoundTripOopPlugin final : public IPluginInstance {
public:
    RoundTripOopPlugin() {
        m_info.id = "test.roundtrip-oop";
        m_info.name = "test.roundtrip-oop";
        m_info.vendor = "Aestra Tests";
        m_info.version = "1.0";
        m_info.category = "Test";
        m_info.format = PluginFormat::Internal;
        m_info.type = PluginType::Effect;
        m_info.numAudioInputs = 2;
        m_info.numAudioOutputs = 2;
    }

    bool initialize(double, uint32_t) override { return true; }
    void shutdown() override {}
    void activate() override {}
    void deactivate() override {}
    bool isActive() const override { return true; }

    std::vector<PluginParameter> getParameters() const override { return {}; }
    uint32_t getParameterCount() const override { return 0; }
    float getParameter(uint32_t) const override { return 0.0f; }
    void setParameter(uint32_t, float) override {}
    std::string getParameterDisplay(uint32_t) const override { return {}; }

    bool isOutOfProcess() const noexcept override { return true; }
    void process(const float* const* inputs, float** outputs, uint32_t, uint32_t numOutputChannels, uint32_t numFrames,
                 const MidiBuffer*, MidiBuffer*) override {
        for (uint32_t ch = 0; ch < numOutputChannels; ++ch) {
            for (uint32_t i = 0; i < numFrames; ++i)
                outputs[ch][i] = inputs ? inputs[ch][i] : 0.0f;
        }
    }
    bool saveStateWithResult(std::vector<uint8_t>& out) const override {
        saveCalls.fetch_add(1, std::memory_order_relaxed);
        entered.store(true, std::memory_order_release);
        if (gate != nullptr) {
            std::unique_lock<std::mutex> lock(mutex);
            wakeCv.wait(lock, [&] { return gate->load(std::memory_order_acquire); });
        }
        if (crashesOverSave) crashed = true;
        if (!succeeds || crashed)
            return false;
        out = blob;
        return true;
    }

    void releaseGate() {
        if (gate != nullptr) {
            std::lock_guard<std::mutex> lock(mutex);
            gate->store(true, std::memory_order_release);
        }
        wakeCv.notify_all();
    }
    std::vector<uint8_t> saveState() const override { return blob; }
    bool loadState(const std::vector<uint8_t>&) override { return true; }

    bool hasEditor() const override { return false; }
    bool openEditor(void*) override { return false; }
    void closeEditor() override {}
    bool isEditorOpen() const override { return false; }
    std::pair<int, int> getEditorSize() const override { return {0, 0}; }
    bool resizeEditor(int, int) override { return false; }

    const PluginInfo& getInfo() const override { return m_info; }
    uint32_t getLatencySamples() const override { return 0; }
    uint32_t getTailSamples() const override { return 0; }
    WatchdogStats getWatchdogStats() const override { return {}; }
    void resetWatchdog() override {}
    bool isBypassedByWatchdog() const override { return false; }
    bool isCrashed() const override { return crashed; }

    std::vector<uint8_t> blob{0x01, 0x02, 0x03};
    mutable std::atomic<int> saveCalls{0};
    bool crashesOverSave{false}; ///< a plugin that does not answer is marked crashed by the save that asked it
    mutable std::atomic<bool> crashed{false};
    bool succeeds{true};
    std::atomic<bool>* gate{nullptr};
    mutable std::atomic<bool> entered{false};
    mutable std::mutex mutex;
    mutable std::condition_variable wakeCv;

private:
    PluginInfo m_info;
};

} // namespace

int main() {
    using namespace Aestra::Audio;

    const Aestra::Tests::ScopedTempDirectory tempDirScope{"ProjectRoundTrip"};
    const auto& tempDir = tempDirScope.path();
    const auto wavPath = tempDir / "test.wav";
    const auto projectPath = tempDir / "project.aes";
    const auto autosavePath = tempDir / "autosave.aes";
    const auto negativeOffsetPath = tempDir / "negative-offset.aes";

    std::cout << "[INFO] TempDir: " << tempDir.string() << "\n";
    std::cout << "[INFO] Writing WAV...\n";
    require(writeMinimalWavMono16(wavPath, 48000, 4800), "Failed to write test WAV");
    std::cout << "[INFO] WAV written: " << wavPath.string() << "\n";

    // --- Arrange: create a tiny project state
    auto tm1 = std::make_shared<TrackManager>();
    tm1->getPlaylistModel().setPatternManager(&tm1->getPatternManager());

    auto& sm1 = tm1->getSourceManager();
    ClipSourceID srcId = sm1.getOrCreateSource(wavPath.string());
    require(srcId.value != 0, "SourceManager failed to create/load source");

    AudioSlicePayload payload;
    payload.audioSourceId = srcId;
    payload.slices.push_back({0.0, 2400.0});

    PatternID patId = tm1->getPatternManager().createAudioPattern("TestPattern", 4.0, payload);
    require(patId.value != 0, "PatternManager failed to create audio pattern");
    tm1->getPatternManager().applyPatch(patId, [](PatternSource& p) { p.explicitLengthBeats = 12.0; });

    auto& playlist1 = tm1->getPlaylistModel();
    playlist1.setBPM(128.0);

    PlaylistLaneID lane1Id = playlist1.createLane("Lane 1");
    require(lane1Id.isValid(), "Failed to create lane 1");
    auto* channel1 = tm1->addChannel("Lane 1");
    require(channel1 != nullptr, "Failed to create channel 1");

    PlaylistLaneID lane2Id = playlist1.createLane("Lane 2");
    require(lane2Id.isValid(), "Failed to create lane 2");
    auto* channel2Src = tm1->addChannel("Lane 2");
    require(channel2Src != nullptr, "Failed to create channel 2");

    if (auto* lane = playlist1.getLane(lane1Id)) {
        lane->volume = 0.75f;
        lane->pan = -0.25f;
        lane->muted = false;
        lane->solo = false;
    }
    channel1->setVolume(0.75f);
    channel1->setPan(-0.25f);
    channel1->setMute(false);
    channel1->setSolo(false);

    if (auto* lane = playlist1.getLane(lane2Id)) {
        lane->volume = 0.65f;
        lane->pan = 0.15f;
        lane->muted = false;
        lane->solo = false;
    }
    channel2Src->setVolume(0.65f);
    channel2Src->setPan(0.15f);
    channel2Src->setMute(false);
    channel2Src->setSolo(false);

    ClipInstanceID clipId = playlist1.addClipFromPattern(lane1Id, patId, 0.0, 4.0);
    require(clipId.isValid(), "Failed to add clip from pattern");

    if (auto* clip = playlist1.getClip(clipId)) {
        clip->durationSeconds = playlist1.beatToSeconds(4.0);
        clip->sourceOffsetSeconds = 0.0;
        clip->edits.gainLinear = 0.9f;
        clip->edits.pan = 0.1f;
        clip->edits.muted = false;
        clip->edits.playbackRate = 1.0f;
        clip->edits.fadeInBeats = 0.0;
        clip->edits.fadeOutBeats = 0.0;
        clip->edits.sourceStart = 0.0;
    }

    // Exercise the same explicit command variant used when the UI releases a
    // live left-edge trim, then carry that state through both save paths.
    const double expectedTrimStartBeat = 1.0;
    const double expectedTrimDurationBeats = 3.0;
    const double expectedTrimDurationSeconds = playlist1.beatToSeconds(expectedTrimDurationBeats);
    const double expectedTrimSourceOffsetSeconds = playlist1.beatToSeconds(expectedTrimStartBeat);
    tm1->setModified(false);
    tm1->getCommandHistory().pushAndExecute(std::make_shared<TrimClipCommand>(
        playlist1, clipId, 0.0, 4.0, 0.0, playlist1.beatToSeconds(4.0), expectedTrimStartBeat, 4.0));
    require(tm1->isModified(), "UI-style trim command did not dirty the project before serialization");

    channel1->setMainOutputId(channel2Src->getChannelId());
    AudioRoute audibleSend{};
    audibleSend.targetChannelId = channel2Src->getChannelId();
    audibleSend.gain = 0.5f;
    audibleSend.pan = -0.2f;
    audibleSend.postFader = false;
    audibleSend.mute = false;
    audibleSend.sidechainOnly = false;
    channel1->addSend(audibleSend);

    AudioRoute sidechainSend{};
    sidechainSend.targetChannelId = channel2Src->getChannelId();
    sidechainSend.gain = 1.0f;
    sidechainSend.pan = 0.0f;
    sidechainSend.postFader = true;
    sidechainSend.mute = false;
    sidechainSend.sidechainOnly = true;
    channel1->addSend(sidechainSend);

    // --- Autosave-style path: serialize compact (indent=0) + atomic write
    std::string autosaveContents;
    {
        std::cout << "[INFO] Serializing (indent=0) + atomic write (autosave)...\n";
        auto ser = ProjectSerializer::serialize(tm1, 128.0, 1.234, 0);
        require(ser.ok, "ProjectSerializer::serialize failed");
        require(!ser.contents.empty(), "ProjectSerializer::serialize produced empty output");
        autosaveContents = ser.contents;
        require(ProjectSerializer::writeAtomically(autosavePath.string(), ser.contents),
                "ProjectSerializer::writeAtomically failed");
        std::cout << "[INFO] Autosave written: " << autosavePath.string() << " (" << ser.contents.size() << " bytes)\n";

        // SPEC-033 pin: the journal codec's canonical hash must equal the
        // serializer's integrity hash for the same tree, or replay chains
        // would never verify against serializer-stamped snapshots.
        {
            Aestra::JSON root = Aestra::JSON::parse(ser.contents);
            require(root.isObject() && root.has("integrity"), "serialized output carries an integrity slot");
            const std::string stamped = root["integrity"]["hash"].asString();
            require(!stamped.empty(), "serializer stamped a non-empty integrity hash");
            require(Aestra::Audio::JournalCodec::canonicalHashHex(root) == stamped,
                    "JournalCodec canonical hash must match the serializer integrity hash");
            std::cout << "[INFO] JournalCodec hash parity with serializer integrity verified\n";
        }
    }

    // --- Canonical save path: pretty-printed save (indent=2) + atomic write internally
    std::cout << "[INFO] Saving canonical project...\n";
    require(ProjectSerializer::save(projectPath.string(), tm1, 128.0, 1.234), "ProjectSerializer::save failed");
    std::cout << "[INFO] Canonical project saved: " << projectPath.string() << "\n";

    auto historyAfterFirstSave = ProjectSerializer::listHistory(projectPath.string());
    require(historyAfterFirstSave.size() == 1, "Expected first canonical save to create one history snapshot");
    require(std::filesystem::exists(historyAfterFirstSave[0].path), "History snapshot path missing after first save");

    std::cout << "[INFO] Saving canonical project a second time to validate unique history snapshots...\n";
    require(ProjectSerializer::save(projectPath.string(), tm1, 128.0, 2.345), "Second ProjectSerializer::save failed");
    auto historyAfterSecondSave = ProjectSerializer::listHistory(projectPath.string());
    require(historyAfterSecondSave.size() >= 2, "Expected second canonical save to create another history snapshot");
    require(historyAfterSecondSave[0].path != historyAfterSecondSave[1].path,
            "Project history snapshots collided across consecutive saves");

    // --- Act: load into a fresh TrackManager (avoids cross-contamination; current loader clears only some subsystems)
    auto tm2 = std::make_shared<TrackManager>();
    tm2->getPlaylistModel().setPatternManager(&tm2->getPatternManager());

    std::cout << "[INFO] Loading canonical project...\n";
    ProjectSerializer::LoadResult loadResult = ProjectSerializer::load(projectPath.string(), tm2);
    require(loadResult.ok, "ProjectSerializer::load failed");
    std::cout << "[INFO] Canonical project loaded.\n";

    // --- Assert: verify key invariants
    require(std::abs(loadResult.tempo - 128.0) < 1e-9, "Tempo did not roundtrip");
    require(std::abs(loadResult.playhead - 2.345) < 1e-9, "Playhead did not roundtrip");

    auto& playlist2 = tm2->getPlaylistModel();
    require(playlist2.getLaneCount() == 2, "Lane count mismatch after load");
    require(tm2->getChannelCount() == 2, "Channel count mismatch after load");

    PlaylistLaneID loadedLane1Id = playlist2.getLaneId(0);
    const auto* loadedLane1 = playlist2.getLane(loadedLane1Id);
    require(loadedLane1 != nullptr, "Loaded lane 1 missing");
    require(loadedLane1->name == "Lane 1", "Lane 1 name mismatch after load");
    require(std::abs(loadedLane1->volume - 0.75f) < 1e-6f, "Lane 1 volume mismatch after load");
    require(std::abs(loadedLane1->pan - (-0.25f)) < 1e-6f, "Lane 1 pan mismatch after load");

    require(loadedLane1->clips.size() == 1, "Clip count mismatch after load");
    const auto& loadedClip = loadedLane1->clips[0];
    require(std::abs(loadedClip.startBeat - expectedTrimStartBeat) < 1e-9,
            "Trimmed clip start mismatch after canonical load");
    require(std::abs(loadedClip.durationBeats - expectedTrimDurationBeats) < 1e-9,
            "Trimmed clip beat duration mismatch after canonical load");
    require(std::abs(loadedClip.durationSeconds - expectedTrimDurationSeconds) < 1e-9,
            "Trimmed clip second duration mismatch after canonical load");
    require(std::abs(loadedClip.sourceOffsetSeconds - expectedTrimSourceOffsetSeconds) < 1e-9,
            "Trimmed clip source offset mismatch after canonical load");
    require(std::abs(loadedClip.edits.gainLinear - 0.9f) < 1e-6f, "Clip gain mismatch after load");

    PlaylistLaneID loadedLane2Id = playlist2.getLaneId(1);
    const auto* loadedLane2 = playlist2.getLane(loadedLane2Id);
    require(loadedLane2 != nullptr, "Loaded lane 2 missing");
    require(loadedLane2->name == "Lane 2", "Lane 2 name mismatch after load");
    require(std::abs(loadedLane2->volume - 0.65f) < 1e-6f, "Lane 2 volume mismatch after load");
    require(std::abs(loadedLane2->pan - 0.15f) < 1e-6f, "Lane 2 pan mismatch after load");
    require(loadedLane2->clips.empty(), "Lane 2 should not gain clips after load");

    const auto* loadedChannel1 = tm2->getChannel(0);
    require(loadedChannel1 != nullptr, "Loaded channel 1 missing");
    require(loadedChannel1->getName() == "Lane 1", "Channel 1 name mismatch after load");
    require(std::abs(loadedChannel1->getVolume() - 0.75f) < 1e-6f, "Channel 1 volume mismatch after load");
    require(std::abs(loadedChannel1->getPan() - (-0.25f)) < 1e-6f, "Channel 1 pan mismatch after load");

    const auto* loadedChannel2 = tm2->getChannel(1);
    require(loadedChannel2 != nullptr, "Loaded channel 2 missing");
    require(loadedChannel2->getName() == "Lane 2", "Channel 2 name mismatch after load");
    require(std::abs(loadedChannel2->getVolume() - 0.65f) < 1e-6f, "Channel 2 volume mismatch after load");
    require(std::abs(loadedChannel2->getPan() - 0.15f) < 1e-6f, "Channel 2 pan mismatch after load");

    require(loadedChannel1->getMainOutputId() == loadedChannel2->getChannelId(),
            "Main output destination mismatch after load");
    const auto loadedSends = loadedChannel1->getSends();
    require(loadedSends.size() == 2, "Send count mismatch after load");
    require(loadedSends[0].targetChannelId == loadedChannel2->getChannelId(),
            "Audible send target mismatch after load");
    require(std::abs(loadedSends[0].gain - 0.5f) < 1e-6f, "Audible send gain mismatch after load");
    require(std::abs(loadedSends[0].pan - (-0.2f)) < 1e-6f, "Audible send pan mismatch after load");
    require(loadedSends[0].postFader == false, "Audible send tap mismatch after load");
    require(loadedSends[0].sidechainOnly == false, "Audible send sidechain flag mismatch after load");
    require(loadedSends[1].targetChannelId == loadedChannel2->getChannelId(),
            "Sidechain send target mismatch after load");
    require(loadedSends[1].postFader == true, "Sidechain send tap mismatch after load");
    require(loadedSends[1].sidechainOnly == true, "Sidechain send flag mismatch after load");

    auto patterns2 = tm2->getPatternManager().getAllPatterns();
    require(patterns2.size() == 1, "Pattern count mismatch after load");
    require(patterns2[0] != nullptr && patterns2[0]->name == "TestPattern", "Pattern name mismatch after load");
    require(std::abs(patterns2[0]->lengthBeats - 4.0) < 1e-9, "Pattern length mismatch after load");
    require(std::abs(patterns2[0]->explicitLengthBeats - 12.0) < 1e-9,
            "Pattern explicit length mismatch after load");

    auto srcIds2 = tm2->getSourceManager().getAllSourceIDs();
    require(srcIds2.size() == 1, "Source count mismatch after load");

    // --- Act/Assert (autosave-style): load compact autosave and validate same invariants
    auto tm3 = std::make_shared<TrackManager>();
    tm3->getPlaylistModel().setPatternManager(&tm3->getPatternManager());

    std::cout << "[INFO] Loading autosave project...\n";
    ProjectSerializer::LoadResult autosaveLoadResult = ProjectSerializer::load(autosavePath.string(), tm3);
    require(autosaveLoadResult.ok, "ProjectSerializer::load failed for autosave path");
    std::cout << "[INFO] Autosave project loaded.\n";
    require(std::abs(autosaveLoadResult.tempo - 128.0) < 1e-9, "Autosave tempo did not roundtrip");
    require(std::abs(autosaveLoadResult.playhead - 1.234) < 1e-9, "Autosave playhead did not roundtrip");
    require(tm3->getChannelCount() == 2, "Autosave channel count mismatch");
    const auto* autosaveChannel1 = tm3->getChannel(0);
    const auto* autosaveChannel2 = tm3->getChannel(1);
    require(autosaveChannel1 != nullptr && autosaveChannel2 != nullptr, "Autosave channels missing");
    require(autosaveChannel1->getMainOutputId() == autosaveChannel2->getChannelId(),
            "Autosave main output destination mismatch");
    const auto autosaveSends = autosaveChannel1->getSends();
    require(autosaveSends.size() == 2, "Autosave send count mismatch");
    require(autosaveSends[0].postFader == false && autosaveSends[0].sidechainOnly == false,
            "Autosave audible send mismatch");
    require(autosaveSends[1].postFader == true && autosaveSends[1].sidechainOnly == true,
            "Autosave sidechain send mismatch");

    const auto* autosaveLane = tm3->getPlaylistModel().getLane(tm3->getPlaylistModel().getLaneId(0));
    require(autosaveLane != nullptr && autosaveLane->clips.size() == 1, "Autosave trimmed clip missing");
    const auto& autosaveClip = autosaveLane->clips[0];
    require(std::abs(autosaveClip.startBeat - expectedTrimStartBeat) < 1e-9,
            "Trimmed clip start mismatch after autosave load");
    require(std::abs(autosaveClip.durationSeconds - expectedTrimDurationSeconds) < 1e-9,
            "Trimmed clip duration mismatch after autosave load");
    require(std::abs(autosaveClip.sourceOffsetSeconds - expectedTrimSourceOffsetSeconds) < 1e-9,
            "Trimmed clip source offset mismatch after autosave load");

    // Pre-explicitLength projects carry no key: the stored length migrates
    // into the explicit floor (a present value, even 0, is kept as-is). Strip
    // the key from a copy of the autosave and load that.
    std::string legacyContents = autosaveContents;
    const std::string explicitKey = "\"explicitLength\":";
    const size_t explicitKeyAt = legacyContents.find(explicitKey);
    require(explicitKeyAt != std::string::npos, "Serialized explicitLength missing for legacy strip");
    const size_t explicitValueAt = explicitKeyAt + explicitKey.size();
    const size_t explicitValueEnd = legacyContents.find_first_of(",}", explicitValueAt);
    require(explicitValueEnd != std::string::npos, "Serialized explicitLength terminator missing");
    legacyContents.erase(explicitKeyAt, explicitValueEnd - explicitKeyAt + 1); // key, value and comma
    const auto legacyPath = tempDir / "legacy-no-explicit.aes";
    require(ProjectSerializer::writeAtomically(legacyPath.string(), legacyContents),
            "Failed to write legacy project");
    auto tm5 = std::make_shared<TrackManager>();
    tm5->getPlaylistModel().setPatternManager(&tm5->getPatternManager());
    const auto legacyLoad = ProjectSerializer::load(legacyPath.string(), tm5);
    require(legacyLoad.ok, "Legacy project without explicitLength failed to load");
    const auto legacyPatterns = tm5->getPatternManager().getAllPatterns();
    require(legacyPatterns.size() == 1 && legacyPatterns[0] != nullptr, "Legacy pattern missing after load");
    require(std::abs(legacyPatterns[0]->lengthBeats - 4.0) < 1e-9 &&
                std::abs(legacyPatterns[0]->explicitLengthBeats - 4.0) < 1e-9,
            "missing explicitLength migrates the stored length as the explicit floor");

    // Historical builds could persist a negative sourceOffsetSeconds after a
    // left-edge extension. Such a file cannot reveal source material before
    // time zero: load must clamp, warn observably, and require a corrective save.
    const std::string offsetKey = "\"sourceOffsetSeconds\":";
    const size_t offsetKeyAt = autosaveContents.find(offsetKey);
    require(offsetKeyAt != std::string::npos, "Serialized audio clip source offset missing");
    const size_t offsetValueAt = offsetKeyAt + offsetKey.size();
    const size_t offsetValueEnd = autosaveContents.find_first_of(",}", offsetValueAt);
    require(offsetValueEnd != std::string::npos, "Serialized audio clip source offset terminator missing");
    autosaveContents.replace(offsetValueAt, offsetValueEnd - offsetValueAt, "-0.5");
    require(ProjectSerializer::writeAtomically(negativeOffsetPath.string(), autosaveContents),
            "Failed to write legacy negative-offset project");

    auto tm4 = std::make_shared<TrackManager>();
    tm4->getPlaylistModel().setPatternManager(&tm4->getPatternManager());
    const auto negativeOffsetLoad = ProjectSerializer::load(negativeOffsetPath.string(), tm4);
    require(negativeOffsetLoad.ok, "Legacy negative-offset project failed to load");
    require(negativeOffsetLoad.negativeAudioClipOffsetsCorrected == 1,
            "Legacy negative source offset correction was not counted");
    require(negativeOffsetLoad.requiresSaveAfterLoad(),
            "Legacy negative source offset correction did not require a resave");
    const auto* correctedLane = tm4->getPlaylistModel().getLane(tm4->getPlaylistModel().getLaneId(0));
    require(correctedLane != nullptr && correctedLane->clips.size() == 1, "Corrected negative-offset clip missing");
    require(std::abs(correctedLane->clips[0].sourceOffsetSeconds) < 1e-12,
            "Legacy negative source offset was not clamped to zero");
    bool sawClipTimingWarning = false;
    if (negativeOffsetLoad.report) {
        for (const auto& issue : negativeOffsetLoad.report->issues) {
            if (issue.category == "clip_timing" && issue.referenceId == correctedLane->clips[0].id.toString()) {
                sawClipTimingWarning = true;
                break;
            }
        }
    }
    require(sawClipTimingWarning, "Legacy negative source offset correction was not reported structurally");

    {
        auto tmCapture = std::make_shared<TrackManager>();
        tmCapture->getPlaylistModel().setPatternManager(&tmCapture->getPatternManager());
        auto* captureChannel = tmCapture->addChannel("Capture");
        require(captureChannel != nullptr, "Capturer test channel missing");
        auto plugin = std::make_shared<RoundTripOopPlugin>();
        require(captureChannel->getEffectChain().insertPlugin(0, plugin), "Capturer test plugin insert failed");

        PluginStatePreCapture pre;
        pre.targets = {plugin};
        pre.captureAll();
        auto capturer = pre.capturer();
        const auto captured = ProjectSerializer::serialize(tmCapture, 120.0, 0.0, 0, nullptr, &capturer);
        require(captured.ok, "Serialize with pre-captured plugin state failed");
        require(!captured.pluginStateCaptureFailed, "Pre-captured plugin state must not report capture failure");
        require(captured.contents.find("010203") != std::string::npos,
                "Pre-captured plugin state missing from the serialized project");

        PluginStatePreCapture empty;
        auto missing = empty.capturer();
        const int callsBeforeMiss = plugin->saveCalls.load(std::memory_order_relaxed);
        const auto missed = ProjectSerializer::serialize(tmCapture, 120.0, 0.0, 0, nullptr, &missing);
        require(missed.pluginStateCaptureFailed, "A capture miss must report plugin state capture failure");
        require(plugin->saveCalls.load(std::memory_order_relaxed) == callsBeforeMiss,
                "A capture miss must not call the out-of-process plugin inline");
    }

    // Async capture (#1562): the out-of-process wait happens off the main
    // thread; collect and serialize run on the poster (main) thread.
    {
        auto tmAsync = std::make_shared<TrackManager>();
        tmAsync->getPlaylistModel().setPatternManager(&tmAsync->getPatternManager());
        auto* asyncChannel = tmAsync->addChannel("AsyncCapture");
        require(asyncChannel != nullptr, "Async capture channel missing");
        auto plugin = std::make_shared<RoundTripOopPlugin>();
        std::atomic<bool> gate{false};
        plugin->gate = &gate;
        require(asyncChannel->getEffectChain().insertPlugin(0, plugin), "Async capture plugin insert failed");

        struct Poster {
            std::mutex mutex;
            std::vector<std::function<void()>> queue;
            bool post(std::function<void()> t) {
                std::lock_guard<std::mutex> lock(mutex);
                queue.push_back(std::move(t));
                return true;
            }
            int pump() {
                std::vector<std::function<void()>> tasks;
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    tasks.swap(queue);
                }
                for (auto& t : tasks)
                    t();
                return static_cast<int>(tasks.size());
            }
            bool empty() {
                std::lock_guard<std::mutex> lock(mutex);
                return queue.empty();
            }
        } poster;

        ProjectSerializer::SerializeResult result;
        std::atomic<bool> workerDone{false};
        std::thread worker([&]() {
            result = ProjectSerializer::serializeWithAsyncPluginCapture(
                tmAsync, 120.0, 0.0, 0, nullptr,
                [&poster](std::function<void()> t) { return poster.post(std::move(t)); });
            workerDone.store(true, std::memory_order_release);
        });

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!plugin->entered.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < deadline) {
            poster.pump();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        require(plugin->entered.load(std::memory_order_acquire),
                "Async capture must reach the plugin on the worker thread");
        poster.pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        poster.pump();
        require(poster.empty(), "Serialize must not be posted while capture waits on the plugin");

        plugin->releaseGate();
        const auto finishDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!workerDone.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < finishDeadline) {
            poster.pump();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        worker.join();
        require(workerDone.load(std::memory_order_acquire), "Async capture must finish after the gate opens");
        require(result.ok, "Async capture serialize must succeed");
        require(!result.pluginStateCaptureFailed, "Async capture must not report capture failure");
        require(result.contents.find("010203") != std::string::npos, "Async capture must carry the pre-captured blob");

        auto tmFail = std::make_shared<TrackManager>();
        tmFail->getPlaylistModel().setPatternManager(&tmFail->getPatternManager());
        auto* failChannel = tmFail->addChannel("AsyncCaptureFail");
        require(failChannel != nullptr, "Async capture fail channel missing");
        auto failing = std::make_shared<RoundTripOopPlugin>();
        failing->succeeds = false;
        require(failChannel->getEffectChain().insertPlugin(0, failing), "Async capture fail plugin insert failed");
        Poster failPoster;
        std::atomic<bool> failDone{false};
        std::thread failWorker([&]() {
            result = ProjectSerializer::serializeWithAsyncPluginCapture(
                tmFail, 120.0, 0.0, 0, nullptr,
                [&failPoster](std::function<void()> t) { return failPoster.post(std::move(t)); });
            failDone.store(true, std::memory_order_release);
        });
        const auto failDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!failDone.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < failDeadline) {
            failPoster.pump();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        failWorker.join();
        require(result.pluginStateCaptureFailed, "A failed async capture must report pluginStateCaptureFailed");

        // Save names the plugin whose settings it could not read, says it in the owner's words, and stays quiet once it can.
        const Aestra::Tests::ScopedTempDirectory own("save-names-plugin"); // this binary runs as two tests at once
        const auto file = (own.path() / "song.aes").string();
        std::vector<std::string> notRead;
        require(ProjectSerializer::save(file, tmFail, 120.0, 0.0, nullptr, &notRead), "A save must go on without one plugin");
        require(notRead == std::vector<std::string>{"test.roundtrip-oop"}, "Save must name the plugin it could not read");
        require(Aestra::pluginSaveNotice(notRead) ==
                    "Saved, but test.roundtrip-oop's latest settings couldn't be read. Save again.", "Save notice wording");
        require(Aestra::pluginSaveNotice({"Vital", "Vital"}) ==
                    "Saved, but Vital's latest settings couldn't be read. Save again.", "Two copies are one name");
        require(Aestra::pluginSaveNotice({"Vital", "Dexed"}) ==
                    "Saved, but the latest settings of Vital and Dexed couldn't be read. Save again.", "Two names");
        require(Aestra::pluginSaveNotice({"A", "B", "C"}) ==
                    "Saved, but the latest settings of 3 plugins couldn't be read. Save again.", "Many plugins");
        failing->succeeds = true;
        notRead.clear();
        require(ProjectSerializer::save(file, tmFail, 120.0, 0.0, nullptr, &notRead) && notRead.empty(),
                "Saving again must clear the notice");
        require(Aestra::pluginSaveNotice(notRead).empty(), "Nothing missed, nothing said");

        // Opening a song says it when a plugin would not take the settings saved in it (AUD-09).
        require(Aestra::pluginLoadNotice({}).empty(), "Every plugin took its settings, nothing said");
        require(Aestra::pluginLoadNotice({"Vital", "Vital"}) ==
                    "Vital couldn't read its saved settings, so it's off. The song still has them.", "Load notice wording");
        require(Aestra::pluginLoadNotice({"Vital", "Dexed"}) ==
                    "Vital and Dexed couldn't read their saved settings, so they're off. The song still has them.",
                "Load notice, two names");
        require(Aestra::pluginLoadNotice({"A", "B", "C"}) ==
                    "3 plugins couldn't read their saved settings, so they're off. The song still has them.",
                "Load notice, many plugins");
        failing->crashesOverSave = true;
        require(ProjectSerializer::save(file, tmFail, 120.0, 0.0, nullptr, &notRead) && notRead.size() == 1,
                "A plugin that stops answering during the save must be named");
        notRead.clear();
        require(ProjectSerializer::save(file, tmFail, 120.0, 0.0, nullptr, &notRead) && notRead.empty(),
                "One that had crashed before is not: saving again would not read it");
    }

    {   // One plugin that never answers again must not end autosave for the session (26 Dec 2026).
        Aestra::AutosavePatience patience;
        require(patience.goAhead(false), "An autosave with everything in it goes ahead");
        require(!patience.goAhead(true), "The first miss waits for one more try");
        require(patience.goAhead(true) && patience.goAhead(true), "After that the song is saved, every time");
        require(!patience.goAhead(true, true) && patience.goAhead(false, true), "While closing, only a whole one");
        require(patience.goAhead(false) && !patience.goAhead(true), "A plugin that answered again gets its try back");
    }

    {   // A capture whose UI-thread hop never runs must stop waiting as soon as its owner
        // is shutting down, not after the 10 s hop timeout (Dylan's log, 17 Dec 2026):
        // the owner's shutdown runs on that same UI thread, so the hop can never run.
        auto tmStuck = std::make_shared<TrackManager>();
        tmStuck->getPlaylistModel().setPatternManager(&tmStuck->getPatternManager());
        std::atomic<bool> abandon{false};
        std::atomic<bool> stuckDone{false};
        ProjectSerializer::SerializeResult stuck;
        std::thread stuckWorker([&]() {
            stuck = ProjectSerializer::serializeWithAsyncPluginCapture(
                tmStuck, 120.0, 0.0, 0, nullptr, [](std::function<void()>) { return true; },
                std::chrono::seconds(10), {}, [&abandon]() { return abandon.load(std::memory_order_acquire); });
            stuckDone.store(true, std::memory_order_release);
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const auto abandonedAt = std::chrono::steady_clock::now();
        abandon.store(true, std::memory_order_release);
        stuckWorker.join();
        const auto tookMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - abandonedAt).count();
        require(stuckDone.load(std::memory_order_acquire) && tookMs < 1000,
                "An abandoned async capture must return promptly instead of waiting out its hop timeout");
        require(!stuck.ok, "An abandoned async capture must not report a snapshot");
    }

#ifndef _WIN32  // Windows forbids control bytes in file names; the JSON-level round trip covers the writer there.
    {   // A source path may hold any byte POSIX allows — a form feed, a vertical tab, 0x01 — and the app
        // has to read back what it saved (CR review, 14 Dec 2026). escapeString used to write those bytes
        // raw, and the strict reader rejects a raw byte below 0x20, so such a project failed to load whole.
        const std::filesystem::path harshPath = tempDir / std::string("harsh\v\x01 take.wav");
        require(writeMinimalWavMono16(harshPath, 48000, 4800), "Failed to write a WAV with control characters in its name");
        const auto harshProjectPath = tempDir / "harsh-path.aes";

        auto tmHarsh = std::make_shared<TrackManager>();
        tmHarsh->getPlaylistModel().setPatternManager(&tmHarsh->getPatternManager());
        auto& harshSources = tmHarsh->getSourceManager();
        const ClipSourceID harshId = harshSources.getOrCreateSource(harshPath.string());
        require(harshId.value != 0, "SourceManager refused a path with control characters");

        AudioSlicePayload harshPayload;
        harshPayload.audioSourceId = harshId;
        harshPayload.slices.push_back({0.0, 2400.0});
        require(tmHarsh->getPatternManager().createAudioPattern("Harsh path", 4.0, harshPayload).value != 0,
                "PatternManager refused a pattern on a control-character source");

        require(ProjectSerializer::save(harshProjectPath.string(), tmHarsh, 120.0, 0.0),
                "Saving a project with a control-character source path failed");

        {   // The saved document must not contain a raw control byte: that is what the strict reader rejects.
            std::ifstream in(harshProjectPath, std::ios::binary);
            require(static_cast<bool>(in), "Saved project could not be reopened");
            const std::string saved((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            for (const char c : saved) {
                require(!(static_cast<unsigned char>(c) < 0x20 && c != '\n'),
                        "The saved project wrote a raw control character instead of an escape");
            }
        }

        auto tmHarshLoad = std::make_shared<TrackManager>();
        tmHarshLoad->getPlaylistModel().setPatternManager(&tmHarshLoad->getPatternManager());
        const auto harshLoad = ProjectSerializer::load(harshProjectPath.string(), tmHarshLoad);
        require(harshLoad.ok, "A project the app saved with a control character in a source path failed to load");

        bool pathSurvived = false;
        auto& loadedSources = tmHarshLoad->getSourceManager();
        for (const ClipSourceID id : loadedSources.getAllSourceIDs()) {
            const auto* source = loadedSources.getSource(id);
            if (source && std::filesystem::path(source->getFilePath()).generic_string() ==
                              std::filesystem::path(harshPath.string()).generic_string()) {
                pathSurvived = true;
            }
        }
        require(pathSurvived, "The source path did not survive save -> load byte for byte");
        std::cout << "[PASS] A control character in a source path round-trips\n";
    }
#endif

    // Nothing a person can put in a project may stop it from saving. A mixer channel whose plugins hold more than 2 MB
    // (a sampler, a wavetable synth) and a pasted wall of text for a name both failed the save's own check, so every
    // save of that song failed (Muse fuzz, 22 Dec).
    {
        auto big = std::make_shared<TrackManager>();
        big->getPlaylistModel().setPatternManager(&big->getPatternManager());
        std::string longName; // two-byte letters, so a cut in the middle of one would show
        for (int i = 0; i < 5000; ++i) longName += "\xC3\xA9";
        big->getPlaylistModel().createLane(longName);
        auto* channel = big->addChannel(longName);
        auto plugin = std::make_shared<RoundTripOopPlugin>();
        plugin->blob.assign(20u * 1024u * 1024u, 0x5A);
        plugin->blob.back() = 0x11;
        require(channel->getEffectChain().insertPlugin(0, plugin), "big-state plugin insert failed");
        const auto path = tempDir / "big.aes";
        require(ProjectSerializer::save(path.string(), big, 120.0, 0.0),
                "A project with 20 MB of plugin state and a very long name does not save");
        auto loaded = std::make_shared<TrackManager>();
        loaded->getPlaylistModel().setPatternManager(&loaded->getPatternManager());
        require(ProjectSerializer::load(path.string(), loaded).ok, "The big project does not open again");
        bool stateBack = false, nameWhole = false;
        for (const auto& c : loaded->getChannelsSnapshot()) {
            if (!c) continue;
            const auto state = c->getEffectChain().saveState();
            stateBack = stateBack || (state.size() > plugin->blob.size() &&
                                      std::search(state.begin(), state.end(), plugin->blob.end() - 64,
                                                  plugin->blob.end()) != state.end());
            nameWhole = nameWhole || (c->getName().size() > 1000 && c->getName().size() % 2 == 0 &&
                                      static_cast<unsigned char>(c->getName().back()) == 0xA9);
        }
        require(stateBack, "The plugin state did not come back whole");
        require(nameWhole, "A long name was cut in the middle of a letter");
        std::cout << "[PASS] Large plugin state and long names save and come back\n";
    }

    std::cout << "[PASS] ProjectRoundTripTest\n";
    return 0;
}

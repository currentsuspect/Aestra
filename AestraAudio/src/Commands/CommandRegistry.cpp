#include "Commands/CommandRegistry.h"
#include "CommandRegistryFlags.h"
#include "Commands/MacroCommand.h"
#include "Commands/ClipFollowsTrackCommand.h"
#include "Commands/AddChannelCommand.h"
#include "Commands/AddClipCommand.h"
#include "Commands/AddNoteCommand.h"
#include "Commands/AddUnitCommand.h"
#include "Commands/ArrangePatternCommand.h"
#include "Commands/ClonePatternCommand.h"
#include "Commands/EffectCommands.h"
#include "Commands/SetPatternLengthCommand.h"
#include "Commands/SetSamplerStateCommand.h"
#include "Commands/SetUnitGainCommand.h"
#include "Plugin/PluginManager.h"
#include "Commands/DuplicateClipCommand.h"
#include "Commands/LoadSampleCommand.h"
#include "Commands/MoveClipCommand.h"
#include "Commands/MoveNoteCommand.h"
#include "Commands/QuantizePatternCommand.h"
#include "Commands/SetStepsCommand.h"
#include "Commands/TransposePatternCommand.h"
#include "Commands/CreateLaneCommand.h"
#include "Commands/SetCompRangeCommand.h"
#include "Commands/CreateTrackWithLaneCommand.h"
#include "Commands/DeleteLaneCommand.h"
#include "Commands/ImportAudioClipCommand.h"
#include "IO/MiniAudioDecoder.h"
#include "Commands/RemoveClipCommand.h"
#include "Commands/RoutingCommands.h"
#include "Commands/MakeClipPatternUniqueCommand.h"
#include "Commands/SetAudioPatternMixerChannelCommand.h"
#include "Commands/SetUnitMixerChannelCommand.h"
#include "Commands/RenderAudioClipCommand.h"
#include "Commands/DeleteSilenceCommand.h"
#include "Denoise/DenoiseProcessor.h"
#include "Models/ArsenalUnitNaming.h"
#include "Models/ClipRenderService.h"
#include "Commands/RemoveNoteCommand.h"
#include "Commands/SetMuteCommand.h"
#include "Commands/SetPanCommand.h"
#include "Commands/SetSoloCommand.h"
#include "Commands/SetVolumeCommand.h"
#include "Commands/TrimClipCommand.h"
#include "Commands/UpdateNoteCommand.h"
#include "Commands/MuseStubs.h"
#include "Commands/CreateTrackWithLaneCommand.h"
#include "Commands/MuseTrackTarget.h"
#include "Commands/RemoveTrackCommand.h"
#include "Commands/RenameCommand.h"
#include "Models/ClipInstance.h"
#include "Models/TrackManager.h"

#include "AestraUUID.h"

#include <cctype>
#include <cmath>
#include <exception>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace Aestra {
namespace Audio {

namespace {
using namespace RegistryFlags; // parseFlagBool, requireFlag, safeStoi/Stof/Stoull

/**
 * Parse the canonical 32-hex-char object id the list_* queries print.
 *
 * Both halves matter: the old code assigned only `low`, so two ids sharing a
 * low word addressed the same object and no listed id could be used at all.
 */
std::optional<AestraUUID> parseObjectId(std::string_view s) {
    AestraUUID parsed;
    if (!AestraUUID::tryParse(std::string(s), parsed)) return std::nullopt;
    if (parsed.low == 0 && parsed.high == 0) return std::nullopt;
    return parsed;
}

// Reason recorded by the most recent factory refusal (see CommandRegistry::fail).
thread_local std::string t_lastBuildError;

/**
 * Read a set_effect_param --value the way it is heard, not the way it is stored.
 *
 * A bare number in 0..1 means normalized, which is what it has always meant and
 * what every existing script sends. Anything else is the parameter's own unit —
 * "3.5k", "3500 Hz", "-1.0 dB", "2:1", "36" for a stepped slope — and the plugin
 * that prints those strings parses them, so the mapping has exactly one owner
 * (#1405). Out of range is refused with the range quoted, never clamped: a
 * value the parameter cannot hold is a mistake worth reporting.
 *
 * "=0.5" is the explicit display-value form, for the parameters whose own range
 * runs through 0..1 (EQ Q is 0.1..10 with no unit, so a bare 0.5 can only ever
 * mean normalized). It reads the value after the '=' in the parameter's own unit.
 */
bool resolveEffectParamValue(IPluginInstance& plugin, uint32_t paramId, const std::string& text,
                             float& normalized, std::string& error) {
    if (text.find_first_not_of(" \t") == std::string::npos) {
        error = "value is empty";
        return false;
    }
    // "=0.5": the parameter's own 0.5, not the middle of its normalized range.
    if (text[0] == '=') {
        const std::string displayValue = text.substr(1);
        if (displayValue.find_first_not_of(" \t") == std::string::npos) {
            error = "'=' needs a value after it (remember: '=' means the parameter's own unit)";
            return false;
        }
        std::string pluginError;
        if (plugin.parseParameterText(paramId, displayValue, normalized, pluginError)) return true;
        error = (pluginError.empty() ? "this parameter publishes no display units, so '=' has nothing to read: " + displayValue
                                     : pluginError) +
                " (a bare 0..1 number means normalized; '=' means the parameter's own unit)";
        return false;
    }
    if (auto plain = safeStof(text); plain && *plain >= 0.0f && *plain <= 1.0f) {
        normalized = *plain;
        return true;
    }
    std::string pluginError;
    if (plugin.parseParameterText(paramId, text, normalized, pluginError)) return true;
    if (pluginError.empty()) {
        // The plugin does not declare units for this parameter at all, so there is
        // nothing to read the text as (get_effects says acceptsText: false).
        error = "value must be a normalized 0..1 number — this parameter publishes no display units, got: " + text;
        return false;
    }
    error = pluginError +
            " (a plain 0..1 number means normalized; '=0.5' means the parameter's own 0.5; get_effects lists units and ranges)";
    return false;
}
} // namespace

void registerPianoRollVerbs(CommandRegistry& reg); // PianoRollVerbs.cpp (V82-M3)
void registerUnitVerbs(CommandRegistry& reg);      // UnitVerbs.cpp

CommandRegistry& CommandRegistry::instance() {
    static CommandRegistry s_instance;
    return s_instance;
}

std::unique_ptr<ICommand> CommandRegistry::fail(const std::string& reason) {
    t_lastBuildError = reason;
    return nullptr;
}

std::string CommandRegistry::consumeLastBuildError() {
    std::string reason = std::move(t_lastBuildError);
    t_lastBuildError.clear();
    return reason;
}

void CommandRegistry::registerCommand(const std::string& verb, Factory factory) {
    m_factories[verb] = std::move(factory);
}

std::unique_ptr<ICommand> CommandRegistry::build(
    const std::string& verb,
    const std::unordered_map<std::string, std::string>& flags,
    const CommandContext& context)
{
    t_lastBuildError.clear();
    auto it = m_factories.find(verb);
    if (it == m_factories.end())
        return nullptr;
    return it->second(flags, context);
}

void CommandRegistry::initialize() {
    auto& reg = instance();
    registerPianoRollVerbs(reg);
    registerUnitVerbs(reg);

    // ===== Transport (3) =====
    reg.registerCommand("set_bpm", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        AudioEngine* engine = ctx.engine;
        if (!engine) return nullptr;
        auto valueRaw = requireFlag(flags, "value");
        if (!valueRaw) return nullptr;
        auto valueOpt = safeStof(*valueRaw);
        if (!valueOpt) return nullptr;
        return std::make_unique<SetBpmCommand>(*engine, *valueOpt, ctx.trackManager);
    });

    reg.registerCommand("play", [](const auto&, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        AudioEngine* engine = ctx.engine;
        if (!engine) return nullptr;
        return std::make_unique<PlayCommand>(*engine);
    });

    reg.registerCommand("stop", [](const auto&, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        AudioEngine* engine = ctx.engine;
        if (!engine) return nullptr;
        return std::make_unique<StopCommand>(*engine);
    });

    // ===== Track (8) =====
    // Every track/clip/unit/pattern/effect factory needs the track model. When
    // the session has none (a headless registry with no TrackManager) the
    // factory refuses to build — the same no-op the old null-TrackManager
    // registration produced, now expressed as a per-factory guard on ctx.

    reg.registerCommand("add_track", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto it = flags.find("name");
        std::string name = (it != flags.end()) ? it->second : "";
        return std::make_unique<CreateTrackWithLaneCommand>(*tm, name); // what the + Track button does
    });

    reg.registerCommand("add_channel", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto it = flags.find("name");
        return std::make_unique<AddChannelCommand>(*tm, it != flags.end() ? it->second : std::string());
    });

    reg.registerCommand("delete_track", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        if (!trackRaw) return nullptr;
        auto trackOpt = safeStoi(*trackRaw);
        if (!trackOpt) return nullptr;
        if (*trackOpt < 0 || !tm->getChannel(static_cast<size_t>(*trackOpt)))
            return CommandRegistry::fail("no such track: " + std::string(*trackRaw));
        // A track on the timeline goes as its own menu deletes it: rows, clips and channel. A bus is only a channel.
        if (const auto lane = laneForTrack(*tm, static_cast<size_t>(*trackOpt)); tm->getTrackForLane(lane))
            return std::make_unique<RemoveTrackCommand>(*tm, lane);
        return std::make_unique<DeleteTrackCommand>(*tm, *trackOpt);
    });

    reg.registerCommand("rename_track", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        if (!trackRaw) return nullptr;
        auto trackOpt = safeStoi(*trackRaw);
        if (!trackOpt) return nullptr;
        auto nameIt = flags.find("name");
        if (nameIt == flags.end()) return nullptr;
        if (*trackOpt < 0 || !tm->getChannel(static_cast<size_t>(*trackOpt)))
            return CommandRegistry::fail("no such track: " + std::string(*trackRaw));
        if (const auto lane = laneForTrack(*tm, static_cast<size_t>(*trackOpt)); tm->getTrackForLane(lane)) {
            auto step = std::make_unique<MacroCommand>("Rename Track"); // the row, the track and its channel together
            step->addCommand(RenameCommand::forTrack(*tm, lane, nameIt->second));
            return step;
        }
        return std::make_unique<RenameTrackCommand>(*tm, *trackOpt, nameIt->second);
    });

    reg.registerCommand("mute_track", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        if (!trackRaw) return nullptr;
        auto trackOpt = safeStoi(*trackRaw);
        if (!trackOpt) return nullptr;
        auto stateRaw = requireFlag(flags, "state");
        if (!stateRaw) return nullptr;
        bool state = parseFlagBool(*stateRaw);
        if (!trackOpt.has_value() || *trackOpt < 0) return nullptr;
        MixerChannel* ch = tm->getChannel(static_cast<size_t>(*trackOpt));
        if (!ch) return CommandRegistry::fail("no such track: " + std::string(*trackRaw));
        return std::make_unique<SetMuteCommand>(*tm, *ch, state);
    });

    reg.registerCommand("solo_track", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        if (!trackRaw) return nullptr;
        auto trackOpt = safeStoi(*trackRaw);
        if (!trackOpt) return nullptr;
        auto stateRaw = requireFlag(flags, "state");
        if (!stateRaw) return nullptr;
        bool state = parseFlagBool(*stateRaw);
        if (*trackOpt < 0) return nullptr;
        MixerChannel* ch = tm->getChannel(static_cast<size_t>(*trackOpt));
        if (!ch) return CommandRegistry::fail("no such track: " + std::string(*trackRaw));
        return std::make_unique<SetSoloCommand>(*tm, *ch, state);
    });

    reg.registerCommand("set_volume", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        if (!trackRaw) return nullptr;
        auto trackOpt = safeStoi(*trackRaw);
        if (!trackOpt) return nullptr;
        auto valueRaw = requireFlag(flags, "value");
        if (!valueRaw) return nullptr;
        auto valueOpt = safeStof(*valueRaw);
        if (!valueOpt) return nullptr;
        if (*trackOpt < 0) return nullptr;
        MixerChannel* ch = tm->getChannel(static_cast<size_t>(*trackOpt));
        if (!ch) return CommandRegistry::fail("no such track: " + std::string(*trackRaw));
        return std::make_unique<SetVolumeCommand>(*tm, *ch, *valueOpt);
    });

    reg.registerCommand("set_pan", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        if (!trackRaw) return nullptr;
        auto trackOpt = safeStoi(*trackRaw);
        if (!trackOpt) return nullptr;
        auto valueRaw = requireFlag(flags, "value");
        if (!valueRaw) return nullptr;
        auto valueOpt = safeStof(*valueRaw);
        if (!valueOpt) return nullptr;
        if (*trackOpt < 0) return nullptr;
        MixerChannel* ch = tm->getChannel(static_cast<size_t>(*trackOpt));
        if (!ch) return CommandRegistry::fail("no such track: " + std::string(*trackRaw));
        return std::make_unique<SetPanCommand>(*tm, *ch, *valueOpt);
    });

    // ===== Clip (5) =====
    reg.registerCommand("add_lane", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        PlaylistModel* pm = ctx.trackManager ? &ctx.trackManager->getPlaylistModel() : nullptr;
        if (!pm) return nullptr;
        std::string name;
        auto nameIt = flags.find("name");
        if (nameIt != flags.end()) name = nameIt->second;
        return std::make_unique<CreateLaneCommand>(*pm, name);
    });

    reg.registerCommand("delete_lane", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto laneIt = flags.find("lane_id");
        if (laneIt == flags.end()) return nullptr;
        PlaylistLaneID laneId;
        if (!AestraUUID::tryParse(laneIt->second, laneId)) return nullptr;
        return std::make_unique<DeleteLaneCommand>(*tm, laneId);
    });

    reg.registerCommand("create_track_lane", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        std::string name;
        auto nameIt = flags.find("name");
        if (nameIt != flags.end()) name = nameIt->second;
        return std::make_unique<CreateTrackWithLaneCommand>(*tm, name);
    });

    // Imports the file for real. This used to record the path as the clip's
    // name and nothing else, producing a silent clip with no pattern — a
    // promise of import that the object never kept. The decode happens here so
    // a bad file is refused precisely; everything that touches the project
    // happens inside ImportAudioClipCommand.
    reg.registerCommand("add_clip", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        PlaylistModel* pm = &tm->getPlaylistModel();
        auto trackRaw = requireFlag(flags, "track");
        if (!trackRaw) return nullptr;
        auto trackOpt = safeStoi(*trackRaw);
        if (!trackOpt) return nullptr;
        auto barRaw = requireFlag(flags, "bar");
        if (!barRaw) return nullptr;
        auto barOpt = safeStoi(*barRaw);
        if (!barOpt) return nullptr;
        if (*trackOpt < 0) return nullptr;
        auto fileIt = flags.find("file");
        if (fileIt == flags.end()) return nullptr;
        const std::string& filePath = fileIt->second;

        PlaylistLaneID laneId = laneForTrack(*tm, static_cast<size_t>(*trackOpt));
        if (!laneId.isValid())
            return CommandRegistry::fail("track " + std::string(*trackRaw) + " has no playlist lane");

        // "cannot be read" and "is not there" are different problems for
        // whoever has to fix it, so do not collapse them into one message.
        std::error_code ec;
        const bool present = std::filesystem::exists(filePath, ec);
        if (ec)
            return CommandRegistry::fail("could not read the path (" + ec.message() + "): " + filePath);
        if (!present)
            return CommandRegistry::fail("no such audio file: " + filePath);

        // Same decoder the UI import uses; there is no Muse-specific importer.
        std::vector<float> decoded;
        uint32_t sampleRate = 0;
        uint32_t numChannels = 0;
        if (!decodeAudioFile(filePath, decoded, sampleRate, numChannels))
            return CommandRegistry::fail("could not decode audio file (unsupported or corrupt): " + filePath);
        if (decoded.empty() || sampleRate == 0 || numChannels == 0)
            return CommandRegistry::fail("audio file decoded to nothing: " + filePath);

        auto buffer = std::make_shared<AudioBufferData>();
        buffer->interleavedData = std::move(decoded);
        buffer->sampleRate = sampleRate;
        buffer->numChannels = numChannels;
        buffer->numFrames = buffer->interleavedData.size() / numChannels;

        const double durationSeconds = buffer->durationSeconds();
        const double durationBeats = pm->secondsToBeats(durationSeconds);
        if (!std::isfinite(durationSeconds) || durationSeconds <= 0.0 || !std::isfinite(durationBeats) ||
            durationBeats <= 0.0)
            return CommandRegistry::fail("audio file has no usable duration: " + filePath);

        // The factory stops here: it decodes and validates, but registers
        // nothing. Every project mutation belongs to the command, so the whole
        // import is one entry the history owns and batches/dry runs can trust.
        const std::string displayName = std::filesystem::path(filePath).stem().string();
        const double startBeat = (*barOpt - 1) * 4.0;
        return std::make_unique<ImportAudioClipCommand>(*tm, laneId, filePath, displayName, std::move(buffer),
                                                        startBeat, durationSeconds, durationBeats);
    });

    reg.registerCommand("delete_clip", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        PlaylistModel* pm = ctx.trackManager ? &ctx.trackManager->getPlaylistModel() : nullptr;
        if (!pm) return nullptr;
        auto idRaw = requireFlag(flags, "id");
        if (!idRaw) return nullptr;
        auto idOpt = parseObjectId(*idRaw);
        if (!idOpt) return CommandRegistry::fail("not a clip id: " + std::string(*idRaw));

        ClipInstanceID clipId(*idOpt);
        return std::make_unique<RemoveClipCommand>(*pm, clipId);
    });

    reg.registerCommand("reverse_clip", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        if (!ctx.trackManager) return nullptr;
        auto idRaw = requireFlag(flags, "id");
        if (!idRaw) return nullptr;
        auto idOpt = parseObjectId(*idRaw);
        if (!idOpt) return CommandRegistry::fail("not a clip id: " + std::string(*idRaw));
        return std::make_unique<ReverseAudioClipCommand>(*ctx.trackManager, ClipInstanceID(*idOpt));
    });

    reg.registerCommand("delete_silence", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        if (!ctx.trackManager) return nullptr;
        auto idRaw = requireFlag(flags, "id");
        if (!idRaw) return nullptr;
        auto idOpt = parseObjectId(*idRaw);
        if (!idOpt) return CommandRegistry::fail("not a clip id: " + std::string(*idRaw));
        // Founder ruling (2026-11-07): ripple on the clip's own lane unless the caller asks for every lane.
        auto allLanes = requireFlag(flags, "all_lanes");
        const auto ripple = (allLanes && parseFlagBool(*allLanes)) ? SilenceRipple::AllLanes : SilenceRipple::ThisLane;
        return std::make_unique<DeleteSilenceCommand>(*ctx.trackManager, std::vector<ClipInstanceID>{ClipInstanceID(*idOpt)},
                                                      ripple);
    });

    // FD-105: the helper runs here, on the calling thread (MuseRepl, tests). The running app answers this verb through
    // a deferred handler instead (Source/App/DenoiseService), so its window keeps working.
    reg.registerCommand("denoise_clip", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        if (!ctx.trackManager) return nullptr;
        auto idRaw = requireFlag(flags, "clip");
        if (!idRaw) return nullptr;
        auto idOpt = parseObjectId(*idRaw);
        if (!idOpt) return CommandRegistry::fail("not a clip id: " + std::string(*idRaw));
        float attenuation = kDefaultDenoiseAttenuationDb;
        if (auto raw = requireFlag(flags, "attenuation")) {
            auto parsed = safeStof(*raw);
            if (!parsed || *parsed < 0.0f || *parsed > 100.0f)
                return CommandRegistry::fail("attenuation must be 0..100 dB");
            attenuation = *parsed;
        }
        const ClipInstanceID clipId(*idOpt);
        auto& tm = *ctx.trackManager;
        const ClipInstance* clip = tm.getPlaylistModel().getClip(clipId);
        if (!clip) return CommandRegistry::fail("no clip with id " + std::string(*idRaw));
        ClipRenderService service(tm.getSourceManager(), tm.getPatternManager());
        const auto region = service.resolveClipRegion(*clip, tm.getPlaylistModel().getProjectSampleRate());
        if (!region.isValid()) return CommandRegistry::fail("this clip has no audio to denoise");
        auto input = ClipRenderService::extractRegion(*region.buffer, region.startFrame, region.frameCount);
        if (!input) return CommandRegistry::fail("this clip has no audio to denoise");
        DenoiseOptions options;
        options.attenuationDb = attenuation;
        options.helperPath = denoiseInstalledHelperPath();
        if (options.helperPath.empty())
            return CommandRegistry::fail(
                "Denoise's helper is not installed here. Run Denoise once in the Aestra app (it downloads the helper), "
                "or set AESTRA_DEEPFILTER_PATH to a deep-filter 0.5.6 executable.");
        const DenoiseOutcome out = denoiseBuffer(*input, options);
        if (!out.ok) return CommandRegistry::fail(out.error);
        return std::make_unique<DenoiseAudioClipCommand>(tm, clipId, out.buffer);
    });

    reg.registerCommand("commit_clip_edits", [](const auto& flags,
                                                const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        if (!ctx.trackManager) return nullptr;
        auto idRaw = requireFlag(flags, "id");
        if (!idRaw) return nullptr;
        auto idOpt = parseObjectId(*idRaw);
        if (!idOpt) return CommandRegistry::fail("not a clip id: " + std::string(*idRaw));
        return std::make_unique<CommitAudioClipEditsCommand>(*ctx.trackManager, ClipInstanceID(*idOpt));
    });

    reg.registerCommand("move_clip", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        PlaylistModel* pm = ctx.trackManager ? &ctx.trackManager->getPlaylistModel() : nullptr;
        if (!pm) return nullptr;
        auto idRaw = requireFlag(flags, "id");
        if (!idRaw) return nullptr;
        auto idOpt = parseObjectId(*idRaw);
        if (!idOpt) return CommandRegistry::fail("not a clip id: " + std::string(*idRaw));
        auto trackRaw = requireFlag(flags, "track");
        if (!trackRaw) return nullptr;
        auto trackOpt = safeStoi(*trackRaw);
        if (!trackOpt) return nullptr;
        if (*trackOpt < 0) return nullptr;
        auto startRaw = requireFlag(flags, "start");
        if (!startRaw) return nullptr;
        auto startOpt = safeStof(*startRaw);
        if (!startOpt) return nullptr;

        ClipInstanceID clipId(*idOpt);
        PlaylistLaneID laneId = laneForTrack(*ctx.trackManager, static_cast<size_t>(*trackOpt));
        auto step = std::make_unique<MacroCommand>("Move Clip"); // the sound goes with the clip, as in the app
        step->addCommand(std::make_shared<MoveClipCommand>(*pm, clipId, *startOpt, laneId));
        step->addCommand(std::make_shared<ClipFollowsTrackCommand>(
            *ctx.trackManager, std::vector<ClipFollowsTrackCommand::Landed>{{clipId, pm->findClipLane(clipId)}}));
        return step;
    });

    reg.registerCommand("duplicate_clip", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        PlaylistModel* pm = ctx.trackManager ? &ctx.trackManager->getPlaylistModel() : nullptr;
        if (!pm) return nullptr;
        auto idRaw = requireFlag(flags, "id");
        if (!idRaw) return nullptr;
        auto idOpt = parseObjectId(*idRaw);
        if (!idOpt) return CommandRegistry::fail("not a clip id: " + std::string(*idRaw));
        auto barRaw = requireFlag(flags, "bar");
        if (!barRaw) return nullptr;
        auto barOpt = safeStoi(*barRaw);
        if (!barOpt) return nullptr;

        if (*barOpt < 1) return CommandRegistry::fail("bar is 1-based: " + std::string(*barRaw));

        // A bar, as the flag says and as add_clip reads it: bar 1 is beat 0.
        // Passing the bar number straight through placed the copy at BEAT N,
        // on top of the clips it was meant to follow.
        ClipInstanceID clipId(*idOpt);
        const double startBeat = (*barOpt - 1) * 4.0;
        return std::make_unique<DuplicateClipCommand>(*pm, clipId, startBeat);
    });

    reg.registerCommand("trim_clip", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        PlaylistModel* pm = ctx.trackManager ? &ctx.trackManager->getPlaylistModel() : nullptr;
        if (!pm) return nullptr;
        auto idRaw = requireFlag(flags, "id");
        if (!idRaw) return nullptr;
        auto idOpt = parseObjectId(*idRaw);
        if (!idOpt) return CommandRegistry::fail("not a clip id: " + std::string(*idRaw));
        auto startRaw = requireFlag(flags, "start");
        if (!startRaw) return nullptr;
        auto startOpt = safeStof(*startRaw);
        if (!startOpt) return nullptr;
        auto endRaw = requireFlag(flags, "end");
        if (!endRaw) return nullptr;
        auto endOpt = safeStof(*endRaw);
        if (!endOpt) return nullptr;

        ClipInstanceID clipId(*idOpt);
        return std::make_unique<TrimClipCommand>(*pm, clipId, *startOpt, *endOpt);
    });

    reg.registerCommand("set_comp", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        auto laneRaw = requireFlag(flags, "lane");
        auto startRaw = requireFlag(flags, "start");
        auto endRaw = requireFlag(flags, "end");
        if (!trackRaw || !laneRaw || !startRaw || !endRaw) return nullptr;
        auto trackOpt = safeStoull(*trackRaw);
        auto startOpt = safeStof(*startRaw);
        auto endOpt = safeStof(*endRaw);
        if (!trackOpt || !startOpt || !endOpt) return nullptr;
        auto laneOpt = parseObjectId(*laneRaw);
        if (!laneOpt) return CommandRegistry::fail("not a lane id: " + std::string(*laneRaw));
        if (!tm->getTrack(*trackOpt)) return CommandRegistry::fail("no such track: " + std::string(*trackRaw));
        if (*endOpt <= *startOpt) return CommandRegistry::fail("a comp range must end after it starts");
        return std::make_unique<SetCompRangeCommand>(*tm, *trackOpt, *startOpt, *endOpt, PlaylistLaneID(*laneOpt));
    });

    // ===== Unit (2) =====
    reg.registerCommand("add_unit", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto nameIt = flags.find("name");
        std::string name = (nameIt != flags.end()) ? nameIt->second : "";
        UnitType type = UnitType::Sampler;
        auto typeIt = flags.find("type");
        if (typeIt != flags.end()) {
            if (typeIt->second == "808") {
                type = UnitType::PitchedSampler;
            } else if (typeIt->second != "sampler") {
                return CommandRegistry::fail("unknown unit type: " + typeIt->second +
                                             " (expected sampler or 808)");
            }
        }
        if (name.empty()) { // named as the Arsenal names one: a unit without a name leaves holes in messages
            std::vector<std::string> existing;
            for (const UnitID id : tm->getUnitManager().getAllUnitIDs())
                if (const auto* unit = tm->getUnitManager().getUnit(id)) existing.push_back(unit->name);
            name = ArsenalUnitNaming::nextUnitName(type == UnitType::PitchedSampler ? "808 " : "Sampler ", existing);
        }
        return std::make_unique<AddUnitCommand>(tm->getUnitManager(), name, type);
    });

    reg.registerCommand("load_sample", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto unitRaw = requireFlag(flags, "unit");
        if (!unitRaw) return nullptr;
        auto unitOpt = safeStoull(*unitRaw);
        if (!unitOpt) return nullptr;
        auto fileRaw = requireFlag(flags, "file");
        if (!fileRaw) return nullptr;

        if (!tm->getUnitManager().getUnit(*unitOpt))
            return CommandRegistry::fail("no such unit: " + std::string(*unitRaw));
        std::error_code ec;
        if (!std::filesystem::exists(std::filesystem::path(std::string(*fileRaw)), ec))
            return CommandRegistry::fail("file not found: " + std::string(*fileRaw));
        // Anything else would replace the unit's sound with silence and answer "ok". The first moment decides; the
        // full decoder, which knows more formats, is only asked when that fails.
        std::vector<float> probe;
        uint32_t rate = 0, channels = 0;
        const std::string file(*fileRaw);
        if (!std::filesystem::is_regular_file(std::filesystem::path(file), ec) ||
            (!decodeAudioPreview(file, probe, rate, channels, 0.05) && !decodeAudioFile(file, probe, rate, channels)))
            return CommandRegistry::fail("could not read audio from: " + file);
        return std::make_unique<LoadSampleCommand>(tm->getUnitManager(), *unitOpt, std::string(*fileRaw));
    });

    reg.registerCommand("set_unit_gain", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto unitRaw = requireFlag(flags, "unit");
        if (!unitRaw) return nullptr;
        auto unitOpt = safeStoull(*unitRaw);
        if (!unitOpt) return nullptr;
        auto valueRaw = requireFlag(flags, "value");
        if (!valueRaw) return nullptr;
        auto valueOpt = safeStof(*valueRaw);
        if (!valueOpt) return nullptr;
        if (!tm->getUnitManager().getUnit(*unitOpt))
            return CommandRegistry::fail("no such unit: " + std::string(*unitRaw));
        return std::make_unique<SetUnitGainCommand>(tm->getUnitManager(), *unitOpt, *valueOpt);
    });

    // The Sample Editor's envelope and play-mode controls, as one undo step. Only
    // the fields given change; the rest keep their current value.
    reg.registerCommand("set_sampler", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto unitRaw = requireFlag(flags, "unit");
        if (!unitRaw) return nullptr;
        auto unitOpt = safeStoull(*unitRaw);
        if (!unitOpt) return nullptr;
        auto& units = tm->getUnitManager();
        if (!units.getUnit(*unitOpt)) return CommandRegistry::fail("no such unit: " + std::string(*unitRaw));
        auto sampler = std::dynamic_pointer_cast<Plugins::SamplerPlugin>(units.getUnitPlugin(*unitOpt));
        if (!sampler) return CommandRegistry::fail("unit " + std::string(*unitRaw) + " has no sampler");

        const SamplerEditState before = SamplerEditState::capture(*sampler);
        SamplerEditState after = before;
        bool any = false;
        const auto seconds = [&](const char* key, float maxValue, float& field) -> bool {
            auto raw = requireFlag(flags, key);
            if (!raw) return true;
            auto value = safeStof(*raw);
            if (!value || *value < 0.0f || *value > maxValue) return false;
            field = *value;
            any = true;
            return true;
        };
        if (!seconds("attack", 2.0f, after.attack) || !seconds("decay", 2.0f, after.decay) ||
            !seconds("sustain", 1.0f, after.sustain) || !seconds("release", 5.0f, after.release))
            return CommandRegistry::fail("attack/decay are 0..2 s, sustain 0..1, release 0..5 s");
        if (auto raw = requireFlag(flags, "voices")) {
            auto value = safeStoi(*raw);
            // The sampler's voice pool is 32 (SamplerPlugin::kMaxVoices); MuseGrammar declares the same range.
            if (!value || *value < 1 || *value > 32) return CommandRegistry::fail("voices is 1..32");
            after.voices = *value;
            any = true;
        }
        if (auto raw = requireFlag(flags, "mono")) { after.mono = parseFlagBool(*raw); any = true; }
        if (auto raw = requireFlag(flags, "cut_self")) { after.cutSelf = parseFlagBool(*raw); any = true; }
        if (!any) return CommandRegistry::fail("set_sampler needs at least one of attack, decay, sustain, release, voices, mono, cut_self");
        if (after == before) return CommandRegistry::fail("set_sampler: the unit already has those values");
        return std::make_unique<SetSamplerStateCommand>(units, *unitOpt, before, after);
    });

    // ===== Pattern / note (4) =====
    // Notes are addressed by (pattern, unit, pitch, start) — the same key the
    // piano-roll note commands match on. `findNote` resolves that key against
    // stored notes with a small tolerance on start, because the caller's beat
    // value round-tripped through JSON text.
    const auto findNote = [](TrackManager& tm, PatternID patternId, uint64_t unitId, int pitch,
                             double startBeat) -> std::optional<MidiNote> {
        const PatternSource* pattern = tm.getPatternManager().getPattern(patternId);
        if (!pattern || !pattern->isMidi()) return std::nullopt;
        for (const MidiNote& note : std::get<MidiPayload>(pattern->payload).notes) {
            if (note.pitch == pitch && note.unitId == unitId &&
                std::abs(note.startBeat - startBeat) < 1e-6) {
                return note;
            }
        }
        return std::nullopt;
    };

    // Shared front half: parse pattern/unit/pitch/start, which every note verb takes.
    struct NoteKey {
        PatternID patternId;
        uint64_t unitId;
        int pitch;
        double startBeat;
    };
    const auto parseNoteKey =
        [](const std::unordered_map<std::string, std::string>& flags) -> std::optional<NoteKey> {
        auto patternRaw = requireFlag(flags, "pattern");
        if (!patternRaw) return std::nullopt;
        auto patternOpt = safeStoull(*patternRaw);
        if (!patternOpt) return std::nullopt;
        auto unitRaw = requireFlag(flags, "unit");
        if (!unitRaw) return std::nullopt;
        auto unitOpt = safeStoull(*unitRaw);
        if (!unitOpt) return std::nullopt;
        auto pitchRaw = requireFlag(flags, "pitch");
        if (!pitchRaw) return std::nullopt;
        auto pitchOpt = safeStoi(*pitchRaw);
        if (!pitchOpt) return std::nullopt;
        auto startRaw = requireFlag(flags, "start");
        if (!startRaw) return std::nullopt;
        auto startOpt = safeStof(*startRaw);
        if (!startOpt) return std::nullopt;
        return NoteKey{PatternID{*patternOpt}, *unitOpt, *pitchOpt, static_cast<double>(*startOpt)};
    };

    reg.registerCommand("add_note", [parseNoteKey](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto key = parseNoteKey(flags);
        if (!key) return nullptr;
        auto durationRaw = requireFlag(flags, "duration");
        if (!durationRaw) return nullptr;
        auto durationOpt = safeStof(*durationRaw);
        if (!durationOpt) return nullptr;

        float velocity = 0.8f;
        if (auto it = flags.find("velocity"); it != flags.end()) {
            auto v = safeStof(it->second);
            if (!v) return nullptr;
            velocity = *v;
        }
        float pan = 0.0f;
        if (auto it = flags.find("pan"); it != flags.end()) {
            auto p = safeStof(it->second);
            if (!p) return nullptr;
            pan = *p;
        }

        const PatternSource* pattern = tm->getPatternManager().getPattern(key->patternId);
        if (!pattern || !pattern->isMidi())
            return CommandRegistry::fail("no such MIDI pattern: " +
                                         std::to_string(key->patternId.value));
        if (!tm->getUnitManager().getUnit(key->unitId))
            return CommandRegistry::fail("no such unit: " + std::to_string(key->unitId));

        MidiNote note;
        note.pitch = key->pitch;
        note.startBeat = key->startBeat;
        note.durationBeats = static_cast<double>(*durationOpt);
        note.velocity = velocity;
        note.pan = pan;
        note.unitId = key->unitId;
        return std::make_unique<AddNoteCommand>(tm->getPatternManager(), key->patternId, note);
    });

    reg.registerCommand("delete_note", [parseNoteKey, findNote](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto key = parseNoteKey(flags);
        if (!key) return nullptr;
        auto note = findNote(*tm, key->patternId, key->unitId, key->pitch, key->startBeat);
        if (!note)
            return CommandRegistry::fail("no note at pattern " +
                                         std::to_string(key->patternId.value) + ", unit " +
                                         std::to_string(key->unitId) + ", pitch " +
                                         std::to_string(key->pitch) + ", start " +
                                         std::to_string(key->startBeat));
        return std::make_unique<RemoveNoteCommand>(tm->getPatternManager(), key->patternId, *note);
    });

    reg.registerCommand("move_note", [parseNoteKey, findNote](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto key = parseNoteKey(flags);
        if (!key) return nullptr;
        auto toStartRaw = requireFlag(flags, "to_start");
        if (!toStartRaw) return nullptr;
        auto toStartOpt = safeStof(*toStartRaw);
        if (!toStartOpt) return nullptr;

        auto note = findNote(*tm, key->patternId, key->unitId, key->pitch, key->startBeat);
        if (!note)
            return CommandRegistry::fail("no note at pattern " +
                                         std::to_string(key->patternId.value) + ", unit " +
                                         std::to_string(key->unitId) + ", pitch " +
                                         std::to_string(key->pitch) + ", start " +
                                         std::to_string(key->startBeat));

        int toPitch = note->pitch;
        if (auto it = flags.find("to_pitch"); it != flags.end()) {
            auto p = safeStoi(it->second);
            if (!p) return nullptr;
            toPitch = *p;
        }
        return std::make_unique<MoveNoteCommand>(tm->getPatternManager(), key->patternId, *note,
                                                 static_cast<double>(*toStartOpt), toPitch);
    });

    reg.registerCommand("arrange_pattern", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto patternRaw = requireFlag(flags, "pattern");
        if (!patternRaw) return nullptr;
        auto patternOpt = safeStoull(*patternRaw);
        if (!patternOpt) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        if (!trackRaw) return nullptr;
        auto trackOpt = safeStoi(*trackRaw);
        if (!trackOpt || *trackOpt < 0) return nullptr;
        auto startRaw = requireFlag(flags, "start");
        if (!startRaw) return nullptr;
        auto startOpt = safeStof(*startRaw);
        if (!startOpt) return nullptr;

        const PatternID patternId{*patternOpt};
        const PatternSource* pattern = tm->getPatternManager().getPattern(patternId);
        if (!pattern || !pattern->isMidi())
            return CommandRegistry::fail("no such MIDI pattern: " + std::string(*patternRaw));
        // The target is a Playlist lane. Permit exactly one append position;
        // mixer insert count is intentionally unrelated.
        const auto row = laneIndexForTrack(*tm, static_cast<size_t>(*trackOpt));
        if (!row) return CommandRegistry::fail("track " + std::string(*trackRaw) + " has no playlist lane");
        if (*row > tm->getPlaylistModel().getLaneCount())
            return CommandRegistry::fail("no such playlist lane: " + std::string(*trackRaw));

        return std::make_unique<ArrangePatternCommand>(*tm, patternId,
                                                       *row,
                                                       static_cast<double>(*startOpt));
    });

    reg.registerCommand("set_steps", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto patternRaw = requireFlag(flags, "pattern");
        if (!patternRaw) return nullptr;
        auto patternOpt = safeStoull(*patternRaw);
        if (!patternOpt) return nullptr;
        auto unitRaw = requireFlag(flags, "unit");
        if (!unitRaw) return nullptr;
        auto unitOpt = safeStoull(*unitRaw);
        if (!unitOpt) return nullptr;
        auto pitchRaw = requireFlag(flags, "pitch");
        if (!pitchRaw) return nullptr;
        auto pitchOpt = safeStoi(*pitchRaw);
        if (!pitchOpt) return nullptr;
        auto stepsRaw = requireFlag(flags, "steps");
        if (!stepsRaw) return nullptr;

        double stepBeats = 0.25; // 16th notes
        if (auto it = flags.find("step"); it != flags.end()) {
            auto v = safeStof(it->second);
            if (!v) return nullptr;
            stepBeats = static_cast<double>(*v);
        }
        float velocity = 0.8f;
        if (auto it = flags.find("velocity"); it != flags.end()) {
            auto v = safeStof(it->second);
            if (!v) return nullptr;
            velocity = *v;
        }
        float gate = 0.9f;
        if (auto it = flags.find("gate"); it != flags.end()) {
            auto v = safeStof(it->second);
            if (!v) return nullptr;
            gate = *v;
        }
        double swing = 0.0;
        if (auto it = flags.find("swing"); it != flags.end()) {
            auto v = safeStof(it->second);
            if (!v) return nullptr;
            swing = static_cast<double>(*v);
        }

        const PatternID patternId{*patternOpt};
        const PatternSource* pattern = tm->getPatternManager().getPattern(patternId);
        if (!pattern || !pattern->isMidi())
            return CommandRegistry::fail("no such MIDI pattern: " + std::string(*patternRaw));
        if (!tm->getUnitManager().getUnit(*unitOpt))
            return CommandRegistry::fail("no such unit: " + std::string(*unitRaw));

        // steps: 'x' hit, 'X' accent, digits '1'-'9' hit at velocity n/9,
        // '-' '.' or ' ' rest. Anything else is a typo the agent should hear
        // about, not a silent rest.
        const std::string steps(*stepsRaw);
        if (steps.empty() || steps.size() > 256)
            return CommandRegistry::fail("steps must be 1..256 characters");
        const double rowLengthBeats = static_cast<double>(steps.size()) * stepBeats;
        std::vector<MidiNote> rowNotes;
        for (size_t i = 0; i < steps.size(); ++i) {
            const char c = steps[i];
            if (c == '-' || c == '.' || c == ' ') continue;
            float noteVelocity;
            if (c == 'x') {
                noteVelocity = velocity;
            } else if (c == 'X') {
                noteVelocity = std::min(1.0f, velocity + 0.2f);
            } else if (c >= '1' && c <= '9') {
                noteVelocity = static_cast<float>(c - '0') / 9.0f;
            } else {
                return CommandRegistry::fail(std::string("invalid step character '") + c +
                                             "' (use x, X, 1-9, -, ., or space)");
            }
            MidiNote note;
            note.pitch = *pitchOpt;
            note.startBeat = static_cast<double>(i) * stepBeats;
            // Swing: every second step lands late by swing * step/2 — the
            // classic shuffle placement.
            if (i % 2 == 1) {
                note.startBeat += swing * stepBeats * 0.5;
            }
            note.durationBeats = stepBeats * static_cast<double>(gate);
            // A swung last step must still end inside the row. Its tail used to run past the row end, and the
            // piano roll grows a pattern to fit its notes in whole bars, so one swung shaker turned a 2-bar
            // pattern into 3 (and set_pattern_length back to 2 bars was undone on the next edit).
            note.durationBeats = std::max(0.0, std::min(note.durationBeats, rowLengthBeats - note.startBeat));
            note.velocity = noteVelocity;
            note.unitId = *unitOpt;
            rowNotes.push_back(note);
        }

        return std::make_unique<SetStepsCommand>(tm->getPatternManager(), patternId,
                                                 std::move(rowNotes), *unitOpt, *pitchOpt,
                                                 rowLengthBeats);
    });

    reg.registerCommand("quantize_pattern", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto patternRaw = requireFlag(flags, "pattern");
        if (!patternRaw) return nullptr;
        auto patternOpt = safeStoull(*patternRaw);
        if (!patternOpt) return nullptr;
        auto gridRaw = requireFlag(flags, "grid");
        if (!gridRaw) return nullptr;
        auto gridOpt = safeStof(*gridRaw);
        if (!gridOpt) return nullptr;

        double strength = 1.0;
        if (auto it = flags.find("strength"); it != flags.end()) {
            auto v = safeStof(it->second);
            if (!v) return nullptr;
            strength = static_cast<double>(*v);
        }
        uint64_t unitId = 0; // all units
        if (auto it = flags.find("unit"); it != flags.end()) {
            auto v = safeStoull(it->second);
            if (!v) return nullptr;
            unitId = *v;
        }

        const PatternID patternId{*patternOpt};
        const PatternSource* pattern = tm->getPatternManager().getPattern(patternId);
        if (!pattern || !pattern->isMidi())
            return CommandRegistry::fail("no such MIDI pattern: " + std::string(*patternRaw));

        return std::make_unique<QuantizePatternCommand>(tm->getPatternManager(), patternId,
                                                        static_cast<double>(*gridOpt), strength,
                                                        unitId);
    });

    reg.registerCommand("transpose_pattern", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto patternRaw = requireFlag(flags, "pattern");
        if (!patternRaw) return nullptr;
        auto patternOpt = safeStoull(*patternRaw);
        if (!patternOpt) return nullptr;
        auto semitonesRaw = requireFlag(flags, "semitones");
        if (!semitonesRaw) return nullptr;
        auto semitonesOpt = safeStoi(*semitonesRaw);
        if (!semitonesOpt) return nullptr;

        uint64_t unitId = 0; // all units
        if (auto it = flags.find("unit"); it != flags.end()) {
            auto v = safeStoull(it->second);
            if (!v) return nullptr;
            unitId = *v;
        }

        const PatternID patternId{*patternOpt};
        const PatternSource* pattern = tm->getPatternManager().getPattern(patternId);
        if (!pattern || !pattern->isMidi())
            return CommandRegistry::fail("no such MIDI pattern: " + std::string(*patternRaw));

        // Reject rather than clamp: a clamped transpose is not invertible,
        // which would corrupt undo.
        for (const MidiNote& note : std::get<MidiPayload>(pattern->payload).notes) {
            if (unitId != 0 && note.unitId != unitId) continue;
            const int shifted = note.pitch + *semitonesOpt;
            if (shifted < 0 || shifted > 127)
                return CommandRegistry::fail(
                    "transpose would move pitch " + std::to_string(note.pitch) + " to " +
                    std::to_string(shifted) + " (outside MIDI range 0..127)");
        }

        return std::make_unique<TransposePatternCommand>(tm->getPatternManager(), patternId,
                                                         *semitonesOpt, unitId);
    });

    // Shared by the effect factories: case-insensitive string equality.
    const auto equalsIgnoreCase = [](std::string_view a, std::string_view b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(a[i])) !=
                std::tolower(static_cast<unsigned char>(b[i])))
                return false;
        }
        return true;
    };

    reg.registerCommand("add_effect", [equalsIgnoreCase](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        if (!trackRaw) return nullptr;
        auto trackOpt = safeStoi(*trackRaw);
        if (!trackOpt || *trackOpt < -1) return nullptr;
        // -1 names the master channel (mastering inserts), as in the routing verbs.
        MixerChannel* ch = *trackOpt == -1 ? tm->getMasterChannel() : tm->getChannel(static_cast<size_t>(*trackOpt));
        if (!ch) return CommandRegistry::fail("no such track: " + std::string(*trackRaw));
        auto effectRaw = requireFlag(flags, "effect");
        if (!effectRaw) return nullptr;

        auto& pluginManager = PluginManager::getInstance();
        const PluginInfo* match = nullptr;
        const auto effects = pluginManager.getEffectPlugins();
        for (const auto& info : effects) {
            if (info.id == *effectRaw || equalsIgnoreCase(info.name, *effectRaw)) {
                match = &info;
                break;
            }
        }
        if (!match)
            return CommandRegistry::fail("unknown effect: " + std::string(*effectRaw) +
                                         " (list_plugins shows what is available)");

        auto& chain = ch->getEffectChain();
        size_t slot = chain.getFirstEmptySlot();
        if (auto it = flags.find("slot"); it != flags.end()) {
            auto s = safeStoi(it->second);
            if (!s) return nullptr;
            slot = static_cast<size_t>(*s);
            if (chain.getPlugin(slot))
                return CommandRegistry::fail("slot " + it->second + " on track " +
                                             std::string(*trackRaw) + " is occupied");
        }
        if (slot >= EffectChain::kMaxSlots) // also catches getFirstEmptySlot() == kNoSlot
            return CommandRegistry::fail("no empty effect slots on track " +
                                         std::string(*trackRaw));

        // Same lifecycle the app runs before inserting an effect.
        auto instance = pluginManager.createInstanceById(match->id);
        if (!instance)
            return CommandRegistry::fail("failed to create effect: " + match->id);
        if (!instance->initialize(pluginManager.getDefaultSampleRate(),
                                  pluginManager.getDefaultBlockSize()))
            return CommandRegistry::fail("failed to initialize effect: " + match->id);
        instance->activate();
        chain.prepare(pluginManager.getDefaultSampleRate(), pluginManager.getDefaultBlockSize());

        return std::make_unique<AddEffectCommand>(*tm, *ch, slot, std::move(instance),
                                                  match->name);
    });

    reg.registerCommand("remove_effect", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        if (!trackRaw) return nullptr;
        auto trackOpt = safeStoi(*trackRaw);
        if (!trackOpt || *trackOpt < -1) return nullptr;
        // -1 names the master channel (mastering inserts), as in the routing verbs.
        MixerChannel* ch = *trackOpt == -1 ? tm->getMasterChannel() : tm->getChannel(static_cast<size_t>(*trackOpt));
        if (!ch) return CommandRegistry::fail("no such track: " + std::string(*trackRaw));
        auto slotRaw = requireFlag(flags, "slot");
        if (!slotRaw) return nullptr;
        auto slotOpt = safeStoi(*slotRaw);
        if (!slotOpt) return nullptr;
        if (!ch->getEffectChain().getPlugin(static_cast<size_t>(*slotOpt)))
            return CommandRegistry::fail("no effect in slot " + std::string(*slotRaw) +
                                         " of track " + std::string(*trackRaw));
        return std::make_unique<RemoveEffectCommand>(*tm, *ch, static_cast<size_t>(*slotOpt));
    });

    reg.registerCommand("bypass_effect", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        if (!trackRaw) return nullptr;
        auto trackOpt = safeStoi(*trackRaw);
        if (!trackOpt || *trackOpt < -1) return nullptr;
        // -1 names the master channel (mastering inserts), as in the routing verbs.
        MixerChannel* ch = *trackOpt == -1 ? tm->getMasterChannel() : tm->getChannel(static_cast<size_t>(*trackOpt));
        if (!ch) return CommandRegistry::fail("no such track: " + std::string(*trackRaw));
        auto slotRaw = requireFlag(flags, "slot");
        if (!slotRaw) return nullptr;
        auto slotOpt = safeStoi(*slotRaw);
        if (!slotOpt) return nullptr;
        auto stateRaw = requireFlag(flags, "state");
        if (!stateRaw) return nullptr;
        if (!ch->getEffectChain().getPlugin(static_cast<size_t>(*slotOpt)))
            return CommandRegistry::fail("no effect in slot " + std::string(*slotRaw) +
                                         " of track " + std::string(*trackRaw));
        return std::make_unique<SetEffectBypassCommand>(*tm, *ch, static_cast<size_t>(*slotOpt),
                                                        parseFlagBool(*stateRaw));
    });

    reg.registerCommand("set_effect_param", [equalsIgnoreCase](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        if (!trackRaw) return nullptr;
        auto trackOpt = safeStoi(*trackRaw);
        if (!trackOpt || *trackOpt < -1) return nullptr;
        // -1 names the master channel (mastering inserts), as in the routing verbs.
        MixerChannel* ch = *trackOpt == -1 ? tm->getMasterChannel() : tm->getChannel(static_cast<size_t>(*trackOpt));
        if (!ch) return CommandRegistry::fail("no such track: " + std::string(*trackRaw));
        auto slotRaw = requireFlag(flags, "slot");
        if (!slotRaw) return nullptr;
        auto slotOpt = safeStoi(*slotRaw);
        if (!slotOpt) return nullptr;
        auto plugin = ch->getEffectChain().getPlugin(static_cast<size_t>(*slotOpt));
        if (!plugin)
            return CommandRegistry::fail("no effect in slot " + std::string(*slotRaw) +
                                         " of track " + std::string(*trackRaw));
        auto paramRaw = requireFlag(flags, "param");
        if (!paramRaw) return nullptr;
        auto valueRaw = requireFlag(flags, "value");
        if (!valueRaw) return nullptr;

        // param is a name (case-insensitive) or a numeric id from get_effects.
        const auto params = plugin->getParameters();
        const PluginParameter* target = nullptr;
        if (auto numeric = safeStoull(*paramRaw);
            numeric && *numeric <= std::numeric_limits<uint32_t>::max()) {
            for (const auto& param : params) {
                if (param.id == static_cast<uint32_t>(*numeric)) {
                    target = &param;
                    break;
                }
            }
        }
        if (!target) {
            for (const auto& param : params) {
                if (equalsIgnoreCase(param.name, *paramRaw) ||
                    equalsIgnoreCase(param.shortName, *paramRaw)) {
                    target = &param;
                    break;
                }
            }
        }
        if (!target)
            return CommandRegistry::fail("no parameter '" + std::string(*paramRaw) + "' on " +
                                         plugin->getInfo().name +
                                         " (get_effects lists parameters)");
        if (target->isReadOnly)
            return CommandRegistry::fail("parameter '" + target->name + "' is read-only");

        float value = 0.0f;
        std::string valueError;
        if (!resolveEffectParamValue(*plugin, target->id, std::string(*valueRaw), value, valueError))
            return CommandRegistry::fail("parameter '" + target->name + "': " + valueError);

        return std::make_unique<SetEffectParamCommand>(plugin, target->id, value);
    });

    reg.registerCommand("clone_pattern", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto patternRaw = requireFlag(flags, "pattern");
        if (!patternRaw) return nullptr;
        auto patternOpt = safeStoull(*patternRaw);
        if (!patternOpt) return nullptr;
        const PatternID patternId{*patternOpt};
        if (!tm->getPatternManager().getPattern(patternId))
            return CommandRegistry::fail("no such pattern: " + std::string(*patternRaw));
        return std::make_unique<ClonePatternCommand>(tm->getPatternManager(), patternId);
    });

    reg.registerCommand("set_pattern_length", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto patternRaw = requireFlag(flags, "pattern");
        if (!patternRaw) return nullptr;
        auto patternOpt = safeStoull(*patternRaw);
        if (!patternOpt) return nullptr;
        auto beatsRaw = requireFlag(flags, "beats");
        if (!beatsRaw) return nullptr;
        auto beatsOpt = safeStof(*beatsRaw);
        if (!beatsOpt) return nullptr;
        const PatternID patternId{*patternOpt};
        if (!tm->getPatternManager().getPattern(patternId))
            return CommandRegistry::fail("no such pattern: " + std::string(*patternRaw));
        return std::make_unique<SetPatternLengthCommand>(tm->getPatternManager(), patternId,
                                                         static_cast<double>(*beatsOpt), true);
    });

    reg.registerCommand("set_note", [parseNoteKey, findNote](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto key = parseNoteKey(flags);
        if (!key) return nullptr;
        auto note = findNote(*tm, key->patternId, key->unitId, key->pitch, key->startBeat);
        if (!note)
            return CommandRegistry::fail("no note at pattern " +
                                         std::to_string(key->patternId.value) + ", unit " +
                                         std::to_string(key->unitId) + ", pitch " +
                                         std::to_string(key->pitch) + ", start " +
                                         std::to_string(key->startBeat));

        float velocity = note->velocity;
        if (auto it = flags.find("velocity"); it != flags.end()) {
            auto v = safeStof(it->second);
            if (!v) return nullptr;
            velocity = *v;
        }
        float pan = note->pan;
        if (auto it = flags.find("pan"); it != flags.end()) {
            auto p = safeStof(it->second);
            if (!p) return nullptr;
            pan = *p;
        }
        // V82-M2: per-step chance and ratchet (FD-27's engine fields).
        float chance = note->chance;
        if (auto it = flags.find("chance"); it != flags.end()) {
            auto c = safeStof(it->second);
            if (!c || *c < 0.0f || *c > 1.0f) return CommandRegistry::fail("chance is 0..1");
            chance = *c;
        }
        uint8_t ratchet = note->ratchet;
        if (auto it = flags.find("ratchet"); it != flags.end()) {
            auto r = safeStoi(it->second);
            if (!r || *r < 1 || *r > 4) return CommandRegistry::fail("ratchet is 1..4");
            ratchet = static_cast<uint8_t>(*r);
        }
        return std::make_unique<UpdateNoteCommand>(tm->getPatternManager(), key->patternId, *note, velocity, pan,
                                                   chance, ratchet);
    });

    // ===== Mixer routing (V82-M5, FD-53) =====
    // Tracks are addressed by index, as every other verb does (list_tracks
    // shows index and id); -1 names the master. The routing commands throw on
    // an illegal route and CommandHistory swallows a throwing execute(), so
    // every illegal request is refused HERE with a reason — never reported ok.
    const auto trackAt = [](TrackManager& tm, std::string_view raw, const char* what,
                            MixerChannel*& out) -> std::optional<std::string> {
        auto idx = safeStoi(raw);
        if (!idx || *idx < 0) return std::string(what) + " must be a track index >= 0";
        out = tm.getChannel(static_cast<size_t>(*idx));
        if (!out) return "no track at index " + std::string(raw);
        return std::nullopt;
    };
    const auto sendRoute = [](MixerChannel& ch, uint64_t sendId, AudioRoute& out) {
        for (const auto& r : ch.getSends()) {
            if (r.sendId == sendId) {
                out = r;
                return true;
            }
        }
        return false;
    };

    reg.registerCommand("route_unit", [trackAt](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto unitRaw = requireFlag(flags, "unit");
        auto trackRaw = requireFlag(flags, "track");
        if (!unitRaw || !trackRaw) return nullptr;
        auto unit = safeStoull(*unitRaw);
        if (!unit || !tm->getUnitManager().getUnit(static_cast<UnitID>(*unit)))
            return CommandRegistry::fail("no unit " + std::string(*unitRaw) + " (list_units shows them)");
        uint32_t channelId = MASTER_MIXER_CHANNEL_ID; // a unit's "master" destination is 0
        if (*trackRaw != "-1") {
            MixerChannel* ch = nullptr;
            if (auto err = trackAt(*tm, *trackRaw, "track", ch)) return CommandRegistry::fail(*err);
            channelId = ch->getChannelId();
        }
        return std::make_unique<SetUnitMixerChannelCommand>(*tm, static_cast<UnitID>(*unit), channelId);
    });

    reg.registerCommand("route_pattern", [trackAt](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto patternRaw = requireFlag(flags, "pattern");
        auto trackRaw = requireFlag(flags, "track");
        if (!patternRaw || !trackRaw) return nullptr;
        auto patternId = safeStoull(*patternRaw);
        const PatternSource* pattern =
            patternId ? tm->getPatternManager().getPattern(PatternID{*patternId}) : nullptr;
        if (!pattern) return CommandRegistry::fail("no pattern " + std::string(*patternRaw) + " (list_patterns shows them)");
        if (!pattern->isAudio())
            return CommandRegistry::fail("pattern " + std::string(*patternRaw) +
                                         " is a MIDI pattern; its notes follow their units (use route_unit)");
        uint32_t channelId = MASTER_MIXER_CHANNEL_ID;
        if (*trackRaw != "-1") {
            MixerChannel* ch = nullptr;
            if (auto err = trackAt(*tm, *trackRaw, "track", ch)) return CommandRegistry::fail(*err);
            channelId = ch->getChannelId();
        }
        // The command reports failure by not executing (no throw), and a
        // non-executed command is not undoable — validated above so it runs.
        return std::make_unique<SetAudioPatternMixerChannelCommand>(*tm, PatternID{*patternId}, channelId);
    });

    reg.registerCommand("make_clip_unique", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto idRaw = requireFlag(flags, "id");
        if (!idRaw) return nullptr;
        auto idOpt = parseObjectId(*idRaw);
        if (!idOpt) return CommandRegistry::fail("not a clip id: " + std::string(*idRaw));
        const ClipInstanceID clipId(*idOpt);
        const auto* clip = tm->getPlaylistModel().getClip(clipId);
        if (!clip || !clip->patternId.isValid()) return CommandRegistry::fail("no clip " + std::string(*idRaw));
        if (!tm->getPatternManager().getPattern(clip->patternId))
            return CommandRegistry::fail("clip " + std::string(*idRaw) + " has no pattern to copy");
        return std::make_unique<MakeClipPatternUniqueCommand>(*tm, clipId);
    });

    reg.registerCommand("set_output", [trackAt](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        auto toRaw = requireFlag(flags, "to");
        if (!trackRaw || !toRaw) return nullptr;
        MixerChannel* src = nullptr;
        if (auto err = trackAt(*tm, *trackRaw, "track", src)) return CommandRegistry::fail(*err);
        uint32_t target = kMasterId;
        if (*toRaw != "-1") {
            MixerChannel* dst = nullptr;
            if (auto err = trackAt(*tm, *toRaw, "to", dst)) return CommandRegistry::fail(*err);
            target = dst->getChannelId();
            if (target == src->getChannelId()) return CommandRegistry::fail("a track cannot output into itself");
            if (!tm->canRouteTo(src->getChannelId(), target))
                return CommandRegistry::fail("that output would make a routing loop");
        }
        return std::make_unique<SetMainOutputCommand>(*tm, src->getChannelId(), target);
    });

    reg.registerCommand("add_send", [trackAt](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        auto toRaw = requireFlag(flags, "to");
        if (!trackRaw || !toRaw) return nullptr;
        MixerChannel* src = nullptr;
        if (auto err = trackAt(*tm, *trackRaw, "track", src)) return CommandRegistry::fail(*err);
        MixerChannel* dst = nullptr;
        if (*toRaw == "-1") return CommandRegistry::fail("a send cannot target the master; use set_output");
        if (auto err = trackAt(*tm, *toRaw, "to", dst)) return CommandRegistry::fail(*err);
        if (dst == src) return CommandRegistry::fail("a track cannot send to itself");
        if (!tm->canRouteTo(src->getChannelId(), dst->getChannelId()))
            return CommandRegistry::fail("that send would make a routing loop");
        AudioRoute route;
        route.targetChannelId = dst->getChannelId();
        if (auto it = flags.find("level"); it != flags.end()) {
            auto v = safeStof(it->second);
            if (!v) return nullptr;
            route.gain = *v;
        }
        if (auto it = flags.find("pan"); it != flags.end()) {
            auto v = safeStof(it->second);
            if (!v) return nullptr;
            route.pan = *v;
        }
        if (auto it = flags.find("pre_fader"); it != flags.end()) route.postFader = !parseFlagBool(it->second);
        if (auto it = flags.find("sidechain"); it != flags.end()) route.sidechainOnly = parseFlagBool(it->second);
        return std::make_unique<AddSendCommand>(*tm, src->getChannelId(), route);
    });

    reg.registerCommand("set_send", [trackAt, sendRoute](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        auto sendRaw = requireFlag(flags, "send");
        if (!trackRaw || !sendRaw) return nullptr;
        MixerChannel* src = nullptr;
        if (auto err = trackAt(*tm, *trackRaw, "track", src)) return CommandRegistry::fail(*err);
        auto sendId = safeStoull(*sendRaw);
        AudioRoute route;
        if (!sendId || !sendRoute(*src, *sendId, route))
            return CommandRegistry::fail("no send " + std::string(*sendRaw) + " on track " + std::string(*trackRaw) +
                                         " (get_routing_graph shows sendIds)");
        if (auto it = flags.find("level"); it != flags.end()) {
            auto v = safeStof(it->second);
            if (!v) return nullptr;
            route.gain = *v;
        }
        if (auto it = flags.find("pan"); it != flags.end()) {
            auto v = safeStof(it->second);
            if (!v) return nullptr;
            route.pan = *v;
        }
        if (auto it = flags.find("pre_fader"); it != flags.end()) route.postFader = !parseFlagBool(it->second);
        if (auto it = flags.find("mute"); it != flags.end()) route.mute = parseFlagBool(it->second);
        if (auto it = flags.find("sidechain"); it != flags.end()) route.sidechainOnly = parseFlagBool(it->second);
        return std::make_unique<EditSendCommand>(*tm, src->getChannelId(), *sendId, route);
    });

    reg.registerCommand("remove_send", [trackAt, sendRoute](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        auto sendRaw = requireFlag(flags, "send");
        if (!trackRaw || !sendRaw) return nullptr;
        MixerChannel* src = nullptr;
        if (auto err = trackAt(*tm, *trackRaw, "track", src)) return CommandRegistry::fail(*err);
        auto sendId = safeStoull(*sendRaw);
        AudioRoute route;
        if (!sendId || !sendRoute(*src, *sendId, route))
            return CommandRegistry::fail("no send " + std::string(*sendRaw) + " on track " + std::string(*trackRaw));
        return std::make_unique<RemoveSendCommand>(*tm, src->getChannelId(), *sendId);
    });

    reg.registerCommand("move_effect", [trackAt](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto trackRaw = requireFlag(flags, "track");
        auto fromRaw = requireFlag(flags, "from");
        auto toRaw = requireFlag(flags, "to");
        if (!trackRaw || !fromRaw || !toRaw) return nullptr;
        MixerChannel* ch = nullptr;
        if (auto err = trackAt(*tm, *trackRaw, "track", ch)) return CommandRegistry::fail(*err);
        auto from = safeStoi(*fromRaw);
        auto to = safeStoi(*toRaw);
        if (!from || !to || *from < 0 || *to < 0) return nullptr;
        auto& chain = ch->getEffectChain();
        if (static_cast<size_t>(*from) >= chain.slotCount() || !chain.getPlugin(static_cast<size_t>(*from)))
            return CommandRegistry::fail("no effect in slot " + std::string(*fromRaw));
        if (static_cast<size_t>(*to) >= EffectChain::kMaxSlots) return CommandRegistry::fail("slot out of range");
        if (*from == *to) return CommandRegistry::fail("the effect is already in that slot");
        return std::make_unique<MovePluginCommand>(*tm, *ch, static_cast<size_t>(*from), static_cast<size_t>(*to));
    });
}

} // namespace Audio
} // namespace Aestra

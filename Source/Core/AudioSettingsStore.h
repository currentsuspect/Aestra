// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// One parser for audio_settings.conf (#649).
//
// The file previously had two independent readers that disagreed about what it
// contained: AestraAudioController::loadSavedAudioSelection read `device` and
// `input_device` and nothing else, while AudioSettingsPage::loadSettings read
// all thirteen keys but could not apply any of them. That is why `samplerate`
// and `buffersize` were persisted, displayed, and applied by nobody — the
// reader that ran at startup did not know they existed.
//
// parse() and serialize() are stream-based and dependency-free so they can be
// tested without a platform layer or a UI; only path resolution and the
// convenience load()/save() wrappers live in the .cpp.

#include <cstdint>
#include <filesystem>
#include <istream>
#include <ostream>
#include <string>

namespace Aestra {

/**
 * @brief Audio configuration as persisted in audio_settings.conf.
 *
 * Every field carries an explicit "not present in the file" state. That
 * distinction is load-bearing: applying a *default* over a value the driver
 * negotiated is indistinguishable, at the call site, from applying a value the
 * user chose. Absent must mean "leave it alone", not "apply the default".
 */
struct AudioSettings {
    /// Sentinel for a key that was absent or unparseable.
    static constexpr int kUnset = -1;

    // Device-manager settings: applied before the stream is opened.
    int driver{kUnset};
    int deviceId{kUnset};
    int inputDeviceId{kUnset};
    /// The devices' names (empty = not saved). Ids shift when devices come and go; the name wins when present.
    std::string deviceName;
    std::string inputDeviceName;
    int sampleRate{kUnset};
    /// tri-state: 1 the rate was picked in Settings; 0 or absent: follow the device where the driver shares it (#1618)
    int sampleRateFixed{kUnset};
    int bufferSize{kUnset};

    // Engine DSP settings: applied once the engine exists.
    int qualityPreset{kUnset};
    int resampling{kUnset};
    int dithering{kUnset};
    int threads{kUnset};
    int previewDuckingDb{kUnset};
    int dcRemoval{kUnset};     ///< tri-state: kUnset / 0 off / 1 on
    int masterLimiter{kUnset}; ///< tri-state
    int multiThreading{kUnset};///< tri-state
    int stopCutsSound{kUnset}; ///< tri-state: stop cuts all sound instead of letting notes release
};

/// True when a field was actually present in the file.
inline bool isSet(int field) { return field != AudioSettings::kUnset; }

// Presence is not sanity. kUnset rules out exactly one value (-1), so a
// hand-edited or corrupted config can still carry 0 or a negative through
// isSet() and reach a consumer. buffersize=0 is the dangerous one: it is a
// divisor and an allocation size. A value outside these ranges carries no user
// intent, so consumers treat it as absent and fall back to their default —
// loudly, never silently.

/// Plausible device sample rates. Generous on purpose; this rejects garbage,
/// not unusual-but-real hardware.
inline bool isPlausibleSampleRate(int v) { return v >= 8000 && v <= 768000; }

/// The rate a stream opens at when neither the device nor the file gives one.
inline constexpr std::uint32_t kDefaultStreamRate = 48000;

/**
 * @brief The rate to open the stream at (#1618).
 *
 * A driver that shares the device with other apps (PulseAudio, PipeWire, JACK) re-clocks an idle device to whatever
 * rate a stream asks for, and every other app hears it. There the device's own rate wins unless a rate was picked in
 * Settings. A saved samplerate alone is no pick: Settings wrote it on every save, whatever the user touched.
 *
 * @param saved What audio_settings.conf holds.
 * @param driverSharesDevice True for a driver whose device runs at a rate the system sets.
 * @param deviceRate The rate the system runs the device at now; 0 when unknown.
 * @return The rate to ask the driver for.
 */
inline std::uint32_t chooseStreamRate(const AudioSettings& saved, bool driverSharesDevice, std::uint32_t deviceRate) {
    const bool savedIsPlausible = isPlausibleSampleRate(saved.sampleRate);
    const bool deviceIsKnown = isPlausibleSampleRate(static_cast<int>(deviceRate));
    if (driverSharesDevice && deviceIsKnown && !(saved.sampleRateFixed == 1 && savedIsPlausible)) return deviceRate;
    if (savedIsPlausible) return static_cast<std::uint32_t>(saved.sampleRate);
    return kDefaultStreamRate;
}

/// Plausible driver buffer sizes, in frames.
inline bool isPlausibleBufferSize(int v) { return v >= 16 && v <= 16384; }

/// Valid DitheringMode enumerators (None, Triangular, HighPass, NoiseShaped).
/// Casting an out-of-range integer to the enum and handing it to the engine is
/// not something the engine is required to survive.
inline bool isPlausibleDitheringMode(int v) { return v >= 0 && v <= 3; }

/// Valid resampling-quality indices as offered by the settings dropdown.
inline bool isPlausibleResamplingIndex(int v) { return v >= 0 && v <= 3; }

/**
 * @brief Parse `key=value` lines. Unknown keys are ignored; malformed values
 *        leave their field unset rather than defaulting.
 *
 * Deliberately tolerant: a corrupt line must not discard the rest of the file,
 * because that would silently reset every setting after it.
 */
AudioSettings parseAudioSettings(std::istream& in);

/**
 * @brief Write every SET field. Unset fields are omitted, so a round trip
 *        through parse/serialize never invents a value that was not there.
 */
void serializeAudioSettings(std::ostream& out, const AudioSettings& settings);

/// Writes @p text beside @p target and swaps it in. False when any of it could not be written: the old file is then whole.
bool replaceWholeFile(const std::filesystem::path& target, const std::string& text);

/// Resolved path to audio_settings.conf (app-data, with the legacy cwd fallback).
std::string audioSettingsConfigPath();

/// Convenience: parse the file at audioSettingsConfigPath(). All-unset if absent.
AudioSettings loadAudioSettings();

} // namespace Aestra

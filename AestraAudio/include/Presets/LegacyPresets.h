// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Presets/Preset.h"
#include "Presets/PresetLibrary.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {
namespace Presets {

/// The plugin id of Aestra Verb, whose editor kept its own user presets before FD-72.
inline constexpr const char* kVerbPluginId = "com.Aestrastudios.verb";

/// Every folder the Verb editor may have kept its user presets in before FD-72 (one `.aeverb` JSON file each).
/// It used $HOME, and the working folder when there was none, which is the usual case on Windows: there that is the
/// folder Aestra was started from. An in-app update moves that folder to `<folder>.old`, so that is looked in too.
std::vector<std::filesystem::path> legacyVerbPresetDirs();

/// Reads one `.aeverb` file's text as a Verb preset (params by name). `fallbackName` is used when the file has none.
std::optional<Preset> presetFromLegacyVerb(const std::string& text, const std::string& fallbackName);

/// Copies every `.aeverb` in `legacyDirs` into the library as "Yours", once: a marker in the library root records
/// that it ran, so a preset the producer later deletes does not come back. While none of the folders exists there is
/// no marker, so a folder that turns up later is still read. The old files are left where they are.
/// Returns how many were imported.
int importLegacyVerbPresets(const PresetLibrary& library, const std::vector<std::filesystem::path>& legacyDirs);

} // namespace Presets
} // namespace Audio
} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Files dragged in from another program (the file manager, a browser): what each one is, and where it goes. They land
// through the same drop targets as a sound dragged from Aestra's own browser, so both behave alike.
#pragma once

#include "../../AestraUI/Core/NUIDragDrop.h"
#include "../../AestraUI/Core/NUIThemeSystem.h"
#include "../Components/FileBrowser.h"

#include <filesystem>
#include <string>
#include <vector>

namespace Aestra::ExternalFileDrop {

/// Lands @p paths at @p position. A song opens wherever it is dropped, through @p timeline. Returns what to tell the
/// user, or nothing when everything landed.
inline std::string land(const std::vector<std::string>& paths, const AestraUI::NUIPoint& position, AestraUI::IDropTarget* timeline) {
    using AestraUI::DragDataType;
    using AestraUI::FileFilter;
    using AestraUI::FileType;
    std::vector<AestraUI::DragData> files;
    bool folder = false;
    for (const auto& path : paths) {
        std::error_code ec;
        const bool isFolder = std::filesystem::is_directory(path, ec);
        folder = folder || isFolder;
        if (isFolder || !FileFilter::isAllowed(path)) continue;
        AestraUI::DragData data;
        const auto type = FileFilter::getType(path, false);
        data.type = type == FileType::ProjectFile ? DragDataType::Project
                    : type == FileType::MidiFile  ? DragDataType::MidiClip
                                                  : DragDataType::File;
        data.filePath = path;
        data.displayName = path.substr(path.find_last_of("/\\") + 1);
        data.accentColor = AestraUI::NUIThemeManager::getInstance().getColor("accentPrimary");
        if (data.type == DragDataType::Project) {
            if (timeline) timeline->onDrop(data, position);
            return {};
        }
        files.push_back(std::move(data));
    }
    if (files.empty()) return folder ? "Drop the sounds in the folder, not the folder itself" : "Aestra cannot use this kind of file";

    std::string refusal;
    const int landed = AestraUI::NUIDragDropManager::getInstance().dropFiles(files, position, &refusal);
    if (landed == 0) return refusal.empty() ? "Drop sounds on the timeline or in the Arsenal" : refusal;
    if (landed < static_cast<int>(paths.size()))
        return "Added " + std::to_string(landed) + " of " + std::to_string(paths.size()) + " files";
    return {};
}

} // namespace Aestra::ExternalFileDrop

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../Core/FilePicking.h"
#include "AestraFileDialog.h"

#include <functional>
#include <string>
#include <utility>

namespace Aestra {

/// One request for Aestra's file picker: what it is for, what its main button says, and what to do with the answer.
struct FilePickerRequest {
    std::string title;                 ///< "Import a MIDI file"
    FilePicking::Kind kind{FilePicking::Kind::Audio};
    std::string actionLabel;           ///< the main button: "Import", "Relink", "Use this folder"
    std::string startFolder;           ///< where to open; empty = where the last picker of this kind was
    std::function<void(const std::string& path)> onPick;  ///< called on the UI thread after the sheet hides
    std::function<void()> onCancel;    ///< Esc or the close cross (not Browse…, which hands over to onBrowse)
    std::function<void()> onBrowse;    ///< the system picker, for a file somewhere unusual; empty = no Browse… button
    bool save{false};                  ///< saving: a name field, and onPick gets the folder plus that name
    std::string saveName;              ///< saving: what the name field starts with ("Untitled")
    std::string saveExtension;         ///< saving: added to the name when it doesn't end in it ("aes")
    bool newFolder{false};             ///< saving: the name is for a new folder the caller makes, so nothing here is replaced
    /// A folder picker that also lists the sounds in each folder, to hear them: the second button, which hands back the
    /// chosen sound instead of the folder ("Load this sound"). Empty = a plain folder picker, folders only.
    std::string soundLabel;
    std::string hint;                  ///< the line under the list; empty = the picker's own words for its kind
};

/**
 * @brief The one way to ask for a file or folder (FD-81: one named path per capability). The app installs Aestra's
 * picker sheet at startup; every place that used to open the system picker asks here. Where no sheet is installed
 * (headless tools, tests), open() returns false and the caller keeps its system picker. UI thread only.
 */
namespace InAppFilePicker {

/// Opens the sheet for a request; false when the sheet is gone (window closing).
using Opener = std::function<bool(FilePickerRequest&)>;

inline Opener& opener() {
    static Opener installed;
    return installed;
}

inline void install(Opener open) { opener() = std::move(open); }

/// Show Aestra's picker for @p request. False (and nothing shown) when there is none.
inline bool open(FilePickerRequest request) {
    return opener() && opener()(request);
}

/// Show Aestra's picker for @p request; where there is none, run its Browse… (the system picker) straight away.
inline bool openOrBrowse(FilePickerRequest request) {
    auto browse = request.onBrowse;
    if (open(std::move(request))) return true;
    if (browse) browse();
    return false;
}

/// For a component that polls a PendingFileDialog from onUpdate(): Aestra's picker answers into @p pending when
/// there is one (its Browse… runs @p systemCall), else @p systemCall runs as before. @p request's callbacks are set
/// here. Returns whether a picker opened.
inline bool pickInto(PendingFileDialog& pending, FilePickerRequest request, FileDialogCall systemCall) {
    if (!opener()) return pending.start(std::move(systemCall));
    return pending.startWith([&request, &systemCall](std::function<void(std::string)> deliver) {
        request.onPick = [deliver](const std::string& path) { deliver(path); };
        request.onCancel = [deliver]() { deliver({}); };
        request.onBrowse = [deliver, call = systemCall]() {
            if (!runFileDialogDetached(call, deliver)) deliver({});
        };
        return open(std::move(request));
    });
}

} // namespace InAppFilePicker
} // namespace Aestra

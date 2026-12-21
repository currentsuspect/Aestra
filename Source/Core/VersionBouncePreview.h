// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Hearing a version's bounce from the Versions dock (and Bring over's Listen). The bounce plays on the shared preview
// voice, the one the audio callback mixes in every view: the Audition engine it used before is only heard in the
// Audition view, so on the Timeline the play button turned to pause and nothing came out. Tested headlessly by
// VersionBouncePreviewTest.

#include "Playback/PreviewEngine.h"
#include "VersionBounce.h"

#include <string>

namespace Aestra {
namespace VersionBounce {

/// The bounce is heard as it was rendered: its loudness is what the card shows, so no preview trim is added.
constexpr float kPreviewGainDb = 0.0f;

/// Starts the whole bounce on the preview voice. It decodes on the engine's worker, so a ten-minute bounce never
/// holds up the screen, and it plays to its end: a browser preview stops at 60 seconds, a bounce runs up to
/// kMaxSeconds. Pending while it decodes; Failed for an empty path.
inline Audio::PreviewResult playForPreview(Audio::PreviewEngine& engine, const std::string& wavPath) {
    if (wavPath.empty())
        return Audio::PreviewResult::Failed;
    return engine.playWhole(wavPath, kPreviewGainDb, kMaxSeconds);
}

} // namespace VersionBounce
} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// ClipJobUi — FD-106: how the clip views reach the long clip jobs (Denoise, Bounce in Place).
//
// The timeline, its right-click menu and the Audio Clip Editor never run a job and never draw their own progress: they
// ask "what is this clip doing?" and say "start this" through these hooks, which the app fills in from its services.

#include "../App/ClipJobBoard.h"
#include "Models/ClipInstance.h"

#include <functional>
#include <string>
#include <vector>

namespace Aestra {

struct ClipJobUiHooks {
    /// Start Denoise on one audio clip (the question about the one-time download, if any, is the service's).
    std::function<void(Audio::ClipInstanceID)> denoise;
    /// Start Bounce in Place on these clips.
    std::function<void(const std::vector<Audio::ClipInstanceID>&)> bounce;
    /// Freeze the track these clips play (Audio::freezableClips): the same job as a bounce, but it can be thawed.
    std::function<void(const std::vector<Audio::ClipInstanceID>&)> freeze;
    /// What a clip is doing right now (any thread; cheap).
    std::function<ClipJobStatus(Audio::ClipInstanceID)> status;
    /// Whether Denoise can run on this machine, and if not, why (the tooltip). Empty = available.
    std::function<std::string()> denoiseUnavailable;
};

} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Hearing a version's bounce from the Versions dock (and Bring over's Listen). The bounce plays on the shared preview
// voice, the one the audio callback mixes in every view: the Audition engine it used before is only heard in the
// Audition view, so on the Timeline the play button turned to pause and nothing came out. Tested headlessly by
// VersionBouncePreviewTest.

#include "VersionBounce.h"

#include "IO/MiniAudioDecoder.h"
#include "IO/SamplePool.h"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {
namespace VersionBounce {

/// The bounce is heard as it was rendered: its loudness is what the card shows, so no preview trim is added.
constexpr float kPreviewGainDb = 0.0f;

/// The whole bounce, ready for PreviewEngine::playBuffer; nothing when it cannot be read. A path play would cut it
/// short: the browser preview decodes at most 60 seconds, and a bounce runs up to kMaxSeconds.
inline std::shared_ptr<Audio::AudioBuffer> loadForPreview(const std::string& wavPath) {
    std::vector<float> audio;
    uint32_t rate = 0, channels = 0;
    if (wavPath.empty() || !Audio::decodeAudioFile(wavPath, audio, rate, channels) || audio.empty() || rate == 0 ||
        channels == 0)
        return nullptr;
    auto buffer = std::make_shared<Audio::AudioBuffer>();
    buffer->numFrames = audio.size() / channels;
    buffer->data = std::move(audio);
    buffer->channels = channels;
    buffer->sampleRate = rate;
    buffer->sourcePath = wavPath;
    return buffer;
}

} // namespace VersionBounce
} // namespace Aestra

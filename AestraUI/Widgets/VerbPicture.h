// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUITypes.h"
#include "PluginPicture.h"

#include <functional>
#include <vector>

namespace AestraUI {

class NUIRenderer;

/// The Verb's picture: every sound walks away from you into the room and fades as far as the decay lets it.
///
/// The front line is the sound arriving now, measured. Each line behind it is the sound that arrived that long ago,
/// lowered by what the room has taken from each frequency since: a line lies flat once it has lost 60 dB.
class VerbPicture {
public:
    struct Room {
        float seconds = 1.0f;      ///< the decay the knob reports
        float predelaySeconds = 0.0f;
        float width = 1.0f;        ///< 0..1
        float lowCutHz = 0.0f;     ///< 0 = off
        float highCutHz = 0.0f;    ///< 0 = off
        bool frozen = false;
        bool bypassed = false;
        std::function<float(float)> decaySecondsAt; ///< decay time by frequency
    };

    explicit VerbPicture(std::shared_ptr<Aestra::Audio::IPluginInstance> instance);

    void setRoom(const Room& room);
    void update(double deltaTime);
    void draw(NUIRenderer& renderer, const NUIRect& well);

    /// Level the room still holds, at the point nearest @p hz, of the sound that arrived @p secondsAgo.
    float heldDb(float hz, float secondsAgo) const;
    /// Level arriving now at the point nearest @p hz.
    float arrivingDb(float hz) const;
    /// How far back the picture reaches.
    float reachSeconds() const;

private:
    using Levels = EditorKit::PictureSpectrum::Levels;
    static constexpr double kRowSeconds = 1.0 / 30.0;
    static constexpr size_t kRows = 1024; ///< 34 s: longer than any decay plus predelay
    static constexpr int kRidges = 46;

    void pushRow();
    float lossDb(int point, float secondsInRoom) const;
    const Levels& row(size_t age) const { return m_rows[(m_next + kRows - 1 - age) % kRows]; }

    EditorKit::PictureWatch m_watch;
    EditorKit::PictureSpectrum m_spectrum;
    std::vector<float> m_samples;
    std::vector<Levels> m_rows;
    Levels m_now{};
    Levels m_rate{};  ///< dB lost each second, by point
    Levels m_gate{};  ///< dB the two cuts take, by point
    Room m_room;
    size_t m_next = 0;
    uint64_t m_rowCount = 0;
    EditorKit::PictureClock m_running;
    double m_clock = 0.0;
};

} // namespace AestraUI

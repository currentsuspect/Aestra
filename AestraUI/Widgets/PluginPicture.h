// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUITypes.h"
#include "Plugin/PluginPictureFeed.h"
#include "PluginHost.h"

#include <array>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <utility>
#include <vector>

namespace AestraUI {

class NUIRenderer;
struct NUIMouseEvent;

namespace EditorKit {

/// Keeps a plugin's picture feed running for as long as its editor exists.
class PictureWatch {
public:
    explicit PictureWatch(std::shared_ptr<Aestra::Audio::IPluginInstance> instance);
    ~PictureWatch();
    PictureWatch(const PictureWatch&) = delete;
    PictureWatch& operator=(const PictureWatch&) = delete;

    /// Null when the plugin has no feed.
    const Aestra::Audio::PluginPictureFeed* feed() const { return m_feed; }

private:
    std::shared_ptr<Aestra::Audio::IPluginInstance> m_instance; ///< owns the feed
    Aestra::Audio::PluginPictureFeed* m_feed = nullptr;
};

/// A measured spectrum on the plugins' shared axis: kPoints steps from 20 Hz to 20 kHz, equal in octaves.
/// A full-scale sine reads 0 dB.
class PictureSpectrum {
public:
    static constexpr uint32_t kFft = 4096;
    static constexpr int kPoints = 121;
    static constexpr float kFloorDb = -120.0f;
    using Levels = std::array<float, kPoints>;

    static float frequencyAt(int point);

    PictureSpectrum();
    void measure(const float* samples, double sampleRate, Levels& out); ///< @p samples holds kFft frames
    /// Amplitude of each FFT bin of the last measurement.
    const std::vector<float>& magnitudes() const { return m_magnitude; }

private:
    std::vector<float> m_window, m_cos, m_sin, m_re, m_im, m_magnitude;
};

/// Mono sum of the newest @p count frames of one side of the plugin, @p delay frames back. False (and silence) when
/// nothing is held.
bool readMono(const Aestra::Audio::PluginPictureFeed& feed, bool output, uint32_t count, std::vector<float>& out,
              uint32_t delay = 0);

/// Tells a plugin that is running from one that has stopped, whose last sound must not stay on screen.
class PictureClock {
public:
    /// True when the plugin has run within the last moments.
    bool update(const Aestra::Audio::PluginPictureFeed* feed, double deltaTime);

private:
    uint64_t m_position = 0;
    double m_quiet = 1.0;
};

/// The spectrum going in beside the spectrum coming out, at the same moment: the input is taken as much earlier as the
/// plugin is late. A peak shows at once and falls smoothly.
class PictureSides {
public:
    explicit PictureSides(std::shared_ptr<Aestra::Audio::IPluginInstance> instance);

    void update(double deltaTime);
    const PictureSpectrum::Levels& in() const { return m_in; }
    const PictureSpectrum::Levels& out() const { return m_out; }
    const std::vector<float>& inWave() const { return m_inWave; }
    const std::vector<float>& outWave() const { return m_outWave; }

    /// Matches the output to the input's own level before measuring, so what differs is only what is new or gone.
    void setLevelMatched(bool matched) { m_matched = matched; }
    /// Level matched only: the energy that was not in the input, as a share of its level, 0..1.
    float addedShare() const { return m_added; }
    double sampleRate() const;

private:
    void matchLevel(double sampleRate);

    std::shared_ptr<Aestra::Audio::IPluginInstance> m_instance;
    PictureWatch m_watch;
    PictureClock m_clock;
    PictureSpectrum m_spectrum;
    PictureSpectrum::Levels m_in{}, m_out{};
    std::vector<float> m_inWave, m_outWave, m_inBins;
    float m_added = 0.0f;
    bool m_matched = false;
};

/// Where the tail in @p levels[from..to) ends: at @p to, or where a later sound comes in on top of it, however quiet.
size_t tailEnd(const float* levels, size_t from, size_t to);

/// How loud each side was over time: one column of peaks for every @p columnSeconds of sound, newest first.
class PictureHistory {
public:
    struct Column {
        float in[2]{};  ///< left, right; linear
        float out[2]{};
        float inPeak() const { return in[0] > in[1] ? in[0] : in[1]; }
        float outPeak() const { return out[0] > out[1] ? out[0] : out[1]; }
    };

    PictureHistory(std::shared_ptr<Aestra::Audio::IPluginInstance> instance, size_t columns, double columnSeconds);

    void update(double deltaTime);
    /// @p age 0 is the newest finished column.
    const Column& at(size_t age) const { return m_columns[(m_next + m_columns.size() - 1 - age) % m_columns.size()]; }
    size_t size() const { return m_columns.size(); }
    uint64_t count() const { return m_count; } ///< columns finished since the editor opened
    bool running() const { return m_running; } ///< false once the plugin has stopped, as when its slot is bypassed
    double columnSeconds() const { return m_columnSeconds; }
    /// How often sound was missed because the window stalled for longer than the feed holds.
    uint64_t gaps() const { return m_gaps; }

private:
    void push(const Column& column);

    std::shared_ptr<Aestra::Audio::IPluginInstance> m_instance;
    PictureWatch m_watch;
    PictureClock m_clock;
    std::vector<Column> m_columns;
    std::vector<float> m_lane;
    double m_columnSeconds;
    double m_silence = 0.0; ///< time to fill with silence while the plugin is stopped
    double m_carry = 0.0;   ///< fraction of a frame owed to the next column
    uint64_t m_read = 0;
    uint64_t m_count = 0;
    uint64_t m_gaps = 0;
    bool m_running = false;
    size_t m_next = 0;
};

/// Height 0..1 on a picture whose floor is @p floorDb and top @p topDb, for a level that leans 3 dB an octave the way
/// music does.
float musicHeight(float db, float hz, float floorDb, float topDb);

/// A curve on the shared axis as heights 0..1 over a plot.
using PictureCurve = PictureSpectrum::Levels;
PictureCurve heightsOf(const PictureSpectrum::Levels& levels, float floorDb, float topDb);
PictureCurve lowerOf(const PictureCurve& a, const PictureCurve& b);
PictureCurve higherOf(const PictureCurve& a, const PictureCurve& b);
void fillBetween(NUIRenderer& renderer, const NUIRect& plot, const PictureCurve& top, const PictureCurve& bottom,
                 NUIColor color);
void strokeCurve(NUIRenderer& renderer, const NUIRect& plot, const PictureCurve& curve, float thickness, NUIColor color);

/// The names of a picture's colours, ending at @p rightX.
void drawLegend(NUIRenderer& renderer, float rightX, float centreY,
                std::initializer_list<std::pair<NUIColor, const char*>> entries);

/// A violet dot on a picture that is dragged to set what it sits on. A double-click puts it back.
class PictureHandle {
public:
    void draw(NUIRenderer& renderer, NUIPoint at, const NUIPoint* mouse, bool bypassed);
    /// @p moved gets the pointer's travel since the last event, in pixels.
    bool onMouse(const NUIMouseEvent& event, const std::function<void(float, float)>& moved,
                 const std::function<void()>& reset);
    bool dragging() const { return m_dragging; }

private:
    NUIPoint m_at, m_last;
    bool m_dragging = false;
};

/// Puts one parameter back to the plugin's own default.
void resetParameter(Aestra::Audio::IPluginInstance& instance, uint32_t id);

/// The notes standing out of a sound: up to three, loudest first, as MIDI note numbers with their fractions. The overtones
/// of a note already found are left out. Empty for silence and for noise.
struct PictureNote {
    float note = 0.0f;
    float db = 0.0f;
};
std::vector<PictureNote> notesIn(const std::vector<float>& magnitudes, double sampleRate);

/// Finds the hits in a history: a column well above what came just before it.
class HitFinder {
public:
    /// Feed columns oldest first. True when @p level starts a hit at least @p gap columns after the last one.
    bool isHit(float level, double columnSeconds, double gapSeconds);

private:
    float m_fast = 0.0f, m_slow = 0.0f, m_last = 0.0f;
    double m_since = 10.0;
};

} // namespace EditorKit
} // namespace AestraUI

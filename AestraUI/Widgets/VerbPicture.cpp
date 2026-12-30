// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "VerbPicture.h"

#include "NUIRenderer.h"
#include "PluginEditorKit.h"
#include "../Core/NUISkin.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace AestraUI {

namespace {
using Spectrum = EditorKit::PictureSpectrum;

constexpr float kDecayDb = 60.0f; // a decay time is the time to lose this much

// Drawn height of a level. Music falls about 3 dB an octave, so the axis leans by that much around 1 kHz.
float heightOf(float db, float hz) {
    return std::clamp((db + 3.0f * std::log2(hz / 1000.0f) + 72.0f) / kDecayDb, 0.0f, 1.1f);
}

int pointNearest(float hz) {
    const float at = std::log(std::max(20.0f, hz) / 20.0f) / std::log(1000.0f);
    return std::clamp(static_cast<int>(std::lround(at * (Spectrum::kPoints - 1))), 0, Spectrum::kPoints - 1);
}

float octaveLossDb(float ratio) { return 10.0f * std::log10(1.0f + ratio * ratio); } // one-pole filter
} // namespace

VerbPicture::VerbPicture(std::shared_ptr<Aestra::Audio::IPluginInstance> instance)
    : m_watch(std::move(instance)), m_rows(kRows) {
    m_now.fill(Spectrum::kFloorDb);
    for (auto& r : m_rows) r.fill(Spectrum::kFloorDb);
    setRoom({});
}

void VerbPicture::setRoom(const Room& room) {
    m_room = room;
    for (int p = 0; p < Spectrum::kPoints; ++p) {
        const float hz = Spectrum::frequencyAt(p);
        const float t60 = room.decaySecondsAt ? room.decaySecondsAt(hz) : room.seconds;
        const size_t i = static_cast<size_t>(p);
        m_rate[i] = kDecayDb / std::max(0.05f, t60);
        m_gate[i] = (room.lowCutHz > 0.0f ? octaveLossDb(room.lowCutHz / hz) : 0.0f) +
                    (room.highCutHz > 0.0f ? octaveLossDb(hz / room.highCutHz) : 0.0f);
    }
}

float VerbPicture::reachSeconds() const {
    const float longest = static_cast<float>((kRows - 2) * kRowSeconds);
    return std::clamp((m_room.predelaySeconds + m_room.seconds) * 1.02f, 1.2f, longest);
}

float VerbPicture::lossDb(int point, float secondsInRoom) const {
    const size_t i = static_cast<size_t>(point);
    return m_gate[i] + m_rate[i] * std::max(0.0f, secondsInRoom);
}

float VerbPicture::arrivingDb(float hz) const { return m_now[static_cast<size_t>(pointNearest(hz))]; }

float VerbPicture::heldDb(float hz, float secondsAgo) const {
    if (secondsAgo < m_room.predelaySeconds) return Spectrum::kFloorDb; // the room has not answered yet
    const size_t age = std::min(kRows - 1, static_cast<size_t>(secondsAgo / kRowSeconds));
    const int p = pointNearest(hz);
    return std::max(Spectrum::kFloorDb,
                    row(age)[static_cast<size_t>(p)] - lossDb(p, secondsAgo - m_room.predelaySeconds));
}

void VerbPicture::update(double deltaTime) {
    m_clock += deltaTime;
    if (m_clock < kRowSeconds) return;

    const auto* feed = m_watch.feed();
    const bool running = m_running.update(feed, m_clock);
    if (running && EditorKit::readMono(*feed, false, Spectrum::kFft, m_samples))
        m_spectrum.measure(m_samples.data(), feed->sampleRate(), m_now);
    else
        m_now.fill(Spectrum::kFloorDb);

    // A held room keeps what it has and lets nothing in, as the plugin does. After a long stall the lines catch up.
    const int due = static_cast<int>(m_clock / kRowSeconds);
    m_clock -= due * kRowSeconds;
    if (!m_room.frozen)
        for (int i = 0; i < std::min(due, static_cast<int>(kRows)); ++i) pushRow();
}

void VerbPicture::pushRow() {
    m_rows[m_next] = m_now;
    m_next = (m_next + 1) % kRows;
    ++m_rowCount;
}

void VerbPicture::draw(NUIRenderer& renderer, const NUIRect& well) {
    constexpr int kN = Spectrum::kPoints;
    const auto c = EditorKit::emberColors();
    // The new look: your sound in the track's colour, the room answering in grey (owner's drawing, 29 Dec 2026).
    const NUIColor yours = Skin::dark() ? c.meter : c.inkSoft, room = Skin::dark() ? c.inkSoft : c.meter;
    const float reach = reachSeconds();
    const float floorY = well.bottom() - 36.0f;
    const float depth = well.height * 0.66f;
    const float centre = well.x + well.width * 0.5f;
    const float half = well.width * 0.43f * (0.72f + 0.34f * m_room.width);
    const float tall = well.height * 0.44f;

    // One eye, one floor: z 0 is where the sound arrives and 1 is as far back as the picture reaches.
    struct Place { float left, width, y, scale; };
    const auto place = [&](float z) {
        const float s = 1.0f / (1.0f + 1.55f * z);
        return Place{centre - half * s, 2.0f * half * s, floorY - depth * (1.0f - s) / (1.0f - 1.0f / 2.55f), s};
    };
    const auto across = [&](float hz) { return std::log(hz / 20.0f) / std::log(1000.0f); };

    const Place front = place(0.0f), back = place(1.0f);
    const float step = reach > 8.0f ? 2.0f : reach > 3.0f ? 1.0f : 0.5f;
    for (float t = 0.0f; t < reach; t += step) {
        const Place at = place(t / reach);
        renderer.drawLine({at.left, at.y}, {at.left + at.width, at.y}, 1.0f, c.gridMajor.withAlpha(0.9f - 0.5f * t / reach));
        if (t <= 0.0f) continue;
        char label[16];
        std::snprintf(label, sizeof(label), "%g s", static_cast<double>(t));
        EditorKit::drawTextLeft(renderer, label, at.left + at.width + 8.0f, at.y, 10.0f, c.inkMuted);
    }
    constexpr std::pair<float, const char*> kMarks[] = {{100.0f, "100"}, {1000.0f, "1k"}, {10000.0f, "10k"}};
    for (const auto& [hz, label] : kMarks) {
        const float u = across(hz);
        renderer.drawLine({front.left + front.width * u, front.y}, {back.left + back.width * u, back.y}, 1.0f,
                          c.gridMajor.withAlpha(0.5f));
        const float w = renderer.measureText(label, 10.0f).width;
        EditorKit::drawTextLeft(renderer, label, front.left + front.width * u - w * 0.5f, floorY + 11.0f, 10.0f, c.inkMuted);
    }

    std::array<NUIPoint, kN> top{}, base{};
    const auto line = [&](const Place& at, const auto& heightAt) {
        for (int p = 0; p < kN; ++p) {
            const float x = at.left + at.width * static_cast<float>(p) / static_cast<float>(kN - 1);
            top[static_cast<size_t>(p)] = {x, at.y - heightAt(p) * tall * (0.35f + 0.65f * at.scale)};
            base[static_cast<size_t>(p)] = {x, at.y + 1.0f};
        }
    };

    if (!m_room.bypassed) {
        // Lines sit on whole multiples of their spacing in the room's own time, so they walk back smoothly.
        const int every = std::max(1, static_cast<int>(std::ceil(reach / kRowSeconds / kRidges)));
        const int offset = static_cast<int>(m_rowCount % static_cast<uint64_t>(every));
        const float partial = m_room.frozen ? 0.0f : static_cast<float>(m_clock / kRowSeconds);
        const int last = static_cast<int>(reach / kRowSeconds);
        for (int age = offset + (last / every) * every; age >= 0; age -= every) {
            const float seconds = (static_cast<float>(age) + partial) * static_cast<float>(kRowSeconds);
            const float inRoom = seconds - m_room.predelaySeconds;
            if (inRoom < 0.0f || seconds > reach) continue;
            const float z = seconds / reach;
            float loudest = 0.0f;
            line(place(z), [&](int p) {
                float db = Spectrum::kFloorDb; // the line stands for every moment up to the next one
                for (int k = 0; k < every; ++k)
                    db = std::max(db, row(static_cast<size_t>(age + k))[static_cast<size_t>(p)]);
                const float h = heightOf(db - lossDb(p, inRoom), Spectrum::frequencyAt(p));
                loudest = std::max(loudest, h);
                return h;
            });
            if (loudest <= 0.0f) continue; // nothing of it is left
            renderer.fillWaveform(top.data(), base.data(), kN, c.well.withAlpha(0.82f)); // hides the lines behind
            const float near = std::exp(-inRoom / 0.09f);
            renderer.drawPolyline(top.data(), kN, 1.0f + 0.8f * near,
                                  room.withAlpha((0.2f + 0.8f * std::pow(1.0f - z, 1.3f)) * (0.75f + 0.25f * near)));
        }
    }

    line(front, [&](int p) { return heightOf(m_now[static_cast<size_t>(p)], Spectrum::frequencyAt(p)); });
    renderer.fillWaveform(top.data(), base.data(), kN, yours.withAlpha(0.16f));
    renderer.drawPolyline(top.data(), kN, 1.8f, m_room.bypassed ? c.inkOff : yours);

    if (m_room.predelaySeconds >= 0.001f && !m_room.bypassed) {
        const Place answer = place(std::min(1.0f, m_room.predelaySeconds / reach));
        renderer.drawLine({front.left, front.y}, {answer.left, answer.y}, 2.0f, c.inkSoft);
        char label[48];
        std::snprintf(label, sizeof(label), "%d ms before the room answers",
                      static_cast<int>(std::lround(m_room.predelaySeconds * 1000.0f)));
        EditorKit::drawTextLeft(renderer, label, front.left, well.bottom() - 12.0f, 10.0f, c.inkMuted);
    }
    char head[24];
    std::snprintf(head, sizeof(head), "%.1f s", static_cast<double>(m_room.seconds));
    EditorKit::drawTextRight(renderer, m_room.bypassed ? "Bypassed" : m_room.frozen ? "Held" : head, well.right() - 14.0f,
                             well.y + 18.0f, 16.0f, m_room.bypassed ? c.inkMuted : c.ink);
}

} // namespace AestraUI

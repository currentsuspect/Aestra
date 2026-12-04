// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// File > Import MIDI File: every pattern the file makes is created, and undone, as ONE step.
// Redo puts the same patterns (same ids) back, so anything that remembered an id still finds it.
// When the import also sets the project tempo (an empty project takes the file's tempo), that is
// part of the same step: undo puts the old tempo back, redo the file's.

#include "Commands/ICommand.h"
#include "Midi/MidiPatternBridge.h"
#include "Models/PatternManager.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

class ImportMidiPatternsCommand final : public ICommand {
public:
    /// @param setTempo Applies a project tempo everywhere the app keeps one (engine, plugins, playlist,
    ///        timeline clock). Omitted when the import leaves the tempo alone.
    ImportMidiPatternsCommand(PatternManager& patterns, std::vector<Midi::ImportedPattern> plan,
                              std::function<void(double)> setTempo = {}, double previousBpm = 0.0,
                              double importedBpm = 0.0)
        : m_patterns(patterns), m_plan(std::move(plan)), m_setTempo(std::move(setTempo)),
          m_previousBpm(previousBpm), m_importedBpm(importedBpm) {
        m_changesTempo = m_setTempo && m_importedBpm > 0.0;
    }

    void execute() override {
        if (m_executed) return;
        if (m_detached.empty()) {
            for (const auto& p : m_plan) {
                MidiPayload payload;
                payload.notes = p.notes;
                m_ids.push_back(m_patterns.createMidiPattern(p.name, p.lengthBeats, payload));
            }
        } else {
            restoreDetached();
        }
        if (m_changesTempo && !m_ids.empty()) m_setTempo(m_importedBpm);
        m_executed = !m_ids.empty();
    }
    void undo() override {
        if (!m_executed) return;
        for (auto it = m_ids.rbegin(); it != m_ids.rend(); ++it) m_detached.insert(m_detached.begin(), m_patterns.detachPattern(*it));
        if (m_changesTempo) m_setTempo(m_previousBpm);
        m_executed = false;
    }
    void redo() override { execute(); }

    std::string getName() const override { return "Import MIDI File"; }
    size_t getSizeInBytes() const override {
        size_t notes = 0;
        for (const auto& p : m_plan) notes += p.notes.size();
        for (const auto& d : m_detached)
            if (d) notes += d->getMidiNotes().size();
        return sizeof(*this) + m_plan.size() * 64 + notes * sizeof(MidiNote);
    }
    bool changesProjectState() const override { return true; }
    bool changesTempo() const { return m_changesTempo; }
    const std::vector<PatternID>& createdIds() const { return m_ids; }

private:
    /// Put the detached patterns back. An id can be taken while they are detached (detachPattern frees
    /// it, so createMidiPatternWithId will happily claim it); that pattern is then re-created under a
    /// fresh id instead of being dropped, and m_ids follows the ids that actually landed.
    void restoreDetached() {
        std::vector<PatternID> restored;
        restored.reserve(m_detached.size());
        for (size_t i = 0; i < m_detached.size(); ++i) {
            auto& detached = m_detached[i];
            if (!detached) {
                if (i < m_ids.size()) restored.push_back(m_ids[i]);
                continue;
            }
            const PatternID wantedId = i < m_ids.size() ? m_ids[i] : detached->id;
            if (m_patterns.reinsertPattern(detached)) {
                restored.push_back(wantedId);
                continue;
            }
            // The identity is taken. Keep the pattern object — it carries swing, scale overrides, the
            // mixer channel and anything else it gained since import — and give it a fresh ID.
            detached->id = m_patterns.mintId();
            restored.push_back(detached->id);
            m_patterns.reinsertPattern(detached);
        }
        m_detached.clear();
        m_ids = std::move(restored);
    }

    PatternManager& m_patterns;
    std::vector<Midi::ImportedPattern> m_plan;
    std::vector<PatternID> m_ids;
    std::vector<std::unique_ptr<PatternSource>> m_detached;
    std::function<void(double)> m_setTempo;
    double m_previousBpm{0.0};
    double m_importedBpm{0.0};
    bool m_changesTempo{false};
    bool m_executed{false};
};

} // namespace Audio
} // namespace Aestra

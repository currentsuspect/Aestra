// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/ICommand.h"
#include "Models/AudioPieces.h"
#include "Models/TrackManager.h"

#include <string>
#include <utility>

namespace Aestra {
namespace Audio {

/**
 * @brief One undoable clip-editor edit: the audio pattern's pieces go from @p before to @p after.
 *
 * Every clip-editor action (cut, remove a line, slice by, move, drag, reverse, duplicate, remove, shuffle,
 * a knob turn, send to Arsenal) is one of these, named for what it did, so undo reads "Undo Reverse piece".
 * The whole list is stored on both sides: pieces are small, and a snapshot can never drift the way an
 * inverse operation can. The pattern is shared, so every copy of the clip changes together.
 */
class SetAudioPiecesCommand final : public ICommand {
public:
    SetAudioPiecesCommand(TrackManager& manager, PatternID patternId, AudioPieceList before, AudioPieceList after,
                          std::string name)
        : m_manager(manager), m_patternId(patternId), m_before(std::move(before)), m_after(std::move(after)),
          m_name(std::move(name)) {}

    /// Write @p list onto the pattern and have the engine pick it up. False when the pattern is not audio.
    static bool apply(TrackManager& manager, PatternID patternId, const AudioPieceList& list) {
        if (list.pieces.size() > kMaxAudioPieces)
            return false;
        auto& patterns = manager.getPatternManager();
        const PatternSource* pattern = patterns.getPattern(patternId);
        if (!pattern || !pattern->isAudio())
            return false;
        patterns.applyPatch(patternId, [&list](PatternSource& p) {
            if (auto* payload = std::get_if<AudioSlicePayload>(&p.payload))
                payload->pieces = list;
        });
        manager.markGraphDirty();
        manager.markModified();
        return true;
    }

    void execute() override { m_executed = apply(m_manager, m_patternId, m_after); }
    void undo() override {
        if (m_executed)
            apply(m_manager, m_patternId, m_before);
    }
    void redo() override { m_executed = apply(m_manager, m_patternId, m_after); }

    std::string getName() const override { return m_name; }
    size_t getSizeInBytes() const override {
        return sizeof(*this) + (m_before.pieces.size() + m_after.pieces.size()) * sizeof(AudioPiece) +
               (m_before.cuts.size() + m_after.cuts.size()) * sizeof(uint64_t);
    }
    bool changesProjectState() const override { return true; }
    bool isUndoable() const override { return m_executed; }

    const AudioPieceList& before() const { return m_before; }
    const AudioPieceList& after() const { return m_after; }

private:
    TrackManager& m_manager;
    PatternID m_patternId;
    AudioPieceList m_before;
    AudioPieceList m_after;
    std::string m_name;
    bool m_executed{false};
};

} // namespace Audio
} // namespace Aestra

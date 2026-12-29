// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Muse in the piano roll (FD-63 Quiet): which ideas to show for the sound being edited, hearing one in time before it
// is kept, and learning from what is kept. All of it happens on this computer; nothing lands until the producer keeps it.
#include "PianoRollPanel.h"

#include "AudioEngine.h"
#include "Models/MusicalRole.h"
#include "PianoRollHarmonyNotes.h"
#include "Playback/NoteExpression.h"

#include <algorithm>
#include <cmath>

using namespace Aestra::Audio;
namespace M = Aestra::Audio::Muse;

namespace {
/// What a sound with this role could be asked to play; nothing when Muse has no part for it (a vocal, an effect).
std::optional<M::Part> partFor(const MusicalRole& role) {
    switch (role.category) {
    case RoleCategory::Bass: return M::Part::Bass;
    case RoleCategory::Keys:
    case RoleCategory::Strings: return M::Part::Chords;
    case RoleCategory::Guitar:
    case RoleCategory::Synth: return role.sub == RoleSub::Lead ? M::Part::Lead : M::Part::Any;
    case RoleCategory::Percussion: return M::Part::Percussion;
    case RoleCategory::Drums:
        switch (role.sub) {
        case RoleSub::Kick: return M::Part::Kick;
        case RoleSub::Snare:
        case RoleSub::Clap: return M::Part::Snare;
        case RoleSub::HiHat: return M::Part::Hat;
        case RoleSub::Tom:
        case RoleSub::Shaker:
        case RoleSub::Tambourine: return M::Part::Percussion;
        default: return std::nullopt;
        }
    case RoleCategory::Unknown: return M::Part::Any;
    default: return std::nullopt;
    }
}

std::vector<M::Idea> firstIdeas(const PatternSource& pattern, const UnitManager& units, UnitID editing, double beatsPerBar, const Harmony::HarmonyTimeline& harmony) {
    const auto* unit = units.getUnit(editing);
    // A one-shot that does not say what it is could be anything: chords on a door slam are no help.
    if (!unit || (!unit->role.known() && !unit->followsKey())) return {};
    const auto part = partFor(unit->role);
    if (!part) return {};
    M::StartRequest ask;
    ask.part = *part;
    ask.beatsPerBar = beatsPerBar;
    ask.bars = std::clamp(static_cast<int>(pattern.lengthBeats / beatsPerBar + 1e-6), 1, 4);
    ask.center = *part == M::Part::Bass ? 40 : 60;
    for (const auto& n : std::get<MidiPayload>(pattern.payload).notes)
        if (const auto* other = units.getUnit(n.unitId); other && other->role.sub == RoleSub::Kick) ask.kicks.push_back(n.startBeat);
    return M::startIdeas(ask, harmony);
}
} // namespace

void PianoRollPanel::connectMuse() {
    m_pianoRoll->setOnIdeaPreviewed([this](int index) { hearIdea(index); });
    m_pianoRoll->setOnIdeasDecided([this](int kept) { learnFromIdeas(kept); });
}

// V83-MU1: ideas for the bar after the editing unit's last note, then for the next 2 and 4 bars; for a sound with no notes,
// a part to start with. Shown as a dot on the ruler.
void PianoRollPanel::refreshMuseIdeas() {
    if (!m_trackManager || !m_pianoRoll || !m_currentPatternId.isValid()) return;
    const auto* pattern = m_trackManager->getPatternManager().getPattern(m_currentPatternId);
    if (!pattern || !pattern->isMidi()) return;
    const UnitManager& units = m_trackManager->getUnitManager();
    std::vector<Harmony::HarmonyNote> mine;
    for (const auto& n : std::get<MidiPayload>(pattern->payload).notes) {
        if (m_editingUnitId != 0 && n.unitId != 0 && n.unitId != m_editingUnitId) continue;
        if (n.startBeat >= pattern->lengthBeats) continue; // kept past the end of a shortened pattern, and not heard
        mine.push_back({n.startBeat, n.durationBeats, n.pitch, n.velocity});
    }
    Harmony::HarmonyTimeline harmony = m_harmony;
    if (const auto& set = units.harmony(); set.hasKey()) // the key the producer chose wins over the guess
        harmony.key = {set.writtenTonic, set.minor ? Harmony::KeyMode::Minor : Harmony::KeyMode::Major, 1.0};

    const double bpb = m_pianoRoll->getBeatsPerBar();
    double bar = M::nextBarStart(mine, bpb);
    std::vector<M::Idea> found;
    if (bar < 0.0) {
        bar = 0.0;
        found = firstIdeas(*pattern, units, m_editingUnitId, bpb, harmony);
    } else {
        // What the other sounds play, so an idea does not clash with them. With no unit chosen, every note is "mine".
        std::vector<Harmony::HarmonyNote> others;
        if (m_editingUnitId != 0) others = harmonyNotes(*pattern, units, m_editingUnitId);
        const auto* unit = units.getUnit(m_editingUnitId);
        const bool drum = unit && (unit->role.category == RoleCategory::Drums || unit->role.category == RoleCategory::Percussion);
        found = M::nextBarIdeas(mine, harmony, bpb, bar, 3, others, m_museTaste, drum);
        for (auto& phrase : M::nextPhraseIdeas(mine, harmony, bpb, bar, others, m_museTaste, drum)) found.push_back(std::move(phrase));
    }
    m_ideaKinds.clear();
    std::vector<AestraUI::PianoRollIdea> ideas;
    for (const auto& idea : found) {
        if (idea.notes.empty()) continue;
        AestraUI::PianoRollIdea out;
        out.label = idea.label;
        for (const auto& n : idea.notes) {
            AestraUI::MidiNote ui{n.pitch, n.startBeat, n.durationBeats, n.velocity};
            ui.unitId = m_editingUnitId;
            out.notes.push_back(ui);
        }
        // Whole bars, up to the one its last note starts in.
        out.lengthBeats = (std::floor((idea.notes.back().startBeat - bar) / bpb + 1e-6) + 1.0) * bpb;
        m_ideaKinds.push_back(idea.kind);
        ideas.push_back(std::move(out));
    }
    m_ideasHeard.assign(ideas.size(), false);
    m_pianoRoll->setMuseIdeas(bar, std::move(ideas));
}

// The idea as it would sound once kept: the bar before it, so there is something for it to answer, then the idea with
// everything the other sounds play there. On the units' own instruments, with their mute, solo, swing and transpose.
void PianoRollPanel::hearIdea(int index) {
    if (index >= 0 && index < static_cast<int>(m_ideasHeard.size())) m_ideasHeard[static_cast<size_t>(index)] = true;
    if (!m_audioEngine || !m_trackManager) return;
    if (m_heardFrom >= 0.0) m_audioEngine->phrasePlayer().stop();
    m_heardFrom = -1.0;
    m_pianoRoll->setIdeaPlayhead(-1.0);
    const auto& ideas = m_pianoRoll->getMuseIdeas();
    const auto* pattern = m_trackManager->getPatternManager().getPattern(m_currentPatternId);
    if (index < 0 || index >= static_cast<int>(ideas.size()) || !pattern || !pattern->isMidi() || m_trackManager->isPlaying()) return;

    const auto& idea = ideas[static_cast<size_t>(index)];
    const double from = std::max(0.0, m_pianoRoll->getIdeaBar() - m_pianoRoll->getBeatsPerBar());
    const double to = m_pianoRoll->getIdeaBar() + idea.lengthBeats;
    // The idea first: a phrase holds so many notes, and it is the one that must be heard.
    std::vector<MidiNote> notes;
    for (const auto& n : idea.notes) {
        MidiNote note;
        note.pitch = n.pitch;
        note.startBeat = n.startBeat;
        note.durationBeats = n.durationBeats;
        note.velocity = n.velocity;
        note.unitId = m_editingUnitId;
        notes.push_back(note);
    }
    for (const auto& n : std::get<MidiPayload>(pattern->payload).notes) {
        if (n.startBeat >= std::min(to, pattern->lengthBeats) - 1e-6) continue;
        if (n.startBeat < from - 1e-6) { // a chord still held when the preview begins; never a drum, that would hit again
            const auto* unit = m_trackManager->getUnitManager().getUnit(n.unitId);
            if (!unit || !unit->followsKey() || n.startBeat + n.durationBeats < from + 0.25) continue;
        }
        notes.push_back(n);
    }
    const auto harmony = m_trackManager->getUnitManager().playbackHarmony();
    const double tempo = std::max(1.0, m_trackManager->getTimelineClock().getCurrentTempo());
    m_heardFramesPerBeat = m_audioEngine->getSampleRate() * 60.0 / tempo;
    std::vector<PhraseNote> phrase;
    MidiPayload written, played; // which note comes next is read off the written ones, as the scheduler does
    written.notes = notes;
    played.notes = expandForPlayback(notes, *pattern, pattern->id.value, 0, 0);
    for (const auto& n : played.notes) {
        if (n.unitId == 0) continue;
        const auto* unit = m_trackManager->getUnitManager().getUnit(n.unitId);
        HeardNote heard = heardNote(written, n, unit);
        if (heard.slides) heard.endBeat = std::max(heard.endBeat, heardNote(played, n, unit).endBeat); // where swing put it
        const int pitch = transposedMidiNote(heard.pitch, harmony ? harmony->transposeFor(n.unitId) : 0);
        const double start = std::max(from, n.startBeat);
        if (heard.endBeat <= start + 1e-6) continue; // over before the preview begins
        const uint32_t past = heard.slides ? 2 : 0; // frames, so the next note has begun: both ends are rounded down
        phrase.push_back({n.unitId, static_cast<uint32_t>((start - from) * m_heardFramesPerBeat),
                          static_cast<uint32_t>(std::max(1.0, (heard.endBeat - start) * m_heardFramesPerBeat)) + past, static_cast<uint8_t>(pitch),
                          static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(n.velocity * 127.0f)), 0, 127))});
    }
    if (m_audioEngine->phrasePlayer().play(phrase)) m_heardFrom = from;
}

void PianoRollPanel::followHeardIdea() {
    if (m_heardFrom < 0.0 || !m_audioEngine) return;
    PhrasePlayer& player = m_audioEngine->phrasePlayer();
    if (player.isPlaying()) return m_pianoRoll->setIdeaPlayhead(m_heardFrom + player.position() / m_heardFramesPerBeat);
    m_heardFrom = -1.0;
    m_pianoRoll->setIdeaPlayhead(-1.0);
}

void PianoRollPanel::learnFromIdeas(int kept) {
    for (size_t i = 0; i < m_ideaKinds.size() && i < m_ideasHeard.size(); ++i) {
        if (static_cast<int>(i) == kept) m_museTaste.keep(m_ideaKinds[i]);
        else if (m_ideasHeard[i]) m_museTaste.pass(m_ideaKinds[i]);
    }
    m_ideasHeard.assign(m_ideasHeard.size(), false);
    if (m_onTasteLearned) m_onTasteLearned(m_museTaste);
}

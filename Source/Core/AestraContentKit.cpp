// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// "Browse a folder" in the Arsenal (owner, 16 Dec 2026): a folder of sounds, nested folders included, loads into a
// sampler. The folder is looked through off the UI thread; the first sound then loads like any other sample (decoded off
// the UI thread, one undo step), and as it commits the unit's kit folder is set in that same step, so its arrows and
// drawer walk the whole kit. Kept out of AestraContent.cpp, which is at its size pin.
#include "AestraContent.h"

#include "../AestraAudio/include/Commands/LoadSampleCommand.h"
#include "ArsenalPanel.h"
#include "FileBrowser.h"
#include "KitFolderLoad.h"
#include "PianoRollPanel.h"

#include <filesystem>
#include <string>
#include <thread>
#include <vector>

using namespace Aestra;
using namespace Aestra::Audio;

void AestraContent::wireArsenalKit() {
    if (!m_sequencerPanel) return;
    m_sequencerPanel->setOnLoadIntoUnit([this](UnitID unit, const std::string& path, bool folder) { loadKitIntoUnit(unit, path, folder); });
}

void AestraContent::loadKitIntoUnit(UnitID unit, const std::string& path, bool folder) {
    if (!m_trackManager || unit == 0 || path.empty()) return;
    // Starts the sample load and notes what it does to the unit's kit folder, for applyKitSoundSource.
    const auto start = [this, unit](const std::string& sound, const std::string& newFolder) {
        const auto* u = m_trackManager->getUnitManager().getUnit(unit);
        if (!u) return;
        PendingKitSource source{0, u->soundFolder, u->soundSet, newFolder, sound};
        loadSampleIntoUnitAsync(unit, sound, false);
        {
            std::lock_guard<std::mutex> lock(m_sampleUnitLoadGenerationsMutex);
            source.generation = m_sampleUnitLoadGenerations[unit];
        }
        m_pendingKitSources[unit] = std::move(source);
    };
    if (!folder) {  // Load this sound: one sound, and the unit walks that sound's own folder again
        start(path, {});
        return;
    }
    // The latest choice wins, in the order you made them: this request takes the unit's next load generation now, so a
    // sound still decoding for it is dropped, and a sound or folder chosen for it while this folder is looked through
    // makes this folder load nothing.
    uint64_t requested = 0;
    {
        std::lock_guard<std::mutex> lock(m_sampleUnitLoadGenerationsMutex);
        requested = ++m_sampleUnitLoadGenerations[unit];
    }
    auto weakSelf = weak_from_this();
    std::thread([weakSelf, unit, path, start, requested]() {
        const auto sounds = KitFolderLoad::sounds(path);  // a directory walk, capped; no decoding
        auto self = std::dynamic_pointer_cast<AestraContent>(weakSelf.lock());
        if (!self) return;
        self->enqueueMainThreadTask([weakSelf, unit, path, start, requested, count = sounds.size(),
                                     first = sounds.empty() ? std::string() : sounds.front()]() {
            auto self = std::dynamic_pointer_cast<AestraContent>(weakSelf.lock());
            if (!self || !self->m_trackManager) return;
            {
                std::lock_guard<std::mutex> lock(self->m_sampleUnitLoadGenerationsMutex);
                if (self->m_sampleUnitLoadGenerations[unit] != requested) return;
            }
            const std::string name = std::filesystem::path(path).filename().string();
            if (first.empty()) {
                self->showToast("No sounds in " + name);
                return;
            }
            start(first, path);
            // Said, and the folder shown, only once the first sound is in (applyKitSoundSource): a sound that cannot load says so instead.
            const auto pending = self->m_pendingKitSources.find(unit);
            if (pending != self->m_pendingKitSources.end())
                pending->second.loadedNote = "Loaded " + std::to_string(count) + (count == 1 ? " sound from " : " sounds from ") + name;
        });
    }).detach();
}

void AestraContent::applyKitSoundSource(UnitID unit, uint64_t generation, LoadSampleCommand& command) {
    const auto it = m_pendingKitSources.find(unit);
    if (it == m_pendingKitSources.end()) return;
    if (it->second.generation != generation) {
        if (it->second.generation < generation) m_pendingKitSources.erase(it);  // left by a load that never finished
        return;
    }
    auto& units = m_trackManager->getUnitManager();
    units.setUnitSoundFolder(unit, it->second.newFolder);
    units.setUnitSoundSet(unit, {});
    command.setSoundSource(it->second.previousFolder, it->second.previousSet, it->second.newFolder);
    if (!it->second.newFolder.empty()) {  // a folder: its first sound plays once, through the preview voice; transport stays put
        const std::string sound = it->second.sound, folder = it->second.newFolder;
        playSoundPreview(AestraUI::FileItem(std::filesystem::path(sound).filename().string(), sound, AestraUI::FileType::AudioFile, false));
        if (!it->second.loadedNote.empty()) showToast(it->second.loadedNote);
        // The folder also opens in the File Browser, to drag a sound from it elsewhere.
        if (m_browserToggle) m_browserToggle->setSelectedIndex(0);
        if (m_fileBrowser) {
            m_fileBrowser->setVisible(true);
            m_fileBrowser->navigateTo(folder);
        }
    }
    m_pendingKitSources.erase(it);
}

bool AestraContent::arsenalClipboardKey(AestraUI::NUIKeyCode key) {
    const bool pianoRollShown = m_pianoRollPanel && m_pianoRollPanel->isVisible();
    if (!m_sequencerPanel || !m_sequencerPanel->isVisible() ||
        !WorkspaceFocusModel::arsenalOwnsSelectionKeys(m_viewFocus, pianoRollShown, m_keySurface))
        return false;
    AestraUI::NUIKeyEvent event;
    event.keyCode = key;
    event.modifiers = AestraUI::NUIModifiers::Ctrl;
    event.pressed = true;
    m_sequencerPanel->onKeyEvent(event);
    return true;
}

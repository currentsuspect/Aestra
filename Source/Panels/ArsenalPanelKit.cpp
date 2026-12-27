// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// "Browse a folder" (owner, 16 Dec 2026): the picker loads a folder of sounds, nested folders included, or one sound,
// into a sampler. The rules are KitFolderLoad's; this is the panel's side. Its own file because ArsenalPanel.cpp is
// size-pinned. "+ Add a sound" lives here too.
#include "ArsenalPanel.h"
#include "../../AestraUI/Core/NUIAppIcons.h"
#include "NUIContextMenu.h"
#include "NUIIcon.h"

#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace Aestra {
namespace Audio {

KitFolderLoad::Target ArsenalPanel::kitTarget() const {
    std::vector<KitFolderLoad::Row> rows;
    if (m_trackManager) {
        const auto& units = m_trackManager->getUnitManager();
        for (const auto& row : m_unitRows) {
            const auto* unit = row ? units.getUnit(row->getUnitId()) : nullptr;
            if (!unit) continue;
            const bool sampler = unit->type == UnitType::Sampler || unit->type == UnitType::PitchedSampler;
            rows.push_back({unit->id, sampler, !unit->audioClipPath.empty()});
        }
    }
    return KitFolderLoad::target(rows, primaryUnit());
}

void ArsenalPanel::openKitPicker() {
    const auto target = kitTarget();
    std::string name;
    if (target.kind == KitFolderLoad::Target::Kind::Unit && m_trackManager)
        if (const auto* unit = m_trackManager->getUnitManager().getUnit(target.unit)) name = unit->name;
    FilePickerRequest request{KitFolderLoad::pickerTitle(name), FilePicking::Kind::Folder, KitFolderLoad::kLoadFolder, {}, {}, {}, {}};
    request.soundLabel = KitFolderLoad::kLoadSound;  // a click only plays a sound; this button loads it
    request.hint = KitFolderLoad::kHint;
    const std::string title = request.title;
    // Aestra's picker; Browse… hands over to the system one (a folder), off the UI thread.
    InAppFilePicker::pickInto(m_kitPicker, std::move(request), [title](IPlatformUtils& u) { return u.selectFolderDialog(title); });
}

void ArsenalPanel::loadKitFromFolder(const std::string& picked) {
    if (picked.empty() || !m_trackManager) return;  // picker cancelled
    std::error_code ec;
    const bool folder = std::filesystem::is_directory(picked, ec);
    const auto target = kitTarget();
    // Loads into the sampler chosen now (the one a question names), never one chosen again later: a sample that finishes
    // loading while the question is up selects its own unit.
    const auto load = [this, picked, folder, target]() {
        UnitID unit = target.unit;
        if (target.kind == KitFolderLoad::Target::Kind::NewSampler) {
            createUnitOfType(UnitType::Sampler);
            unit = primaryUnit();
        }
        const auto* u = unit == 0 ? nullptr : m_trackManager->getUnitManager().getUnit(unit);
        if (!u || (u->type != UnitType::Sampler && u->type != UnitType::PitchedSampler)) return;  // gone, or no longer a sampler
        m_lanes.reveal(unit);  // its row opens, so the kit's arrows and count show
        if (m_onLoadIntoUnit) m_onLoadIntoUnit(unit, picked, folder);
        repaint();
    };
    if (target.replaces && m_onConfirmDelete) {
        const auto* unit = m_trackManager->getUnitManager().getUnit(target.unit);
        const auto q = KitFolderLoad::replaceQuestion(unit ? unit->name : std::string("this sampler"),
                                                      std::filesystem::path(picked).filename().string(), folder);
        m_onConfirmDelete(q.title, q.message, q.confirm, [load](bool confirmed) { if (confirmed) load(); });
        return;
    }
    load();
}

void ArsenalPanel::openSoundTypePicker() {
    using namespace AestraUI;
    if (m_addSoundMenu && m_addSoundMenu->isVisible()) return m_addSoundMenu->hide();
    struct Kind { UnitType type; const char* name; const char* hint; const char* icon; };
    static const Kind kinds[] = {
        {UnitType::Sampler, "Sampler", "Steps", // four pads
         AestraUI::Icons::kDrums},
        {UnitType::PitchedSampler, "808", "Bass and slides", // a hit and its long tail
         AestraUI::Icons::kDecay},
        {UnitType::Instrument, "MIDI", "Notes and chords", // keys, the black ones cut out
         AestraUI::Icons::kInstruments},
        {UnitType::Audio, "Audio", "One clip", // a waveform
         AestraUI::Icons::kSamples}};
    // The app's own menu: hover, arrows, Enter and Esc work as in every other one.
    m_addSoundMenu = std::make_shared<NUIContextMenu>();
    m_addSoundMenu->setCloseOnSelection(true);
    for (const auto& kind : kinds) {
        auto item = std::make_shared<NUIContextMenuItem>(kind.name);
        item->setIconObject(std::make_shared<NUIIcon>(kind.icon));
        item->setNote(kind.hint);
        item->setOnClick([this, type = kind.type] { createUnitOfType(type); });
        m_addSoundMenu->addItem(item);
    }
    NUIComponent* root = this;
    while (root->getParent()) root = root->getParent();
    root->addChild(m_addSoundMenu);
    m_addSoundMenu->setOwner(weak_from_this()); // it outlives the panel's callbacks, so it drops them with it
    m_addSoundMenu->setOnHide([weak = std::weak_ptr<NUIContextMenu>(m_addSoundMenu)] {
        if (auto menu = weak.lock(); menu && menu->getParent()) menu->getParent()->removeChild(menu);
    });
    const NUIRect& button = m_addUnitButtonRect;
    m_addSoundMenu->showAt({button.x - 6.0f, button.bottom() - 2.0f});
    if (m_addSoundMenu->getBounds().y < button.bottom()) // no room under the button: open above it, never over it
        m_addSoundMenu->showAt({button.x - 6.0f, button.y - m_addSoundMenu->getBounds().height - 10.0f});
    root->repaint();
}

} // namespace Audio
} // namespace Aestra

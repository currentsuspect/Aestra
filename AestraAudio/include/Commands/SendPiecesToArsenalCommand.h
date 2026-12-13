// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/AddUnitCommand.h"
#include "Commands/ICommand.h"
#include "Commands/LoadSampleCommand.h"
#include "Models/UnitManager.h"

#include <memory>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief The clip editor's Send to Arsenal (CE-3): one sampler pad per piece, as ONE undo step.
 *
 * Each piece was already rendered to its own file (off the UI thread). This adds a sampler unit per file, named
 * for the clip and the piece's place ("drumloop 3"), and loads the file into it, through the same AddUnitCommand
 * and LoadSampleCommand the Arsenal uses, so undo takes every pad back and redo returns them. The files stay on
 * disk either way: they are the pads' samples, like any rendered material.
 */
class SendPiecesToArsenalCommand final : public ICommand {
public:
    struct Pad {
        std::string name;
        std::string path;
    };

    SendPiecesToArsenalCommand(UnitManager& units, std::vector<Pad> pads) : m_units(units), m_pads(std::move(pads)) {}

    void execute() override {
        if (m_executed || m_pads.empty())
            return;
        if (m_steps.empty()) {
            for (const auto& pad : m_pads) {
                Step step;
                step.add = std::make_shared<AddUnitCommand>(m_units, pad.name, UnitType::Sampler);
                step.add->execute();
                const UnitID id = step.add->getCreatedUnitId();
                if (id == 0)
                    continue;
                step.load = std::make_shared<LoadSampleCommand>(m_units, id, pad.path);
                step.load->execute();
                m_steps.push_back(std::move(step));
            }
        } else {
            for (auto& step : m_steps) {
                step.add->redo();
                step.load->redo();
            }
        }
        m_executed = !m_steps.empty();
    }

    void undo() override {
        if (!m_executed)
            return;
        for (auto it = m_steps.rbegin(); it != m_steps.rend(); ++it) {
            it->load->undo();
            it->add->undo();
        }
        m_executed = false;
    }

    void redo() override { execute(); }

    std::string getName() const override { return "Send " + std::to_string(m_pads.size()) + " pieces to the Arsenal"; }
    size_t getSizeInBytes() const override { return sizeof(*this) + m_pads.size() * 128; }
    bool changesProjectState() const override { return true; }
    bool isUndoable() const override { return m_executed; }

    /// The pads' units, in piece order (for tests and the toast).
    std::vector<UnitID> unitIds() const {
        std::vector<UnitID> ids;
        for (const auto& step : m_steps)
            ids.push_back(step.add->getCreatedUnitId());
        return ids;
    }

private:
    struct Step {
        std::shared_ptr<AddUnitCommand> add;
        std::shared_ptr<LoadSampleCommand> load;
    };
    UnitManager& m_units;
    std::vector<Pad> m_pads;
    std::vector<Step> m_steps;
    bool m_executed{false};
};

} // namespace Audio
} // namespace Aestra

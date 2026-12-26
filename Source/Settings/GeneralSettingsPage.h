// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "ISettingsPage.h"
#include "NUIButton.h"
#include "NUICoreWidgets.h"
#include "NUILabel.h"
#include "NUITextInput.h"
#include "SettingsForm.h"

#include <functional>
#include <string>

namespace Aestra {

/// Whether an assistant may connect, as the app has it. AestraAppMuse.cpp answers.
struct MuseConnection {
    std::function<bool()> allowed;
    std::function<void(bool)> allow;
    std::function<std::string()> words; ///< beside the switch: waiting, connected, or why not
};

class GeneralSettingsPage : public ISettingsPage {
public:
    GeneralSettingsPage();
    ~GeneralSettingsPage() override = default;

    std::string getPageID() const override { return "general"; }
    std::string getTitle() const override { return "General"; }

    void applyChanges() override;
    void cancelChanges() override;
    bool hasUnsavedChanges() const override { return m_dirty; }

    void onRender(AestraUI::NUIRenderer& renderer) override;
    void onUpdate(double deltaTime) override;
    void onResize(int width, int height) override;

    void setOnAutoSaveToggled(std::function<void(bool)> callback) { m_onAutoSaveToggled = std::move(callback); }
    void setMuseConnection(MuseConnection connection);

private:
    SettingsForm m_form;
    void createUI();
    void layoutComponents();

    void syncAutoSaveLabel();

    bool m_dirty = false;
    
    std::shared_ptr<AestraUI::NUILabel> m_projectsPathLabel;
    std::shared_ptr<AestraUI::NUITextInput> m_projectsPathInput;
    std::shared_ptr<AestraUI::NUIButton> m_browseButton;
    
    std::shared_ptr<AestraUI::NUILabel> m_autoSaveLabel;
    std::shared_ptr<AestraUI::NUIToggle> m_autoSaveToggle;
    std::shared_ptr<AestraUI::NUILabel> m_autoSaveDetail;

    std::shared_ptr<AestraUI::NUIToggle> m_askPasteToggle;

    std::shared_ptr<AestraUI::NUIToggle> m_museToggle;
    MuseConnection m_muse;
    std::string m_museWords;

    std::function<void(bool)> m_onAutoSaveToggled;
};

} // namespace Aestra

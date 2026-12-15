// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PluginEditorDispatchTest — a sandboxed plugin's editor must be its OWN window.
//
// Before this, openPluginEditor() only ever built a widget editor, so every VST3/CLAP
// plugin fell through the registry to GenericPluginEditor and the user got a grid of
// sliders where the plugin's real GUI should be. The host side was already complete:
// OutOfProcessPluginInstance::openEditor() asks the helper process to create the window,
// attach the plugin's view and pump it (HelperEditorHost.h), and the helper keeps serving
// audio commands while that window is open.
//
// The dispatch is the whole fix, so this test pins it: the host is asked exactly once,
// activating the same plugin again raises rather than duplicating, and the window is
// closed when the controller goes away.

#include "PluginUIController.h"
#include "NUIContextMenu.h"
#include "PanelMode.h"
#include "Plugin/PluginHost.h"

#include <iostream>
#include <memory>
#include <string>

using namespace AestraUI;
using namespace Aestra::Audio;

namespace {

int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        ++g_failures;
    }
}

class SandboxedTestPlugin final : public IPluginInstance {
public:
    explicit SandboxedTestPlugin(std::string id) {
        m_info.id = std::move(id);
        m_info.name = "Sandboxed Test";
        m_info.vendor = "Aestra Tests";
        m_info.version = "1";
        m_info.category = "Test";
        m_info.format = PluginFormat::CLAP;
        m_info.type = PluginType::Effect;
        m_info.numAudioInputs = 2;
        m_info.numAudioOutputs = 2;
    }

    bool initialize(double, uint32_t) override { return true; }
    void shutdown() override {}
    void activate() override {}
    void deactivate() override {}
    bool isActive() const override { return true; }
    void process(const float* const*, float**, uint32_t, uint32_t, uint32_t, const MidiBuffer* = nullptr,
                 MidiBuffer* = nullptr) override {}
    std::vector<PluginParameter> getParameters() const override { return {}; }
    uint32_t getParameterCount() const override { return 0; }
    float getParameter(uint32_t) const override { return 0.0f; }
    void setParameter(uint32_t, float) override {}
    std::string getParameterDisplay(uint32_t) const override { return {}; }
    std::vector<uint8_t> saveState() const override { return {}; }
    bool loadState(const std::vector<uint8_t>&) override { return true; }

    bool hasEditor() const override { return true; }
    bool ownsEditorWindow() const override { return ownsWindow; }
    bool openEditor(void*) override {
        ++openCalls;
        editorOpen = true;
        return true;
    }
    bool raiseEditor() override {
        ++raiseCalls;
        // A host whose window the user closed with the plugin's own close button
        // cannot raise it: it reports false so the app opens a new one.
        return raiseSucceeds;
    }
    void closeEditor() override {
        if (!editorOpen) return;
        editorOpen = false;
        ++closeCalls;
    }
    bool isEditorOpen() const override { return editorOpen; }
    std::pair<int, int> getEditorSize() const override { return {920, 600}; }
    bool resizeEditor(int, int) override { return false; }

    const PluginInfo& getInfo() const override { return m_info; }
    uint32_t getLatencySamples() const override { return 0; }
    uint32_t getTailSamples() const override { return 0; }
    WatchdogStats getWatchdogStats() const override { return {}; }
    void resetWatchdog() override {}
    bool isBypassedByWatchdog() const override { return false; }
    bool isCrashed() const override { return false; }

    int openCalls = 0;
    int raiseCalls = 0;
    int closeCalls = 0;
    bool editorOpen = false;
    bool raiseSucceeds = true;
    bool ownsWindow = true; // false: a built-in plugin, whose editor is Aestra's own panel

private:
    PluginInfo m_info{};
};

} // namespace

int main() {
    auto plugin = std::make_shared<SandboxedTestPlugin>("com.aestra.test.sandboxed");

    {
        PluginUIController controller;

        // The plugin's own GUI, not the generic parameter editor.
        controller.openPluginEditor(plugin);
        expect(plugin->openCalls == 1, "a sandboxed plugin's editor is opened through the host");
        expect(plugin->isEditorOpen(), "the host is left with the editor open");

        // Activating the same plugin again must not stack a second copy of the GUI.
        controller.openPluginEditor(plugin);
        expect(plugin->openCalls == 1, "activating an open editor does not reopen it");
        expect(plugin->raiseCalls == 1, "activating an open editor raises the existing window");

        // The user closes the plugin's own window. The next Edit has to reopen it:
        // raising a window the host no longer has would show nothing at all.
        plugin->raiseSucceeds = false;
        controller.openPluginEditor(plugin);
        expect(plugin->openCalls == 2, "a closed window is opened again, not raised");
        expect(plugin->isEditorOpen(), "the reopened editor is left open");
    }

    expect(plugin->closeCalls == 2, "each opened editor is closed when the controller goes away");
    expect(!plugin->isEditorOpen(), "no window outlives the controller");

    // A built-in plugin's editor is Aestra's own panel. Owner, 13 Dec 2026: with Keep Open, the editor went behind
    // the mixer, and opening the plugin again (from somewhere else, so under another surface key) built a SECOND
    // editor on the same instance; both drove the same parameters. The same instance gets the same panel, raised.
    {
        auto builtin = std::make_shared<SandboxedTestPlugin>("com.aestra.test.builtin");
        builtin->ownsWindow = false;
        NUIComponent layer;
        layer.setBounds({0.0f, 0.0f, 1366.0f, 768.0f});
        {
            PluginUIController controller;
            controller.setPopupLayer(&layer);
            controller.openPluginEditor(builtin, nullptr, "7.0.com.aestra.test.builtin"); // from the mixer strip
            const size_t once = layer.getChildren().size();
            expect(once >= 1, "a built-in plugin's editor is added to the popup layer");
            auto first = once ? layer.getChildren().back() : nullptr;
            if (first) first->setVisible(false); // e.g. covered and hidden behind the mixer
            controller.openPluginEditor(builtin, nullptr, ""); // again, from another place (another key)
            expect(layer.getChildren().size() == once, "opening the same plugin again does not add a second editor");
            expect(first && first->isVisible(), "the existing editor is shown again instead");
            expect(first && layer.getChildren().back() == first, "and raised to the top");

            // Layers (owner, 13 Dec 2026): panels (the mixer, the piano roll) are one tier and plugin windows sit
            // above all of them. Clicking the mixer raises it among the panels, never over an open plugin.
            auto mixer = std::make_shared<NUIComponent>();
            mixer->setBounds({100.0f, 100.0f, 800.0f, 500.0f});
            layer.addChild(mixer);
            mixer->bringToFront();
            expect(first && layer.getChildren().back() == first, "raising the mixer leaves the plugin window above it");
        }
    }

    // The editor's own title-bar menu must open ABOVE the editor (owner, 13 Dec 2026: after plugin windows moved to
    // the top tier the menu opened behind its editor, invisible, and a second right-click stacked a second menu).
    {
        auto builtin = std::make_shared<SandboxedTestPlugin>("com.aestra.test.menu");
        builtin->ownsWindow = false;
        NUIComponent layer;
        layer.setBounds({0.0f, 0.0f, 1366.0f, 768.0f});
        {
            PluginUIController controller;
            controller.setPopupLayer(&layer);
            controller.setEditorModeProvider([] { return PanelMode{false, true}; }, [](PanelMode) {});
            controller.openPluginEditor(builtin, nullptr, "menu");
            auto editor = layer.getChildren().empty() ? nullptr : layer.getChildren().back();
            expect(editor != nullptr, "the editor opened");
            auto countMenus = [&] {
                int n = 0;
                for (const auto& c : layer.getChildren())
                    if (std::dynamic_pointer_cast<NUIContextMenu>(c) && c->isVisible()) ++n;
                return n;
            };
            auto rightClickTitle = [&] {
                const auto b = editor->getBounds();
                NUIMouseEvent e;
                e.position = {b.x + 40.0f, b.y + 10.0f};
                e.button = NUIMouseButton::Right;
                e.type = NUIMouseEventType::Down;
                e.pressed = true;
                editor->onMouseEvent(e);
                e.type = NUIMouseEventType::Up;
                e.pressed = false;
                e.released = true;
                editor->onMouseEvent(e);
            };
            if (editor) {
                rightClickTitle();
                expect(countMenus() == 1, "a right-click on the title bar opens the menu");
                expect(std::dynamic_pointer_cast<NUIContextMenu>(layer.getChildren().back()) != nullptr,
                       "the menu is the top-most thing in the layer, above its editor");
                rightClickTitle();
                expect(countMenus() == 1, "a second right-click does not stack a second menu");
            }
        }
    }

    if (g_failures > 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "plugin editor dispatch passed\n";
    return 0;
}

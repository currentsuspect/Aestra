// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraRootComponent.h"
#include "AestraContent.h"
#include "TrackManager.h"
#include "AudioEngine.h"
#include "KeyRouting.h"
#include "../AestraUI/Base/NUITextInput.h"
#include "../AestraCore/include/AestraLog.h"

bool AestraRootComponent::onKeyEvent(const NUIKeyEvent& event) {
    // Real key events arrive through AestraWindowManager's key callback; Ctrl+S is handled there.
    // 0. Ctrl+S — save project (highest priority, before any panel)
    if (event.pressed && (event.modifiers & NUIModifiers::Ctrl) &&
        event.keyCode == NUIKeyCode::S && m_rootSaveCallback) {
        m_rootSaveCallback();
        return true;
    }

    // 1. Global app-level shortcuts and key releases go first. Releases must
    // reach musical typing even if focus moved after note-on.
    const bool arsenalSelectionKey = event.keyCode == NUIKeyCode::Escape ||
        event.keyCode == NUIKeyCode::Delete || event.keyCode == NUIKeyCode::Backspace || event.keyCode == NUIKeyCode::F2;
    const bool typingInField = dynamic_cast<AestraUI::NUITextInput*>(AestraUI::NUIComponent::getFocusedComponent()) != nullptr;
    const bool globalFirst = Aestra::KeyRouting::appKeyGoesFirst(
        event.released, (event.modifiers & NUIModifiers::Ctrl),
        event.keyCode == NUIKeyCode::Space, arsenalSelectionKey, typingInField);
    if (globalFirst && m_rootContent) {
        if (m_rootContent->onKeyEvent(event)) {
            return true;
        }
    }

    // 2. Dispatch to focused component
    if (auto focused = AestraUI::NUIComponent::getFocusedComponent()) {
        if (focused->onKeyEvent(event)) {
             return true;
        }
    }

    // 3. Non-global fallback after the focused control declined the key.
    if (!globalFirst && m_rootContent && m_rootContent->onKeyEvent(event)) {
        return true;
    }

    // 4. Fallback: overlay toggles. F12 performance, F11 text pipeline (V8-C9).
    if (event.pressed) {
        if (event.keyCode == NUIKeyCode::F12) {
            if (m_rootUnifiedHUD) {
                m_rootUnifiedHUD->setVisible(!m_rootUnifiedHUD->isVisible());
                return true;
            }
        }
        if (event.keyCode == NUIKeyCode::F11) {
            if (m_rootTextDiagnostics) {
                m_rootTextDiagnostics->setVisible(!m_rootTextDiagnostics->isVisible());
                return true;
            }
        }
    }
    
    return false;
}

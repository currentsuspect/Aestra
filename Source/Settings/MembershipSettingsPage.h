// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AestraMarkPainter.h"
#include "ISettingsPage.h"
#include "NUIButton.h"
#include "NUITextInput.h"

#if defined(AESTRA_HAS_LICENSE_GATE) && AESTRA_HAS_LICENSE_GATE
#include "AccountApiClient.h"
#include "AccountService.h"
#include "EntitlementStore.h"
#include "HttpTransport.h"
#include "LicenseGate.h"
#include "LocalAccountCache.h"
#endif

#include <functional>
#include <memory>
#include <string>

namespace Aestra {

/// Settings > Account: one narrow column in the middle of the page. Signed out it asks for an email, then for the six digits
/// sent there; signed in it says who, which plan, and when that was last checked.
class MembershipSettingsPage : public ISettingsPage {
public:
    MembershipSettingsPage();
    ~MembershipSettingsPage() override = default;

    std::string getPageID() const override { return "membership"; }
    std::string getTitle() const override { return "Account"; }

    void onShow() override;
    void applyChanges() override {}
    void cancelChanges() override { refreshDisplay(); }
    bool hasUnsavedChanges() const override { return false; }
    void onRender(AestraUI::NUIRenderer& renderer) override;
    void onResize(int width, int height) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;

    void setOnSignOutConfirmed(std::function<void()> callback) { m_onSignOutConfirmed = callback; }

private:
    enum class Step { Email, Code, SignedIn };
    enum class Tone { Quiet, Good, Bad };

    void createUI();
    void layoutComponents();
    void refreshDisplay();
    void refreshAccount();
    void signOut();
    void startLogin();
    void verifyLogin();
    void useAnotherEmail();
    void confirmSignOut();
    void say(std::string message, Tone tone);
    void renderSignOutBox(AestraUI::NUIRenderer& renderer);

    Step m_step = Step::Email;
    bool m_open = false;         ///< accounts can be used: see kAccountsOpen
    bool m_askedClosed = false;  ///< pressed Send while accounts are closed: the note under it lights up

    std::shared_ptr<AestraUI::NUITextInput> m_emailInput;
    std::shared_ptr<AestraUI::NUITextInput> m_codeInput; ///< six boxes, one text field
    std::shared_ptr<AestraUI::NUIButton> m_sendButton;
    std::shared_ptr<AestraUI::NUIButton> m_signInButton;
    std::shared_ptr<AestraUI::NUIButton> m_againButton;
    std::shared_ptr<AestraUI::NUIButton> m_otherEmailButton;
    std::shared_ptr<AestraUI::NUIButton> m_checkButton;
    std::shared_ptr<AestraUI::NUIButton> m_signOutButton;

    std::string m_account, m_plan;
    std::string m_lastChecked = "Not yet";
    std::string m_message; ///< one line about the last thing asked, under the buttons
    Tone m_messageTone = Tone::Quiet;
    std::string m_pendingLoginEmail;
    std::string m_pendingChallengeId;

    AestraMarkPainter m_mark;
    AestraUI::NUIRect m_logoRect, m_headingRect, m_leadRect, m_cardRect, m_messageRect, m_footRect;

    // Sign-out confirmation overlay
    bool m_showingSignOutConfirm = false;
    AestraUI::NUIRect m_confirmDialogBounds;
    AestraUI::NUIRect m_confirmCancelBtnBounds;
    AestraUI::NUIRect m_confirmSignOutBtnBounds;
    bool m_confirmCancelHovered = false;
    bool m_confirmSignOutHovered = false;
    int m_confirmPressedButton = -1;

    // Callback fired after confirmed sign-out (parent should close dialog + show activation screen)
    std::function<void()> m_onSignOutConfirmed;

#if defined(AESTRA_HAS_LICENSE_GATE) && AESTRA_HAS_LICENSE_GATE
    std::unique_ptr<Aestra::License::IHttpTransport> m_transport;
    std::unique_ptr<Aestra::License::AccountApiClient> m_apiClient;
    std::unique_ptr<Aestra::License::LicenseGateLeaseInstaller> m_leaseInstaller;
    std::unique_ptr<Aestra::License::AccountService> m_accountService;
    Aestra::License::LocalAccountCache m_accountCache;
#endif
};

} // namespace Aestra

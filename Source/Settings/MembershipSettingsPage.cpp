// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "MembershipSettingsPage.h"

#include "NUIThemeSystem.h"
#include "../../AestraUI/Graphics/NUIDepth.h"
#include "../../AestraUI/Widgets/HistorySheet.h"

#if defined(AESTRA_HAS_LICENSE_GATE) && AESTRA_HAS_LICENSE_GATE
#include "AccountSession.h"
#include "MembershipViewModel.h"
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <vector>

namespace Aestra {

namespace {
// Turn this on with the release that opens accounts. Until then the page says so and asks no server anything; a staging
// address in AESTRA_ACCOUNT_API_BASE_URL opens it for testing.
constexpr bool kAccountsOpen = false;
constexpr float kColumn = 340.0f;
constexpr float kMark = 52.0f;
constexpr float kFieldHeight = 38.0f;
constexpr float kCodeHeight = 54.0f;
constexpr float kFooterHeight = 36.0f;
constexpr size_t kCodeDigits = 6; // what the account server sends

std::string planName(const std::string& tierLabel) {
    if (tierLabel == "Aestra Founder") return "Founder";
    if (tierLabel == "Aestra Supporter") return "Supporter";
    return "Core, free";
}

std::string todayAt() {
    const std::time_t now = std::time(nullptr);
    char text[32] = {};
    std::strftime(text, sizeof text, "Today, %H:%M", std::localtime(&now));
    return text;
}

std::string onlyDigits(const std::string& text) {
    std::string out;
    for (const char c : text)
        if (std::isdigit(static_cast<unsigned char>(c)) && out.size() < kCodeDigits) out += c;
    return out;
}

/// The six boxes of the code: one ordinary text field, so typing, Backspace and paste work, drawn as six wells.
class CodeInput : public AestraUI::NUITextInput {
public:
    void onRender(AestraUI::NUIRenderer& renderer) override {
        using namespace AestraUI;
        const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
        const NUIRect b = getBounds();
        const float width = 48.0f, gap = (b.width - width * static_cast<float>(kCodeDigits)) / static_cast<float>(kCodeDigits - 1);
        const std::string& text = getText();
        for (size_t i = 0; i < kCodeDigits; ++i) {
            const NUIRect box{std::round(b.x + static_cast<float>(i) * (width + gap)), b.y, width, b.height};
            Depth::bed(renderer, box, 9.0f);
            if (isFocused() && i == std::min(text.size(), kCodeDigits - 1)) renderer.strokeRoundedRect(box, 9.0f, 1.4f, t.textSecondary);
            if (i < text.size()) renderer.drawTextCentered(text.substr(i, 1), box, 23.0f, t.textPrimary);
        }
    }
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override {
        if (!isVisible() || !getBounds().contains(event.position)) return false;
        if (event.pressed && event.button == AestraUI::NUIMouseButton::Left) {
            setFocused(true);
            setCaretPosition(static_cast<int>(getText().size())); // there is only one place to type: the next box
        }
        return true;
    }
};

#if defined(AESTRA_HAS_LICENSE_GATE) && AESTRA_HAS_LICENSE_GATE
// What went wrong, in words that say what to do next.
std::string problemWith(Aestra::License::AccountServiceStatus status) {
    switch (status) {
    case Aestra::License::AccountServiceStatus::SyncUnavailable:
    case Aestra::License::AccountServiceStatus::NotConfigured:
        return "I couldn't reach the account server. Try again in a moment.";
    case Aestra::License::AccountServiceStatus::CacheWriteFailed:
        return "I couldn't save the sign-in on this computer.";
    default:
        return "The account server gave an answer I couldn't use.";
    }
}
#endif
} // namespace

MembershipSettingsPage::MembershipSettingsPage()
#if defined(AESTRA_HAS_LICENSE_GATE) && AESTRA_HAS_LICENSE_GATE
    : m_transport(Aestra::License::createDefaultHttpTransport())
#endif
{
    createUI();
#if defined(AESTRA_HAS_LICENSE_GATE) && AESTRA_HAS_LICENSE_GATE
    Aestra::License::AccountApiConfig config = Aestra::License::accountApiConfigFromEnvironment();
    m_open = kAccountsOpen || std::getenv("AESTRA_ACCOUNT_API_BASE_URL") != nullptr;
    m_apiClient = std::make_unique<Aestra::License::AccountApiClient>(config, *m_transport);
    m_leaseInstaller = std::make_unique<Aestra::License::LicenseGateLeaseInstaller>();
    m_accountService =
        std::make_unique<Aestra::License::AccountService>(*m_apiClient, m_accountCache, *m_leaseInstaller);
#endif
    refreshDisplay();
}

void MembershipSettingsPage::createUI() {
    m_emailInput = std::make_shared<AestraUI::NUITextInput>();
    m_emailInput->setInputType(AestraUI::NUITextInput::InputType::Email);
    m_emailInput->setPlaceholderText("Your email");
    m_emailInput->setMaxLength(254);
    m_emailInput->setPadding(13.0f);
    m_emailInput->setOnReturnKey([this]() { startLogin(); });
    addChild(m_emailInput);

    m_codeInput = std::make_shared<CodeInput>();
    m_codeInput->setMaxLength(16); // a pasted "417 203" loses its space here, not its last digit
    m_codeInput->setOnTextChange([this](const std::string& text) {
        const std::string digits = onlyDigits(text);
        if (!digits.empty() && !m_message.empty()) { say("", Tone::Quiet); repaint(); } // typing again answers it
        if (digits == text) return;
        m_codeInput->setText(digits);
        m_codeInput->setCaretPosition(static_cast<int>(digits.size()));
    });
    m_codeInput->setOnReturnKey([this]() { verifyLogin(); });
    addChild(m_codeInput);

    const auto button = [this](const char* text, bool main, void (MembershipSettingsPage::*action)()) {
        auto b = std::make_shared<AestraUI::NUIButton>();
        b->setText(text);
        b->setStyle(main ? AestraUI::NUIButton::Style::Primary : AestraUI::NUIButton::Style::Secondary);
        b->setFontSize(main ? 14.0f : 12.5f);
        b->setOnClick([this, action]() { (this->*action)(); });
        addChild(b);
        return b;
    };
    m_sendButton = button("Send me a code", true, &MembershipSettingsPage::startLogin);
    m_signInButton = button("Sign in", true, &MembershipSettingsPage::verifyLogin);
    m_againButton = button("Send it again", false, &MembershipSettingsPage::startLogin);
    m_otherEmailButton = button("Use another email", false, &MembershipSettingsPage::useAnotherEmail);
    m_checkButton = button("Check again", false, &MembershipSettingsPage::refreshAccount);
    m_signOutButton = button("Sign out", false, &MembershipSettingsPage::confirmSignOut);
}

void MembershipSettingsPage::onShow() {
    m_askedClosed = false;
    m_message.clear();
    refreshDisplay();
}

void MembershipSettingsPage::say(std::string message, Tone tone) {
    m_message = std::move(message);
    m_messageTone = tone;
}

void MembershipSettingsPage::refreshDisplay() {
    bool signedIn = false;
#if defined(AESTRA_HAS_LICENSE_GATE) && AESTRA_HAS_LICENSE_GATE
    Aestra::License::EntitlementStore entitlements;
    Aestra::License::AccountSession accountSession(m_accountCache, entitlements);
    const Aestra::License::MembershipViewState state = Aestra::License::MembershipViewModel(accountSession, entitlements).current();
    signedIn = state.signedIn;
    m_account = state.accountLabel;
    m_plan = planName(state.tierLabel);
    m_checkButton->setEnabled(state.canRefresh);
    m_signOutButton->setEnabled(state.canSignOut);
#endif
    m_step = signedIn ? Step::SignedIn : m_pendingChallengeId.empty() ? Step::Email : Step::Code;
    layoutComponents();
    setDirty(true);
}

void MembershipSettingsPage::refreshAccount() {
#if defined(AESTRA_HAS_LICENSE_GATE) && AESTRA_HAS_LICENSE_GATE
    using Status = Aestra::License::AccountServiceStatus;
    const Status status = m_accountService->refreshEntitlements().status;
    if (status == Status::Success) {
        m_lastChecked = todayAt();
        say("", Tone::Quiet);
    } else if (status == Status::Unauthorized || status == Status::RejectedSignature) {
        signOut(); // the sign-in is over, or its answer can't be trusted
        say("Your sign-in has ended. Please sign in again.", Tone::Bad);
    } else {
        say(problemWith(status), Tone::Bad);
    }
#endif
    refreshDisplay();
}

void MembershipSettingsPage::startLogin() {
    m_askedClosed = !m_open;
    if (m_open) {
#if defined(AESTRA_HAS_LICENSE_GATE) && AESTRA_HAS_LICENSE_GATE
        using Status = Aestra::License::AccountServiceStatus;
        const bool again = m_step == Step::Code;
        const std::string email = again ? m_pendingLoginEmail : m_emailInput->getText();
        if (email.find('@') == std::string::npos) {
            say("Type your email first.", Tone::Bad);
            m_emailInput->setFocused(true);
        } else if (const auto result = m_accountService->loginStart(email);
                   result.status == Status::Success && !result.challengeId.empty()) {
            m_pendingLoginEmail = email;
            m_pendingChallengeId = result.challengeId;
            m_codeInput->setText("");
            m_codeInput->setFocused(true);
            say(again ? "I sent a new code." : "", Tone::Good);
        } else {
            say(problemWith(result.status), Tone::Bad);
        }
#endif
    }
    refreshDisplay();
}

void MembershipSettingsPage::verifyLogin() {
#if defined(AESTRA_HAS_LICENSE_GATE) && AESTRA_HAS_LICENSE_GATE
    using Status = Aestra::License::AccountServiceStatus;
    const std::string code = m_codeInput->getText();
    if (code.size() < kCodeDigits) {
        say("The code has six digits.", Tone::Bad);
    } else if (const Status status = m_accountService->loginVerify(m_pendingLoginEmail, m_pendingChallengeId, code).status;
               status == Status::Success) {
        m_pendingChallengeId.clear();
        m_codeInput->setFocused(false);
        say("", Tone::Quiet);
        refreshAccount(); // the plan comes with the first check
        return;
    } else if (status == Status::SyncUnavailable || status == Status::CacheWriteFailed) {
        say(problemWith(status), Tone::Bad);
    } else {
        say("That code didn't work. Check it, or send it again.", Tone::Bad);
        m_codeInput->setText("");
    }
#endif
    refreshDisplay();
}

void MembershipSettingsPage::useAnotherEmail() {
    m_pendingChallengeId.clear();
    m_codeInput->setFocused(false);
    say("", Tone::Quiet);
    refreshDisplay();
}

void MembershipSettingsPage::signOut() {
#if defined(AESTRA_HAS_LICENSE_GATE) && AESTRA_HAS_LICENSE_GATE
    if (m_accountService) m_accountService->revokeSession(true);
#endif
    m_pendingChallengeId.clear();
    m_pendingLoginEmail.clear();
    m_lastChecked = "Not yet";
    m_showingSignOutConfirm = false;
    say("", Tone::Quiet);
    refreshDisplay();
}

void MembershipSettingsPage::confirmSignOut() {
    m_showingSignOutConfirm = true;
    m_confirmCancelHovered = false;
    m_confirmSignOutHovered = false;
    m_confirmPressedButton = -1;

    const AestraUI::NUIRect b = getBounds();
    const float dialogW = 400.0f;
    const float dialogH = 160.0f;
    m_confirmDialogBounds = AestraUI::NUIRect(
        b.x + (b.width - dialogW) * 0.5f,
        b.y + (b.height - dialogH) * 0.5f,
        dialogW, dialogH);

    const float btnW = 110.0f;
    const float btnH = 34.0f;
    const float btnGap = 10.0f;
    const float btnY = m_confirmDialogBounds.bottom() - 24.0f - btnH;
    float totalBtnW = 2.0f * btnW + btnGap;
    float btnStartX = m_confirmDialogBounds.x + (dialogW - totalBtnW) * 0.5f;
    m_confirmCancelBtnBounds = AestraUI::NUIRect(btnStartX, btnY, btnW, btnH);
    m_confirmSignOutBtnBounds = AestraUI::NUIRect(btnStartX + btnW + btnGap, btnY, btnW, btnH);

    repaint();
}

// From the top: the mark (or the account's letter), who or what, one line under it, then the step's own controls.
void MembershipSettingsPage::layoutComponents() {
    const AestraUI::NUIRect b = getBounds();
    const float x = std::round(b.x + (b.width - kColumn) * 0.5f);
    float y = std::round(b.y + std::clamp(b.height - 454.0f, 14.0f, 78.0f)); // a short window gives up the air first
    const auto take = [&](float height, float after) {
        const AestraUI::NUIRect r{x, y, kColumn, height};
        y += height + after;
        return r;
    };
    const bool email = m_step == Step::Email, code = m_step == Step::Code, in = m_step == Step::SignedIn;
    const auto show = [](AestraUI::NUIComponent& c, bool on, const AestraUI::NUIRect& r) {
        c.setVisible(on);
        if (on) c.setBounds(r);
    };
    const auto pair = [](const AestraUI::NUIRect& r) {
        const float half = std::floor((r.width - 10.0f) * 0.5f);
        return std::pair{AestraUI::NUIRect{r.x, r.y, half, r.height}, AestraUI::NUIRect{r.right() - half, r.y, half, r.height}};
    };

    m_logoRect = take(in ? 64.0f : kMark, 16.0f);
    m_headingRect = take(30.0f, 5.0f);
    m_leadRect = take(20.0f, 26.0f);
    m_cardRect = {};
    AestraUI::NUIRect field{}, main{}, small{};
    if (in) {
        m_cardRect = take(74.0f, 14.0f);
        small = take(34.0f, 16.0f);
    } else {
        field = take(code ? kCodeHeight : kFieldHeight, code ? 14.0f : 10.0f);
        main = take(kFieldHeight, 14.0f);
        if (code) small = take(28.0f, 14.0f);
    }
    m_messageRect = take(38.0f, 0.0f);
    m_footRect = {x, std::max(y + 4.0f, b.bottom() - 26.0f - kFooterHeight), kColumn, kFooterHeight};

    const auto [left, right] = pair(small);
    show(*m_emailInput, email, field);
    show(*m_sendButton, email, main);
    show(*m_codeInput, code, field);
    show(*m_signInButton, code, main);
    show(*m_againButton, code, left);
    show(*m_otherEmailButton, code, right);
    show(*m_checkButton, in, left);
    show(*m_signOutButton, in, right);
}

void MembershipSettingsPage::onRender(AestraUI::NUIRenderer& renderer) {
    if (getBounds().isEmpty()) return;
    const auto& t = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    renderer.setClipRect(getBounds());

    const float middle = m_logoRect.x + m_logoRect.width * 0.5f;
    if (m_step == Step::SignedIn) {
        const AestraUI::NUIRect face{std::round(middle - 32.0f), m_logoRect.y, 64.0f, 64.0f};
        renderer.fillRoundedRect(face, 32.0f, t.surfaceTertiary); // no shadow: at this radius it showed square corners
        renderer.strokeRoundedRect(face, 32.0f, 1.0f, t.textPrimary.withAlpha(0.1f));
        const char letter = m_account.empty() ? 'A' : static_cast<char>(std::toupper(static_cast<unsigned char>(m_account.front())));
        renderer.drawTextCentered(std::string(1, letter), face, 26.0f, t.textPrimary);
    } else {
        // At rest: it moves while a song loads and in About, not beside something you are typing.
        m_mark.draw(renderer, {std::round(middle - kMark * 0.5f), m_logoRect.y, kMark, kMark}, ProjectLoadingMark::playThenRest(1000.0, 1), 1.0f);
    }

    const bool code = m_step == Step::Code, in = m_step == Step::SignedIn;
    renderer.drawTextCentered(in ? m_account : code ? "Check your email" : "Sign in to Aestra", m_headingRect, in ? 20.0f : 24.0f, t.textPrimary);
    if (code) { // the address stands out from the sentence around it
        const std::string lead = "I sent a code to ";
        const float leadW = renderer.measureText(lead, 14.0f).width, emailW = renderer.measureText(m_pendingLoginEmail, 14.0f).width;
        const float x = std::round(middle - (leadW + emailW) * 0.5f), y = renderer.calculateTextY(m_leadRect, 14.0f);
        renderer.drawText(lead, {x, y}, 14.0f, t.textSecondary);
        renderer.drawText(m_pendingLoginEmail, {x + leadW, y}, 14.0f, t.textPrimary);
    } else {
        renderer.drawTextCentered(in ? "Signed in on this computer" : "I'll email you a code. No password to remember.", m_leadRect, 14.0f, t.textSecondary);
    }

    if (in) {
        AestraUI::Depth::bed(renderer, m_cardRect, 9.0f);
        float y = m_cardRect.y + 7.0f;
        for (const auto& [name, value] : {std::pair<std::string, std::string>{"Plan", m_plan}, {"Last checked", m_lastChecked}}) {
            const AestraUI::NUIRect row{m_cardRect.x + 14.0f, y, m_cardRect.width - 28.0f, 30.0f};
            const float textY = renderer.calculateTextY(row, 13.0f);
            renderer.drawText(name, {row.x, textY}, 13.0f, t.textSecondary);
            renderer.drawText(value, {std::round(row.right() - renderer.measureText(value, 13.0f).width), textY}, 13.0f, t.textPrimary);
            y += 30.0f;
        }
    }

    const auto twoLines = [&](const AestraUI::NUIRect& r, const char* first, const char* second, float size, const AestraUI::NUIColor& ink) {
        renderer.drawTextCentered(first, {r.x, r.y, r.width, r.height * 0.5f}, size, ink);
        renderer.drawTextCentered(second, {r.x, r.y + r.height * 0.5f, r.width, r.height * 0.5f}, size, ink);
    };
    if (!m_message.empty()) {
        renderer.drawTextCentered(m_message, {m_messageRect.x - 40.0f, m_messageRect.y, m_messageRect.width + 80.0f, 19.0f}, 12.5f,
                                  m_messageTone == Tone::Bad ? t.error : m_messageTone == Tone::Good ? t.success : t.textSecondary);
    } else if (m_step == Step::Email && !m_open) {
        twoLines(m_messageRect, "Accounts aren't open yet.", "Everything in Aestra works without one.", 12.5f, m_askedClosed ? t.textPrimary : t.textSecondary);
    }
    if (!code) twoLines(m_footRect, "Aestra, every plugin it makes, and Muse on your own", "computer are free for everyone.", 12.0f, t.textMuted);

    renderChildren(renderer);
    renderer.clearClipRect();
    if (m_showingSignOutConfirm) renderSignOutBox(renderer);
}

void MembershipSettingsPage::renderSignOutBox(AestraUI::NUIRenderer& renderer) {
    namespace HS = AestraUI::HistorySheet;
    const auto& t = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    const auto& box = m_confirmDialogBounds;
    HS::drawSheet(renderer, getBounds(), box);
    renderer.drawText("Sign out of Aestra?", {box.x + 24.0f, box.y + 24.0f}, 16.0f, t.textPrimary);
    renderer.drawText("Your songs and sounds stay where they are.", {box.x + 24.0f, box.y + 54.0f}, 13.0f, t.textSecondary);
    renderer.drawText("You can sign in again any time.", {box.x + 24.0f, box.y + 72.0f}, 13.0f, t.textSecondary);
    HS::drawButton(renderer, m_confirmCancelBtnBounds, "Cancel", HS::ButtonKind::Secondary, m_confirmCancelHovered, m_confirmPressedButton == 0);
    HS::drawButton(renderer, m_confirmSignOutBtnBounds, "Sign out", HS::ButtonKind::Danger, m_confirmSignOutHovered, m_confirmPressedButton == 1);
}

void MembershipSettingsPage::onResize(int width, int height) {
    AestraUI::NUIComponent::onResize(width, height);
    layoutComponents();
}

bool MembershipSettingsPage::onMouseEvent(const AestraUI::NUIMouseEvent& event) {
    float mx = event.position.x;
    float my = event.position.y;

    // Sign-out confirmation overlay takes priority
    if (m_showingSignOutConfirm) {
        // Update hover states based on current position
        bool oldCancel = m_confirmCancelHovered;
        bool oldSignOut = m_confirmSignOutHovered;
        m_confirmCancelHovered = m_confirmCancelBtnBounds.contains(mx, my);
        m_confirmSignOutHovered = m_confirmSignOutBtnBounds.contains(mx, my);
        if (oldCancel != m_confirmCancelHovered || oldSignOut != m_confirmSignOutHovered) {
            repaint();
        }

        if (event.button == AestraUI::NUIMouseButton::Left && event.pressed) {
            m_confirmPressedButton = m_confirmCancelHovered ? 0
                                     : m_confirmSignOutHovered ? 1
                                     : !m_confirmDialogBounds.contains(mx, my) ? 2
                                                                                : -1;
            repaint();
            return true;
        }
        if (event.button == AestraUI::NUIMouseButton::Left && event.released) {
            const int armedButton = m_confirmPressedButton;
            m_confirmPressedButton = -1;
            if ((armedButton == 0 && m_confirmCancelHovered) ||
                (armedButton == 2 && !m_confirmDialogBounds.contains(mx, my))) {
                m_showingSignOutConfirm = false;
                repaint();
                return true;
            }
            if (armedButton == 1 && m_confirmSignOutHovered) {
                m_showingSignOutConfirm = false;
                signOut();
                if (m_onSignOutConfirmed) m_onSignOutConfirmed();
                return true;
            }
            repaint();
            return true;
        }
        return true; // Consume all mouse events while modal is open
    }

    return AestraUI::NUIComponent::onMouseEvent(event);
}

} // namespace Aestra

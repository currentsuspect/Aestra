// © 2026 Aestra Studios — All Rights Reserved.

#include "Widgets/AestraPanelWindow.h"
#include "ConfirmationDialog.h"
#include "NUIThemeSystem.h"
#include "RecoveryDialog.h"
#include "Widgets/HistorySheet.h"
#include "../Support/NullRenderer.h"

#include <cmath>
#include <iostream>
#include <vector>

using namespace Aestra;
using namespace AestraUI;

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cout << "[FAIL] " << message << '\n';
        ++failures;
    }
}

NUIMouseEvent leftButton(float x, float y, bool pressed) {
    NUIMouseEvent event;
    event.type = pressed ? NUIMouseEventType::Down : NUIMouseEventType::Up;
    event.position = {x, y};
    event.button = NUIMouseButton::Left;
    event.pressed = pressed;
    event.released = !pressed;
    return event;
}

void testRecoveryRequiresMatchingPressAndRelease() {
    RecoveryDialog dialog;
    dialog.setBounds({0.0f, 0.0f, 800.0f, 600.0f});
    RecoveryResponse response = RecoveryResponse::None;
    int callbacks = 0;
    dialog.show("", [&](RecoveryResponse value) {
        response = value;
        ++callbacks;
    });

    // The card says where its buttons are; copying its geometry here broke on every restyle.
    const auto lastSaved = dialog.buttonRect(RecoveryResponse::OpenLastSaved);
    const float discardX = lastSaved.x + lastSaved.width * 0.5f;
    const float buttonY = lastSaved.y + lastSaved.height * 0.5f;

    check(dialog.onMouseEvent(leftButton(discardX, buttonY, true)), "recovery consumes the button press");
    check(dialog.isDialogVisible() && callbacks == 0, "recovery waits for the matching release");
    check(dialog.onMouseEvent(leftButton(discardX, buttonY, false)), "recovery consumes the button release");
    check(!dialog.isDialogVisible() && response == RecoveryResponse::OpenLastSaved && callbacks == 1,
          "one recovery click activates Open last saved version exactly once");
}

void testConfirmationReleaseCannotEscapeModal() {
    ConfirmationDialog dialog;
    dialog.setBounds({0.0f, 0.0f, 800.0f, 600.0f});
    DialogResponse response = DialogResponse::None;
    int callbacks = 0;
    dialog.show("Unsaved Changes", "Save before closing?", [&](DialogResponse value) {
        response = value;
        ++callbacks;
    });

    // The dialog says where its buttons are; copying its geometry here broke on every restyle.
    const auto dontSave = dialog.buttonRect(DialogResponse::DontSave);
    const float dontSaveX = dontSave.x + dontSave.width * 0.5f;
    const float buttonY = dontSave.y + dontSave.height * 0.5f;
    dialog.onMouseEvent(leftButton(dontSaveX, buttonY, true));
    dialog.onMouseEvent(leftButton(dontSaveX, buttonY, false));
    check(!dialog.isDialogVisible() && response == DialogResponse::DontSave && callbacks == 1,
          "confirmation consumes the full click and activates Don't Save once");
}

bool overlaps(const NUIRect& a, const NUIRect& b) {
    return a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
}

// No bleed (owner, 13 Dec 2026): at a narrow window the answers stack instead of hiding one another, and every one
// stays inside the window. The 400 px case hid "Start a new project" behind "Recover as an alt".
void testNarrowWindowAnswersNeverOverlap() {
    for (const float w : {400.0f, 520.0f, 900.0f}) {
        RecoveryDialog card;
        card.setBounds({0.0f, 0.0f, w, 640.0f});
        RecoveryInfo::Info info;
        info.autosaveMs = {1797200000000ull, 1797200060000ull};
        info.detail = "No version of this project has been saved yet.";
        card.show("", [](RecoveryResponse) {}, info);
        const NUIRect a = card.buttonRect(RecoveryResponse::Recover), b = card.buttonRect(RecoveryResponse::RecoverAsAlt),
                      c = card.buttonRect(RecoveryResponse::OpenLastSaved);
        check(!overlaps(a, b) && !overlaps(a, c) && !overlaps(b, c), "recovery answers never overlap at any width");
        check(a.x >= 0.0f && c.x >= 0.0f && a.right() <= w && b.right() <= w && c.right() <= w, "recovery answers stay inside the window");

        ConfirmationDialog prompt;
        prompt.setBounds({0.0f, 0.0f, w, 640.0f});
        prompt.showVersionSwitch("Unsaved work", "Save before switching?", [](DialogResponse) {});
        const NUIRect s1 = prompt.buttonRect(DialogResponse::Save), s2 = prompt.buttonRect(DialogResponse::SaveAsBranch),
                      s3 = prompt.buttonRect(DialogResponse::Cancel), s4 = prompt.buttonRect(DialogResponse::DontSave);
        check(!overlaps(s1, s2) && !overlaps(s1, s3) && !overlaps(s1, s4) && !overlaps(s2, s3) && !overlaps(s2, s4) && !overlaps(s3, s4),
              "version-switch answers never overlap at any width");
        check(s4.x >= 0.0f && s1.right() <= w, "version-switch answers stay inside the window");
    }
}

// Listen before you decide (13 Dec 2026): a recording on the recovery card plays from its own button, and a click on
// its waveform plays from that point. Listening never answers the card.
void testUnfinishedRecordingPlaysOnTheCard() {
    RecoveryDialog card;
    card.setBounds({0.0f, 0.0f, 1000.0f, 700.0f});
    std::vector<RecoveryDialog::UnfinishedRecordingRow> rows(1);
    rows[0].partialPath = "/takes/Vocal.wav.partial";
    rows[0].label = "Vocal, 21:30";
    card.setUnfinishedRecordings(rows, [](const std::string&) {}, [](const std::string&) {});
    std::string toggled, from;
    double fromSeconds = -1.0;
    RecoveryDialog::RecordingPreview preview;
    preview.toggle = [&](const std::string& p) { toggled = p; return true; };
    preview.isPlaying = [](const std::string&) { return false; };
    preview.playFrom = [&](const std::string& p, double s) { from = p; fromSeconds = s; };
    card.setRecordingPreview(preview);
    RecoveryInfo::Info info;
    card.show("", [](RecoveryResponse) {}, info);
    card.setRecordingShape("/takes/Vocal.wav.partial", std::vector<float>(160, 0.5f), 40.0);

    const NUIRect play = card.recordingPlayRect(0), wave = card.recordingWaveRect(0);
    check(play.width > 0.0f, "the recording has a play button");
    card.onMouseEvent(leftButton(play.x + 14.0f, play.y + 14.0f, true));
    check(toggled == "/takes/Vocal.wav.partial", "its play button plays that recording");
    check(card.isDialogVisible(), "listening does not answer the card");
    check(wave.width > 0.0f, "the recording shows its waveform");
    card.onMouseEvent(leftButton(wave.x + wave.width * 0.5f, wave.y + 5.0f, true));
    check(from == "/takes/Vocal.wav.partial" && std::abs(fromSeconds - 20.0) < 0.6, "a click halfway plays from halfway");
}


// Budget, not bleed (CR review, 14 Dec 2026): a short window clamps the sheet, and the listed steps used to be
// drawn straight through the answers — at 400x400 the third step sat under Save. The footer is reserved first
// and the list only draws the rows that fit above the divider.
void testShortWindowHistoryNeverReachesTheAnswers() {
    for (const float h : {240.0f, 320.0f, 400.0f, 900.0f}) {
        ConfirmationDialog prompt;
        prompt.setBounds({0.0f, 0.0f, 400.0f, h});
        AestraUI::HistorySheet::Line line;
        line.startLabel = "Last saved";
        line.endLabel = "Now";
        prompt.setHistory(line, {{"Moved clip \'Drums\' to 2.0", "21:28"},
                                 {"Renamed track to Vocals", "21:14"},
                                 {"Undid the fade on Pad", "20:58"}});
        prompt.setLabels("Close without saving", "Keep working", "Save");
        prompt.show("Save \"Untitled\"?", "3 changes aren't in a saved version yet.", [](DialogResponse) {});
        const NUIRect save = prompt.buttonRect(DialogResponse::Save), cancel = prompt.buttonRect(DialogResponse::Cancel),
                      dontSave = prompt.buttonRect(DialogResponse::DontSave);
        check(save.height > 0.0f && dontSave.height > 0.0f, "the answers are laid out in a short window");
        for (size_t i = 0; i < 3; ++i) {
            const NUIRect row = prompt.historyRowRect(i);
            if (row.height <= 0.0f) continue;  // a row that does not fit is not drawn at all
            check(!overlaps(row, save) && !overlaps(row, cancel) && !overlaps(row, dontSave),
                  "a listed step never overlaps an answer");
            check(row.y >= 0.0f && row.bottom() <= h, "a listed step stays inside the window");
        }
        check(prompt.historyRowRect(3).height == 0.0f, "there is no fourth row to draw");
    }
}


// A saved project is not an unsaved one (CR review, 14 Dec 2026): a project saved to disk but never versioned
// also had no version, so the card offered "Delete and start new" in red and told the user the delete could not
// be undone — while the handler archives the autosave and opens the project.
void testRecoveryWordsMatchWhatTheAnswerDoes() {
    RecoveryDialog card;
    card.setBounds({0.0f, 0.0f, 800.0f, 600.0f});

    RecoveryInfo::Info untitled;             // nothing saved anywhere: starting over really does delete
    untitled.detail = "No version of this project has been saved yet.";
    card.show("", [](RecoveryResponse) {}, untitled);
    check(card.answerLabel(RecoveryResponse::OpenLastSaved) == "Delete and start new",
          "an untitled recovery still says what it deletes");
    check(card.answerIsDestructive(RecoveryResponse::OpenLastSaved), "and is still drawn as destructive");

    RecoveryInfo::Info onDisk;               // saved to disk, never versioned (#1309)
    onDisk.savedToDisk = true;
    onDisk.detail = "Last saved to disk 2 minutes ago; no version of this project yet.";
    card.show("", [](RecoveryResponse) {}, onDisk);
    check(card.answerLabel(RecoveryResponse::OpenLastSaved) == "Open the saved project",
          "a project saved to disk offers to open it, not to delete it");
    check(!card.answerIsDestructive(RecoveryResponse::OpenLastSaved), "and is not drawn as destructive");

    RecoveryInfo::Info versioned;            // the ordinary case: a version to go back to
    versioned.hasVersion = true;
    versioned.lastSavedName = "Main";
    card.show("", [](RecoveryResponse) {}, versioned);
    check(card.answerLabel(RecoveryResponse::OpenLastSaved) == "Open last saved version", "a versioned project says version");
}


// A name is cut at the box, never inside a character (CR review, 14 Dec 2026): a byte-based cut splits "é" in
// half, the renderer stops decoding at the cut and measures the remainder short, so the rest can be accepted
// and drawn past the box.
void testWrappedNameNeverSplitsACharacter() {
    Aestra::Testing::NullRenderer renderer;  // measures 6 px per byte, so a width lands inside a two-byte character
    std::string word;
    for (int i = 0; i < 30; ++i) word += "\xC3\xA9";  // 30 x "é"
    const float size = 10.0f, width = 42.0f;           // 7 bytes: the middle of the fourth character
    const auto lines = AestraUI::HistorySheet::wrap(renderer, word, width, size);
    std::string joined;
    bool boundaries = true;
    for (const auto& line : lines) {
        joined += line;
        if (!line.empty() && (static_cast<unsigned char>(line.front()) & 0xC0) == 0x80) boundaries = false;
        if (!line.empty() && (static_cast<unsigned char>(line.back()) & 0xC0) == 0xC0) boundaries = false;  // a lone lead byte
    }
    check(boundaries, "every wrapped line starts and ends on a character boundary");
    check(joined == word, "wrapping a long name loses none of it");
    bool withinBox = true;
    for (const auto& line : lines) withinBox = withinBox && renderer.measureText(line, size).width <= width;
    check(withinBox, "no wrapped line runs past the box");
}

} // namespace

int main() {
    testRecoveryRequiresMatchingPressAndRelease();
    testConfirmationReleaseCannotEscapeModal();
    testNarrowWindowAnswersNeverOverlap();
    testUnfinishedRecordingPlaysOnTheCard();
    testShortWindowHistoryNeverReachesTheAnswers();
    testRecoveryWordsMatchWhatTheAnswerDoes();
    testWrappedNameNeverSplitsACharacter();

    if (failures == 0) {
        std::cout << "Modal dialog interaction tests passed\n";
        return 0;
    }
    std::cout << failures << " modal dialog interaction test(s) failed\n";
    return 1;
}

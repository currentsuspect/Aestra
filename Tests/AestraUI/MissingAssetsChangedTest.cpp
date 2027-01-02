// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// MissingAssetsChangedTest (#264): the missing-files window also lists samples that changed since the project was
// saved, and a relink to a file that is not the one saved is never taken without the user's say.
//
//   1. The words: a missing-only list reads as it always did; a changed-only and a mixed list say what they hold.
//   2. Each row says its state: "Missing" or "Changed since you saved", drawn clear of its buttons.
//   3. After a relink to a file that does not match, the row says "Doesn't match what you saved" and offers
//      "Use anyway" beside Relink. "Use anyway" hands that very file back; Relink asks again, with no file attached.

#include "../Support/NullRenderer.h"
#include "MissingAssetsDialog.h"

#include <iostream>
#include <string>
#include <vector>

using namespace Aestra;
using namespace AestraUI;

namespace {

int g_failures = 0;

void check(bool condition, const std::string& message) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << message << "\n";
    if (!condition)
        ++g_failures;
}

struct Drawn {
    std::string text;
    float left, right, top;
    NUIRect box; ///< the box a centred text was centred in; empty for plain text
};

class RecordingRenderer : public Testing::NullRenderer {
public:
    std::vector<Drawn> texts;
    void drawText(const std::string& text, const NUIPoint& at, float size, const NUIColor&) override {
        texts.push_back({text, at.x, at.x + measureText(text, size).width, at.y, NUIRect()});
    }
    void drawTextCentered(const std::string& text, const NUIRect& box, float size, const NUIColor&) override {
        const float w = measureText(text, size).width;
        texts.push_back({text, box.x + (box.width - w) * 0.5f, box.x + (box.width + w) * 0.5f, box.y, box});
    }
    std::vector<Drawn> all(const std::string& text) const {
        std::vector<Drawn> out;
        for (const auto& d : texts)
            if (d.text == text)
                out.push_back(d);
        return out;
    }
};

NUIMouseEvent mouse(NUIPoint p, bool down, bool up) {
    NUIMouseEvent e;
    e.position = p;
    e.button = (down || up) ? NUIMouseButton::Left : NUIMouseButton::None;
    e.pressed = down;
    e.released = up;
    return e;
}

void click(MissingAssetsDialog& dialog, const NUIRect& box) {
    const NUIPoint at{box.x + box.width * 0.5f, box.y + box.height * 0.5f};
    dialog.onMouseEvent(mouse(at, false, false));
    dialog.onMouseEvent(mouse(at, true, false));
    dialog.onMouseEvent(mouse(at, false, true));
}

RecordingRenderer draw(MissingAssetsDialog& dialog) {
    RecordingRenderer r;
    dialog.onRender(r);
    return r;
}

using Entry = MissingAssetsDialog::MissingEntry;

} // namespace

int main() {
    const Entry missing{"/songs/kit/kick.wav", Audio::ClipSourceID{1}, false, {}};
    const Entry changed{"/songs/kit/snare.wav", Audio::ClipSourceID{2}, true, {}};

    // --- 1. The words ---
    {
        const auto c = MissingAssetsDialog::describe({missing});
        check(c.title == "Missing audio files" && c.summary == "1 audio file is missing from this project." &&
                  c.hint == "Affected clips play silent until their file is relinked." && c.dismiss == "Keep placeholders",
              "a list of missing files reads as it always did");
        const auto ch = MissingAssetsDialog::describe({changed, changed});
        check(ch.title == "Changed audio files" && ch.summary == "2 audio files changed since you saved." &&
                  ch.dismiss == "Keep as they are",
              "a list of changed files says they changed since the save");
        const auto mixed = MissingAssetsDialog::describe({missing, changed});
        check(mixed.title == "Audio files to check" && mixed.summary == "1 missing, 1 changed since you saved.",
              "a mixed list counts both");
        check(MissingAssetsDialog::rowStatus(missing, false) == "Missing" &&
                  MissingAssetsDialog::rowStatus(changed, false) == "Changed since you saved" &&
                  MissingAssetsDialog::rowStatus(changed, true) == "Doesn't match what you saved",
              "each row names its state");
    }

    // --- 2. Rows, drawn clear of their buttons ---
    MissingAssetsDialog dialog;
    dialog.setBounds(NUIRect(0.0f, 0.0f, 1000.0f, 700.0f));
    std::vector<Entry> asked;
    bool accepting = true; // false: the app is busy with another relink and does not take the request
    dialog.setRelinkRequestedCallback([&asked, &accepting](const Entry& e) {
        asked.push_back(e);
        return accepting;
    });
    dialog.show({missing, changed}, [](std::size_t) {});
    {
        const auto r = draw(dialog);
        check(r.all("Audio files to check").size() == 1, "the window is titled for a mixed list");
        check(r.all("Missing").size() == 1 && r.all("Changed since you saved").size() == 1,
              "the missing row says Missing and the changed row says Changed since you saved");
        check(r.all("Relink...").size() == 2 && r.all("Use anyway").empty(), "both rows offer Relink, nothing else yet");
        check(r.all("Keep as they are").size() == 1, "the window can be closed keeping the files as they are");
        const auto status = r.all("Changed since you saved").front();
        const auto relink = r.all("Relink...").back();
        check(status.right <= relink.box.x && status.top >= relink.box.y && status.top < relink.box.bottom(),
              "the row's state sits on its row, before its button");
    }

    // --- 3. A pick that does not match ---
    dialog.markMismatch(changed.storedPath, "/elsewhere/snare.wav");
    check(dialog.isMismatched(changed.storedPath), "the row remembers the file that did not match");
    {
        const auto r = draw(dialog);
        check(r.all("Doesn't match what you saved").size() == 1 && r.all("Changed since you saved").empty(),
              "the row says the picked file does not match what was saved");
        check(r.all("Use anyway").size() == 1 && r.all("Relink...").size() == 2, "it offers Use anyway beside Relink");
        const auto status = r.all("Doesn't match what you saved").front();
        const auto use = r.all("Use anyway").front();
        const auto relink = r.all("Relink...").back();
        check(status.right <= use.box.x && use.box.right() <= relink.box.x, "state, Use anyway and Relink do not overlap");

        click(dialog, use.box);
        check(asked.size() == 1 && asked.back().storedPath == changed.storedPath &&
                  asked.back().acceptPath == "/elsewhere/snare.wav",
              "Use anyway hands back that very file, taken knowingly");
    }
    {
        // While another relink runs the app turns requests away: the row must keep its pick and its Use anyway.
        accepting = false;
        const auto r = draw(dialog);
        click(dialog, r.all("Use anyway").front().box);
        click(dialog, r.all("Relink...").back().box);
        check(asked.size() == 3 && dialog.isMismatched(changed.storedPath),
              "a request the busy app turned away leaves the mismatch and Use anyway in place");
        accepting = true;
    }
    {
        const auto r = draw(dialog);
        click(dialog, r.all("Relink...").back().box);
        check(asked.size() == 4 && asked.back().acceptPath.empty() && dialog.isMismatched(changed.storedPath),
              "Relink asks again with no file attached, and keeps the mismatch until the new pick comes back");
        dialog.markRelinkFailed(changed.storedPath); // the picker was cancelled
        check(dialog.isMismatched(changed.storedPath), "a cancelled pick keeps Use anyway for the earlier file");
        dialog.markMismatch(changed.storedPath, "/elsewhere/snare-2.wav");
        click(dialog, draw(dialog).all("Use anyway").front().box);
        check(asked.size() == 5 && asked.back().acceptPath == "/elsewhere/snare-2.wav",
              "a new pick that does not match replaces the earlier one");
    }
    {
        const auto r = draw(dialog);
        click(dialog, r.all("Relink...").front().box);
        check(asked.size() == 6 && asked.back().storedPath == missing.storedPath && asked.back().acceptPath.empty(),
              "Relink on the missing row asks for that file");
    }

    dialog.markRelinked(changed.storedPath);
    {
        const auto r = draw(dialog);
        check(r.all("Missing audio files").size() == 1 && r.all("Keep placeholders").size() == 1,
              "once the changed file is relinked, the window is back to missing files only");
    }

    // --- 4. A press held while another row is relinked ---
    {
        MissingAssetsDialog list;
        list.setBounds(NUIRect(0.0f, 0.0f, 1000.0f, 700.0f));
        std::vector<Entry> taken;
        list.setRelinkRequestedCallback([&taken](const Entry& e) {
            taken.push_back(e);
            return true;
        });
        Entry second = changed;
        second.storedPath = "/Samples/Drums/hat.wav";
        list.show({missing, changed, second}, [](std::size_t) {});
        list.markMismatch(changed.storedPath, "/elsewhere/snare.wav");
        list.markMismatch(second.storedPath, "/elsewhere/hat.wav");
        const auto uses = draw(list).all("Use anyway");
        check(uses.size() == 2, "both changed rows offer Use anyway");
        const NUIPoint at{uses.front().box.x + 4.0f, uses.front().box.y + 4.0f};
        list.onMouseEvent(mouse(at, false, false));
        list.onMouseEvent(mouse(at, true, false)); // pressed on the snare's Use anyway...
        list.markRelinked(missing.storedPath);     // ...when the missing row above it finishes relinking
        const auto moved = draw(list).all("Use anyway"); // the rows moved up, and the hat is now second
        check(moved.size() == 2, "the changed rows still offer Use anyway");
        const NUIPoint hat{moved.back().box.x + 4.0f, moved.back().box.y + 4.0f};
        list.onMouseEvent(mouse(hat, false, true)); // released on the hat's Use anyway, the row the press's slot holds
        check(taken.empty(), "a press held while the list changed accepts nothing, and never another row's file");

        // A Use anyway held while a new pick for the same row comes back must not take the new pick.
        const auto held = draw(list).all("Use anyway").front();
        const NUIPoint on{held.box.x + 4.0f, held.box.y + 4.0f};
        list.onMouseEvent(mouse(on, false, false));
        list.onMouseEvent(mouse(on, true, false));
        list.markMismatch(changed.storedPath, "/elsewhere/snare-again.wav");
        draw(list);
        list.onMouseEvent(mouse(on, false, true));
        check(taken.empty() && list.isMismatched(changed.storedPath),
              "a new pick drops a held Use anyway, and the row still offers it for the new pick");

        // Another project opens: this list ends, and nothing from it can act on the new project.
        const uint64_t before = list.generation();
        list.endSession();
        check(list.generation() != before && !list.isMismatched(changed.storedPath) && draw(list).all("Use anyway").empty(),
              "opening another project ends the old list, its picks and any relink still running for it");
    }

    if (g_failures == 0) {
        std::cout << "MissingAssetsChangedTest: all checks passed\n";
        return 0;
    }
    std::cout << "MissingAssetsChangedTest: " << g_failures << " check(s) failed\n";
    return 1;
}

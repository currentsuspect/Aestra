// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// V81-K1 / V81-M1 kit pieces behind the new mixer strip (FD-28): the one shared dB scale, the draggable
// parameter bar (the strip's pan, the inspector's trim and width), the footer's gain and peak, the send list's
// level text, and the fader's overlay mode (cap across the meters, on the same scale as the meters).

#include "InlineDbEntry.h"
#include "MixerDensity.h"
#include "MixerLane.h"
#include "MixerScale.h"
#include "UIMixerFader.h"
#include "UIMixerFooter.h"
#include "UIMixerMeter.h"
#include "UIMixerSendList.h"
#include "UIParamBar.h"

#include <cmath>
#include <iostream>
#include <chrono>
#include <string>
#include <thread>

using namespace AestraUI;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok)
        ++g_failures;
}

NUIMouseEvent mouse(NUIMouseEventType type, float x, float y, NUIMouseButton button, bool pressed, bool released) {
    NUIMouseEvent e;
    e.type = type;
    e.position = {x, y};
    e.button = button;
    e.pressed = pressed;
    e.released = released;
    return e;
}
// Two presses within 400 ms read as a double click; separate gestures wait it out.
void pauseBetweenGestures() { std::this_thread::sleep_for(std::chrono::milliseconds(450)); }
NUIMouseEvent down(float x, float y) { return mouse(NUIMouseEventType::Down, x, y, NUIMouseButton::Left, true, false); }
NUIMouseEvent up(float x, float y) { return mouse(NUIMouseEventType::Up, x, y, NUIMouseButton::Left, false, true); }
NUIMouseEvent move(float x, float y) { return mouse(NUIMouseEventType::Move, x, y, NUIMouseButton::None, false, false); }
NUIKeyEvent key(NUIKeyCode code, char c = 0) {
    NUIKeyEvent e;
    e.keyCode = code;
    e.character = c;
    e.pressed = true;
    return e;
}
// Type into the open field through the fader, as the focused field would be: select all, then the characters.
void typeInto(UIMixerFader& fader, const std::string& text) {
    for (char c : text)
        fader.onKeyEvent(key(NUIKeyCode::Unknown, c));
}
void clearField(UIMixerFader& fader) {
    for (int i = 0; i < 12; ++i)
        fader.onKeyEvent(key(NUIKeyCode::Backspace));
}

} // namespace

int main() {
    std::cout << "[1] the shared dB scale\n";
    {
        check(std::fabs(MixerScale::norm(MixerScale::kFloorDb) - 0.02f) < 1e-4f && MixerScale::norm(MixerScale::kTopDb) == 1.0f,
              "-80 dB is the floor (0.02), +6 dB the top");
        check(MixerScale::norm(-120.0f) == 0.0f && MixerScale::norm(20.0f) == 1.0f, "outside the range clamps");
        bool monotone = true;
        float last = -1.0f;
        for (float db = -80.0f; db <= 6.0f; db += 0.5f) {
            const float n = MixerScale::norm(db);
            monotone = monotone && n > last - 1e-6f;
            last = n;
        }
        check(monotone, "louder is always higher");
        bool roundTrip = true;
        for (float db = -79.0f; db <= 5.5f; db += 0.7f)
            roundTrip = roundTrip && std::fabs(MixerScale::db(MixerScale::norm(db)) - db) < 0.02f;
        check(roundTrip, "norm() and db() are inverses");
        check(MixerScale::norm(0.0f) > MixerScale::norm(-6.0f) + 0.1f, "the 6 dB below 0 take real height (mixing happens there)");
        // Design Spec, Mixer (locked): a console scale, 0 dB at three quarters of the travel.
        check(std::fabs(MixerScale::norm(0.0f) - 0.75f) < 1e-4f, "0 dB sits at three quarters of the travel");
        check(MixerScale::norm(6.0f) - MixerScale::norm(0.0f) > MixerScale::norm(-42.0f) - MixerScale::norm(-48.0f),
              "6 dB around unity is wider than 6 dB near the bottom");
    }

    std::cout << "[1b] peak hold: holds 1.5 s, then falls 20 dB a second\n";
    {
        float hold = -90.0f;
        double timer = 0.0;
        MixerScale::stepPeakHold(hold, timer, -6.0f, 1.0 / 60.0);
        check(hold == -6.0f, "a new peak sets the line at once");
        for (int i = 0; i < 89; ++i) // 89 frames of quiet: 1.483 s
            MixerScale::stepPeakHold(hold, timer, -40.0f, 1.0 / 60.0);
        check(hold == -6.0f, "the line holds for 1.5 s");
        for (int i = 0; i < 31; ++i) // past 1.5 s, then half a second more
            MixerScale::stepPeakHold(hold, timer, -40.0f, 1.0 / 60.0);
        check(hold < -6.0f && std::fabs(hold - (-6.0f - 20.0f * 0.5f)) < 0.5f, "then it falls at 20 dB per second");
        MixerScale::stepPeakHold(hold, timer, -3.0f, 1.0 / 60.0);
        check(hold == -3.0f && timer == 0.0, "a louder peak resets the hold");
        for (int i = 0; i < 600; ++i)
            MixerScale::stepPeakHold(hold, timer, -90.0f, 1.0 / 60.0);
        check(hold >= -90.0f, "it never falls below the signal");
    }

    std::cout << "[2] the parameter bar drags, commits and resets\n";
    {
        UIParamBar bar(UIParamBar::Look::Row);
        bar.setBounds({100, 100, 200, 22});
        bar.setLabel("Trim");
        bar.setRange(-24.0f, 24.0f, 0.0f);
        float live = 99.0f, committed = 99.0f;
        int commits = 0;
        bar.onValueChanged = [&](float v) { live = v; };
        bar.onValueCommitted = [&](float v) { committed = v; ++commits; };
        bar.onMouseEvent(down(200, 111));
        check(bar.isDragging(), "a press starts a drag");
        check(std::fabs(bar.value()) < 1e-4f, "and does not move the value (no jump on click)");
        bar.onMouseEvent(move(230, 111));
        check(bar.value() > 0.0f && std::fabs(live - bar.value()) < 1e-5f, "dragging right raises it, live");
        const float afterRight = bar.value();
        bar.onMouseEvent(move(170, 111));
        check(bar.value() < afterRight, "dragging left lowers it");
        bar.onMouseEvent(up(170, 111));
        check(commits == 1 && std::fabs(committed - bar.value()) < 1e-5f, "release commits once");
        bar.setValue(10.0f);
        check(std::fabs(bar.value() - 10.0f) < 1e-5f, "the model can set it when idle");
        pauseBetweenGestures();
        bar.onMouseEvent(down(200, 111));
        bar.setValue(-5.0f);
        check(std::fabs(bar.value() - 10.0f) < 1e-5f, "but not under the user's finger");
        bar.onMouseEvent(up(200, 111));

        pauseBetweenGestures();
        bar.setValue(7.0f);
        bar.onMouseEvent(down(150, 111));
        bar.onMouseEvent(up(150, 111));
        bar.onMouseEvent(down(150, 111));
        check(std::fabs(bar.value()) < 1e-5f, "a double click resets to the default");
        bar.onMouseEvent(up(150, 111));

        bar.setValue(100.0f);
        check(bar.value() <= 24.0f, "values clamp to the range");
        bar.setValue(std::nanf(""));
        check(std::isfinite(bar.value()), "a NaN from the model is ignored");
    }

    std::cout << "[3] footer: gain on the left, peak on the right\n";
    {
        check(UIMixerFooter::formatDb(-4.5f) == "\xE2\x88\x92" "4.5", "negative gain keeps its minus sign");
        check(UIMixerFooter::formatDb(0.0f) == "0.0" && UIMixerFooter::formatDb(0.01f) == "0.0", "zero reads 0.0");
        check(UIMixerFooter::formatDb(-90.0f) == "\xE2\x88\x92\xE2\x88\x9E", "the floor reads minus infinity");
        UIMixerFooter footer;
        footer.setBounds({0, 0, 88, 23});
        footer.setGainDb(-65.0f);
        check(footer.gainText() == "\xE2\x88\x92" "65.0", "-65 dB is a number: minus infinity is only the scale's floor");
        footer.setGainDb(-85.0f);
        check(footer.gainText() == "\xE2\x88\x92\xE2\x88\x9E", "a fader pulled to its floor reads minus infinity");
        footer.setPeakDb(-1.2f, false);
        check(!footer.clipped() && footer.peakText() == "\xE2\x88\x92" "1.2", "peak text");
        footer.setPeakDb(0.8f, true);
        check(footer.clipped(), "a clip is flagged (it draws as a red block)");
        bool reset = false;
        footer.onResetPeakRequested = [&] { reset = true; };
        footer.onMouseEvent(down(10, 9));
        check(!reset, "a click on the gain side does nothing");
        footer.onMouseEvent(down(60, 9));
        check(reset, "a click on the peak asks for a reset");
    }

    std::cout << "[4] send list level text\n";
    {
        check(UIMixerSendList::formatLevel(0.0f) == "0", "unity reads 0");
        check(UIMixerSendList::formatLevel(-18.2f) == "\xE2\x88\x92" "18", "above 10 dB it drops the decimal");
        check(UIMixerSendList::formatLevel(-6.5f) == "\xE2\x88\x92" "6.5", "below 10 dB it keeps one");
        check(UIMixerSendList::formatLevel(-120.0f) == "\xE2\x88\x92\xE2\x88\x9E", "silence reads minus infinity");
        check(UIMixerSendList::heightForRows(0) == 0.0f, "no sends ask for no height");
        check(UIMixerSendList::heightForRows(9) == UIMixerSendList::heightForRows(UIMixerSendList::kMaxRows), "the list caps its rows");
        UIMixerSendList list;
        list.setBounds({0, 0, 76, UIMixerSendList::heightForRows(2)});
        std::vector<UIMixerSendList::Row> rows(3);
        rows[0].name = "Reverb";
        rows[1].name = "Delay";
        rows[2].name = "Bus";
        list.setRows(rows);
        check(list.rows().size() == 3 && list.visibleRowCapacity() == 2, "three sends in room for two fold the rest");
    }

    std::cout << "[5b] the console fader (Normal and Wide strips): slot in the track, minus infinity only at the bottom\n";
    {
        UIMixerFader fader;
        fader.setRangeDb(-90.0f, 6.0f);
        fader.setDefaultDb(0.0f);
        fader.setBounds({100, 100, MixerLane::kFaderW, 400}); // the 34px cap hangs 17px over each end: track y=117 to y=483
        const float trackTop = 117.0f, trackBottom = 483.0f;
        const float slotX = 100.0f + MixerLane::slotCentre();
        const float y0 = trackBottom - MixerScale::norm(0.0f) * (trackBottom - trackTop);
        fader.setValueDb(-30.0f);
        fader.onMouseEvent(down(slotX, y0));
        check(std::fabs(fader.getValueDb()) < 0.3f, "clicking where the scale puts 0 dB sets 0 dB (" + std::to_string(fader.getValueDb()) + ")");
        fader.onMouseEvent(up(slotX, y0));
        pauseBetweenGestures();
        fader.setValueDb(-30.0f);
        fader.onMouseEvent(down(slotX, trackBottom - 0.015f * (trackBottom - trackTop)));
        check(fader.getValueDb() <= UIMixerFader::FADER_FLOOR_THRESHOLD, "the bottom 2% of the throw is minus infinity");
        fader.onMouseEvent(up(slotX, trackBottom - 0.015f * (trackBottom - trackTop)));
        pauseBetweenGestures();
        fader.onMouseEvent(down(slotX, trackBottom - MixerScale::norm(-60.0f) * (trackBottom - trackTop)));
        check(fader.getValueDb() > UIMixerFader::FADER_FLOOR_THRESHOLD && std::fabs(fader.getValueDb() + 60.0f) < 0.5f,
              "-60 dB is a number now, not minus infinity (" + std::to_string(fader.getValueDb()) + ")");
        fader.onMouseEvent(up(slotX, trackBottom - MixerScale::norm(-60.0f) * (trackBottom - trackTop)));
        check(UIMixerFader::FADER_FLOOR_THRESHOLD == MixerScale::kFloorDb, "the threshold is the scale's floor");
    }

    std::cout << "[5] the overlay fader shares the meters' scale\n";
    {
        UIMixerFader fader;
        fader.setRangeDb(-90.0f, 6.0f);
        fader.setDefaultDb(0.0f);
        fader.setOverlay(true, 26.0f);
        fader.setBounds({100, 100, 20, 400}); // the 26px cap hangs 13px over each end: track y=113 to y=487
        fader.setValueDb(0.0f);
        float seen = 99.0f;
        fader.onValueChanged = [&](float db) { seen = db; };
        // A click at the height 0 dB occupies on the shared scale lands on 0 dB.
        const float trackTop = 113.0f, trackBottom = 487.0f;
        const float y0 = trackBottom - MixerScale::norm(0.0f) * (trackBottom - trackTop);
        fader.setValueDb(-30.0f);
        fader.onMouseEvent(down(110, y0));
        check(std::fabs(fader.getValueDb()) < 0.3f, "clicking where the scale puts 0 dB sets 0 dB (" + std::to_string(fader.getValueDb()) + ")");
        fader.onMouseEvent(up(110, y0));
        pauseBetweenGestures();
        const float yMinus12 = trackBottom - MixerScale::norm(-12.0f) * (trackBottom - trackTop);
        fader.onMouseEvent(down(110, yMinus12));
        check(std::fabs(fader.getValueDb() - (-12.0f)) < 0.3f, "and -12 dB lands on -12 dB");
        fader.onMouseEvent(up(110, yMinus12));
        pauseBetweenGestures();
        fader.onMouseEvent(down(110, trackBottom + 8.0f));
        check(fader.getValueDb() <= -60.0f, "the very bottom is minus infinity (the fader range floor)");
        fader.onMouseEvent(up(110, trackBottom + 8.0f));
        (void)seen;
    }

    std::cout << "[7] the cap rides its slot (owner report: the fader leans left of the strip it glides on)\n";
    {
        UIMixerFader fader;
        fader.setRangeDb(-90.0f, 6.0f);
        fader.setBounds({100, 100, MixerLane::kFaderW, 400});
        const float slotCentreX = 100.0f + MixerLane::slotCentre();
        for (float db : {-90.0f, -12.0f, 0.0f, 6.0f}) {
            fader.setValueDb(db);
            const NUIRect cap = fader.capRect();
            check(std::fabs((cap.x + cap.width * 0.5f) - slotCentreX) < 0.01f,
                  "at " + std::to_string(static_cast<int>(db)) + " dB the cap is centred on the slot (cap centre " +
                      std::to_string(cap.x + cap.width * 0.5f) + ", slot " + std::to_string(slotCentreX) + ")");
        }
        // The track spans the lane's 38 px after the 21 px scale column; the cap sits inside it, not over the labels.
        const NUIRect cap = fader.capRect();
        check(cap.x >= 100.0f + MixerLane::kLabelW + MixerLane::kGap &&
                  cap.right() <= 100.0f + MixerLane::kFaderW,
              "the cap stays inside the track, clear of the scale labels");
        // What you see is what you grab: a press on the drawn cap's centre does not jump the value.
        fader.setValueDb(-12.0f);
        const NUIPoint c{cap.x + cap.width * 0.5f, fader.capRect().y + fader.capRect().height * 0.5f};
        fader.onMouseEvent(down(c.x, c.y));
        check(std::fabs(fader.getValueDb() + 12.0f) < 0.01f, "pressing the drawn cap grabs it without a jump");
        fader.onMouseEvent(up(c.x, c.y));
        pauseBetweenGestures();
    }

    std::cout << "[8] a playing channel keeps its level readout without a hover\n";
    {
        check(UIMixerMeter::showsLevelReadout(false, false, -12.0f), "signal at -12 dBFS: the readout shows");
        check(UIMixerMeter::showsLevelReadout(false, false, -60.0f), "a quiet tail at -60 dBFS still shows");
        check(!UIMixerMeter::showsLevelReadout(false, false, -90.0f), "silence: the readout steps back");
        check(UIMixerMeter::showsLevelReadout(true, false, -90.0f), "hovering a silent channel shows it");
        check(UIMixerMeter::showsLevelReadout(false, true, -90.0f), "a latched clip shows it");
    }

    std::cout << "[9] type a gain: double-click the footer pill, Enter, Escape, clamping, one change per commit\n";
    {
        check(UIMixerFooter::formatDb(-6.5f) == "\xE2\x88\x92" "6.5", "the pill prints a real minus sign");
        bool ok = false;
        check(InlineDbEntry::parse("\xE2\x88\x92" "6.5", ok).value_or(0.0f) == -6.5f && ok, "and it reads back");
        check(InlineDbEntry::parse("-3 dB", ok).value_or(0.0f) == -3.0f && ok, "a trailing dB is fine");
        check(!InlineDbEntry::parse("   ", ok).has_value() && ok, "empty means silence");
        InlineDbEntry::parse("abc", ok);
        check(!ok, "garbage is refused");
        InlineDbEntry::parse("nan", ok);
        check(!ok, "nan is refused");
        InlineDbEntry::parse("-6x", ok);
        check(!ok, "trailing junk is refused");

        UIMixerFader fader;
        fader.setRangeDb(-90.0f, 6.0f);
        fader.setBounds({100, 100, MixerLane::kFaderW, 400});
        UIMixerFooter footer;
        footer.setBounds({100, 520, 76, 23});
        int changes = 0;
        float last = 99.0f;
        fader.onValueChanged = [&](float db) { ++changes; last = db; };
        // The strip's wiring (UIMixerStrip): the pill asks, the fader's entry opens over it, the pill steps aside.
        footer.onGainEditRequested = [&](const NUIRect& field) {
            fader.beginEditAt(field);
            footer.setGainEditing(fader.isEditing());
        };
        bool closed = false;
        fader.onEditClosed = [&] { closed = true; footer.setGainEditing(false); };
        fader.setValueDb(-10.0f);
        changes = 0;

        footer.onMouseEvent(down(110, 530));
        check(!fader.isEditing(), "one click on the gain does not open the field");
        footer.onMouseEvent(down(110, 530));
        check(fader.isEditing(), "a double-click on the gain opens the field");
        const NUIRect pill = footer.gainPillRect();
        check(pill.x == 100.0f && pill.width >= 58.0f, "the field covers the gain pill");

        fader.onKeyEvent(key(NUIKeyCode::Escape));
        check(!fader.isEditing() && closed && changes == 0 && fader.getValueDb() == -10.0f,
              "Escape closes it and changes nothing");
        pauseBetweenGestures();

        const auto entry = [&](const std::string& text) {
            closed = false;
            footer.onMouseEvent(down(110, 530));
            footer.onMouseEvent(down(110, 530));
            clearField(fader);
            typeInto(fader, text);
            fader.onKeyEvent(key(NUIKeyCode::Enter));
            pauseBetweenGestures();
        };
        entry("-6.5");
        check(!fader.isEditing() && fader.getValueDb() == -6.5f && changes == 1 && last == -6.5f,
              "Enter commits -6.5 as one change (one undo step)");
        entry("20");
        check(fader.getValueDb() == 6.0f && changes == 2, "20 is clamped to the fader's +6 dB top");
        entry("-200");
        check(fader.getValueDb() == -90.0f && changes == 3, "-200 is clamped to the floor");
        entry("-3");
        entry("");
        check(fader.getValueDb() == -90.0f, "an empty field means silence");
        entry("..");
        check(fader.getValueDb() == -90.0f && !fader.isEditing(), "an unreadable entry leaves the gain alone");

        footer.onMouseEvent(down(110, 530));
        footer.onMouseEvent(down(110, 530));
        clearField(fader);
        typeInto(fader, "-4");
        fader.dismissEditAt({pill.x + 4.0f, pill.y + pill.height * 0.5f});
        check(fader.isEditing(), "a press inside the field is not a press elsewhere");
        fader.dismissEditAt({600.0f, 50.0f});
        check(!fader.isEditing() && fader.getValueDb() == -4.0f, "a press elsewhere commits what was typed");
        pauseBetweenGestures();

        bool reset = false;
        footer.onResetPeakRequested = [&] { reset = true; };
        footer.onMouseEvent(down(170, 530));
        footer.onMouseEvent(down(170, 530));
        check(reset && !fader.isEditing(), "the peak side still resets the peak and never opens the field");
    }

    std::cout << "[6] density widths and the saved name\n";
    {
        check(mixerStripWidth(MixerDensity::Wide) == 136.0f && mixerStripWidth(MixerDensity::Normal) == 96.0f &&
                  mixerStripWidth(MixerDensity::Narrow) == 44.0f,
              "Wide 120, Normal 84, Narrow 44 px");
        bool roundTrip = true;
        for (const auto d : {MixerDensity::Wide, MixerDensity::Normal, MixerDensity::Narrow})
            roundTrip = roundTrip && mixerDensityFromName(mixerDensityName(d)) == d;
        check(roundTrip, "each density survives being saved and read back");
        check(mixerDensityFromName("") == MixerDensity::Normal && mixerDensityFromName("huge") == MixerDensity::Normal &&
                  mixerDensityFromName(nullptr) == MixerDensity::Normal,
              "a missing or damaged preference means Normal");
    }

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}

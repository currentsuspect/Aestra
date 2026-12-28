// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "KeyboardNoteInput.h"
#include "MusicalTypingController.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {
struct MidiEvent {
    uint64_t unitId;
    uint8_t status;
    uint8_t note;
    uint8_t velocity;
};

[[noreturn]] void fail(const char* message) {
    std::cerr << "[FAIL] " << message << '\n';
    std::exit(1);
}

void require(bool condition, const char* message) {
    if (!condition) {
        fail(message);
    }
}

AestraUI::NUIKeyEvent press(AestraUI::NUIKeyCode key, AestraUI::NUIModifiers modifiers = AestraUI::NUIModifiers::None) {
    AestraUI::NUIKeyEvent event;
    event.keyCode = key;
    event.modifiers = modifiers;
    event.pressed = true;
    return event;
}

AestraUI::NUIKeyEvent shifted(AestraUI::NUIKeyCode key) {
    auto event = press(key);
    event.modifiers = AestraUI::NUIModifiers::Shift;
    return event;
}

AestraUI::NUIKeyEvent release(AestraUI::NUIKeyCode key) {
    AestraUI::NUIKeyEvent event;
    event.keyCode = key;
    event.released = true;
    return event;
}
} // namespace

int main() {
    std::vector<MidiEvent> events;
    Aestra::MusicalTypingController typing([&](uint64_t unitId, uint8_t status, uint8_t note, uint8_t velocity) {
        events.push_back({unitId, status, note, velocity});
        return true;
    });
    typing.setTargetUnit(7);

    require(typing.handleKeyEvent(press(AestraUI::NUIKeyCode::Z)), "Z press should be handled");
    require(events.size() == 1 && events[0].unitId == 7 && events[0].status == 0x90 && events[0].note == 60,
            "Z should emit middle-C note-on for selected unit");

    typing.handleKeyEvent(press(AestraUI::NUIKeyCode::Z));
    require(events.size() == 1, "held key must suppress repeated note-ons without relying on repeat flag");
    typing.handleKeyEvent(release(AestraUI::NUIKeyCode::Z));
    require(events.size() == 2 && events[1].status == 0x80 && events[1].note == 60,
            "Z release should emit matching note-off");

    typing.handleKeyEvent(press(AestraUI::NUIKeyCode::Q));
    require(events.back().note == 72, "Q should begin the upper keyboard row one octave above Z");
    typing.setTargetUnit(9);
    require(events.back().unitId == 7 && events.back().status == 0x80 && events.back().note == 72,
            "target changes must release held notes on their original unit");

    // Owner, 22 Dec 2026: the plain arrows belong to lists, clips and the browser; typing used to take them and move C3.
    for (const auto arrow : {AestraUI::NUIKeyCode::Up, AestraUI::NUIKeyCode::Down}) {
        require(!typing.handleKeyEvent(press(arrow)), "a plain arrow is left for the list or clip under it");
        require(!typing.handleKeyEvent(release(arrow)), "and so is its release");
        require(typing.displayOctave() == 3, "a plain arrow leaves the root alone");
    }
    require(typing.handleKeyEvent(shifted(AestraUI::NUIKeyCode::Up)), "Shift+Up belongs to the typing keyboard");
    require(typing.displayOctave() == 4, "Shift+Up should shift the base octave by one");
    typing.handleKeyEvent(press(AestraUI::NUIKeyCode::M));
    require(events.back().unitId == 9 && events.back().note == 83, "M should follow selected unit and shifted octave");
    typing.releaseAllNotes();
    require(typing.heldNoteCount() == 0 && events.back().status == 0x80,
            "focus-loss panic should release every held key");

    const size_t beforeShortcut = events.size();
    require(!typing.handleKeyEvent(press(AestraUI::NUIKeyCode::Z, AestraUI::NUIModifiers::Ctrl)),
            "modified application shortcut must not be claimed");
    require(events.size() == beforeShortcut, "modified shortcut must not emit MIDI");

    typing.handleKeyEvent(press(AestraUI::NUIKeyCode::Z));
    const size_t beforeDisable = events.size();
    typing.handleKeyEvent(press(AestraUI::NUIKeyCode::CapsLock));
    require(!typing.isEnabled(), "Caps Lock should disable musical typing");
    require(events.size() == beforeDisable + 1 && events.back().status == 0x80 && typing.heldNoteCount() == 0,
            "disabling musical typing must send all-notes-off for held computer keys");
    require(!typing.handleKeyEvent(press(AestraUI::NUIKeyCode::Z)), "disabled mode should not claim note keys");
    typing.handleKeyEvent(press(AestraUI::NUIKeyCode::CapsLock));
    require(typing.isEnabled(), "Caps Lock should re-enable musical typing");

    for (int i = 0; i < 20; ++i) {
        typing.handleKeyEvent(shifted(AestraUI::NUIKeyCode::Up));
        typing.handleKeyEvent(release(AestraUI::NUIKeyCode::Up));
    }
    require(typing.baseMidiNote() == 96, "octave shift must clamp below MIDI 127 for upper row");

    for (int i = 0; i < 20; ++i) {
        typing.handleKeyEvent(shifted(AestraUI::NUIKeyCode::Down));
        typing.handleKeyEvent(release(AestraUI::NUIKeyCode::Down));
    }
    require(typing.baseMidiNote() == 0, "octave shift must clamp at MIDI 0 for the lower row");
    typing.handleKeyEvent(press(AestraUI::NUIKeyCode::Z));
    require(events.back().status == 0x90 && events.back().note == 0, "lowest octave must still play valid notes");
    typing.handleKeyEvent(release(AestraUI::NUIKeyCode::Z));

    // Owner, 26 Dec 2026: a key stayed on until Stop. With Caps Lock typing on and the piano roll open, the roll's keyboard
    // plays the note, and this one, asked first about releases, took the key-up and did nothing with it.
    std::vector<MidiEvent> rollEvents;
    Aestra::KeyboardNoteInput roll;
    roll.setTagProvider([] { return uint64_t{5}; });
    roll.setSink([&](uint8_t note, uint8_t velocity, bool on, uint64_t tag) {
        rollEvents.push_back({tag, on ? uint8_t{0x90} : uint8_t{0x80}, note, velocity});
    });
    const auto keyUp = [&](const AestraUI::NUIKeyEvent& e) { return typing.handleKeyEvent(e) || roll.handleKeyEvent(e); };
    require(typing.isEnabled() && roll.handleKeyEvent(press(AestraUI::NUIKeyCode::W)), "the roll's keyboard plays W, a key both keyboards know");
    require(keyUp(release(AestraUI::NUIKeyCode::W)) && rollEvents.size() == 2 && rollEvents.back().status == 0x80,
            "and hears it come up while Caps Lock typing is on");

    // Ctrl pressed before the note's key came up (reaching for a shortcut): the note still ends, on both keyboards.
    auto releaseWithCtrl = release(AestraUI::NUIKeyCode::S);
    releaseWithCtrl.modifiers = AestraUI::NUIModifiers::Ctrl;
    typing.handleKeyEvent(press(AestraUI::NUIKeyCode::S));
    require(typing.handleKeyEvent(releaseWithCtrl) && typing.heldNoteCount() == 0 && events.back().status == 0x80,
            "a release with Ctrl held ends the note");
    roll.handleKeyEvent(press(AestraUI::NUIKeyCode::S));
    require(roll.handleKeyEvent(releaseWithCtrl) && roll.activeNoteCount() == 0 && rollEvents.back().status == 0x80,
            "in the piano roll too");

    std::cout << "[PASS] MusicalTypingControllerTest\n";
    return 0;
}

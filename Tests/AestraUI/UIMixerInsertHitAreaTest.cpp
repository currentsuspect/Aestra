// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The insert list answers only where it draws something (owner, 13 Dec 2026): "+ insert" itself, or the insert rows.
// Every strip reserves three insert rows, so the list is much bigger than what it shows; a click on that empty
// space meant to select the strip used to open "add an insert".

#include "UIMixerInsertList.h"

#include <iostream>
#include <string>

using namespace AestraUI;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::cout << "[FAIL] " << what << '\n';
        ++failures;
    }
}

bool clicks(UIMixerInsertList& list, float x, float y) {
    int fired = 0;
    list.onClicked = [&]() { ++fired; };
    NUIMouseEvent e;
    e.position = {x, y};
    e.button = NUIMouseButton::Left;
    e.type = NUIMouseEventType::Down;
    e.pressed = true;
    const bool took = list.onMouseEvent(e);
    e.type = NUIMouseEventType::Up;
    e.pressed = false;
    e.released = true;
    list.onMouseEvent(e);
    return took && fired == 1;
}
} // namespace

int main() {
    // A Normal strip's list: 76 px wide, three reserved rows (66 px).
    UIMixerInsertList empty;
    empty.setBounds({0.0f, 0.0f, 76.0f, 66.0f});
    check(clicks(empty, 38.0f, 10.0f), "a click on \"+ insert\" adds an insert");
    check(!clicks(empty, 3.0f, 10.0f), "a click beside \"+ insert\", at the row's edge, does nothing");
    check(!clicks(empty, 38.0f, 40.0f), "a click on the empty reserved rows under it does nothing");

    UIMixerInsertList one;
    one.setBounds({0.0f, 0.0f, 76.0f, 66.0f});
    one.setRows({UIMixerInsertList::Row{"Aestra EQ", false}});
    {
        int slot = -1;
        one.onRowClicked = [&](int s) { slot = s; };
        NUIMouseEvent e;
        e.position = {5.0f, 10.0f};
        e.button = NUIMouseButton::Left;
        e.type = NUIMouseEventType::Down;
        e.pressed = true;
        one.onMouseEvent(e);
        e.type = NUIMouseEventType::Up;
        e.pressed = false;
        e.released = true;
        one.onMouseEvent(e);
        check(slot == 0, "a click anywhere on a real insert row opens it");
        one.onRowClicked = nullptr;
    }
    check(clicks(one, 38.0f, 22.0f + 10.0f), "the next free row says \"+ insert\" and a click on it adds one");
    check(!clicks(one, 3.0f, 22.0f + 10.0f), "beside those words, in the same row, does nothing");
    check(!clicks(one, 38.0f, 44.0f + 10.0f), "the row under that, still empty, does nothing");

    UIMixerInsertList full;
    full.setBounds({0.0f, 0.0f, 76.0f, 66.0f});
    full.setRows({{"EQ", false}, {"Press", false}, {"Sat", false}});
    check(full.addRect().isEmpty(), "a full chain has no \"+ insert\" row");

    // A click on an insert's name opens THAT insert; only "+ insert" adds (owner, 13 Dec 2026).
    UIMixerInsertList two;
    two.setBounds({0.0f, 0.0f, 76.0f, 66.0f});
    two.setRows({{"EQ", false, 0}, {"Sat", false, 3}}); // slots 1 and 2 are empty in the chain
    int opened = -1, added = 0;
    two.onRowClicked = [&](int slot) { opened = slot; };
    auto press = [&](float x, float y) {
        NUIMouseEvent e;
        e.position = {x, y};
        e.button = NUIMouseButton::Left;
        e.type = NUIMouseEventType::Down;
        e.pressed = true;
        two.onMouseEvent(e);
        e.type = NUIMouseEventType::Up;
        e.pressed = false;
        e.released = true;
        two.onMouseEvent(e);
    };
    two.onClicked = [&]() { ++added; };
    press(20.0f, 22.0f + 10.0f);
    check(opened == 3 && added == 0, "the second name opens its own slot (3), not the add picker");
    opened = -1;
    press(38.0f, 44.0f + 10.0f);
    check(opened == -1 && added == 1, "\"+ insert\" under them adds");

    // The same insert moved to another slot (dragged in the inspector) opens its new slot (CodeRabbit, #1570).
    two.setRows({{"EQ", false, 1}, {"Sat", false, 3}});
    opened = -1;
    press(20.0f, 10.0f);
    check(opened == 1, "after a move to slot 1, a click opens slot 1, not the old slot 0");

    if (failures == 0) std::cout << "Insert hit-area tests passed\n";
    return failures == 0 ? 0 : 1;
}

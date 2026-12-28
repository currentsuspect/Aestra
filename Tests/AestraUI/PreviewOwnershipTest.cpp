// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// PreviewOwnershipTest — one preview owner at a time (browser preview, clip editor, Audition, Sample Editor,
// a Versions bounce).
//
// Browser preview and the clip editor's "Play clip" share the single PreviewEngine voice, but neither knew when
// the other took it: starting the clip left the browser's playhead running on the clip's audio, and starting a
// browser preview left the clip editor's playhead running on the browser file ("both playheads run"). The fix is a
// UI-thread coordinator: claiming calls ONLY the previous owner's stop callback (which resets that owner's UI
// state, never the engine voice the new owner is about to start), claiming the current owner again is free, and a
// non-owner cannot release what it does not own.

#include "PreviewOwnership.h"

#include <iostream>
#include <string>
#include <vector>

namespace {
int g_failures = 0;

void check(bool condition, const std::string& label) {
    if (!condition) {
        std::cerr << "FAIL: " << label << "\n";
        ++g_failures;
    }
}

const char* name(PreviewOwner owner) {
    switch (owner) {
    case PreviewOwner::None:
        return "None";
    case PreviewOwner::BrowserPreview:
        return "BrowserPreview";
    case PreviewOwner::ClipEditor:
        return "ClipEditor";
    case PreviewOwner::Audition:
        return "Audition";
    case PreviewOwner::SampleEditor:
        return "SampleEditor";
    case PreviewOwner::Versions:
        return "Versions";
    }
    return "?";
}
} // namespace

int main() {
    PreviewOwnership ownership;
    std::vector<std::string> stopped;
    for (const auto owner :
         {PreviewOwner::BrowserPreview, PreviewOwner::ClipEditor, PreviewOwner::Audition, PreviewOwner::SampleEditor,
          PreviewOwner::Versions}) {
        ownership.setStopCallback(owner, [&stopped, owner]() { stopped.push_back(name(owner)); });
    }

    check(ownership.current() == PreviewOwner::None, "starts with no owner");

    // First claim: nobody to stop, previous owner is None.
    check(ownership.claim(PreviewOwner::BrowserPreview) == PreviewOwner::None, "first claim returns None");
    check(ownership.current() == PreviewOwner::BrowserPreview, "browser owns after its claim");
    check(stopped.empty(), "first claim stops nobody");

    // Re-claiming the same owner (e.g. browser seek restarting its own file) calls nothing.
    check(ownership.claim(PreviewOwner::BrowserPreview) == PreviewOwner::BrowserPreview,
          "re-claim returns the same owner");
    check(stopped.empty(), "re-claiming the current owner calls no stop callback");

    // The bug itself: clip editor takes the engine. Only the browser callback fires, exactly once.
    check(ownership.claim(PreviewOwner::ClipEditor) == PreviewOwner::BrowserPreview,
          "clip claim returns the browser as previous owner");
    check(ownership.current() == PreviewOwner::ClipEditor, "clip editor owns after its claim");
    check(stopped == std::vector<std::string>{"BrowserPreview"},
          "clip claim stops only the browser, once (its UI resets; the new voice then replaces the old)");

    // Release by a non-owner is ignored: the clip editor keeps ownership.
    ownership.release(PreviewOwner::BrowserPreview);
    check(ownership.current() == PreviewOwner::ClipEditor, "release by a non-owner is ignored");

    // And the other direction: browser takes back from the clip editor, only the clip callback fires.
    check(ownership.claim(PreviewOwner::BrowserPreview) == PreviewOwner::ClipEditor,
          "browser claim returns the clip editor as previous owner");
    check(stopped == std::vector<std::string>{"BrowserPreview", "ClipEditor"},
          "browser claim stops only the clip editor");

    // Audition takes over from the browser; its own callback is not fired by its own claim.
    check(ownership.claim(PreviewOwner::Audition) == PreviewOwner::BrowserPreview, "audition claim returns browser");
    check(stopped.back() == "BrowserPreview" && stopped.size() == 3, "audition claim stopped the browser");

    // The Sample Editor preview stops whatever came before it, and is itself stopped by the next claim.
    check(ownership.claim(PreviewOwner::SampleEditor) == PreviewOwner::Audition, "sample claim returns audition");
    check(stopped.back() == "Audition", "sample claim stops audition (it pauses)");
    check(ownership.claim(PreviewOwner::ClipEditor) == PreviewOwner::SampleEditor, "clip claim returns sample editor");
    check(stopped.back() == "SampleEditor", "clip claim stops the sample editor preview");

    // A clean stop by the owner releases without firing any callback.
    const size_t stopsBeforeRelease = stopped.size();
    ownership.release(PreviewOwner::ClipEditor);
    check(ownership.current() == PreviewOwner::None, "owner release clears ownership");
    check(stopped.size() == stopsBeforeRelease, "release fires no stop callback");

    // Double release / release with no owner: harmless, still None.
    ownership.release(PreviewOwner::ClipEditor);
    check(ownership.current() == PreviewOwner::None, "releasing when nobody owns is a no-op");

    // A Versions bounce takes the shared voice like any other owner: the browser resets its UI when the bounce
    // starts, and the bounce's own reset runs when the browser takes the voice back (it used to play through the
    // Audition engine, which is only heard in the Audition view, so the Versions play button made no sound).
    ownership.claim(PreviewOwner::BrowserPreview);
    const size_t stopsBeforeVersions = stopped.size();
    check(ownership.claim(PreviewOwner::Versions) == PreviewOwner::BrowserPreview, "versions claim returns browser");
    check(stopped.size() == stopsBeforeVersions + 1 && stopped.back() == "BrowserPreview",
          "versions claim stops only the browser");
    ownership.release(PreviewOwner::BrowserPreview);
    check(ownership.current() == PreviewOwner::Versions, "a late browser release leaves the bounce playing");
    check(ownership.claim(PreviewOwner::BrowserPreview) == PreviewOwner::Versions, "browser claim returns versions");
    check(stopped.back() == "Versions", "browser claim resets the Versions bounce state");
    ownership.release(PreviewOwner::BrowserPreview);

    // An owner with no registered callback can still claim and be claimed from.
    PreviewOwnership bare;
    check(bare.claim(PreviewOwner::BrowserPreview) == PreviewOwner::None, "bare: first claim");
    check(bare.claim(PreviewOwner::Audition) == PreviewOwner::BrowserPreview,
          "bare: claiming over an owner without a callback still hands over");
    check(bare.current() == PreviewOwner::Audition, "bare: audition owns");

    if (g_failures > 0) {
        std::cerr << "PreviewOwnershipTest: " << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "PreviewOwnershipTest: all checks passed\n";
    return 0;
}

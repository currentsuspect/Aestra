// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PluginStoppedNoticeTest — what the app says when plugins crash: which one, what it means for the sound, and one button.
#include "PluginStoppedNotice.h"

#include <iostream>

namespace {
int g_failures = 0;
void expect(const Aestra::PluginStoppedNotice::Notice& got, const std::string& text, const std::string& button) {
    if (got.text == text && got.button == button) return;
    std::cerr << "FAIL: \"" << got.text << "\" [" << got.button << "], expected \"" << text << "\" [" << button << "]\n";
    ++g_failures;
}
} // namespace

int main() {
    using Aestra::PluginStoppedNotice::notice;
    expect(notice({{"Surge XT Effects", "Vox"}}), "Surge XT Effects stopped working. Vox plays on without it.", "Restart");
    expect(notice({{"Vital", ""}}), "Vital stopped working. It is silent until you restart it.", "Restart");
    expect(notice({{"Vital", ""}, {"OTT", "Vox"}}), "Vital and OTT stopped working.", "Restart both");
    expect(notice({{"OTT", "Bass"}, {"OTT", "Vox"}}), "2 plugins stopped working.", "Restart both");
    expect(notice({{"Vital", ""}, {"OTT", "Vox"}, {"OTT", "Bass"}}), "3 plugins stopped working.", "Restart all");
    if (g_failures == 0) std::cout << "PluginStoppedNoticeTest: all checks passed\n";
    return g_failures ? 1 : 0;
}

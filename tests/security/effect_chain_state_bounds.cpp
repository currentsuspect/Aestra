// © 2026 Aestra Studios — All Rights Reserved.
// EffectChain::loadState reads a length-prefixed slot record from untrusted
// project state. A payload that ends right after a slot's dry/wet value must be
// rejected before the plugin-state length is read, never read past its end.

#include "EffectChain.h"
#include "PluginManager.h"

#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {

std::vector<uint8_t> slotEndingAfterDryWet(uint8_t version, uint8_t slots, bool hasInstanceId) {
    std::vector<uint8_t> s;
    s.push_back('N');
    s.push_back('E');
    s.push_back('C');
    s.push_back(version);
    s.push_back(slots);
    // slot 0: occupied, plugin id "test", bypass true, dry/wet 0.5
    s.push_back(1);
    if (hasInstanceId) {
        const uint64_t id = 7;
        const auto* p = reinterpret_cast<const uint8_t*>(&id);
        s.insert(s.end(), p, p + sizeof(id));
    }
    const uint32_t idLen = 4;
    const auto* idp = reinterpret_cast<const uint8_t*>(&idLen);
    s.insert(s.end(), idp, idp + sizeof(idLen));
    s.insert(s.end(), {'t', 'e', 's', 't'});
    s.push_back(1); // bypassed
    const float dryWet = 0.5f;
    const auto* f = reinterpret_cast<const uint8_t*>(&dryWet);
    s.insert(s.end(), f, f + sizeof(dryWet));
    // deliberately no 4-byte stateLen: the payload ends here
    return s;
}

std::vector<uint8_t> emptySlots(uint8_t version, uint8_t slots) {
    std::vector<uint8_t> s{'N', 'E', 'C', version, slots};
    for (uint8_t i = 0; i < slots; ++i) s.push_back(0);
    return s;
}

bool expectRejected(const std::vector<uint8_t>& state, const char* label) {
    EffectChain chain;
    auto& manager = PluginManager::getInstance();
    if (chain.loadState(state, manager, nullptr)) {
        std::cerr << "  [FAIL] " << label << " was accepted\n";
        return false;
    }
    std::cout << "  [PASS] " << label << " rejected\n";
    return true;
}

} // namespace

int main() {
    std::cout << "=== EffectChain state bounds ===\n";
    bool ok = true;

    ok &= expectRejected(slotEndingAfterDryWet(1, 10, false), "v1 slot truncated after dry/wet");
    ok &= expectRejected(slotEndingAfterDryWet(2, 10, true), "v2 slot truncated after dry/wet");
    ok &= expectRejected(slotEndingAfterDryWet(3, 10, true), "v3 slot truncated after dry/wet");

    // Positive control: a well-formed all-empty chain still loads.
    {
        EffectChain chain;
        if (!chain.loadState(emptySlots(1, 10), PluginManager::getInstance(), nullptr)) {
            std::cerr << "  [FAIL] valid empty chain rejected\n";
            ok = false;
        } else {
            std::cout << "  [PASS] valid empty chain loads\n";
        }
    }

    if (!ok) {
        std::cerr << "FAILED\n";
        return 1;
    }
    std::cout << "PASSED\n";
    return 0;
}

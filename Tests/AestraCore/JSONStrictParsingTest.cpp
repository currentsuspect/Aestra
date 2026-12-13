// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "AestraJSON.h"

#include <iostream>
#include <string>
#include <utility>
#include <vector>

int main() {
    using Aestra::JSON;
    int failures = 0;

    const std::vector<std::string> validDocuments = {
        "null",
        "{\"autoSave\": {\"intervalSeconds\": 120}} \n",
        "[1, true, null, {\"x\": \"escaped \\\" quote\"}]",
        "{\"unicodeEscape\": \"\\u1A2b\"}",
    };
    for (const auto& input : validDocuments) {
        bool consumedAll = false;
        (void)JSON::parseStrict(input, consumedAll);
        if (!consumedAll) {
            std::cerr << "[FAIL] valid JSON rejected: " << input << '\n';
            ++failures;
        }
    }

    const std::vector<std::string> invalidDocuments = {
        "",
        "not-json",
        "{",
        "{\"autoSave\": {\"intervalSeconds\": 120}",
        "[1, 2",
        "\"unterminated",
        "[1,]",
        "{\"key\" 1}",
        "01",
        "\fnull",
        "\"bad \\x escape\"",
    };
    for (const auto& input : invalidDocuments) {
        bool consumedAll = true;
        (void)JSON::parseStrict(input, consumedAll);
        if (consumedAll) {
            std::cerr << "[FAIL] invalid JSON accepted: " << input << '\n';
            ++failures;
        }
    }

    bool consumedAll = true;
    (void)JSON::parseStrict("{\"value\": 1} trailing-corruption", consumedAll);
    if (consumedAll) {
        std::cerr << "[FAIL] valid prefix with trailing corruption accepted\n";
        ++failures;
    }

    if (failures == 0) {
        std::cout << "All JSON strict parsing checks passed.\n";
        return 0;
    }
    std::cerr << failures << " JSON strict parsing check(s) failed.\n";
    return 1;
}

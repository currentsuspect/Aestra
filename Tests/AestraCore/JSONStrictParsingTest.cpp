// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "AestraJSON.h"

#include <cmath>
#include <iostream>
#include <limits>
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


    // A project the app can save is a project the app must be able to read back (CR review, 14 Dec 2026). Every
    // C0 control character has to leave through an escape: parseStrictString rejects a raw byte below 0x20, so a
    // path carrying a form feed (POSIX allows one) used to be written raw and then failed the whole project on
    // load. Round-trip the full C0 range through toString -> parseStrict, not just the friendly characters.
    {
        std::string harsh;
        for (char c = 1; c < 0x20; ++c) harsh += c;
        harsh += "/Music/Session\x0B 1.wav";  // a source path with a vertical tab in its name
        JSON document = JSON::object();
        JSON sources = JSON::array();
        JSON entry = JSON::object();
        entry.set("path", JSON(harsh));
        sources.push(entry);
        document.set("sources", sources);

        const std::string serialized = document.toString();
        bool roundTrip = false;
        const JSON reloaded = JSON::parseStrict(serialized, roundTrip);
        const std::string back = reloaded["sources"][size_t{0}]["path"].asString();
        if (!roundTrip) {
            std::cerr << "[FAIL] a document holding control characters no longer parses strictly\n";
            ++failures;
        } else if (back != harsh) {
            std::cerr << "[FAIL] control characters did not survive the round trip (" << back.size() << " vs "
                      << harsh.size() << " bytes)\n";
            ++failures;
        }
        for (const char c : serialized) {
            if (static_cast<unsigned char>(c) < 0x20 && c != '\n') {
                std::cerr << "[FAIL] toString wrote a raw control character into the document\n";
                ++failures;
                break;
            }
        }
    }

    // Out-of-range literals (CR review, 14 Dec 2026): "1e1000" is valid JSON syntax and invalid as a double.
    // Reading it as 0.0 made it indistinguishable from a real zero, so a consumer that validates finiteness
    // accepted it and clamped. It has to arrive non-finite, with its sign.
    {
        const std::pair<const char*, double> overflows[] = {
            {"{\"v\": 1e1000}", std::numeric_limits<double>::infinity()},
            {"{\"v\": -1e1000}", -std::numeric_limits<double>::infinity()},
            {"{\"v\": 1e309}", std::numeric_limits<double>::infinity()},
        };
        for (const auto& [text, expected] : overflows) {
            bool all = false;
            const JSON parsed = JSON::parseStrict(text, all);
            const double value = parsed["v"].asNumber();
            if (!all) {
                std::cerr << "[FAIL] an out-of-range literal is not a syntax error: " << text << '\n';
                ++failures;
            } else if (std::isfinite(value) || value != expected) {
                std::cerr << "[FAIL] " << text << " read as a finite or unsigned number\n";
                ++failures;
            }
        }
        bool finiteConsumed = false;
        const JSON inside = JSON::parseStrict("{\"v\": 1e308}", finiteConsumed);  // still in range
        if (!std::isfinite(inside["v"].asNumber())) {
            std::cerr << "[FAIL] an in-range literal was reported out of range\n";
            ++failures;
        }

        // The checked integer reads must never convert infinity (or a finite value past the target
        // range) to an integer: that conversion is undefined behaviour, and loaders cast these
        // values straight into ids and counts. Out of range reads as 0, the value every loader's
        // invalid path already defaults from.
        const auto checkedReads = [](const char* text, int wantInt, uint64_t wantU64, uint32_t wantU32, const char* what) {
            bool all = false;
            const JSON parsed = JSON::parseStrict(text, all);
            const JSON& v = parsed["v"];
            if (!all || v.asInt() != wantInt || v.asUint64() != wantU64 || v.asUint32() != wantU32) {
                std::cerr << "[FAIL] checked integer read: " << what << "\n";
                return 1;
            }
            return 0;
        };
        failures += checkedReads("{\"v\": 1e1000}", 0, 0, 0, "positive overflow reads 0");
        failures += checkedReads("{\"v\": -1e1000}", 0, 0, 0, "negative overflow reads 0");
        failures += checkedReads("{\"v\": 1e300}", 0, 0, 0, "finite but past every integer range reads 0");
        failures += checkedReads("{\"v\": 42}", 42, 42, 42, "an ordinary integer reads as itself");
        failures += checkedReads("{\"v\": -3}", -3, 0, 0, "a negative reads signed-only");
    }

    // \uXXXX escapes decode to UTF-8 (#1424): foreign writers (Python json.dump by default) escape every
    // non-ASCII character, surrogate pairs included; reading them literally breaks names and paths.
    {
        const auto decoded = [](const char* text) {
            bool all = false;
            return JSON::parseStrict(text, all)["x"].asString();
        };
        if (decoded("{\"x\": \"\\u00e9\"}") != "\xC3\xA9") {
            std::cerr << "[FAIL] \\u00e9 did not decode to UTF-8 e-acute\n";
            ++failures;
        }
        if (decoded("{\"x\": \"\\u0041\\u00DF\"}") != "A\xC3\x9F") {
            std::cerr << "[FAIL] \\u0041/\\u00DF did not decode\n";
            ++failures;
        }
        if (decoded("{\"x\": \"\\u0001\"}") != std::string(1, '\x01')) {
            std::cerr << "[FAIL] \\u0001 did not decode to the control character\n";
            ++failures;
        }
        if (decoded("{\"x\": \"\\ud83d\\ude00\"}") != "\xF0\x9F\x98\x80") {
            std::cerr << "[FAIL] a surrogate pair did not decode to its code point\n";
            ++failures;
        }
        if (decoded("{\"x\": \"\\ud83dX\"}") != "\xEF\xBF\xBD" "X") {
            std::cerr << "[FAIL] a lone surrogate did not become U+FFFD\n";
            ++failures;
        }
        bool consumedAll = true;
        (void)JSON::parseStrict("{\"x\": \"\\u00zz\"}", consumedAll);
        if (consumedAll) {
            std::cerr << "[FAIL] a malformed \\u escape was accepted strictly\n";
            ++failures;
        }
    }

    if (failures == 0) {
        std::cout << "All JSON strict parsing checks passed.\n";
        return 0;
    }
    std::cerr << failures << " JSON strict parsing check(s) failed.\n";
    return 1;
}

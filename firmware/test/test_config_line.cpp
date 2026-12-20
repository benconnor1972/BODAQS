// test_config_line.cpp - comment handling for loggercfg.txt lines (ConfigLine.h)
//
// Bug fixed: a Wi-Fi password containing '#' was saved whole, then cut short
// when the settings file was read back, because the first '#' ended the line.
// '#' now starts a comment only at the start of a line or after a space/tab.

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

#include "ConfigLine.h"

namespace {

// What the reader did before the fix: cut at the first '#' anywhere.
void oldStrip(char* line) {
    char* hash = std::strchr(line, '#');
    if (hash) *hash = '\0';
}

std::string stripped(const char* in) {
    char buf[512];
    std::snprintf(buf, sizeof(buf), "%s", in);
    stripConfigComment(buf);
    return buf;
}

}  // namespace

int runConfigLineTests() {
    int passed = 0;
    int failed = 0;

    auto check = [&](bool condition, const char* description) {
        if (condition) {
            ++passed;
        } else {
            std::printf("    FAIL: test_config_line: %s\n", description);
            ++failed;
        }
    };

    // The bug: '#' inside a value is kept.
    check(stripped("wifi0.password=pass#word") == "wifi0.password=pass#word",
          "password with # in the middle is kept whole");
    check(stripped("wifi0.password=password#") == "wifi0.password=password#",
          "password ending in # is kept whole");
    check(stripped("wifi0.password=a#b#c#d") == "wifi0.password=a#b#c#d",
          "password with several # is kept whole");
    check(stripped("wifi_ap_password=ab#12") == "wifi_ap_password=ab#12",
          "access point password with # is kept whole");
    check(stripped("wifi0.password=#a") == "wifi0.password=#a",
          "# straight after = is part of the value (no space before it)");

    // Comments still work.
    check(stripped("# whole line comment").empty(),
          "full-line comment is removed");
    check(stripped("   # indented comment") == "   ",
          "indented comment leaves only the indent");
    check(stripped("tz=AWST-8 #note") == "tz=AWST-8 ",
          "comment after a space is cut");
    check(stripped("tz=AWST-8\t#note") == "tz=AWST-8\t",
          "comment after a tab is cut");
    check(stripped("wifi0.password= #<your password>") == "wifi0.password= ",
          "shipped-style placeholder comment gives an empty value");
    check(stripped("a=pass#word #real comment") == "a=pass#word ",
          "only the comment is cut when a value also holds #");
    check(stripped("").empty(), "empty line stays empty");
    check(stripped("key=value") == "key=value", "line with no # is untouched");

    // Safety net: every line of the shipped example configs reads exactly as
    // it did before the fix (they all put a space before an inline #).
    const char* files[] = {
        "../Configs/bodaqs-a8/loggercfg.txt",
        "../Configs/bodaqs-rc3/loggercfg.txt",
        "../Configs/prototype-f/loggercfg.txt",
    };
    for (const char* path : files) {
        std::ifstream in(path);
        if (!in) {
            std::printf("    FAIL: test_config_line: cannot open %s\n", path);
            ++failed;
            continue;
        }
        std::string line;
        int lines = 0;
        int differing = 0;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            char a[1024], b[1024];
            std::snprintf(a, sizeof(a), "%s", line.c_str());
            std::snprintf(b, sizeof(b), "%s", line.c_str());
            oldStrip(a);
            stripConfigComment(b);
            ++lines;
            if (std::strcmp(a, b) != 0) {
                ++differing;
                std::printf("    differs: %s\n", line.c_str());
            }
        }
        check(lines > 0, "shipped config has lines");
        check(differing == 0, "shipped config lines read the same as before the fix");
    }

    std::printf("Config line comments: %d passed, %d failed\n", passed, failed);
    return failed;
}

// test_menu_number.cpp - rules behind the OLED number screens (MenuNumber.h)

#include <cstdio>
#include <cstring>

#include "MenuNumber.h"

int runMenuNumberTests() {
    int passed = 0;
    int failed = 0;

    auto check = [&](bool condition, const char* description) {
        if (condition) {
            ++passed;
        } else {
            std::printf("    FAIL: test_menu_number: %s\n", description);
            ++failed;
        }
    };
    auto same = [](float a, float b) { return a - b < 0.001f && b - a < 0.001f; };

    using namespace MenuNumber;

    // Pot length list
    check(kPotLengthCount == 9, "nine common pot lengths");
    check(kPotLengthsMm[nearestPotLengthIndex(203.0f)] == 200, "203 mm starts on 200");
    check(kPotLengthsMm[nearestPotLengthIndex(78.0f)] == 75, "78 mm starts on 75");
    check(kPotLengthsMm[nearestPotLengthIndex(0.0f)] == 200, "nothing saved starts on 200");
    check(kPotLengthsMm[nearestPotLengthIndex(-5.0f)] == 200, "negative starts on 200");
    check(kPotLengthsMm[nearestPotLengthIndex(1000.0f)] == 250, "huge value picks the longest");
    check(kPotLengthsMm[nearestPotLengthIndex(10.0f)] == 50, "tiny value picks the shortest");
    check(kPotLengthsMm[nearestPotLengthIndex(187.5f)] == 175, "tie goes to the shorter size");
    check(kPotLengthsMm[nearestPotLengthIndex(188.0f)] == 200, "just past the tie goes longer");

    // 1 mm fine adjust and limits
    check(same(stepMm(200, +kPotLengthFineStepMm, kPotLengthMinMm, kPotLengthMaxMm), 201), "fine +1");
    check(same(stepMm(200, -kPotLengthFineStepMm, kPotLengthMinMm, kPotLengthMaxMm), 199), "fine -1");
    check(same(stepMm(20, -1, kPotLengthMinMm, kPotLengthMaxMm), 20), "pot length stops at 20");
    check(same(stepMm(400, +1, kPotLengthMinMm, kPotLengthMaxMm), 400), "pot length stops at 400");

    // Fork travel: 10 mm steps, Right adds 5
    check(same(stepMm(170, +kForkStepMm, kTravelMinMm, kTravelMaxMm), 180), "fork up 10");
    check(same(stepMm(170, -kForkStepMm, kTravelMinMm, kTravelMaxMm), 160), "fork down 10");
    float v = 170;
    v = stepMm(v, -kForkStepMm, kTravelMinMm, kTravelMaxMm);
    v = stepMm(v, +kForkNudgeMm, kTravelMinMm, kTravelMaxMm);
    check(same(v, 165), "fork 165 = Down then Right");
    check(same(stepMm(15, -kForkStepMm, kTravelMinMm, kTravelMaxMm), 10), "travel stops at 10");

    // Shock stroke: 2.5 mm steps without drift
    float s = 60;
    for (int i = 0; i < 5; ++i) s = stepMm(s, +kShockStepMm, kTravelMinMm, kTravelMaxMm);
    check(same(s, 72.5), "five 2.5 mm steps from 60 = 72.5");
    for (int i = 0; i < 5; ++i) s = stepMm(s, -kShockStepMm, kTravelMinMm, kTravelMaxMm);
    check(same(s, 60), "and back to 60 with no drift");
    check(same(stepMm(399, +kShockStepMm, kTravelMinMm, kTravelMaxMm), 400), "shock stops at 400");

    // Defaults and step choice
    check(same(startingTravelMm(0, false), 170), "no saved fork travel starts at 170");
    check(same(startingTravelMm(0, true), 60), "no saved shock stroke starts at 60");
    check(same(startingTravelMm(165, false), 165), "saved fork travel is kept");
    check(same(startingTravelMm(55, true), 55), "saved shock stroke is kept");
    check(same(travelStepMm(false), 10) && same(travelStepMm(true), 2.5f), "step by end");

    // Text for the screens (21 characters per line)
    char buf[32];
    formatMm(buf, sizeof(buf), 170, false);
    check(std::strcmp(buf, "170 mm") == 0, "fork shows whole millimetres");
    formatMm(buf, sizeof(buf), 62.5f, false);
    check(std::strcmp(buf, "62.5 mm") == 0, "62.5 shows one decimal");
    formatMm(buf, sizeof(buf), 60, true);
    check(std::strcmp(buf, "60.0 mm") == 0, "shock shows 60.0");
    formatMm(buf, sizeof(buf), 200, false);
    check(std::strcmp(buf, "200 mm") == 0, "pot length shows 200 mm");
    char tiny[4];
    formatMm(tiny, sizeof(tiny), 170, false);
    check(std::strlen(tiny) < sizeof(tiny), "small buffer is never overrun");

    std::printf("Menu number rules: %d passed, %d failed\n", passed, failed);
    return failed;
}

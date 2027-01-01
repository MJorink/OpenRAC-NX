// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* For host/numbers.c, given to discdiff.py --gen in a folder of its own with an empty game_protos.h (--args ppp).
 * A text that starts with a number most times. The library's state and the blocks of its long numbers are kept in the
 * part of the stack that is not compared: the port's strtod has none. The tables of powers of ten are put back, since a
 * trial has other values in the globals its code names. Numbers under about 1e-292 are left out but for the texts below:
 * the console's unit in the last place is a denormal there, so 0, and its last digit can be one off. */
#include <string>

static constexpr uint32_t kState = kStackLow + 0x1000, kLists = kStackLow + 0x2000, kBlocks = kStackLow + 0x3000;

static std::string digits_(uint32_t n) {
    std::string s;

    for (uint32_t i = 0; i < n; ++i) {
        s += static_cast<char>('0' + (rnd(4) ? rnd(10) : rnd(2) * 9));
    }

    return s;
}

static std::string number_() {
    static const char* const texts[] = {"", "-", ".", "+.e3", "1e", "2e+", "3e-x", "inf", "nan", "0x1F", "0", "-0.0", "00012.50",
                                        "4.9406564584124654e-324", "2.4703282292062327e-324", "2.2250738585072011e-308",
                                        "2.2250738585072014e-308", "1.7976931348623157e308", "1.7976931348623159e308",
                                        "9007199254740993", "9007199254740992.99999999999999999999", "1e99999", "1e-99999",
                                        "1e400", "-1e309", "8.5899345920000005e9", "0.000000000000000000000000000001"};

    if (rnd(4) == 0) {
        return texts[rnd(sizeof texts / sizeof texts[0])];
    }

    std::string s;
    s += rnd(3) ? "" : rnd(2) ? "-" : "+";
    s += digits_(rnd(3) ? rnd(8) : rnd(rnd(9) ? 28 : 200));
    s += rnd(3) ? "." + digits_(rnd(3) ? rnd(8) : rnd(28)) : "";

    if (rnd(3) == 0) {
        s += rnd(2) ? "e" : "E";
        s += rnd(4) == 0 ? "-" + std::to_string(200 + rnd(85)) : rnd(4) == 0 ? "-" + digits_(rnd(3)) : (rnd(2) ? "" : "+") + digits_(rnd(4));
    }

    return s;
}

static void double_(uint32_t at, double value) {
    memcpy(mem(at), &value, 8);
}

/** The disc's constants: the largest number, 10^0 to 10^24, 10^(16 << i) and its inverse. */
static void tables_() {
    static const double big[] = {1e16, 1e32, 1e64, 1e128, 1e256}, tiny[] = {1e-16, 1e-32, 1e-64, 1e-128, 1e-256};
    static const double tens[] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11, 1e12,
                                  1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22, 1e23, 1e24};

    double_(0x192110, __builtin_inf());
    for (uint32_t i = 0; i < 25; ++i) {
        double_(0x192660 + 8 * i, tens[i]);
    }
    for (uint32_t i = 0; i < 5; ++i) {
        double_(0x192728 + 8 * i, big[i]);
        double_(0x192750 + 8 * i, tiny[i]);
    }
}

static void seed_(uint32_t* a) {
    static const char* const after[] = {"", " ", ")", ".5", "e", "f, 3", "-1"};
    const std::string text = std::string(rnd(4) ? 0 : rnd(3), rnd(2) ? ' ' : '\t') + number_() + after[rnd(7)];

    tables_();
    a[0] = kState;
    a[2] = rnd(4) ? a[2] : 0;
    memcpy(mem(a[1]), text.c_str(), text.size() + 1);

    // Free blocks of 1 to 1024 words, 16 of each small size and three of the others.
    for (uint32_t i = 0; i < 0x400; i += 4) {
        W32(kState + i, 0);
    }

    W32(kState + 0x4C, kLists);

    for (uint32_t k = 0, at = kBlocks; k < 16; ++k) {
        uint32_t next = 0;

        for (uint32_t i = 0; i < (k < 8 ? 16 : 3) && k < 11; ++i, at += (24 + (4u << k) + 15) & ~15u) {
            W32(at, next);
            W32(at + 4, k);
            W32(at + 8, 1u << k);
            next = at;
        }

        W32(kLists + 4 * k, next);
    }
}

#define SEED(a) seed_(a)

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A hero in one of his states, with what hangs from him: his kind's calls, his moby, his pad and the items in his
 * hands. The fields the update reads hold numbers of the size the game keeps in them. */
/* As rnd: the generator's words of one trial are alike from call to call, these are not. */
static uint32_t mixed_(uint32_t n) {
    uint64_t x = next64() * 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 32)) * 0xD1342543DE82EF95ull;
    return static_cast<uint32_t>((x >> 33) % n);
}

/* A number the code compares with: mostly small. */
static uint32_t count_() {
    switch (mixed_(6)) {
        case 0:
        case 1: return 0;
        case 2: return 1;
        case 3: return mixed_(8);
        case 4: return mixed_(40);
        default: return mixed_(320);
    }
}

static uint32_t real_() {
    switch (mixed_(6)) {
        case 0: return 0;
        case 1:
        case 2: return fbits(mixed_(1000) * 0.001f);
        case 3: return fbits(mixed_(1000) * 0.0063f - 3.15f);
        case 4: return fbits(mixed_(1000) * 0.0001f);
        default: return fbits(mixed_(1000) * 0.2f - 20.0f);
    }
}

static uint32_t state_() {
    static const uint8_t states[] = {
        0x00, 0x01, 0x02, 0x03, 0x04, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13,
        0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1D, 0x1F, 0x22, 0x23, 0x24, 0x25, 0x27, 0x28, 0x29, 0x2A, 0x2B,
        0x2C, 0x2E, 0x35, 0x36, 0x38, 0x39, 0x3E, 0x3F, 0x64, 0x65, 0x66, 0x68, 0x69, 0x6A, 0x6F, 0x70, 0x72, 0x74, 0x76,
        0x78, 0x79, 0x7A, 0x7B, 0x7D, 0x7E, 0x7F, 0x81, 0x83, 0x85, 0x8C, 0x8D, 0x8E, 0x8F, 0x90, 0x91, 0x92, 0x93, 0x94,
        0x95, 0x96, 0x97, 0x99, 0x9B};
    static const uint8_t longest[] = {0x00, 0x02, 0x09, 0x10, 0x2A, 0x99};  // the ones with the most ways out
    return mixed_(3) ? states[mixed_(sizeof states)] : longest[mixed_(sizeof longest)];
}

/* A clip the code compares the moby's with. */
static uint32_t clip_() {
    static const uint8_t clips[] = {0, 1, 6, 0x0C, 0x0D, 0x14, 0x2D, 0x46};
    return mixed_(4) ? clips[mixed_(sizeof clips)] : mixed_(0x60);
}

/* His kind's calls are functions the update calls by name too, with arguments of the same kinds: of an address
 * that is no function's the arguments would not be compared. */
static constexpr uint32_t kChange = 0x00441088u;  // his kind's change of state, with the hero first

static void seed_(uint32_t* a) {
    static const uint16_t reals[] = {
        0x01B0, 0x01B4, 0x0218, 0x02CC, 0x02E4, 0x04A8, 0x04BC, 0x04C0, 0x04C8, 0x04DC, 0x0508, 0x0640, 0x0658, 0x09C8, 0x0A74,
        0x0A78, 0x1780, 0x1784, 0x17A0, 0x17A8, 0x1850, 0x1AFC, 0x1CA8, 0x1D18, 0x1D38, 0x1D3C, 0x1D40, 0x1D78, 0x1D7C, 0x1D80,
        0x1D84, 0x1D90, 0x1E80, 0x1E84, 0x1EA0, 0x1EAC, 0x25C4, 0x2CE8, 0x2E08, 0x2E14, 0x2FC0};
    static const uint16_t bytes[] = {
        0x0226, 0x0432, 0x0435, 0x0438, 0x043B, 0x05F6, 0x05F7, 0x1C8E, 0x1D0C, 0x1D0D, 0x1D0E, 0x1D0F, 0x1D9E, 0x1D9F, 0x2658,
        0x265A, 0x2660, 0x2661, 0x2662, 0x2663, 0x2664, 0x2666, 0x2667, 0x266C, 0x266D, 0x266E, 0x2E41, 0x2ECD, 0x2ECE, 0x2ED0,
        0x2ED5, 0x2FCB, 0x31CD};
    static const uint16_t halves[] = {
        0x02F8, 0x02FA, 0x02FC, 0x02FE, 0x0388, 0x038A, 0x039C, 0x03B2, 0x03BA, 0x03BC, 0x03C0, 0x03C4, 0x03CA, 0x03DC,
        0x03F8, 0x03FC, 0x03FE, 0x04FC, 0x04FE, 0x053C, 0x05F4, 0x1D1C, 0x1D1E, 0x1D8A, 0x1D96, 0x1D9A, 0x2E2C};
    static const uint16_t words[] = {
        0x02E8, 0x02EC, 0x02F0, 0x0370, 0x0378, 0x037C, 0x04A0, 0x04A4, 0x04AC, 0x04B0, 0x04C4, 0x04D0, 0x04D4, 0x04D8,
        0x04E0, 0x04E8, 0x04F8, 0x0500, 0x0504, 0x0538, 0x056C, 0x0648, 0x064C, 0x1AE0, 0x1C30, 0x1C34, 0x1C48, 0x1C90,
        0x1CA0, 0x1CA4, 0x1CB0, 0x1DC8, 0x1E04, 0x1F1C, 0x1F70, 0x25D0, 0x25DC, 0x265C, 0x26A8, 0x26C0, 0x2DD4, 0x2DD8,
        0x2DDC, 0x2DF0, 0x2EE0, 0x2EE8, 0x2F9C};
    static const uint16_t places[] = {0x0010, 0x0020, 0x0040, 0x00A0, 0x00B0, 0x00F0, 0x0130, 0x0150, 0x01A0, 0x0440,
                                      0x0480, 0x0490, 0x1C10, 0x1E60, 0x2CD0, 0x2F70, 0x2F80};
    const uint32_t hero = 0x01810000u, calls = 0x01814000u, moby = 0x01815000u, pad = 0x01816000u, vehicle = 0x01817000u,
                   other = 0x01820000u;
    static const uint8_t before[] = {0x01, 0x08, 0x10, 0x1D, 0x8F};
    a[0] = hero;

    for (const uint16_t at : reals) W32(hero + at, real_());
    for (const uint16_t at : bytes) W8(hero + at, mixed_(3) ? mixed_(2) : count_());
    for (const uint16_t at : halves) W16(hero + at, count_());
    for (const uint16_t at : words) W32(hero + at, count_());
    for (const uint16_t at : places) {
        for (uint32_t i = 0; i < 16; i += 4) W32(hero + at + i, real_());
    }

    W32(hero + 0x2E20, mixed_(6) ? 0x42C80000u : 0);  // his health
    W32(hero + 0x25CC, state_());
    W32(hero + 0x25D4, state_());
    W32(hero + 0x25D8, mixed_(2) ? state_() : before[mixed_(sizeof before)]);
    W32(hero + 0x2EE0, mixed_(2) ? 0 : count_()), W32(hero + 0x1AE0, mixed_(2) ? 1 : mixed_(3)), W32(hero + 0x2DD4, clip_());
    W16(hero + 0x03B2, mixed_(3) == 0 ? count_() : mixed_(3) == 0 ? 1 : 60 * mixed_(4) + mixed_(2));
    W32(hero + 0x2FC0, fbits(mixed_(3) ? 1.0f : 0.5f));
    W32(hero + 0x2F10, mixed_(4));
    W16(hero + 0x184C, mixed_(8));
    W32(hero + 0x0014, calls);
    W32(calls + 0x3C, kChange), W32(calls + 0x4C, 0x00521078u), W32(calls + 0x50, 0x00522438u);
    W32(hero + 0x2EF0, moby), W8(moby + 0x54, clip_()), W8(moby + 0x55, mixed_(4));
    W32(hero + 0x1F10, moby + 0x100), W8(moby + 0x154, clip_()), W8(moby + 0x155, mixed_(4));
    W32(hero + 0x31E0, mixed_(3) ? moby + 0x200 : 0), W16(moby + 0x2BC, mixed_(4) ? 0x2075 : count_());
    W32(moby + 0x24, moby + 0x300), W32(moby + 0x374, count_());
    for (uint32_t i = 0; i < 10; ++i) W32(0x003367B8 + 4 * i, mixed_(2) ? 0 : mixed_(2) ? hero : other);
    W32(other + 0x25CC, mixed_(2) ? 0x99 : state_());
    W32(hero + 0x2F00, pad);
    for (const uint32_t at : {0x1A0, 0x1A4, 0x1C0, 0x1C4, 0x1D4}) W32(pad + at, mixed_(2) ? 0 : mixed_(0x10000));
    W32(hero + 0x2EFC, pad + 0x400), W32(pad + 0x418, real_());
    W32(hero + 0x2F28, mixed_(4) ? vehicle : 0), W32(vehicle + 4, vehicle + 0x100), W32(vehicle + 0x144, real_());

    for (uint32_t i = 0; i < 6; ++i) {  // the items in his hands
        const uint32_t item = hero + 0x22F0 + 0x50 * i, held = 0x01818000u + 0x200 * i;
        W32(item, mixed_(4) ? held : 0), W32(item + 4, mixed_(4) ? held + 0x100 : 0);
        W32(item + 0x10, count_()), W8(item + 0x19, count_()), W8(item + 0x1A, count_()), W8(item + 0x1C, mixed_(4));
        W32(item + 0x24, mixed_(2) ? 2 : mixed_(5)), W32(item + 0x28, mixed_(20));
        for (const uint32_t of : {held, held + 0x100}) {
            W8(of + 0x54, mixed_(4)), W8(of + 0x55, mixed_(4)), W32(of + 0x24, of + 0xC0);
        }
    }

    if (mixed_(2)) W32(hero + 0x2DD8, R32(hero + 0x2318));  // the item he had is the one he has
    W32(0x0021EDD4, mixed_(2)), W32(0x0021EDD8, mixed_(3)), W32(0x0021EE28, mixed_(2)), W32(0x0021EE2C, mixed_(3) == 0);
    W32(0x0021DE10, count_()), W8(0x0021DE3C, mixed_(3) == 0), W32(0x002212E4, mixed_(12)), W32(0x0021F198, mixed_(6));
    for (uint32_t i = 0; i < 4; ++i) W8(0x00171DE0 + i, mixed_(3));
}
#define SEED(a) seed_(a)

/* An angle or a length, a clip, a flag, one of the pad's buttons; a hero or a moby from the calls that give one. The
 * calls ahead of the switch mostly let the update go on. */
static uint32_t returns_(uint32_t at, char kind) {
    if (kind == 'f') return real_();
    switch (at) {
        case 0x005185D0:
        case 0x0053B578:
        case 0x0053C3D8:
        case 0x0053C800: return mixed_(24) == 0;
        case 0x004908D0: return mixed_(4) ? 1u << mixed_(16) : 0;
        case 0x0048F878: return mixed_(2);
        case 0x0048F808: return mixed_(0x80);
        case 0x00512650: return clip_();
        case 0x00515718: return mixed_(3) ? mixed_(4) : 0x0F;
        case 0x00496B88: return mixed_(5);
        case 0x00510BE8: return mixed_(6) ? 0x01810000u : 0;
        case 0x0046D428: return mixed_(4) ? 0x01817200u : 0;
        case 0x0045E038:
        case 0x0046B4E0: return mixed_(3) ? 0x01817300u : 0;
        case 0x00548D28: return 0x01817300u;
        default: return mixed_(2) ? mixed_(3) : count_();
    }
}
#define RETURNS(at, n, kind) returns_(at, kind)

/* His kind's change of state, which the update reads back, and the countdown. */
static void writes_(uint32_t at, size_t n, const std::vector<uint32_t>& args, uint8_t* ram) {
    if (at == kChange && args[0] == 0x01810000u && (n & 3) != 0) memcpy(ram + args[0] + 0x25CC, &args[1], 4);
    if (at == 0x00453508u) {
        int16_t left;
        memcpy(&left, ram + args[0], 2);
        left -= left > 0;
        memcpy(ram + args[0], &left, 2);
    }
}
#define WRITES(at, n, args, ram) writes_(at, n, args, ram)

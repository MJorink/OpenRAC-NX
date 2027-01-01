// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

/**
 * discdiff.py's calls out of the tested code, and which count as the same on both sides. discdiff.cpp
 * includes this file in its anonymous namespace, after the memory's places (kRam, kStack, kStackLow) and
 * discdiff_case.inc (DECOMPILED: the C is the decompilation's); test_discdiff.py tests it alone.
 */

#pragma once

/** A call out of the tested code, as one side made it. */
struct Call {
    uint32_t at;
    std::vector<uint32_t> args;
    std::vector<uint32_t> locals;  // the words the pointers to its own frame point at
    // To an address that is no function's: "?" on the disc's side, whose `args` are then all the argument
    // registers (kOpen), and on the C's what each register holds as the call itself says (a kind, ' ' none).
    std::string open;
};

constexpr size_t kOpen =
    24;  // eight general registers' low words, their high words, eight float registers

/** What a type in a call's text is: a kind of discdiff.py's. */
char kind_of(const std::string& type) {
    const auto has = [&](const char* word) {
        for (size_t at = type.find(word); at != std::string::npos; at = type.find(word, at + 1)) {
            const size_t end = at + strlen(word);
            const auto letter = [](char c) {
                return isalnum(static_cast<unsigned char>(c)) || c == '_';
            };

            if ((at == 0 || !letter(type[at - 1])) && (end == type.size() || !letter(type[end]))) {
                return true;
            }
        }

        return false;
    };

    if (type.find('*') != std::string::npos) {
        return 'w';
    }

    const bool plain =
        has("unsigned") || has("uint8_t") || has("uint16_t") || has("u8") || has("u16");
    return has("float") || has("f32") || has("openrac_f32")                               ? 'f'
           : has("double") || has("f64")                                                  ? 'd'
           : has("__int128") || has("u128") || has("s128") || has("vu0_q")                ? 'o'
           : has("long") || has("int64_t") || has("uint64_t") || has("s64") || has("u64") ? 'q'
           : has("char") || has("int8_t") || has("uint8_t") || has("s8") || has("u8")
               ? (plain ? 'B' : 'b')
           : has("short") || has("int16_t") || has("uint16_t") || has("s16") || has("u16")
               ? (plain ? 'H' : 'h')
               : 'w';
}

/** The parts of a list, at its commas outside brackets, up to the bracket that closes it. */
std::vector<std::string> parts(const std::string& text, size_t at) {
    std::vector<std::string> out(1);

    for (int depth = 0; at < text.size(); ++at) {
        const char c = text[at];
        depth += (c == '(' || c == '{' || c == '[') - (c == ')' || c == '}' || c == ']');

        if (depth < 0) {
            break;
        }

        if (c == ',' && depth == 0) {
            out.emplace_back();
        } else if (c != ' ' || !out.back().empty()) {
            out.back() += c;
        }
    }

    return out;
}

/** The kinds of the parameters of a function pointer's type, in their order. */
std::string kinds_of(const std::string& type) {
    const size_t star = type.find("(*)");
    const size_t list = star == std::string::npos ? star : type.find('(', star + 3);
    std::string out;

    for (const std::string& part :
         list == std::string::npos ? std::vector<std::string>{} : parts(type, list + 1)) {
        if (part.empty() || part == "void" || part == "...") {
            break;
        }

        out += kind_of(part);
    }

    return out;
}

/** Which registers a call by registers sets: the locals hostgen puts its arguments in (a0_, a1_). What it hands
 * on of its own parameters, and an assembly function's registers, need not be arguments: ' '. */
std::string registers_of(const std::string& text) {
    std::string out(16, ' ');
    size_t first = 0;

    for (const char* const list : {"uint64_t[8]){", "float[8]){"}) {
        const size_t at = text.rfind(list);

        if (at != std::string::npos) {
            size_t i = first;

            for (std::string part : parts(text, at + strlen(list))) {
                part = part.rfind("(uint64_t)", 0) == 0 ? part.substr(10) : part;
                const bool local = part.size() > 2 && part[0] == 'a' && part.back() == '_'
                                   && part.find_first_not_of("0123456789", 1) == part.size() - 1;

                if (i < first + 8) {
                    out[i++] = local ? (first == 0 ? 'w' : 'f') : ' ';
                }
            }
        }

        first += 8;
    }

    return out;
}

/** An integer argument as its type leaves it. */
uint32_t narrowed_to(char kind, uint32_t word) {
    return kind == 'B'   ? static_cast<uint8_t>(word)
           : kind == 'b' ? static_cast<uint32_t>(static_cast<int8_t>(word))
           : kind == 'H' ? static_cast<uint16_t>(word)
           : kind == 'h' ? static_cast<uint32_t>(static_cast<int16_t>(word))
                         : word;
}

#ifdef DISCDIFF_LINKED
/**
 * Where the C sees main memory a second time in a run "above": the port's game stack, statics and texts lie above
 * 0x80000000, the console's below 0x02000000, so what takes an address for a signed number, compares it with a limit or
 * cuts it goes wrong in the port alone. The C then gets its frames and the addresses it is given up there.
 */
constexpr uint32_t kAbove = 0xE0000000u;
bool above = false;

/** An address as the console has it. */
uint32_t below(uint32_t a) {
    return above && a - kAbove < kRam ? a - kAbove : a;
}

/** Which of the tested function's words the disc's code takes for an address: it loads or stores there, or hands it to
 * a function that takes a pointer. A count or a hash that happens to look like one stays what it is. */
struct Addresses {
    const uint32_t* args = nullptr;
    bool taken[64] = {};

    void start(const uint32_t* of) {
        args = of;
        std::fill(std::begin(taken), std::end(taken), false);
    }

    void at(uint32_t base) {
        for (size_t i = 0; above && i < std::size(taken) && KINDS[i] != '\0'; ++i) {
            taken[i] |= base - args[i] < 0x200u;
        }
    }
} addresses;
#endif

/** Whether an address is in the tested code's own frame, which each side lays out its own way. */
bool is_local(uint32_t a) {
#ifdef DISCDIFF_LINKED
    // The arguments on the stack are the disc's function's to point at; the C has them in locals of its own.
    a = below(a);
    return a >= kStackLow && a < kStack + 0x200;
#else
    return a >= kStackLow && a < kStack;
#endif
}

uint32_t stack_unset;  // what the stack holds where nothing has written, with the decompilation's C

/** Whether the disc's code at an address returns at once. A program has several such functions, and the
 * decompilation gives the ones with the same code one name. */
bool does_nothing(uint32_t at) {
    uint32_t code[2] = {};
    memcpy(code, openrac_guest_base + (at & (kRam - 4)), at < kRam - 4 ? 8 : 0);
    return code[0] == 0x03E00008 && code[1] == 0;  // jr $ra, nop
}

bool same_registers(const Call& a, const Call& b, const std::vector<bool>& undefined);

bool filling =
    false;  // whether a call leaves something in its caller's locals it is given the addresses of
#ifdef DISCDIFF_LINKED
bool differ(uint32_t disc, uint32_t c);
#else
bool differ(uint32_t disc, uint32_t c) {
    return disc != c;
}
#endif

#ifdef DISCDIFF_LINKED
/** Whether two calls' words differ, a vector's fourth told apart where its other three agree. */
bool argument_differs(const Call& a, const Call& b, size_t i);
#else
bool argument_differs(const Call& a, const Call& b, size_t i) {
    return differ(a.args[i], b.args[i]);
}
#endif

/** Whether two calls are the same, the disc's and the C's; of a pointer to a local variable, the word there is, but
 * not where the decompilation's C has set none yet: the call writes it, and the disc's code keeps something else there
 * before. */
bool same_call(const Call& a, const Call& b, const std::vector<bool>& undefined = {}) {
#ifdef DISCDIFF_LINKED
    // Then what a local holds may be left from before, on either side.
    const bool all =
        !filling && std::find(undefined.begin(), undefined.end(), true) == undefined.end();
#else
    const bool all = std::find(undefined.begin(), undefined.end(), true) == undefined.end();
#endif

    if ((a.at != b.at && !(does_nothing(a.at) && does_nothing(b.at)))
        || a.args.size() != b.args.size() || a.open.empty() != b.open.empty()
        || (all && a.open.empty() && a.locals.size() != b.locals.size())) {
        return false;
    }

    if (!a.open.empty()) {
        return same_registers(a, b, undefined);
    }

    for (size_t i = 0; all && i < a.locals.size(); ++i) {
        if (!(is_local(a.locals[i]) && is_local(b.locals[i]))
            && !(DECOMPILED && b.locals[i] == stack_unset) && differ(a.locals[i], b.locals[i])) {
            return false;
        }
    }

    bool same = true;

    for (size_t i = 0; i < a.args.size(); ++i) {
        const bool unset = i < undefined.size() && undefined[i];

        if (!unset && !(is_local(a.args[i]) && is_local(b.args[i])) && argument_differs(a, b, i)) {
#ifdef DISCDIFF_LINKED
            same = false;  // the next can differ by more
#else
            return false;
#endif
        }
    }

    return same;
}

/** same_call of an address that is no function's: the registers the C's call sets. */
bool same_registers(const Call& a, const Call& b, const std::vector<bool>& undefined) {
    const auto differs_at = [&](size_t i, char kind) {
        const uint32_t disc = narrowed_to(kind, a.args[i]), c = narrowed_to(kind, b.args[i]);
        return !(i < undefined.size() && undefined[i]) && !(is_local(disc) && is_local(c))
               && differ(disc, c);
    };

    for (size_t i = 0; i < b.open.size(); ++i) {
        const char kind = b.open[i];

        if (kind == ' ') {
            continue;
        }

        if (i >= 8 ? differs_at(i + 8, kind)
                   : differs_at(i, kind)
                         || (strchr("qdo", kind) != nullptr && differs_at(i + 8, kind))) {
            return false;
        }

        // What a pointer to a local variable points at.
        if (!filling && i < 8 && is_local(a.args[i]) && is_local(b.args[i])
            && !(i < undefined.size() && undefined[i])
            && !(is_local(a.locals[i]) && is_local(b.locals[i]))
            && !(DECOMPILED && b.locals[i] == stack_unset) && differ(a.locals[i], b.locals[i])) {
            return false;
        }
    }

    return true;
}

/** Notes a call: its arguments, and what those that point at local variables point at. */
void note(
    std::vector<Call>& to,
    uint32_t at,
    std::vector<uint32_t> args,
    const uint8_t* ram,
    std::string open = {}
) {
    std::vector<uint32_t> locals;

    for (const uint32_t a : args) {
        if (is_local(a) || !open.empty()) {  // (of an open call one for each register)
            uint32_t word = 0;
            memcpy(&word, ram + (a & ~3u), is_local(a) ? 4 : 0);
            locals.push_back(word);
        }
    }

    to.push_back({at, std::move(args), std::move(locals), std::move(open)});
}

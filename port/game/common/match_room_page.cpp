// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// See match_room_page.h.

#include "match_room_page.h"

#include <algorithm>
#include <format>

#include "openrac/default_hub.h"

namespace openrac::match_room {
namespace {

// Whether codes are made with `letter`.
bool is_letter(char letter) {
    return kLetters.find(letter) != std::string_view::npos;
}

// The capital of `letter`, or 0 for one that no code has.
char letter_of(char letter) {
    const char capital =
        letter >= 'a' && letter <= 'z' ? static_cast<char>(letter - 'a' + 'A') : letter;

    return is_letter(capital) ? capital : '\0';
}

// The last word of `text` that is a whole code, or an empty one.
std::string code_in(std::string_view text) {
    std::string found;
    std::string word;

    // One more round ends the last word.
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const char c = i < text.size() ? text[i] : ' ';
        const bool in_word =
            (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');

        // The word goes on.
        if (in_word) {
            word += c;
            continue;
        }

        // Codes have their length and their letters; an ordinary word in small letters is none.
        if (word.size() == OPENRAC_MATCH_ROOM_CODE && std::ranges::all_of(word, is_letter)) {
            found = word;
        }

        word.clear();
    }

    return found;
}

}  // namespace

void CodeEntry::put(char letter) {
    const char capital = letter_of(letter);

    // A code is no longer than this.
    if (capital != '\0' && !whole()) {
        m_code += capital;
    }
}

void CodeEntry::paste(std::string_view text) {
    // A message with a code in it.
    if (const std::string found = code_in(text); !found.empty()) {
        m_code = found;
        return;
    }

    // Letters as they were typed.
    for (const char c : text) {
        put(c);
    }
}

void CodeEntry::erase() {
    // There may be none left.
    if (!m_code.empty()) {
        m_code.pop_back();
    }
}

std::string CodeEntry::shown() const {
    std::string all = m_code;

    all.resize(OPENRAC_MATCH_ROOM_CODE, '_');

    return apart(all);
}

std::string apart(std::string_view code) {
    std::string out;

    // A space between two.
    for (const char c : code) {
        out += out.empty() ? "" : " ";
        out += c;
    }

    return out;
}

Page page_of(const openrac_match_room_view& view) {
    Page page;

    // What is under way, and what the player can do about it.
    switch (view.state) {
        case OPENRAC_MATCH_ROOM_NONE:
            page.fields = true;
            page.can_open = view.cannot == nullptr;
            page.status = view.cannot != nullptr
                              ? view.cannot
                              : "Two computers play one match, each with its own picture. Both "
                                "need the same version of the game, and no mods.";
            page.note = view.why[0] != 0 ? std::format("The last room: {}.", view.why) : "";
            break;
        case OPENRAC_MATCH_ROOM_OPENING:
            page.status = view.first != 0 ? "Opening a room..." : "Looking for the room...";
            page.leave = "Cancel";
            break;
        case OPENRAC_MATCH_ROOM_WAITING:
            page.status = "Waiting for the other player";
            page.note = view.first != 0 ? "Tell the other player this code. The match begins once "
                                          "they are here."
                                        : "";
            page.code = true;
            page.leave = "Close the room";
            break;
        case OPENRAC_MATCH_ROOM_STARTING:
            page.status = "Connected. The game goes to the match.";
            page.code = true;
            page.leave = "Leave the match";
            break;
        case OPENRAC_MATCH_ROOM_PLAYING:
            page.status = "Connected";
            page.note = std::format("Your buttons act after {} ms.", view.delay_ms);
            page.code = true;
            page.leave = "Leave the match";
            break;
        case OPENRAC_MATCH_ROOM_ALONE:
            page.status = "The other player is gone.";
            page.note = "You play on alone. Quit the match to come back to the title.";
            break;
    }

    return page;
}

std::string server_of(std::string_view named, std::string_view kept) {
    // For one run, as online play takes it.
    if (!named.empty()) {
        return std::string(named);
    }

    return kept.empty() ? OPENRAC_DEFAULT_HUB_HOST ":" OPENRAC_DEFAULT_HUB_PORT : std::string(kept);
}

bool is_address(std::string_view text) {
    // What names, numbers with dots, and numbers in brackets are written with.
    constexpr std::string_view kWritten = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                          "0123456789.-_:[]";

    // A host's name is no longer than 253 letters, and a port adds six.
    return text.size() < 260 && text.find_first_not_of(kWritten) == std::string_view::npos;
}

}  // namespace openrac::match_room

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The menu's page for a match with another computer (openrac/match_room.h): open a room and tell its
// code, or enter one by its code. Letters come from the keyboard, the clipboard, or the page's own,
// which a controller and a finger can press.

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_stdinc.h>

#include "common/env.h"
#include "debug/menu_ui.h"
#include "match_room_page.h"
#include "openrac/match_room.h"
#include "settings.h"

namespace openrac::frontend::debug_overlay {
namespace {

// What the page remembers between two frames.
struct RoomPage {
    match_room::CodeEntry code;
    std::array<char, 64> typed_code{};  // the field for the code, as ImGui edits it
    bool typing_server = false;         // the field for the server is open
    std::array<char, 272> typed_server{};
    bool bad_server = false;  // what was typed there is no address
    openrac_match_room_state before = OPENRAC_MATCH_ROOM_NONE;
};

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): the overlay's thread alone
RoomPage g_page;

// Puts `text` into a field of ImGui's, cut to fit with its closing zero.
template <std::size_t N>
void fill(std::array<char, N>& field, std::string_view text) {
    field.fill('\0');
    std::copy_n(text.begin(), std::min(text.size(), N - 1), field.begin());
}

// The server that OPENRAC_SERVER names for this run, or an empty one.
std::string_view named_server() {
    return env::value(env::Var::Server).value_or("");
}

std::string server_now() {
    return openrac_match_room_server();
}

// A line in the middle of the card in large letters: a code to read out.
void large_line(const std::string& text, ImU32 ink) {
    ImFont* font = menu_fonts.title;
    const float size = font->FontSize;
    const float height = size + dp(24.0f);
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;

    ImGui::GetWindowDrawList()->AddText(
        font,
        size,
        centred_text(font, size, text, ImVec2(a.x + width * 0.5f, a.y + height * 0.5f)),
        ink,
        text.c_str()
    );
    ImGui::Dummy(ImVec2(width, height));
}

// The letters that codes are made of, a button each, in rows. Returns the one pressed, or 0.
char letter_buttons() {
    constexpr int kAcross = 8;
    const float gap = dp(6.0f);
    const float width = (ImGui::GetContentRegionAvail().x - gap * (kAcross - 1)) / kAcross;
    const ImVec2 size(width, dp(38.0f));
    ImDrawList* list = ImGui::GetWindowDrawList();
    char pressed = '\0';

    // As far from one another down the page as across.
    ImGui::Dummy(ImVec2(0.0f, gap));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));

    // Row after row, as a book has them.
    for (std::size_t i = 0; i < match_room::kLetters.size(); ++i) {
        const std::string letter(1, match_room::kLetters[i]);

        // The next one stands beside it until the row is full.
        if (i % kAcross != 0) {
            ImGui::SameLine(0.0f, gap);
        }

        ImGui::PushID(static_cast<int>(i));

        const ImVec2 a = ImGui::GetCursorScreenPos();
        const ImVec2 b(a.x + size.x, a.y + size.y);

        // A press sounds as a row's does.
        if (ImGui::InvisibleButton("letter", size, ImGuiButtonFlags_EnableNav)) {
            pressed = letter.front();
            menu_sound(MenuSound::Confirm);
        }

        const bool lit = ImGui::IsItemHovered() || ImGui::IsItemActive();

        list->AddRectFilled(a, b, ui_colors::fade(ui().gold, lit ? 0.28f : 0.10f), dp(6.0f));
        focus_ring(list, a, b, dp(6.0f));
        list->AddText(
            menu_fonts.strong,
            menu_fonts.strong->FontSize,
            centred_text(
                menu_fonts.strong,
                menu_fonts.strong->FontSize,
                letter,
                ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f)
            ),
            ui().text,
            letter.c_str()
        );
        ImGui::PopID();
    }

    ImGui::PopStyleVar();

    return pressed;
}

// The server's row, and the field to type another one in.
void server_rows() {
    // Named for this run: the player's own waits for the next.
    if (!named_server().empty()) {
        menu_note(("Server: " + server_now()).c_str());
        return;
    }

    // The field is open: Enter keeps what is in it, Escape or leaving drops it.
    if (g_page.typing_server) {
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);

        // It takes the keyboard when it appears.
        if (!ImGui::IsAnyItemActive()) {
            ImGui::SetKeyboardFocusHere();
        }

        const bool done = ImGui::InputTextWithHint(
            "##server",
            "HOST:PORT, empty for the usual one",
            g_page.typed_server.data(),
            g_page.typed_server.size(),
            ImGuiInputTextFlags_CharsNoBlank | ImGuiInputTextFlags_EnterReturnsTrue
                | ImGuiInputTextFlags_AutoSelectAll
        );

        // Kept when it can be one.
        if (done) {
            const std::string typed = g_page.typed_server.data();

            g_page.bad_server = !match_room::is_address(typed);
            g_page.typing_server = false;

            // The usual one is not written down: it may change with the program.
            if (!g_page.bad_server) {
                settings::get().match_server = typed == match_room::server_of("", "") ? "" : typed;
                settings::save();
            }
        } else if (ImGui::IsItemDeactivated() || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            g_page.typing_server = false;
        }

        return;
    }

    const std::string server = server_now();
    const auto shown = [&server](ImDrawList* list, ImVec2 right) {
        ImFont* font = ImGui::GetFont();
        const float width = font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.0f, server.c_str()).x;

        list->AddText(
            ImVec2(right.x - width, beside_caps(font, right.y)), ui().gold, server.c_str()
        );
    };

    // Pressed, its address can be changed.
    if (menu_row("Server", ui().text, shown)) {
        g_page.typing_server = true;
        g_page.bad_server = false;
        fill(g_page.typed_server, server);
    }

    // What was typed last could not be taken.
    if (g_page.bad_server) {
        menu_note("That is no server's address.", ui().err);
    }
}

// The code from the keyboard: letters as they are typed or pasted.
void code_field() {
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);

    // A whole code that did not lead to a room goes as another one is typed.
    const ImGuiInputTextFlags whole = g_page.code.whole() ? ImGuiInputTextFlags_AutoSelectAll : 0;

    // What the page's letters changed shows here once nobody types.
    const bool changed = ImGui::InputTextWithHint(
        "##code",
        "Type or paste the code",
        g_page.typed_code.data(),
        g_page.typed_code.size(),
        ImGuiInputTextFlags_CharsUppercase | whole
    );

    // The field's text is the code, without what no code has.
    if (changed) {
        g_page.code.clear();
        g_page.code.paste(g_page.typed_code.data());
    } else if (!ImGui::IsItemActive()) {
        fill(g_page.typed_code, g_page.code.code());
    }
}

// The two ways to another computer.
void ways_in() {
    // A room of one's own.
    if (menu_button("Create a room")) {
        openrac_game_match_room->open(server_now().c_str(), nullptr);
        return;
    }

    menu_note("Or join the other player's room. Enter its code:");
    large_line(g_page.code.shown(), g_page.code.whole() ? ui().gold : ui().soft);
    code_field();

    // The page's own letters.
    if (const char letter = letter_buttons(); letter != '\0') {
        g_page.code.put(letter);
    }

    // For a finger and a controller, which have no Backspace.
    if (!g_page.code.code().empty() && menu_row("Take the last letter back")) {
        g_page.code.erase();
    }

    // Only a whole code is one.
    if (g_page.code.whole() && menu_button("Join the room")) {
        openrac_game_match_room->open(server_now().c_str(), g_page.code.code().c_str());
    }
}

// What the page does by itself when the room moves on.
void follow(const openrac_match_room_view& view) {
    const openrac_match_room_state before = g_page.before;

    g_page.before = view.state;

    // Nothing new.
    if (view.state == before) {
        return;
    }

    // The code of a new room is what the player sends next.
    if (view.state == OPENRAC_MATCH_ROOM_WAITING && view.first != 0) {
        openrac_match_room_copy(view.code);
    }

    // The match begins: the menu is in its way.
    if (view.state == OPENRAC_MATCH_ROOM_STARTING) {
        g_page.code.clear();
        set_menu(false);
    }
}

}  // namespace

void match_room_panel() {
    openrac_match_room_view view{};

    openrac_game_match_room->look(&view);
    follow(view);

    const match_room::Page page = match_room::page_of(view);

    menu_note(page.status.c_str(), ui().text);

    // To be read out or sent.
    if (page.code) {
        large_line(match_room::apart(view.code), ui().gold);
    }

    // What else there is to know.
    if (!page.note.empty()) {
        menu_note(page.note.c_str());
    }

    // Once more, should something else have gone to the clipboard.
    if (page.code && view.first != 0 && menu_row("Copy the code")) {
        SDL_SetClipboardText(view.code);
    }

    // Before a room.
    if (page.fields) {
        server_rows();

        // Not from anywhere in the game.
        if (page.can_open) {
            ways_in();
        }
    }

    // Out of it.
    if (page.leave != nullptr && menu_row(page.leave, ui().err)) {
        openrac_game_match_room->leave();
    }
}

}  // namespace openrac::frontend::debug_overlay

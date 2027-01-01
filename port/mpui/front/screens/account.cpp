// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The player's profile: made, brought back or passed by on the way into online play, and its
// settings from the online menu. One box shows one step at a time, a sentence and what to do.

#include <algorithm>
#include <array>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mpui/front/common.h"
#include "mpui/front/text_edit.h"

namespace openrac::mpui::front {

void AccountMemory::forget() {
    wipe_text(name);
    wipe_text(password);
    wipe_text(code);
}

namespace {

using Step = AccountStep;

constexpr float kWidth = 440.0f;
constexpr float kPitch = 18.0f;
constexpr float kField = 25.0f;
constexpr float kFieldLabel = 17.0f;
constexpr float kFieldGap = 7.0f;
constexpr float kCode = 40.0f;
// Two small lines for what went wrong or goes on; always there, so that the box stands still.
constexpr float kStatusPitch = 15.0f;
constexpr float kStatus = 2.0f * kStatusPitch + 6.0f;

constexpr int kNameMost = 16;
// Allow one extra character so a long paste cannot become a different, valid password.
constexpr int kPasswordMost = OPENRAC_FRONT_PASSWORD_BYTES + 1;
// Keep one character past the payload limit so even a long ASCII paste is refused.
constexpr int kCodeMost = sizeof(openrac_front_command::text);
constexpr int kWebsiteCodeMost = 9;

constexpr TextStyle kCodeText{Font::PLAIN, 21.0f};

// A line of text to type in.
struct Field {
    const char* label;
    std::string* text;
    const char* placeholder;
    int most;
    bool secret;
};

// What a step shows.
struct Page {
    const char* title = "";
    std::string text{};
    std::vector<Field> fields{};
    bool code = false;
    std::vector<const char*> commands{};  // Under each other, as a menu.
    std::vector<const char*> answers{};   // Beside each other, the first for the fields.
};

// What the player did on a page: an index, -1 for none.
struct Choice {
    int command = -1;
    int answer = -1;
    bool back = false;
};

// Returns what to say about the way a step ended, by the launcher's word for it.
const char* explain(std::string_view result, Step step) {
    struct Reason {
        std::string_view word;
        const char* text;
    };

    static constexpr std::array<Reason, 17> kReasons{{
        {"taken", "Another player has this name."},
        {"close", "This name is too much like another player's."},
        {"name", "Use 3 to 16 letters, digits or _."},
        {"code", "This code is not right. Check it."},
        {"offline", "The server does not answer. Try again later."},
        {"same", "This is already your name."},
        {"length", "Password too long. Use up to 72 UTF-8 bytes."},
        {"busy", "Wait a moment and try again."},
        {"quota", "Too many requests. Wait a minute and try again."},
        {"slow", "Still working. You can go back while it finishes."},
        {"timeout", "The launcher did not start this request. Try again."},
        {"wait", "Wait a moment and try again."},
        {"deleted", "This profile was deleted."},
        {"removed", "This device was logged out of the profile."},
        {"full", "Too many devices use this profile. Log the others out first."},
        {"cooldown", "You can change your name once in 30 days."},
        {"expired", "This code is too old. Get a new one on the website."},
    }};

    if (result.empty() || result == "ok") {
        return "";
    }
    if (result == "password") {
        return step == Step::LOCKED
                   ? "The passphrase is not right."
                   : "Wrong name or password. If the account has a profile, use its code.";
    }
    if (result == "invalid" && step == Step::WEBSITE) {
        return "This code is not right. Check it.";
    }

    for (const Reason& reason : kReasons) {
        if (reason.word == result) {
            return reason.text;
        }
    }

    return "That did not work. Try again.";
}

// Goes to `step`, as if it was never open.
void go(Front& front, Step step) {
    AccountMemory& memory = front.memory().account;

    memory.step = step;
    memory.trouble = "";
    memory.fresh = true;
    front.ui().stop_editing();
}

// Copies a validated profile command for the game to take.
void send(Front& front, int id, std::string_view name = {}, std::string_view text = {}) {
    openrac_front_command command{};

    command.kind = OPENRAC_FRONT_DO_ACCOUNT;
    command.id = id;
    copy_text(command.name, sizeof command.name, name);
    copy_text(command.text, sizeof command.text, text);
    front.send(command);
}

// Sends a step to the launcher and waits for its end.
void start(Front& front, int id, std::string_view name = {}, std::string_view text = {}) {
    AccountMemory& memory = front.memory().account;

    // The hub limits UTF-8 bytes, while the editor counts characters.
    if (id == OPENRAC_FRONT_PROFILE_ADOPT && text.size() > OPENRAC_FRONT_PASSWORD_BYTES) {
        memory.trouble = explain("length", memory.step);
        memory.good = false;
        return;
    }

    // Shortening a recovery phrase or passphrase would change the player's input.
    if (text.size() >= sizeof(openrac_front_command::text)) {
        memory.trouble = "Text too long. Use up to 255 UTF-8 bytes.";
        memory.good = false;
        return;
    }

    // An empty restore or website code has the same explanation as a mistyped one.
    if ((id == OPENRAC_FRONT_PROFILE_RESTORE || id == OPENRAC_FRONT_PROFILE_WEBSITE)
        && text.empty()) {
        memory.trouble = explain("code", memory.step);
        memory.fresh = true;
        memory.good = false;
        return;
    }

    memory.doing = id + 1;
    memory.was = front.state().account.step;
    memory.trouble = "";
    front.ui().stop_editing();
    send(front, id, name, text);
}

// Goes on from a step that ended well.
void follow(Front& front, int done) {
    AccountMemory& memory = front.memory().account;
    const openrac_front_account& account = front.state().account;

    memory.forget();

    switch (done) {
        case OPENRAC_FRONT_PROFILE_CREATE:
        case OPENRAC_FRONT_PROFILE_ADOPT:
            // Naming an old profile restored with words gives it no code.
            if (!account.coded) {
                send(front, OPENRAC_FRONT_PROFILE_PLAY);
                go(front, Step::HOME);
                break;
            }

            send(front, OPENRAC_FRONT_PROFILE_SHOW_CODE);
            go(front, Step::CODE);
            memory.made = true;
            break;
        case OPENRAC_FRONT_PROFILE_RESTORE:
        case OPENRAC_FRONT_PROFILE_UNLOCK:
            if (account.phase == OPENRAC_FRONT_ACCOUNT_READY) {
                send(front, OPENRAC_FRONT_PROFILE_PLAY);
            }

            go(front, Step::HOME);
            break;
        case OPENRAC_FRONT_PROFILE_WEBSITE:
            go(front, Step::APPROVE);
            break;
        default:
            go(front, Step::HOME);
            break;
    }

    if (done == OPENRAC_FRONT_PROFILE_APPROVE) {
        memory.trouble = "You are signed in on the website.";
        memory.good = true;
    }
}

// Takes the end of the step under way.
void take_end(Front& front) {
    AccountMemory& memory = front.memory().account;
    const openrac_front_account& account = front.state().account;

    if (memory.doing == 0 || account.busy != 0 || account.step == memory.was) {
        return;
    }

    const int done = std::exchange(memory.doing, 0) - 1;
    const std::string_view result = account.result;

    memory.good = false;

    if (result == "ok") {
        follow(front, done);
    } else if (done == OPENRAC_FRONT_PROFILE_CREATE && result == "taken") {
        // It may be the player's own, from the website.
        go(front, Step::TAKEN);
    } else {
        // Approval consumes the question even when the browser code has expired.
        if (done == OPENRAC_FRONT_PROFILE_APPROVE) {
            go(front, Step::WEBSITE);
        }

        memory.trouble = explain(result, memory.step);
        memory.fresh = true;
    }
}

// A slow step can still finish after the player goes back.
bool slow_step(const Front& front) {
    const auto& account = front.state().account;

    return account.busy && std::string_view(account.result) == "slow";
}

// Draws the line under the fields: what goes on, or what went wrong.
void draw_status(Front& front, const Area& area) {
    const AccountMemory& memory = front.memory().account;

    if (memory.doing != 0 && !slow_step(front)) {
        draw_wait(front, Area{area.x, area.y + 12.0f, area.w, 8.0f});
        return;
    }

    front.paint().wrapped(
        area,
        say(slow_step(front) ? explain("slow", memory.step) : memory.trouble),
        kSmallText,
        memory.good ? theme::kFriend : theme::kWarning,
        kStatusPitch,
        Align::CENTRE
    );
}

// Draws the code in a field of its own, large enough to copy down.
void draw_code(Front& front, const Area& area) {
    const char* code = front.state().account.code;
    const Area box = area.inset(0.0f, 3.0f);

    front.paint().fill(box, theme::kField);
    front.paint().outline(box, theme::kLine);
    front.paint().text(box, code[0] != 0 ? code : "...", kCodeText, theme::kBright, Align::CENTRE);
}

// Gives a newly opened page its initial focus.
void focus_page(Ui& ui, AccountMemory& memory, const Page& page) {
    // A page opens on what to do first: its field, or the first choice.
    if (std::exchange(memory.fresh, false)) {
        // Offer the first empty field when the player has already typed a name.
        if (!page.fields.empty()) {
            // The first field is also the fallback on a retry.
            const auto empty =
                std::find_if(page.fields.begin(), page.fields.end(), [](const Field& field) {
                    return field.text->empty();
                });
            const Field& first = empty != page.fields.end() ? *empty : page.fields.front();

            ui.focus(make_id(first.label));

            // The on-screen keys would hide what the page says: the player brings them up.
            if (ui.input().device == Device::KEYBOARD) {
                ui.edit(first.label);
            }
        } else if (!page.commands.empty()) {
            ui.focus(make_id("account command", 0));
        } else if (!page.answers.empty()) {
            // The last answer is the safe choice for a confirmation.
            ui.focus(make_id(page.answers.back()));
        }
    }
}

// Draws the fields and handles Enter. Returns whether the first answer is available.
bool draw_fields(Front& front, const Page& page, bool idle, Area& area, Choice& choice) {
    Ui& ui = front.ui();
    const AccountMemory& memory = front.memory().account;

    // Both DONE and LOG OUT need a visible code. CANCEL stays available.
    bool filled = !page.code || front.state().account.code[0] != 0;

    const char* next = nullptr;

    // Each field consumes one row and its label.
    for (std::size_t n = 0; n < page.fields.size(); ++n) {
        const Field& field = page.fields[n];

        front.paint().text(area.cut_top(kFieldLabel), say(field.label), kSmallText, theme::kMuted);

        const bool done = ui.text_field(
            area.cut_top(kField),
            field.label,
            *field.text,
            field.placeholder,
            field.most,
            field.secret
        );

        area.cut_top(kFieldGap);
        // Empty codes get an explanation on submit.
        filled = filled
                 && (!field.text->empty() || memory.step == Step::RESTORE
                     || memory.step == Step::WEBSITE);

        // Enter goes to the next field, and the last one's sends them.
        if (done && idle && n + 1 < page.fields.size()) {
            next = page.fields[n + 1].label;
        } else if (done && idle && filled) {
            choice.answer = 0;
        }
    }

    // Move after drawing both fields so the password never receives the name or its Enter.
    if (next) {
        ui.focus(make_id(next));
        ui.edit(next);
    }

    return filled;
}

// Closes the box: online play goes without it, or the online menu is back.
void leave(Front& front) {
    front.memory().account.forget();
    front.ui().stop_editing();

    if (front.state().account.ask != 0) {
        send(front, OPENRAC_FRONT_PROFILE_CANCEL);
    } else {
        front.close_popup();
    }
}

// Draws `page` and returns what the player chose.
Choice draw_page(Front& front, const Page& page) {
    Ui& ui = front.ui();
    AccountMemory& memory = front.memory().account;
    const bool idle = memory.doing == 0 && !front.state().account.busy;
    const bool slow = slow_step(front);
    const bool has_answers = slow || !page.answers.empty();
    const float inside = message_width(std::min(kWidth, front.paint().picture().w - 60.0f));

    const auto lines = page.text.empty() ? std::vector<std::string>{}
                                         : front.paint().wrap(page.text, kBodyText, inside);
    const float words = static_cast<float>(lines.size()) * kPitch;

    const float fields =
        static_cast<float>(page.fields.size()) * (kFieldLabel + kField + kFieldGap);
    const float commands = static_cast<float>(page.commands.size()) * theme::kRow;

    const float high = words + 6.0f + fields + (page.code ? kCode : 0.0f) + commands + kStatus
                       + (has_answers ? theme::kAnswer : 0.0f);

    Area area = begin_message(front, "account", kWidth, high, page.title);

    focus_page(ui, memory, page);

    front.paint().wrapped(
        area.cut_top(words + 1.0f), page.text, kBodyText, theme::kGold, kPitch, Align::CENTRE
    );
    area.cut_top(5.0f);

    // Reserve the code row even while the launcher holds the profile.
    if (page.code) {
        draw_code(front, area.cut_top(kCode));
    }

    Choice choice;
    const bool filled = draw_fields(front, page, idle, area, choice);

    // Commands are the full-width menu choices.
    for (std::size_t n = 0; n < page.commands.size(); ++n) {
        const Id id = make_id("account command", n);
        const Area at = area.cut_top(theme::kRow);

        // Keep the page still until the launcher answers.
        if (ui.command(at, id, say(page.commands[n]), idle, theme::kGold)) {
            choice.command = static_cast<int>(n);
        }
    }

    const Area row = has_answers ? area.cut_bottom(theme::kAnswer) : Area{};

    draw_status(front, area);

    // The first answer submits the fields. The others let the player go back.
    for (std::size_t n = 0; !slow && n < page.answers.size(); ++n) {
        const Area at =
            answer_area(row, static_cast<int>(page.answers.size()), static_cast<int>(n));

        const char* label = page.answers[n];

        // An incomplete form can still be cancelled.
        if (ui.button(at, make_id(label), say(label), idle && (n > 0 || filled))) {
            choice.answer = static_cast<int>(n);
        }
    }

    ui.hints({{PRESS_ACCEPT, say("SELECT")}, {PRESS_BACK, say("BACK")}});

    // Leave the whole box during a long wait. The step may still finish.
    const bool back = ui.take(PRESS_BACK);

    if (slow && (ui.button(answer_area(row, 1, 0), say("BACK")) || back)) {
        ui.sound(SOUND_BACK);
        leave(front);
    } else if (idle && back) {
        ui.sound(SOUND_BACK);
        choice.back = true;
    }

    ui.end_layer();

    return choice;
}

// ---- The steps ----

// No profile yet: the three ways on.
void draw_choices(Front& front) {
    const bool asks = front.state().account.ask != 0;
    const Choice choice = draw_page(
        front,
        {.title = say("YOUR PROFILE"),
         .text = say("A profile keeps your name, friends and stats."),
         .commands = {"NEW PROFILE", "I HAVE A PROFILE", asks ? "PLAY AS A GUEST" : "CLOSE"}}
    );

    if (choice.command == 0) {
        go(front, Step::NEW);
    } else if (choice.command == 1) {
        go(front, Step::RESTORE);
    } else if (choice.command == 2 && asks) {
        send(front, OPENRAC_FRONT_PROFILE_PLAY);
    } else if (choice.command == 2 || choice.back) {
        leave(front);
    }
}

// The settings of the profile there is.
void draw_settings_of(Front& front) {
    const openrac_front_account& account = front.state().account;

    struct Setting {
        const char* label;
        Step step;
        bool offered;
    };

    const std::array<Setting, 6> settings{{
        {"SHOW MY CODE", Step::CODE, account.coded != 0},
        {"CHANGE NAME", Step::RENAME, true},
        {"SIGN IN ON THE WEBSITE", Step::WEBSITE, true},
        {"LOG OUT OTHER DEVICES", Step::OTHERS, account.others > 0},
        {"LOG OUT", Step::LEAVE, true},
        {"DELETE PROFILE", Step::DELETE, true},
    }};
    std::vector<Step> steps;
    Page page{
        .title = say("YOUR PROFILE"),
        .text = std::string(account.name) + (account.tag[0] != 0 ? " #" : "") + account.tag,
    };

    for (const Setting& setting : settings) {
        if (setting.offered) {
            page.commands.push_back(setting.label);
            steps.push_back(setting.step);
        }
    }

    const Choice choice = draw_page(front, page);

    if (choice.command >= 0) {
        const Step step = steps[static_cast<std::size_t>(choice.command)];

        if (step == Step::CODE || step == Step::LEAVE) {
            send(front, OPENRAC_FRONT_PROFILE_SHOW_CODE);
        }

        go(front, step);
    } else if (choice.back) {
        leave(front);
    }
}

void draw_home(Front& front) {
    switch (front.state().account.phase) {
        case OPENRAC_FRONT_ACCOUNT_OPENING: {
            // Only a timed-out open reaches the profile box.
            const Choice choice = draw_page(
                front,
                {.title = say("YOUR PROFILE"),
                 .text =
                     say("Your device is still opening your profile. Guest play keeps it safe."),
                 .commands = {"PLAY AS A GUEST", "BACK"}}
            );

            // The stored profile remains untouched whichever way the player goes.
            if (choice.command == 0) {
                send(front, OPENRAC_FRONT_PROFILE_PLAY);
            } else if (choice.command == 1 || choice.back) {
                leave(front);
            }

            break;
        }
        case OPENRAC_FRONT_ACCOUNT_LOCKED:
            go(front, Step::LOCKED);
            break;
        case OPENRAC_FRONT_ACCOUNT_UNNAMED:
            go(front, Step::NEW);
            break;
        case OPENRAC_FRONT_ACCOUNT_READY:
            // On the way in there is nothing left to choose.
            if (front.state().account.ask != 0) {
                send(front, OPENRAC_FRONT_PROFILE_PLAY);
            } else {
                draw_settings_of(front);
            }
            break;
        default:
            draw_choices(front);
            break;
    }
}

// A new profile takes a name and nothing else.
void draw_new(Front& front) {
    AccountMemory& memory = front.memory().account;
    const Choice choice = draw_page(
        front,
        {.title = say("NEW PROFILE"),
         .text = say("Choose your name. Other players will see it."),
         .fields = {{"NAME", &memory.name, "", kNameMost, false}},
         .answers = {"CREATE", "BACK"}}
    );

    if (choice.answer == 0) {
        start(front, OPENRAC_FRONT_PROFILE_CREATE, memory.name);
    } else if (choice.answer == 1 || choice.back) {
        // A profile without a name has nothing before this step.
        if (front.state().account.phase == OPENRAC_FRONT_ACCOUNT_UNNAMED) {
            leave(front);
        } else {
            go(front, Step::HOME);
        }
    }
}

// Sends the same website credentials from either page and clears them on Back.
void answer_adopt(Front& front, const Choice& choice, Step previous) {
    AccountMemory& memory = front.memory().account;

    // The player can return to the name or the restore code without signing in.
    if (choice.answer == 0) {
        start(front, OPENRAC_FRONT_PROFILE_ADOPT, memory.name, memory.password);
    } else if (choice.answer == 1 || choice.back) {
        memory.forget();
        go(front, previous);
    }
}

// Somebody has the name. Who registered on the website first is that somebody.
void draw_taken(Front& front) {
    AccountMemory& memory = front.memory().account;
    const Choice choice = draw_page(
        front,
        {.title = say("NEW PROFILE"),
         .text =
             say("{0} is taken. Is it your account on openrac.dev? Type its password.",
                 memory.name),
         .fields = {{"PASSWORD", &memory.password, "", kPasswordMost, true}},
         .answers = {"IT IS MINE", "OTHER NAME"}}
    );

    answer_adopt(front, choice, Step::NEW);
}

// Accepts a recovery code or the words and optional passphrase of an older profile.
void draw_restore(Front& front) {
    AccountMemory& memory = front.memory().account;
    const Choice choice = draw_page(
        front,
        {.title = say("I HAVE A PROFILE"),
         .text =
             say("Type your code. Old profile? Enter the 24 words, then your extra passphrase "
                 "if you set one."),
         .fields = {{"CODE", &memory.code, "XXXX-XXXX-XXXX-XXXX", kCodeMost, false}},
         .answers = {"RESTORE", "NO CODE", "BACK"}}
    );

    // Keep the words for corrections only while this page is open.
    if (choice.answer == 0) {
        start(front, OPENRAC_FRONT_PROFILE_RESTORE, {}, memory.code);
    } else if (choice.answer == 1) {
        memory.forget();
        go(front, Step::ADOPT);
    } else if (choice.answer == 2 || choice.back) {
        memory.forget();
        go(front, Step::HOME);
    }
}

// An account that is only on the website becomes a profile.
void draw_adopt(Front& front) {
    AccountMemory& memory = front.memory().account;
    const Choice choice = draw_page(
        front,
        {.title = say("I HAVE A PROFILE"),
         .text = say("An account from openrac.dev without a code? Type its name and password."),
         .fields =
             {{"NAME", &memory.name, "", kNameMost, false},
              {"PASSWORD", &memory.password, "", kPasswordMost, true}},
         .answers = {"SIGN IN", "BACK"}}
    );

    answer_adopt(front, choice, Step::RESTORE);
}

// The passphrase of a profile from before codes, for the last time.
void draw_locked(Front& front) {
    AccountMemory& memory = front.memory().account;
    const bool asks = front.state().account.ask != 0;
    const Choice choice = draw_page(
        front,
        {.title = say("YOUR PROFILE"),
         .text = say("Type the passphrase of your profile. It is not asked for again."),
         .fields = {{"PASSPHRASE", &memory.password, "", kCodeMost, true}},
         .answers = {"OPEN", "I FORGOT IT", asks ? "GUEST" : "CLOSE"}}
    );

    if (choice.answer == 0) {
        start(front, OPENRAC_FRONT_PROFILE_UNLOCK, {}, memory.password);
    } else if (choice.answer == 1) {
        // The website password field shares this storage with the passphrase.
        memory.forget();
        go(front, Step::RESTORE);
    } else if (choice.answer == 2 && asks) {
        memory.forget();
        send(front, OPENRAC_FRONT_PROFILE_PLAY);
    } else if (choice.answer == 2 || choice.back) {
        leave(front);
    }
}

// Releases the displayed code when the player leaves the page.
void draw_code_of(Front& front) {
    const Choice choice = draw_page(
        front,
        {.title = say("YOUR CODE"),
         .text =
             say("Write it down. It brings your profile back on any device. Do not show it "
                 "to anyone."),
         .code = true,
         .answers = {"DONE"}}
    );

    // Back cannot dismiss a new code while the launcher still holds it.
    if (choice.answer == 0
        || (choice.back && (!front.memory().account.made || front.state().account.code[0]))) {
        // The game goes online as the new profile once its code was seen.
        if (std::exchange(front.memory().account.made, false)) {
            send(front, OPENRAC_FRONT_PROFILE_PLAY);
        } else {
            send(front, OPENRAC_FRONT_PROFILE_HIDE_CODE);
        }

        go(front, Step::HOME);
    }
}

void draw_rename(Front& front) {
    AccountMemory& memory = front.memory().account;
    const Choice choice = draw_page(
        front,
        {.title = say("CHANGE NAME"),
         .text = say("You can change your name once in 30 days."),
         .fields = {{"NAME", &memory.name, "", kNameMost, false}},
         .answers = {"SAVE", "BACK"}}
    );

    if (choice.answer == 0) {
        start(front, OPENRAC_FRONT_PROFILE_RENAME, memory.name);
    } else if (choice.answer == 1 || choice.back) {
        memory.forget();
        go(front, Step::HOME);
    }
}

void draw_website(Front& front) {
    AccountMemory& memory = front.memory().account;
    const Choice choice = draw_page(
        front,
        {.title = say("SIGN IN ON THE WEBSITE"),
         .text =
             say("Choose to sign in with the game on openrac.dev, then type the code it shows."),
         .fields = {{"CODE", &memory.code, "", kWebsiteCodeMost, false}},
         .answers = {"NEXT", "BACK"}}
    );

    if (choice.answer == 0) {
        start(front, OPENRAC_FRONT_PROFILE_WEBSITE, {}, memory.code);
    } else if (choice.answer == 1 || choice.back) {
        memory.forget();
        go(front, Step::HOME);
    }
}

// The website's question. It opens on "NO", so a press too many signs nobody in.
void draw_approve(Front& front) {
    const openrac_front_account& account = front.state().account;
    const Choice choice = draw_page(
        front,
        {.title = say("SIGN IN ON THE WEBSITE"),
         .text = say("Sign in on {0} as {1}?", account.site, account.name) + ' '
                 + (account.network == 1 ? say("The browser is on your network.")
                                         : say("The browser may be on another network. Say yes "
                                               "only if it is yours.")),
         .answers = {"YES", "NO"}}
    );

    if (choice.answer == 0) {
        start(front, OPENRAC_FRONT_PROFILE_APPROVE);
    } else if (choice.answer == 1 || choice.back) {
        start(front, OPENRAC_FRONT_PROFILE_DECLINE);
    }
}

void draw_others(Front& front) {
    const Choice choice = draw_page(
        front,
        {.title = say("LOG OUT OTHER DEVICES"),
         .text = say("Your other devices will need the code again."),
         .answers = {"LOG OUT", "CANCEL"}}
    );

    if (choice.answer == 0) {
        start(front, OPENRAC_FRONT_PROFILE_OTHERS);
    } else if (choice.answer == 1 || choice.back) {
        go(front, Step::HOME);
    }
}

// Nobody can give a lost code back, so the way out shows it once more.
void draw_leave(Front& front) {
    const bool coded = front.state().account.coded != 0;
    const Choice choice = draw_page(
        front,
        {.title = say("LOG OUT"),
         .text = coded
                     ? say("Do you have your code? Without it nobody can bring this profile back.")
                     : say("Do you have your 24 words? Without them nobody can bring this profile "
                           "back."),
         .code = coded,
         .answers = {"LOG OUT", "CANCEL"}}
    );

    // Cancelling also closes the reminder, even if the code has not arrived yet.
    if (choice.answer == 0) {
        start(front, OPENRAC_FRONT_PROFILE_LEAVE);
    } else if (choice.answer == 1 || choice.back) {
        if (coded) {
            send(front, OPENRAC_FRONT_PROFILE_HIDE_CODE);
        }

        go(front, Step::HOME);
    }
}

void draw_delete(Front& front) {
    const Choice choice = draw_page(
        front,
        {.title = say("DELETE PROFILE"),
         .text =
             say("Your name, friends and stats are deleted on every device. This cannot be "
                 "undone."),
         .answers = {"DELETE", "CANCEL"}}
    );

    if (choice.answer == 0) {
        start(front, OPENRAC_FRONT_PROFILE_DELETE);
    } else if (choice.answer == 1 || choice.back) {
        go(front, Step::HOME);
    }
}

}  // namespace

void draw_account_popup(Front& front) {
    static constexpr std::array<void (*)(Front&), 13> kSteps{
        draw_home,
        draw_new,
        draw_taken,
        draw_restore,
        draw_adopt,
        draw_locked,
        draw_code_of,
        draw_rename,
        draw_website,
        draw_approve,
        draw_others,
        draw_leave,
        draw_delete,
    };

    take_end(front);
    AccountMemory& memory = front.memory().account;

    // Rebuild the code page after a change of stage or a restart.
    if (front.state().account.coded == OPENRAC_FRONT_CODE_UNSEEN && !memory.made) {
        memory.forget();
        memory.doing = 0;
        memory.made = true;
        go(front, Step::CODE);
    }

    kSteps[static_cast<std::size_t>(front.memory().account.step)](front);
}

void show_account(Front& front) {
    front.memory().account = {};
    front.show(Popup::ACCOUNT);
}

}  // namespace openrac::mpui::front

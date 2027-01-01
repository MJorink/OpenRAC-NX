// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The pad for profile_walk.py. Built only for the walk and the front end's tests.
// Only fixed labels describe the pages. The code stays in this process.

#pragma once

#include <algorithm>
#include <deque>
#include <string>
#include <string_view>
#include <utility>

#include "mpui/front/front.h"

namespace openrac::mpui::front {

class ProfileWalk {
public:
    explicit ProfileWalk(std::string name) : m_name(std::move(name)) {}

    // The last page reached, for the driver's progress report.
    std::string_view page() const { return m_page; }

    // The visible page can change while the walk still waits for the same milestone.
    std::string_view view(Front& front, const openrac_front_state& state) const {
        const auto& account = state.account;
        const auto& form = front.memory().account;

        if (state.rules.id) {
            return "server rules";
        }

        if (state.notice.id) {
            return "notice";
        }

        if (front.ui().keys_out()) {
            return "keyboard";
        }

        if (account.ask || front.popup_open()) {
            switch (form.step) {
                case AccountStep::NEW:
                    return "new profile";
                case AccountStep::CODE:
                    return "your code";
                case AccountStep::RESTORE:
                    return "restore";
                case AccountStep::LEAVE:
                    return "log out";
                default:
                    return account.ask ? "your profile" : "profile or popup";
            }
        }

        if (state.stage == OPENRAC_FRONT_STAGE_NONE) {
            return "login";
        }

        if (state.stage != OPENRAC_FRONT_STAGE_MENU || front.screen() != OPENRAC_FRONT_ONLINE) {
            return "other menu";
        }

        if (account.busy || form.doing || account.phase != OPENRAC_FRONT_ACCOUNT_READY) {
            return "online waiting for profile";
        }

        if (state.me.flags & OPENRAC_FRONT_GUEST) {
            return "online guest";
        }

        if (state.me.name != m_name || account.name != m_name) {
            return "online name mismatch";
        }

        if (account.tag != m_tag) {
            return "online tag mismatch";
        }

        return "online";
    }

    // One frame, with a release and time for the next layer to get focus after each press.
    Input frame(Front& front, const openrac_front_state& state) {
        Input input;

        if (m_rest > 0) {
            --m_rest;
            return input;
        }

        m_rest = 4;

        if (state.rules.id != 0) {
            // The disposable server may ask again on the second login.
            if (state.rules.state == OPENRAC_FRONT_RULES_READY && !state.rules.official) {
                input.presses = input.held = PRESS_ACCEPT;
            }

            return input;
        }

        if (m_keys.empty()) {
            next(front, state);
        }

        if (!m_keys.empty()) {
            input.presses = input.held = m_keys.front();
            m_keys.pop_front();
        }

        return input;
    }

private:
    // Type on the first page of the game's keys, which opens on q.
    void type(std::string_view text) {
        constexpr std::string_view kKeys = "1234567890qwertyuiopasdfghjkl'zxcvbnm,.?";
        int row = 1;
        int column = 0;

        for (char letter : text) {
            if (letter == '-') {
                continue;
            }

            if (letter >= 'A' && letter <= 'Z') {
                m_keys.push_back(PRESS_L1);
                letter = static_cast<char>(letter + ('a' - 'A'));
            }

            const auto at = kKeys.find(letter);

            if (at == std::string_view::npos) {
                m_keys.clear();
                m_page = "failed";
                return;
            }

            move(row, static_cast<int>(at / 10), PRESS_UP, PRESS_DOWN);
            move(column, static_cast<int>(at % 10), PRESS_LEFT, PRESS_RIGHT);
            m_keys.push_back(PRESS_ACCEPT);
        }

        // The keys can remember their selection across logout. Leave it on q.
        move(row, 1, PRESS_UP, PRESS_DOWN);
        move(column, 0, PRESS_LEFT, PRESS_RIGHT);
        m_keys.insert(m_keys.end(), {PRESS_BACK, PRESS_DOWN});

        // The middle answer below the code is NO CODE.
        if (m_page == "restore") {
            m_keys.push_back(PRESS_LEFT);
        }

        m_keys.push_back(PRESS_ACCEPT);
    }

    void move(int& from, int to, Press less, Press more) {
        while (from != to) {
            m_keys.push_back(from > to ? less : more);
            from += from > to ? -1 : 1;
        }
    }

    // Advance only on the expected page. In particular, never read a code from a saved profile.
    void next(Front& front, const openrac_front_state& state) {
        const auto& account = state.account;
        const auto& form = front.memory().account;
        const bool empty = account.ask && account.phase == OPENRAC_FRONT_ACCOUNT_EMPTY;
        const bool ready = account.phase == OPENRAC_FRONT_ACCOUNT_READY && account.name == m_name;

        const bool online =
            state.stage == OPENRAC_FRONT_STAGE_MENU && front.screen() == OPENRAC_FRONT_ONLINE
            && (state.me.flags & OPENRAC_FRONT_GUEST) == 0 && state.me.name == m_name;

        if (account.busy || form.doing) {
            return;
        }

        if (form.trouble[0] || form.step == AccountStep::TAKEN) {
            m_page = "failed";
        } else if (m_page == "start" && empty && form.asked && !form.fresh) {
            m_page = "new profile";
            m_keys.push_back(PRESS_ACCEPT);
        } else if (m_page == "new profile" && form.step == AccountStep::NEW && !form.fresh) {
            m_page = "name";
            m_keys.push_back(PRESS_ACCEPT);
        } else if (m_page == "name" && front.ui().keys_out()) {
            m_page = "create";
            type(m_name);
        } else if (m_page == "create" && ready && form.step == AccountStep::CODE && form.made
                   && !form.fresh && account.coded == OPENRAC_FRONT_CODE_UNSEEN && account.code[0]
                   && account.tag[0]) {
            m_page = "code";
            m_code = account.code;
            m_tag = account.tag;
            m_keys.push_back(PRESS_ACCEPT);
        } else if (m_page == "code" && ready && online && !front.popup_open()) {
            m_page = "online";
        } else if (m_page == "code" && ready && account.ask && form.step == AccountStep::CODE
                   && !form.fresh) {
            // The page can miss a press in the frame its code arrives. A player presses again.
            m_keys.push_back(PRESS_ACCEPT);
        } else if (m_page == "online" && ready && online && !front.popup_open()) {
            if (front.memory().command == 7) {
                m_page = "profile";
                m_keys.push_back(PRESS_ACCEPT);
            } else {
                m_keys.push_back(PRESS_DOWN);
            }
        } else if (m_page == "profile" && ready && front.popup_open() && !form.fresh) {
            // A new profile has no other devices.
            m_page = "log out";
            m_keys = {PRESS_DOWN, PRESS_DOWN, PRESS_DOWN, PRESS_ACCEPT};
        } else if (m_page == "log out" && form.step == AccountStep::LEAVE && !form.fresh
                   && account.code[0]) {
            m_page = "confirm";
            m_keys = {PRESS_LEFT, PRESS_ACCEPT};
        } else if (m_page == "confirm" && empty && form.asked && !form.fresh) {
            m_page = "i have a profile";
            m_keys = {PRESS_DOWN, PRESS_ACCEPT};
        } else if (m_page == "i have a profile" && form.step == AccountStep::RESTORE
                   && !form.fresh) {
            m_page = "enter code";
            m_keys.push_back(PRESS_ACCEPT);
        } else if (m_page == "enter code" && front.ui().keys_out()) {
            m_page = "restore";
            type(m_code);
            std::fill(m_code.begin(), m_code.end(), '\0');
            m_code.clear();
        } else if (m_page == "restore" && ready && online && account.tag == m_tag && !account.ask) {
            m_page = "restored";
        }
    }

    std::string m_name;
    std::string m_code;
    std::string m_tag;
    std::string_view m_page = "start";
    int m_rest = 0;
    std::deque<Press> m_keys;
};

}  // namespace openrac::mpui::front

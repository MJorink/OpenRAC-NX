// SPDX-License-Identifier: GPL-3.0-or-later
// Host integration runner: never packages or distributes the supplied disc.
#include "polaris/features/scene/disc_import.h"
#include <iostream>
#include <string>
int main(int argc,char** argv) {
    if (argc != 4 && argc != 5) { std::cerr << "usage: native-setup GAME-ID ISO DATA [CANCEL_AFTER_LEVELS]\n"; return 2; }
    try {
        const auto* game = openrac::scene::switch_game(argv[1]);
        if (!game) throw std::runtime_error(std::string(argv[1]) + " is not set up on the Switch");
        if (!openrac::scene::is_switch_disc(*game,argv[2])) throw std::runtime_error("The ISO is another game's");
        std::string last;
        openrac::scene::prepare_switch_disc(*game,argv[2],argv[3],[&](const std::string& text,unsigned n,unsigned total) {
            if (text != last) { std::cout << n << "/" << total << " " << text << std::endl; last = text; }
            return argc < 5 || text.find("Checking level ") != 0 || n < static_cast<unsigned>(std::stoi(argv[4]));
        });
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << std::endl; return 1; }
}

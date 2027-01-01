/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See room_texts.h. */
#include "room_texts.h"

#include <stdint.h>

/* English, Spanish, French, Italian, German, Portuguese, Dutch, Norwegian, Swedish, Finnish, Danish,
 * Polish, Croatian; UTF-8. The game says "tu" and "du", but "vi" in Croatian. A text for the message
 * box has room for 255 letters, GIVE_CODE for a line. */
static const char* const TEXTS[RAC5_ROOM_OWN_TEXTS][RAC5_ROOM_LANGUAGES] = {
    [RAC5_ROOM_OWN_NONE] = {"", "", "", "", "", "", "", "", "", "", "", "", ""},
    [RAC5_ROOM_OWN_GIVE_CODE] =
        {"Give it to the other player.",
         "Dásela al otro jugador.",
         "Donne-le à l'autre joueur.",
         "Dalla all'altro giocatore.",
         "Gib es dem anderen Spieler.",
         "Dá-a ao outro jogador.",
         "Geef het aan de andere speler.",
         "Gi det til den andre spilleren.",
         "Ge det till den andra spelaren.",
         "Anna se toiselle pelaajalle.",
         "Giv det til den anden spiller.",
         "Podaj je drugiemu graczowi.",
         "Dajte je drugom igraču."},
    [RAC5_ROOM_OWN_YOU] =
        {"You", "Tú", "Toi", "Tu", "Du", "Tu", "Jij", "Du", "Du", "Sinä", "Du", "Ty", "Vi"},
    [RAC5_ROOM_OWN_UNLIKE] =
        {"The two games are not alike. Both players need the same version of the game and of "
         "OpenRAC.",
         "Los dos juegos no son iguales. Ambos jugadores necesitan la misma versión del juego y de "
         "OpenRAC.",
         "Les deux jeux ne sont pas identiques. Il faut la même version du jeu et d'OpenRAC aux "
         "deux joueurs.",
         "I due giochi non sono uguali. Entrambi i giocatori hanno bisogno della stessa versione "
         "del gioco e di OpenRAC.",
         "Die beiden Spiele sind nicht gleich. Beide Spieler brauchen dieselbe Version des Spiels "
         "und von OpenRAC.",
         "Os dois jogos não são iguais. Ambos os jogadores precisam da mesma versão do jogo e do "
         "OpenRAC.",
         "De twee spellen zijn niet gelijk. Beide spelers hebben dezelfde versie van het spel en "
         "van OpenRAC nodig.",
         "De to spillene er ikke like. Begge spillerne trenger samme versjon av spillet og av "
         "OpenRAC.",
         "De två spelen är inte lika. Båda spelarna behöver samma version av spelet och av "
         "OpenRAC.",
         "Pelit eivät ole samanlaiset. Molemmat pelaajat tarvitsevat saman version pelistä ja "
         "OpenRACista.",
         "De to spil er ikke ens. Begge spillere skal have samme version af spillet og af OpenRAC.",
         "Obie gry nie są takie same. Obaj gracze potrzebują tej samej wersji gry i OpenRAC.",
         "Dvije igre nisu iste. Oba igrača trebaju istu verziju igre i OpenRAC-a."},
    [RAC5_ROOM_OWN_MODS] =
        {"Turn the mods off to play with another computer.",
         "Desactiva los mods para jugar con otro ordenador.",
         "Désactive les mods pour jouer avec un autre ordinateur.",
         "Disattiva le mod per giocare con un altro computer.",
         "Schalte die Mods aus, um mit einem anderen Computer zu spielen.",
         "Desactiva os mods para jogares com outro computador.",
         "Zet de mods uit om met een andere computer te spelen.",
         "Slå av moddene for å spille med en annen datamaskin.",
         "Stäng av moddarna för att spela med en annan dator.",
         "Poista modit käytöstä pelataksesi toisen tietokoneen kanssa.",
         "Slå mods fra for at spille med en anden computer.",
         "Wyłącz mody, aby grać z innym komputerem.",
         "Isključite modove kako biste igrali s drugim računalom."},
};

/* The letters of PAL's second alphabet, for Polish and Croatian: each its place in Unicode and its
 * byte after SECOND_ALPHABET. */
#define SECOND_ALPHABET 0x93

static const struct {
    uint16_t letter;
    uint8_t byte;
} SECOND[] = {
    {0x104, 0xC0}, {0x105, 0xE0}, {0x118, 0xC1}, {0x119, 0xE1}, {0x106, 0xC2}, {0x107, 0xE2},
    {0x141, 0xC3}, {0x142, 0xE3}, {0x143, 0xC4}, {0x144, 0xE4}, {0x15A, 0xC5}, {0x15B, 0xE5},
    {0x179, 0xC6}, {0x17A, 0xE6}, {0x17B, 0xC7}, {0x17C, 0xE7}, {0x110, 0xD0}, {0x111, 0xF1},
    {0x10C, 0xD3}, {0x10D, 0xF3}, {0x160, 0xD4}, {0x161, 0xF4}, {0x17D, 0xD5}, {0x17E, 0xF5},
};

#define SECONDS (sizeof SECOND / sizeof SECOND[0])

/* A letter's byte in the second alphabet, 0 for one that is not in it. */
static uint8_t second_byte(unsigned int letter) {
    /* Each of them. */
    for (size_t i = 0; i < SECONDS; ++i) {
        /* This one. */
        if (SECOND[i].letter == letter) {
            return SECOND[i].byte;
        }
    }

    return 0;
}

void rac5_room_letters(const char* text, char* out, size_t size) {
    const uint8_t* p = (const uint8_t*)text;
    size_t n = 0;

    /* The disc's letters are the first 256 of Unicode, which UTF-8 writes in one byte or in two, as
     * it does those of the second alphabet. */
    while (*p != 0) {
        const int two = *p >= 0xC2 && *p <= 0xC5 && (p[1] & 0xC0) == 0x80;
        const unsigned int letter = two ? (*p & 0x1Fu) << 6 | (p[1] & 0x3Fu) : *p;
        const uint8_t second = letter > 0xFF ? second_byte(letter) : 0;

        /* No room for it and for the end. */
        if (n + (second != 0 ? 2 : 1) >= size) {
            break;
        }

        /* The byte that says so comes first. */
        if (second != 0) {
            out[n++] = (char)SECOND_ALPHABET;
        }

        out[n++] = (char)(second != 0 ? second : letter > 0xFF ? '?' : letter);
        p += two ? 2 : 1;
    }

    /* The end, where there is room for one. */
    if (size > 0) {
        out[n] = 0;
    }
}

void rac5_room_own_text(enum rac5_room_own_text text, int language, char* out, size_t size) {
    const int known = language >= 0 && language < RAC5_ROOM_LANGUAGES;

    rac5_room_letters(TEXTS[text][known ? language : 0], out, size);
}

int rac5_room_reason_text(
    enum openrac_match_room_reason reason, int creating, enum rac5_room_own_text* own
) {
    *own = RAC5_ROOM_OWN_NONE;

    /* The disc has most of them. */
    switch (reason) {
        case OPENRAC_MATCH_ROOM_NO_SERVER:
            return RAC5_TEXT_NO_SERVER;
        case OPENRAC_MATCH_ROOM_NOT_FOUND:
            return RAC5_TEXT_NOT_FOUND;
        case OPENRAC_MATCH_ROOM_FULL:
            return RAC5_TEXT_GAME_FULL;
        case OPENRAC_MATCH_ROOM_LEFT:
            return RAC5_TEXT_HAS_LEFT;
        case OPENRAC_MATCH_ROOM_BROKEN:
            return RAC5_TEXT_LINE_LOST;
        case OPENRAC_MATCH_ROOM_UNLIKE:
            *own = RAC5_ROOM_OWN_UNLIKE;
            return 0;
        case OPENRAC_MATCH_ROOM_MODS:
            *own = RAC5_ROOM_OWN_MODS;
            return 0;
        default:
            return creating ? RAC5_TEXT_NOT_CREATED : RAC5_TEXT_NOT_JOINED;
    }
}

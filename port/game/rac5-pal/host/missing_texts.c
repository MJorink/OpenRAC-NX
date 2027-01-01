/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The texts that PAL's disc lacks in Polish and Croatian. The disc kept those of the PSP game's
 * online play, with which the pages for a match with another computer speak
 * (../../rac5-ntsc/host/room_texts.h), in its other eleven languages. In these two it has "?NDEF"
 * for them, which the game itself never shows. They come from here where the game looks them up. */
#include <stddef.h>
#include <string.h>

#include "game_protos.h"
#include "game_state.h"
#include "openrac/guest.h"
#include "room_texts.h"

/* The original (libraries.tsv). */
gaddr func_L01_00E7D6E8__game(int number);

/* What the disc has for a text that it lacks. */
#define NONE "?NDEF"
/* The disc's numbers of the two languages, and the settings' word with the one that is in use. */
#define POLISH 11
#define LANGUAGES 2
#define LANGUAGE (RAC5_SETTINGS + 0x3Cu)
/* Bytes of game memory for a text. */
#define TEXT_BYTES 0x80u

/* Polish and Croatian, UTF-8; the byte 0x80 is the picture of Cross, as in the disc's. */
static const struct {
    int number;
    const char* text[LANGUAGES];
} MISSING[] =
    {
        {RAC5_TEXT_JOIN_GAME, {"Dołącz do gry", "Pridružite se igri"}},
        {RAC5_TEXT_CREATE_GAME, {"Utwórz grę", "Stvorite igru"}},
        {RAC5_TEXT_DISCONNECTING, {"Rozłączanie...", "Prekidanje veze..."}},
        {RAC5_TEXT_CREATING, {"Tworzenie gry...", "Stvaranje igre..."}},
        {RAC5_TEXT_CONNECTING, {"Łączenie z grą...", "Povezivanje s igrom..."}},
        {RAC5_TEXT_STAGING_ROOM, {"Poczekalnia", "Čekaonica"}},
        {RAC5_TEXT_DELETE, {"\x80 Usuń", "\x80 Izbriši"}},
        {RAC5_TEXT_JOIN, {"\x80 Dołącz", "\x80 Pridružite se"}},
        {RAC5_TEXT_LINE_LOST, {"Utracono połączenie z siecią.", "Mrežna veza je prekinuta."}},
        {RAC5_TEXT_NO_SERVER,
         {"Nie udało się połączyć z serwerem. Sprawdź połączenie z siecią i spróbuj ponownie "
          "później.",
          "Povezivanje s poslužiteljem nije uspjelo. Provjerite mrežnu vezu i pokušajte ponovo "
          "kasnije."}},
        {RAC5_TEXT_GAME_FULL,
         {"Gra jest pełna. Spróbuj dołączyć do innej gry.",
          "Igra je puna. Pokušajte se pridružiti drugoj igri."}},
        {RAC5_TEXT_NOT_CREATED, {"Nie można utworzyć gry.", "Nije moguće stvoriti igru."}},
        {RAC5_TEXT_NOT_FOUND, {"Nie znaleziono gry.", "Igra nije pronađena."}},
        {RAC5_TEXT_ENTER_PASSWORD, {"Wpisz hasło", "Unesite zaporku"}},
        {RAC5_TEXT_WAITING, {"Oczekiwanie...", "Čekanje..."}},
        {RAC5_TEXT_NOT_JOINED,
         {"Nie udało się dołączyć do gry", "Pridruživanje igri nije uspjelo"}},
        {RAC5_TEXT_OFFLINE, {"Bez sieci", "Bez mreže"}},
};

#define TEXTS (sizeof MISSING / sizeof MISSING[0])

/* The text `number` in game memory, 0 for one that is not here. */
static gaddr missing_text(int number) {
    static gaddr places;
    const int language = GREF(int32_t, LANGUAGE) - POLISH;

    /* Another language: the game shows what it has. */
    if (language < 0 || language >= LANGUAGES) {
        return 0;
    }

    /* Made when one is needed first, and kept: several are on a page at once. */
    if (places == 0) {
        places = openrac_guest_static((uint32_t)TEXTS * TEXT_BYTES);
    }

    for (size_t i = 0; i < TEXTS; ++i) {
        const gaddr place = places + (gaddr)i * TEXT_BYTES;

        /* This one, in the language of now. */
        if (MISSING[i].number == number) {
            rac5_room_letters(MISSING[i].text[language], G(place), TEXT_BYTES);
            return place;
        }
    }

    return 0;
}

/* rac5FindText, FRONTEND + 0x01F778 of the USA release: the text of a number. */
gaddr func_L01_00E7D6E8(int number) {
    const gaddr text = func_L01_00E7D6E8__game(number);
    const gaddr ours = strcmp(G(text), NONE) == 0 ? missing_text(number) : 0;

    return ours != 0 ? ours : text;
}

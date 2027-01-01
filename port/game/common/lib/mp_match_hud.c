/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The lobby program is gone during a match. Use the resident copies of
 * FontPrint and DrawFlatBox in each player's reticle pass, alongside the
 * game's own kill and departure lines, and the game's own panels: its pause
 * menu's frame for Players, its network-error box for notices and the
 * composer. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "mp_card.h"
#include "mp_match_draw.h"
#include "mp_talk.h"
#include "mp_text.h"
#include "mpui/words.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/mp_badges.h"
#include "openrac/mp_ui.h"
#include "openrac/openrac_mod.h"
#include "ui_state.h"

#define GOLD v->in->normal
#define WHITE 0x80FFFFFFu
#define SELECTED v->in->selected
#define FOCUS v->in->focus

typedef MpView View;

static int setting(const char* name, int initial, int lo, int hi) {
    const int v = openrac_game_option(name, initial);

    return v < lo ? lo : v > hi ? hi : v;
}

static void convert(char out[129], const char* utf8) {
    mp_text_hud(out, 129, utf8, openrac_online.hud.glyphs);
}

/* Writes the text `english` in the game's language, in the bytes of its font. */
const char* mp_draw_say(char out[129], const char* english) {
    convert(out, openrac_say(english));
    return out;
}

/* FontPrint uses the selected font's kerning. Keep the natural height when
 * a long localised caption must fit a key or the right edge of a view. The
 * text's middle lies at `y`. */
float mp_draw_label(
    const View* v,
    const char* text,
    float x,
    float y,
    float limit,
    float scale,
    uint32_t colour,
    int centre
) {
    if (!*text || limit <= 0) {
        return 0;
    }

    GFRAME(str, 256);
    const size_t n = strlen(text);

    if (n >= 256) {
        return 0;
    }

    memcpy(G(str), text, n + 1);
    const float width = (float)v->game->width((int)str, (int)n, scale);
    const float sx = width > limit ? scale * limit / width : scale;
    const float used = fminf(width, limit);
    /* The game centres a line by its tallest letter. A game's own look has the lines of a list on
     * one height instead, a capital's middle at `y`, and its menus' shadow. */
    const int menu = v->in->look != NULL;
    const float away = menu ? 2 * v->scale : 1;
    const unsigned shadow = (menu ? colour >> 1 & 0x7F000000u : colour & 0xFF000000u);

    v->game->print(
        menu     ? (centre ? x - used * 0.5f : x)
        : centre ? x
                 : x + used * 0.5f,
        menu ? y - 7 * scale : y,
        sx,
        scale * 1.0769231f,
        (int)colour,
        (int)str,
        (int)n,
        menu ? 0 : 4,
        1,
        shadow,
        away,
        away
    );

    return used;
}

void mp_draw_strip(const View* v, float x, float y, float w, float h, unsigned colour) {
    v->game->box(
        (int)(y - h * 0.5f), (int)(y + h * 0.5f), (int)(x - w * 0.5f), (int)(x + w * 0.5f), colour
    );
}

/* A place in the view, in parts of the 4:3 picture SDL's pointer is given in. */
static float picture_x(const View* v, float x) {
    return (v->at.middle_x + (x - v->w * 0.5f) * v->at.shrink) / v->at.screen_w;
}

static float picture_y(const View* v, float y) {
    return (v->at.middle_y + (y - v->h * 0.5f) * v->at.shrink) / v->at.screen_h;
}

/* The GUI's own panels have the height of the game's view, in the middle of a taller one. */
static float panel_h(const View* v, float part) {
    return part * v->at.panel_h;
}

static float panel_y(const View* v, float part) {
    return v->h / 2 + panel_h(v, part - 0.5f);
}

/* Publish the same geometry SDL will test. */
void mp_draw_hit(const View* v, int action, float x, float y, float w, float h) {
    v->hits[action] = (struct openrac_chat_hit){picture_x(v, x),
                                                picture_y(v, y),
                                                w * v->at.shrink / (2 * v->at.screen_w),
                                                h * v->at.shrink / (2 * v->at.screen_h)};
}

/* The row the cursor is on. */
static void focus(const View* v, float x, float y, float w, float h) {
    const mp_match_look* look = v->in->look;

    if (look && look->selected) {
        look->selected(v, x - w / 2, y - h / 2, x + w / 2, y + h / 2);
    } else {
        mp_draw_strip(v, x, y, w, h, FOCUS);
    }
}

static void button(
    const View* v, int action, const char* text, float x, float y, float w, float h, int selected
) {
    mp_draw_hit(v, action, x, y, w, h);

    if (selected) {
        focus(v, x, y, w - 1, h - 1);
    }

    mp_draw_label(v, text, x, y, w - 4, 0.68f * v->scale, selected ? SELECTED : GOLD, 1);
}

/* A team's colour for text over the picture. The game's own is dark on grass and dirt: a third
 * brighter, then part of the way to white, which the darkest two need to be read at all. */
uint32_t mp_draw_team_text(const View* v, int team) {
    const uint32_t ink = (uint32_t)v->game->team(team);
    uint32_t light = ink & 0xFF000000u;

    for (int shift = 0; shift < 24; shift += 8) {
        const uint32_t part = (ink >> shift & 255) * 4 / 3;
        const uint32_t bright = part < 255 ? part : 255;

        light |= (bright + (255 - bright) * 3 / 8) << shift;
    }

    return light;
}

/* FontPrint as the game's own lines call it: left-aligned from the top, over
 * the game's shadow. A row wider than `limit` is narrowed to fit. */
static float line_print(
    const View* v, const char* text, float x, float y, float limit, float scale, uint32_t colour
) {
    const size_t n = strlen(text);

    if (!n || n >= 256 || limit <= 0) {
        return 0;
    }

    GFRAME(str, 256);
    memcpy(G(str), text, n + 1);
    const float width = (float)v->game->width((int)str, (int)n, scale);
    const float sx = width > limit ? scale * limit / width : scale;

    v->game
        ->print(x, y, sx, scale, (int)colour, (int)str, (int)n, 0, 1, colour & 0xFF000000u, 1, 1);

    return fminf(width, limit);
}

/* Glyphs take full picture coordinates. Map text and boxes use the current view's origin. */
static void badge(const View* v, int id, float x, float y, float size, uint32_t ink) {
    openrac_mp_badge(id, x + v->at.corner_x, y + v->at.corner_y, size, ink);
}

static void team_badge(const View* v, int team, float x, float y, float size, uint32_t ink) {
    badge(v, mpui_team_badge(team), x, y, size, ink);
}

/* A hidden card has only the crossed eye. Give an unfamiliar system room for its name. */
static float card_badges(
    const View* v,
    const struct openrac_player_card* card,
    float x,
    float y,
    float size,
    float label_width,
    uint32_t ink
) {
    const mpui_card_marks marks =
        mpui_marks(card->visibility, card->platform, card->input, card->other);
    const float step = size * 0.92f;

    badge(v, marks.platform, x + step / 2, y, size, ink);
    float used = step;

    if (marks.input != MPUI_NONE) {
        badge(v, marks.input, x + used + step / 2, y, size, ink);
        used += step;
    }

    if (*marks.label) {
        used += mp_draw_label(v, marks.label, x + used, y, label_width, size / 24, ink, 0);
    }

    /* The pictures fill their cells: keep the text clear of the last one. */
    return used + 2 + size * 0.25f;
}

/* Place the accent over the actual kerned glyph. FontPrint can narrow long lines in x only. */
static void accents(
    const View* v,
    const char* text,
    const uint8_t* marks,
    float x,
    float y,
    float limit,
    float scale,
    uint32_t ink
) {
    const int n = (int)strlen(text);

    if (n < 1 || n >= 256 || limit <= 0 || !marks) {
        return;
    }

    int first = 0;

    while (first < n && !marks[first]) {
        ++first;
    }

    if (first == n) {
        return;
    }

    GFRAME(str, 256);
    memcpy(G(str), text, (size_t)n + 1);
    const float width = (float)v->game->width((int)str, n, scale);
    const float squeeze = width > limit ? limit / width : 1;

    for (int i = first; i < n; ++i) {
        const int mark = marks[i];

        if (!mark) {
            continue;
        }

        char* bytes = G(str);

        bytes[i] = 0;
        const float left = i ? (float)v->game->width((int)str, i, scale) : 0;

        bytes[i] = text[i];
        bytes[i + 1] = 0;
        const float right = (float)v->game->width((int)str, i + 1, scale);

        bytes[i + 1] = text[i + 1];
        const int lower = text[i] >= 'a' && text[i] <= 'z';
        float cy = y + (lower ? 2.5f : 0.5f) * scale;
        float fraction = 0.5f;

        if (mark == MP_OGONEK) {
            cy = y + 13 * scale;
            fraction = 0.72f;
        } else if (mark == MP_STROKE) {
            cy = y + 7 * scale;
            fraction = lower ? 0.5f : 0.28f;
        }

        const float cx = x + (left + fraction * (right - left)) * squeeze;

        badge(v, MPUI_ACCENT + mark - 1, cx, cy, 6 * scale, ink);
    }
}

/* Centre a player-supplied caption and its marks with a single fit calculation. */
static void marked_label(
    const View* v,
    const char* text,
    const uint8_t* marks,
    float x,
    float y,
    float limit,
    float size,
    unsigned ink
) {
    const float used = mp_draw_label(v, text, x, y, limit, size, ink, 1);

    accents(v, text, marks, x - used / 2, y - 7 * size, limit, size, ink);
}

float mp_draw_words(
    const View* v,
    const char* utf8,
    float x,
    float y,
    float limit,
    float scale,
    uint32_t colour,
    int centre
) {
    char text[129];
    uint8_t marks[129];

    mp_text_marked(text, marks, sizeof text, utf8, openrac_online.hud.glyphs);
    const float used = mp_draw_label(v, text, x, y, limit, scale, colour, centre);

    accents(v, text, marks, centre ? x - used / 2 : x, y - 7 * scale, limit, scale, colour);

    return used;
}

static void feed_background(
    const View* v, float left, float width, float y, float pitch, unsigned alpha
) {
    if (alpha) {
        mp_draw_strip(v, left + width / 2, y + pitch / 2, width, pitch, (alpha << 24) | 0x140C08u);
    }
}

/* Select the longest complete run that fits. Prefer a nearby space to splitting a word. */
static int fit_run(const View* v, const char* bytes, float width, float size) {
    GFRAME(str, 144);
    const int n = (int)strlen(bytes);

    memcpy(G(str), bytes, (size_t)n + 1);

    if (v->game->width((int)str, n, size) <= width) {
        return n;
    }

    int at = 0, word = 0;

    while (at < n) {
        const int end = at + ((uint8_t)bytes[at] >= 128 ? 2 : 1);

        if (end > n) {
            break;
        }

        GREF(char, str + end) = 0;
        const float used = (float)v->game->width((int)str, end, size);

        GREF(char, str + end) = bytes[end];

        if (at && used > width) {
            break;
        }

        at = end;

        if (bytes[at - 1] == ' ') {
            word = at;
        }
    }

    return word > at / 2 ? word : at;
}

typedef struct {
    float left, width, pitch, scale, top;
    int background;
} Feed;

/* Return the space taken by the sender, including the team marker and both device icons. */
static float sender_label(
    const View* v, const Feed* f, const struct openrac_chat_line* line, float y, unsigned fade
) {
    if (!line->sender) {
        return 0;
    }

    const int team = (unsigned)line->team < MPUI_TEAMS;
    const unsigned ink = team ? (unsigned)v->game->team(line->team) : GOLD;
    const unsigned mark_ink = (ink & 0xFFFFFF) | (((ink >> 24) * fade / 256) << 24);

    const unsigned name_ink =
        ((team ? mp_draw_team_text(v, line->team) : GOLD) & 0xFFFFFF) | (mark_ink & 0xFF000000u);
    const float mid = y + f->pitch * 0.45f;
    float x = f->left;
    const int plain = v->in->look && v->in->look->plain_names;

    if (team && !plain) {
        team_badge(v, line->team, x + f->pitch / 2, mid, f->pitch, mark_ink);
        x += f->pitch;
    }

    if (!plain) {
        x += card_badges(
            v,
            &line->card,
            x,
            mid,
            f->pitch,
            f->width * 0.14f,
            (GOLD & 0xFFFFFFu) | ((fade / 2) << 24)
        );
    }

    char prefix[192] = {0};
    uint8_t marks[192] = {0};

    if (line->channel == 2) {
        snprintf(prefix, sizeof prefix, "%s ", mp_hud_caption(v->game, 0x1631, "TEAM"));
    }

    const size_t start = strlen(prefix);

    mp_text_marked(
        prefix + start,
        marks + start,
        sizeof prefix - start - 2,
        line->name,
        openrac_online.hud.glyphs
    );
    const size_t end = strlen(prefix);

    memcpy(prefix + end, ": ", 3);
    const float limit = f->width * 0.32f;
    const float used = line_print(v, prefix, x, y, limit, f->scale, name_ink);

    accents(v, prefix, marks, x, y, limit, f->scale, name_ink);

    return x + used - f->left;
}

/* Wrap from the start of a message. If it has to fit one last row, retain the whole text. */
static float message(
    const View* v, const Feed* f, const struct openrac_chat_line* line, float y, unsigned fade
) {
    char body[129];
    uint8_t marks[129];

    mp_text_marked(body, marks, sizeof body, line->text, openrac_online.hud.glyphs);
    const unsigned ink = line->sender ? v->in->kill_ink : v->in->notice_ink;
    const unsigned colour = (ink & 0xFFFFFF) | (((ink >> 24) * fade / 256) << 24);
    int starts[129] = {0}, rows = 0;
    const int n = (int)strlen(body);
    const float continuation = f->width - 8;
    const int plain = v->in->look && v->in->look->plain_names;

    while (starts[rows] < n && rows < 128) {
        const int at = starts[rows];

        const float width =
            !rows && line->sender ? f->width * (plain ? 0.62f : 0.46f) : continuation;
        const int fit = fit_run(v, body + at, width, f->scale);

        ++rows;
        starts[rows] = !fit || y - rows * f->pitch < f->top ? n : at + fit;
    }

    if (!rows) {
        return y;
    }

    y -= (rows - 1) * f->pitch;
    const unsigned bg = fade * f->background / 256;

    for (int i = 0; i < rows; ++i) {
        const int at = starts[i];
        const float top = y + i * f->pitch;

        feed_background(v, f->left, f->width, top, f->pitch, bg);
        const float indent = i ? 8 : sender_label(v, f, line, top, fade);
        const float room = f->width - indent;
        const char next = body[starts[i + 1]];

        body[starts[i + 1]] = 0;
        line_print(v, body + at, f->left + indent, top, room, f->scale, colour);
        accents(v, body + at, marks + at, f->left + indent, top, room, f->scale, colour);
        body[starts[i + 1]] = next;
    }

    return y - f->pitch;
}

/* The game owns the kills below the feed and the ammo above it. History scrolls by message. */
void mp_draw_feed(const View* v, float last, float top) {
    struct openrac_chat_editor* c = v->edit;
    const int only = openrac_game_option("game_quick_only", 0);
    const int duration = setting("game_chat_seconds", 8, 2, 30) * 1000;
    const int64_t now = openrac_online.now();

    if (!mp_talk_present(now)) {
        return;
    }

    const float size = setting("game_chat_size", 100, 75, 160) / 100.0f;
    const float pitch = (v->views == 2 ? 12 : 16) * size;
    const float left = c->open ? v->w * 0.1f : 14 - v->at.side;
    const float width = c->open ? v->w - 2 * left : v->w * 0.61f + v->at.side;

    const Feed f =
        {left,
         width,
         pitch,
         (v->views == 2 ? 0.68f : 0.95f) * size,
         top,
         c->open ? 0 : setting("game_chat_background", 0, 0, 100)};
    const int limit = c->open ? 64 : setting("game_chat_lines", 5, 1, 10);
    int count = 0, indices[64];

    for (int i = openrac_online.lines - 1; i >= 0 && count < limit; --i) {
        const struct openrac_chat_line* line = openrac_online.history + i;

        if (!c->open && now - line->shown >= duration) {
            break;
        }

        if (!only || !line->sender || line->quick >= 0) {
            indices[count++] = i;
        }
    }

    if (!c->open || c->offset >= count) {
        c->offset = c->open && count ? count - 1 : 0;
    }

    float y = last - pitch;

    for (int i = c->offset; i < count && y >= top; ++i) {
        const struct openrac_chat_line* line = openrac_online.history + indices[i];
        const int64_t left_ms = duration - (now - line->shown);
        const unsigned fade = c->open || left_ms >= 1000 ? 256 : (unsigned)left_ms * 256 / 1000;

        if (fade >= 2) {
            y = message(v, &f, line, y, fade);
        }
    }
}

/* The four rows and the six captions of the game's own chat keyboard. The map uses the console's cached keys, including
 * alternate character pages. */
static void keyboard(const View* v, float y, float pitch) {
    const struct openrac_chat_editor* c = v->edit;
    const float mid = v->w / 2, w = v->w * 0.8f;
    static const int counts[] = {12, 12, 11, 10};
    int k = 0;

    for (int row = 0; row < 4; row++) {
        const float step = w / 12;

        for (int i = 0; i < counts[row]; ++i, ++k) {
            char key[129];

            convert(key, openrac_online.hud.keys[c->page][k]);
            button(
                v,
                k,
                key,
                mid + (i - (counts[row] - 1) * 0.5f) * step,
                y + row * pitch,
                step,
                pitch,
                c->choice == k
            );
        }
    }

    static const int ids[] = {0x11C4, 0x11C3, 0x11C2, 0x1397, 0x1396, 0x1398};

    static const char* const captions[] = {"SHIFT", "CAPS", "SPACE", "DONE", "DEL", "CANCEL"};

    for (int i = 0; i < 6; i++) {
        const int id = OPENRAC_CHAT_SHIFT + i;

        button(
            v,
            id,
            mp_hud_caption(v->game, ids[i], captions[i]),
            mid + (i - 2.5f) * w / 6,
            y + 4 * pitch,
            w / 6,
            pitch,
            c->choice == id
        );
    }
}

const char* mp_draw_phrase(const View* v, int row, char direction[129]) {
    static const char* const DIRECTIONS[] =
        {"compass|N",
         "compass|NE",
         "compass|E",
         "compass|SE",
         "compass|S",
         "compass|SW",
         "compass|W",
         "compass|NW"};
    const int id = v->edit->order[row];

    if ((unsigned)id >= 8) {
        return NULL;
    }

    mp_draw_say(direction, DIRECTIONS[row]);
    const char* phrase = openrac_online.hud.phrases[id];

    if (!*phrase || openrac_game_option("game_quick_only", 0)) {
        phrase = openrac_online.quick[id];
    }

    return phrase;
}

/* The lobby's own screen of phrases is not here. Give the eight saved commands the same
 * single selection and gold rows in the map's HUD. */
static void commands(const View* v, float y, float pitch) {
    const struct openrac_chat_editor* c = v->edit;

    for (int i = 0; i < 8; i++) {
        char item[144];
        uint8_t marks[144] = {0};
        char direction[129];
        const char* phrase = mp_draw_phrase(v, i, direction);

        if (!phrase) {
            continue;
        }

        const int start = snprintf(item, sizeof item, "%s   ", direction);

        mp_text_marked(
            item + start, marks + start, sizeof item - start, phrase, openrac_online.hud.glyphs
        );
        const float x = v->w * (i % 2 ? .7f : .3f), cy = y + i / 2 * pitch;
        const float width = v->w * .39f;

        mp_draw_hit(v, i, x, cy, width, pitch);

        if (c->choice == i) {
            focus(v, x, cy, width - 1, pitch - 1);
        }

        marked_label(
            v, item, marks, x, cy, width - 4, .68f * v->scale, c->choice == i ? SELECTED : GOLD
        );
    }

    button(
        v,
        OPENRAC_CHAT_CANCEL,
        mp_hud_caption(v->game, 0x1398, "CANCEL"),
        v->w / 2,
        y + 4 * pitch,
        v->w * 0.3f,
        pitch,
        0
    );
}

/* Players, during a match. Player Details belongs to the lobby, so the
 * map's own pause menu takes its place: the same frame, highlight, entry
 * colours, cursor and sounds, with
 * the shown player as its first line and L1 / R1 to step between players.
 * An entry that does not apply is greyed and the cursor passes over it.
 * Leave room above the frame for the public card. */
static void roster(const View* v) {
    const struct openrac_chat_editor* c = v->edit;
    const mp_match_look* look = v->in->look;

    const struct openrac_chat_member* player = mp_card_player(c->player);

    if (player && player->account != c->account) {
        player = NULL;
    }

    char name[129], title[160], rows[MP_PANEL_ROWS][64];
    uint32_t title_colour = GOLD, colours[MP_PANEL_ROWS];

    if (player) {
        convert(name, player->name);
        const int more = openrac_online.count > 1;

        snprintf(title, sizeof title, more ? "\x14  %s  \x15" : "%s", name);

        if ((unsigned)player->team < MPUI_TEAMS) {
            title_colour = mp_draw_team_text(v, player->team);
        }

        const float cy = panel_y(v, .22f);

        if (!look || !look->plain_names) {
            team_badge(
                v,
                player->team,
                v->w * .43f,
                cy,
                20 * v->scale,
                (unsigned)player->team < MPUI_TEAMS ? (unsigned)v->game->team(player->team) : GOLD
            );
            card_badges(v, &player->card, v->w * .46f, cy, 20 * v->scale, v->w * .16f, GOLD);
        }
    } else {
        mp_draw_say(title, "Player left");
    }

    char text[129];

    snprintf(
        rows[0], 64, "%s", mp_draw_say(text, player && player->muted ? "UNMUTE CHAT" : "MUTE CHAT")
    );
    const int voice_muted = openrac_roster_row(player, OPENRAC_ROSTER_MUTE_VOICE)
                            && openrac_online.voice_mute(player, 0);
    snprintf(rows[1], 64, "%s", mp_draw_say(text, voice_muted ? "UNMUTE VOICE" : "MUTE VOICE"));
    snprintf(rows[2], 64, "%s", mp_hud_caption(v->game, 0x1398, "CANCEL"));
    const char* const texts[MP_PANEL_ROWS] = {rows[0], rows[1], rows[2]};
    static const int actions[MP_PANEL_ROWS] =
        {OPENRAC_CHAT_MUTE, OPENRAC_CHAT_MUTE_VOICE, OPENRAC_CHAT_CANCEL};

    for (int i = 0; i < MP_PANEL_ROWS; ++i) {
        colours[i] = !openrac_roster_row(player, i) ? v->in->disabled
                     : i == c->choice               ? v->in->selected
                                                    : v->in->normal;
        mp_draw_hit(
            v,
            actions[i],
            MP_PANEL_X * v->w,
            panel_y(v, v->in->highlight_y(i, v->views)),
            MP_PANEL_W * v->w,
            panel_h(v, v->in->highlight_h(v->views))
        );
    }

    if (openrac_online.count > 1) {
        mp_draw_hit(
            v,
            OPENRAC_CHAT_OLDER,
            0.31f * v->w,
            panel_y(v, v->in->title_y()),
            0.1f * v->w,
            panel_h(v, v->in->highlight_h(v->views))
        );
        mp_draw_hit(
            v,
            OPENRAC_CHAT_NEWER,
            0.69f * v->w,
            panel_y(v, v->in->title_y()),
            0.1f * v->w,
            panel_h(v, v->in->highlight_h(v->views))
        );
    }

    if (v->in->players
        && v->in->players(v->local, title, title_colour, texts, colours, c->choice)) {
        return;
    }

    /* No GUI to reach: the same places in the network-error box's frame. */
    const float panel_top = panel_y(v, 0.37f), panel_bottom = panel_y(v, 0.632f);

    if (look && look->panel) {
        look->panel(v, v->w * 0.27f, panel_top, v->w * 0.73f, panel_bottom);
    } else {
        v->in->box(
            v->game, (int)panel_top, (int)panel_bottom, (int)(v->w * 0.27f), (int)(v->w * 0.73f)
        );
    }

    mp_draw_label(
        v, title, v->w / 2, panel_y(v, v->in->title_y()), v->w * 0.42f, v->scale, title_colour, 1
    );

    for (int i = 0; i < MP_PANEL_ROWS; ++i) {
        const float y = panel_y(v, v->in->row_y(i));

        if (i == c->choice) {
            focus(
                v,
                MP_PANEL_X * v->w,
                panel_y(v, v->in->highlight_y(i, v->views)),
                MP_PANEL_W * v->w,
                panel_h(v, v->in->highlight_h(v->views))
            );
        }

        mp_draw_label(v, texts[i], v->w / 2, y, v->w * 0.42f, v->scale, colours[i], 1);
    }
}

/* Match hud_label's centred, width-limited run. A UTF-8 character can
 * disappear or become a two-byte disc glyph. Measure converted prefixes
 * with the map's font so pointers and the pad share one insertion point. */
void mp_draw_caret(
    const View* v, const char* draft, float mid, float y, float limit, float pitch, float scale
) {
    struct openrac_chat_editor* c = v->edit;
    GFRAME(str, 144);
    memcpy(G(str), draft, strlen(draft) + 1);
    const float width = *draft ? (float)v->game->width((int)str, (int)strlen(draft), scale) : 0;
    const float used = fminf(width, limit);
    const float left = mid - used * 0.5f;
    float places[129];

    c->edit_y = picture_y(v, y);
    c->edit_half_h = pitch * 0.5f * v->at.shrink / v->at.screen_h;
    places[0] = left;
    c->edit_x[0] = picture_x(v, left);
    char prefix[129], encoded[129];

    for (int at = 1; c->text[at - 1] && width > 0; ++at) {
        if (((unsigned char)c->text[at] & 0xC0) == 0x80) {
            continue;
        }

        memcpy(prefix, c->text, (size_t)at);
        prefix[at] = 0;
        convert(encoded, prefix);
        const int n = (int)strlen(encoded);

        memcpy(G(str), encoded, (size_t)n + 1);
        const float x = n ? (float)v->game->width((int)str, n, scale) : 0;

        places[at] = left + x * used / width;
        c->edit_x[at] = picture_x(v, places[at]);
    }

    if (width > 0 && c->caret >= 0 && c->caret <= 128 && c->anchor >= 0 && c->anchor <= 128) {
        const float x = places[c->caret], anchor = places[c->anchor];

        if (x != anchor) {
            mp_draw_strip(v, (x + anchor) * 0.5f, y, fabsf(x - anchor), pitch - 2, FOCUS);
        }

        mp_draw_strip(v, x, y, 2, pitch * 0.8f, GOLD);
    }
}

/* The composer sits in one of the network-error box's panels
 * (the chamfered body and the HUD's gold frame), the
 * draft in a smaller one inside it, as Player Details nests its fields. */
static void composer(const View* v) {
    const struct openrac_chat_editor* c = v->edit;

    if (c->player) {
        roster(v);
        return;
    }

    if (v->in->look && v->in->look->composer) {
        v->in->look->composer(v);
        return;
    }

    const float mid = v->w * 0.5f;
    const float pitch = fminf(v->h * 0.081f, 25 * v->scale);
    const float top = v->h * 0.105f;
    const float start = v->h * 0.89f - pitch * 4.5f;
    const float bar = start - pitch;

    v->in->box(
        v->game,
        (int)(top - pitch * 0.35f),
        (int)(start + pitch * 4.85f),
        (int)(v->w * 0.07f),
        (int)(v->w * 0.93f)
    );

    if (openrac_online.count) {
        button(
            v,
            OPENRAC_CHAT_PLAYERS,
            mp_hud_caption(v->game, 0x1005, "PLAYERS"),
            v->w * 0.58f,
            top + pitch / 2,
            v->w * 0.18f,
            pitch,
            0
        );
    }

    button(v, OPENRAC_CHAT_OLDER, "<<", v->w * 0.74f, top + pitch / 2, v->w * 0.1f, pitch, 0);
    button(v, OPENRAC_CHAT_NEWER, ">>", v->w * 0.85f, top + pitch / 2, v->w * 0.1f, pitch, 0);
    button(
        v,
        OPENRAC_CHAT_CHANNEL,
        c->team ? mp_hud_caption(v->game, 0x1631, "TEAM") : mp_hud_caption(v->game, 0x1178, "All"),
        v->w * 0.16f,
        top + pitch / 2,
        v->w * 0.14f,
        pitch,
        c->team
    );

    if (openrac_online.extended && !openrac_game_option("game_quick_only", 0)) {
        button(
            v,
            OPENRAC_CHAT_SWITCH,
            c->quick ? mp_hud_caption(v->game, 0xFDF, "KEYBOARD")
                     : mp_hud_caption(v->game, 0xFD3, "Message List"),
            v->w * 0.36f,
            top + pitch / 2,
            v->w * 0.24f,
            pitch,
            0
        );
    }

    mp_draw_feed(v, bar - pitch / 2 - 2, top + pitch + 2);
    v->in->box(
        v->game,
        (int)(bar - pitch * 0.45f),
        (int)(bar + pitch * 0.45f),
        (int)(v->w * 0.11f),
        (int)(v->w * 0.89f)
    );
    char draft[129];
    uint8_t marks[129];

    mp_text_marked(draft, marks, sizeof draft, c->text, openrac_online.hud.glyphs);

    if (!c->quick && !c->rejected) {
        mp_draw_caret(v, draft, mid, bar, v->w * .76f, pitch, .72f * v->scale);
    }

    const char* text = c->rejected ? mp_hud_caption(v->game, 0x130C, "Not sent")
                       : c->quick  ? mp_hud_caption(v->game, 0xFD3, "Message List")
                       : *draft    ? draft
                                   : mp_hud_caption(v->game, 0xF84, "Chat Message");

    if (text == draft) {
        marked_label(v, draft, marks, mid, bar, v->w * .76f, .72f * v->scale, WHITE);
    } else {
        mp_draw_label(
            v, text, mid, bar, v->w * .76f, .72f * v->scale, c->rejected ? 0x806060FF : WHITE, 1
        );
    }

    const int input = openrac_online.input;

    const char* typing = openrac_online.hud.system_keyboard ? "Tap the message for your keyboard"
                                                            : "Tap keys, then Done";
    const char* prompt = input == 5   ? (c->quick ? "Tap a message to send" : typing)
                         : input == 4 ? (c->quick ? "1-8 Send    F2 Players    Esc Close"
                                                  : "Enter Send    F2 Players    Esc Close")
                         : c->wheel   ? "Right stick to choose    Release to send"
                         : input == 1 ? "Cross Choose    L3 Channel    Circle Close"
                         : input == 2 ? "B Choose    L stick Channel    A Close"
                                      : "A Choose    L stick Channel    B Close";
    char shown[129];

    mp_draw_label(
        v, mp_draw_say(shown, prompt), mid, v->h * .956f, v->w * .8f, .72f * v->scale, GOLD, 1
    );

    if (c->quick) {
        commands(v, start, pitch);
    } else {
        keyboard(v, start, pitch);
    }
}

/* A sliver stays visible on an empty meter. The bar tracks the decoded peak of this player. */
static void level_bar(const View* v, float x, float y, float width, float level, unsigned ink) {
    const float h = 2;

    mp_draw_strip(v, x + width / 2, y, width, h, 0x500C0806u);
    const float fill = width * sqrtf(fminf(1, fmaxf(0, level)));

    if (fill >= 1) {
        mp_draw_strip(v, x + fill / 2, y, fill, h, ink);
    }
}

/* Keep speaker rows wholly to the right of chat, clear of ammo and the bottom-right radar. */
static void radio(const View* v) {
    const struct openrac_match_hud* hud = &openrac_online.hud;
    const float s = v->scale;
    const float x = v->w * 0.66f + v->at.beside_match;
    const float w = v->w * 0.31f;
    float y = v->h * 0.29f;
    const float pitch = 20 * s;

    if (hud->talk) {
        char text[129];
        const float cx = v->w * 0.71f + v->at.side;
        const float cy = v->h * 0.09f;

        button(
            v,
            OPENRAC_CHAT_TALK,
            mp_draw_say(text, hud->held ? "Talking" : "Hold to talk"),
            cx,
            cy,
            78 * s,
            34 * s,
            hud->held
        );
        badge(v, MPUI_MIC, cx - 45 * s, cy, 17 * s, hud->held ? WHITE : GOLD);
    }

    if (hud->mic_off || hud->udp_blocked) {
        badge(
            v,
            hud->udp_blocked ? MPUI_WARNING : MPUI_MIC_OFF,
            x + w - 9 * s,
            y - pitch,
            18 * s,
            GOLD
        );
    }

    /* Touch controls and warnings stay available without the speaker list. */
    if (!openrac_game_option("game_voice_overlay", 1)) {
        return;
    }

    if (v->in->look && v->in->look->voices) {
        MpVoice rows[MP_VOICE_ROWS];
        int count = 0;

        for (int i = 0; i < openrac_online.count && count < MP_VOICE_ROWS; ++i) {
            const struct openrac_chat_member* p = openrac_online.members + i;
            const int waiting = p->session == openrac_online.session && hud->waiting;

            if (p->speaking || waiting) {
                rows[count++] = (MpVoice){p->name,
                                          (unsigned)p->team < MPUI_TEAMS ? p->team : -1,
                                          waiting,
                                          waiting ? 0 : hud->levels[i]};
            }
        }

        if (count) {
            v->in->look->voices(v, rows, count);
        }

        return;
    }

    int shown = 0;

    for (int i = 0; i < openrac_online.count && shown < 5; ++i) {
        const struct openrac_chat_member* p = openrac_online.members + i;
        const int waiting = p->session == openrac_online.session && hud->waiting;

        if ((!p->speaking && !waiting) || y + pitch / 2 > v->h * 0.68f) {
            continue;
        }

        const unsigned ink = waiting                          ? v->in->disabled
                             : (unsigned)p->team < MPUI_TEAMS ? (unsigned)v->game->team(p->team)
                                                              : WHITE;
        mp_draw_strip(v, x + w / 2, y, w, pitch - 1, 0x580E0B09u);
        badge(v, MPUI_TALKING, x + 9 * s, y, 16 * s, waiting ? ink : GOLD);
        float next = x + 18 * s;

        if ((unsigned)p->team < MPUI_TEAMS) {
            team_badge(v, p->team, next + 6 * s, y, 12 * s, ink);
            next += 13 * s;
        }

        next += card_badges(v, &p->card, next, y, 14 * s, w * 0.22f, waiting ? ink : GOLD);
        float available = x + w - next - 5;

        if (waiting) {
            const float width = fminf(42 * s, available * .45f);
            char text[129];

            mp_draw_label(
                v, mp_draw_say(text, "Waiting"), next + available - width, y, width, .6f * s, ink, 0
            );
            available -= width + 1;
        }

        char name[129];
        uint8_t marks[129];

        mp_text_marked(name, marks, sizeof name, p->name, hud->glyphs);
        const unsigned name_ink =
            !waiting && (unsigned)p->team < MPUI_TEAMS ? mp_draw_team_text(v, p->team) : ink;
        marked_label(
            v, name, marks, next + available / 2, y - 2 * s, available, .72f * s, name_ink
        );
        level_bar(v, next, y + 6 * s, available, waiting ? 0 : hud->levels[i], ink);
        y += pitch;
        ++shown;
    }
}

/* Voice absent, muted and currently speaking are distinct even without team colour. */
int mp_draw_voice(const struct openrac_chat_member* p) {
    if (!p || p->voice != 2) {
        return MPUI_MIC_OFF;
    }

    if (p->session == openrac_online.session) {
        if (openrac_online.hud.mic_off || openrac_online.hud.udp_blocked) {
            return MPUI_MIC_OFF;
        }
    } else if (openrac_online.voice_mute && openrac_online.voice_mute(p, 0)) {
        return MPUI_QUIET;
    }

    return p->speaking ? MPUI_TALKING : MPUI_SOUND;
}

/* An empty scale means no sample has arrived for this player. */
static void strength(const View* v, float x, float y, float pitch, int ms) {
    const int bars = mpui_signal(ms);

    for (int i = 0; i < 4; ++i) {
        const float h = pitch * (0.17f + i * 0.13f);

        mp_draw_strip(
            v, x + (i - 1.5f) * 4, y + pitch * .28f - h / 2, 3, h, i < bars ? GOLD : 0x45433D34u
        );
    }
}

/* A column that counts seconds reads as minutes and seconds. */
static void amount(char* out, size_t size, int n, int clock) {
    if (clock) {
        snprintf(out, size, "%d:%02d", n / 60, n % 60);
    } else {
        snprintf(out, size, "%d", n);
    }
}

/* All columns share their centres with the headings and the team totals. */
static void points(
    const View* v, const MpBoard* b, mpui_score score, float y, float scale, unsigned ink
) {
    char number[16];

    amount(number, sizeof number, score.score, b->clocks & 1u);
    mp_draw_label(v, number, v->w * .57f, y, v->w * .10f, scale, ink, 1);
    amount(number, sizeof number, score.deaths, b->clocks & 2u);
    mp_draw_label(v, number, v->w * .70f, y, v->w * .11f, scale, ink, 1);
}

static void player_row(const View* v, const MpBoard* b, int i, float y, float pitch) {
    const mpui_score score = b->rows.players[i];

    const struct openrac_online_seat* seat = &openrac_online.seats[score.slot];
    const struct openrac_chat_member* p = mp_card_player(seat->session);
    const int own = seat->session && seat->session == openrac_online.session;
    const float icon = fminf(pitch * .9f, v->w * .029f);
    const float scale = fminf(1, pitch / 20);
    const unsigned ink = own ? WHITE : GOLD;

    if (own || (i & 1)) {
        mp_draw_strip(v, v->w / 2, y, v->w * .82f, pitch - 1, own ? FOCUS : 0x200C0B08u);
    }

    if (own) {
        badge(v, MPUI_SELF, v->w * .11f, y, icon, GOLD);
    }

    if (b->teams) {
        team_badge(v, score.team, v->w * .14f, y, icon, (unsigned)v->game->team(score.team));
    }

    float x = v->w * .16f;

    /* The local badge preference does not change the player's shared card. */
    if (p && openrac_game_option("game_score_badges", 1)) {
        x += card_badges(v, &p->card, x, y, icon, v->w * .10f, GOLD);
    }

    const char* source = *b->names[i] ? b->names[i] : p ? p->name : "";
    char name[129];
    uint8_t marks[129];

    mp_text_marked(name, marks, sizeof name, source, openrac_online.hud.glyphs);
    const float limit = v->w * .50f - x;

    mp_draw_label(v, *name ? name : "?", x, y, limit, scale, ink, 0);
    accents(v, name, marks, x, y - 7 * scale, limit, scale, ink);
    points(v, b, score, y, scale, ink);
    strength(v, v->w * .80f, y, pitch, p ? p->ping_ms_plus_one - 1 : -1);
    badge(v, mp_draw_voice(p), v->w * .87f, y, icon, p && p->speaking ? WHITE : GOLD);
}

static void scoreboard(const View* v, const MpBoard* b) {
    const mpui_score_page* page = &b->rows;
    const int rows = page->player_count + (b->teams ? page->group_count : 0);
    const float pitch = fminf(24 * v->scale, v->h * .78f / (rows + 1));
    const float scale = fminf(.86f, pitch / 20);
    const float top = (v->h - pitch * (rows + 1)) / 2;
    float y = top + pitch / 2;

    v->in
        ->box(v->game, (int)top - 4, (int)(v->h - top) + 4, (int)(v->w * .08f), (int)(v->w * .92f));
    mp_draw_strip(v, v->w / 2, v->h / 2, v->w * .83f, pitch * (rows + 1), 0x60130E0Au);
    const char* names = mp_hud_caption(v->game, 0x1332, "Player");

    mp_draw_label(v, names, v->w * .14f, y, v->w * .21f, scale, WHITE, 0);

    if (b->pages > 1) {
        char turn[160], text[129];
        const char* input = openrac_online.input == 5   ? "Swipe"
                            : openrac_online.input == 4 ? "PgUp / PgDn"
                                                        : "L1 / R1";
        snprintf(turn, sizeof turn, "%s   %u/%u", mp_draw_say(text, input), b->page + 1, b->pages);
        mp_draw_label(v, turn, v->w * .42f, y, v->w * .17f, scale, GOLD, 1);
    }

    char head[129];

    mp_draw_say(head, b->heads[0] ? b->heads[0] : b->flags ? "Captures" : "Score");
    mp_draw_label(v, head, v->w * .57f, y, v->w * .11f, scale, WHITE, 1);
    mp_draw_say(head, b->heads[1] ? b->heads[1] : b->flags ? "Returns" : "Deaths");
    mp_draw_label(v, head, v->w * .70f, y, v->w * .11f, scale, WHITE, 1);
    mp_draw_label(v, mp_draw_say(head, "Ping"), v->w * .80f, y, v->w * .07f, scale, WHITE, 1);
    badge(v, MPUI_MIC, v->w * .87f, y, pitch * .86f, WHITE);

    for (int g = 0; g < page->group_count; ++g) {
        if (b->teams) {
            const mpui_score team = page->groups[g];
            const unsigned colour = (unsigned)v->game->team(team.team);

            y += pitch;
            mp_draw_strip(v, v->w / 2, y, v->w * .82f, pitch - 1, 0x500D0A08u);
            team_badge(v, team.team, v->w * .11f, y, pitch * .96f, colour);
            char number[12], text[64], name[129];

            if (v->in->team_name) {
                v->in->team_name(name, sizeof name, team.team);
            } else {
                snprintf(number, sizeof number, "%d", team.team + 1);
                openrac_say_with(
                    text, sizeof text, "Team {0}", (const char* const[]){number, NULL}
                );
                convert(name, text);
            }

            const unsigned ink = mp_draw_team_text(v, team.team);

            mp_draw_label(v, name, v->w * .14f, y, v->w * .28f, scale, ink, 0);
            points(v, b, team, y, scale, ink);
        }

        for (int j = 0; j < page->length[g]; ++j) {
            y += pitch;
            player_row(v, b, page->first[g] + j, y, pitch);
        }
    }
}

/* The voice warning shares the speaker column and yields to connection errors. */
static struct {
    const char* text;
    int64_t since;
} notice_state;

static void notice(const View* v) {
    const struct openrac_match_hud* hud = &openrac_online.hud;
    const int64_t now = openrac_online.now();

    if (hud->warning != notice_state.text) {
        notice_state.text = hud->warning;
        notice_state.since = now;
    }

    /* A speaking list owns the right column. Its warning icon remains visible. */
    for (int i = 0; i < openrac_online.count; ++i) {
        if (openrac_online.members[i].speaking || hud->waiting) {
            return;
        }
    }

    if (!hud->warning || (now - notice_state.since > 8000 && !hud->pressed)
        || v->in->lost_connection()) {
        return;
    }

    const int split = v->views == 2;
    const float cx = v->w * 0.815f + v->at.beside_match, cy = v->h * 0.47f;
    const float hx = v->w * 0.15f, line = split ? 11 : 14;
    const float scale = split ? 0.55f : 0.72f;

    char text[129], lines[4][129];
    mp_draw_say(text, hud->warning);

    /* Break at spaces to the box's width, as its layout box does. */
    GFRAME(str, 136);
    int count = 0;
    const char* at = text;

    while (*at && count < 4) {
        int fit = 0, end = 0;

        while (at[end]) {
            ++end;

            if (at[end] == ' ' || !at[end]) {
                memcpy(G(str), at, (size_t)end);
                GREF(char, str + (unsigned)end) = 0;

                if (fit && v->game->width((int)str, end, scale) > 2 * hx - 2 * line) {
                    break;
                }

                fit = end;
            }
        }

        if (!fit) {
            fit = end;
        }

        memcpy(lines[count], at, (size_t)fit);
        lines[count++][fit] = 0;
        at += fit;

        while (*at == ' ') {
            ++at;
        }
    }

    const float hy = fmaxf(v->h * 0.06f, count * line * 0.5f + line * 0.6f);

    v->in->box(v->game, (int)(cy - hy), (int)(cy + hy), (int)(cx - hx), (int)(cx + hx));

    for (int i = 0; i < count; ++i) {
        const float y = cy + (i - (count - 1) * 0.5f) * line;

        mp_draw_label(v, lines[i], cx, y, 2 * hx - line, scale, GOLD, 1);
    }
}

static void draw_view(int local, const MpHud* game, const mp_hud_game* in) {
    struct openrac_match_hud* hud = &openrac_online.hud;

    if ((unsigned)local >= 2 || !openrac_online.active || !openrac_online.match) {
        return;
    }

    View v = {
        .game = game, .in = in, .local = local, .edit = hud->editor + local, .hits = hud->hit[local]
    };
    memset(v.hits, 0, sizeof hud->hit[local]);
    v.edit->edit_half_h = 0;

    if (!in->view(&v.at)) {
        return;
    }

    openrac_ui_room(v.at.side);
    v.w = v.at.w;
    v.h = v.at.h;
    v.scale = v.at.scale;
    hud->views = v.views = v.at.views;
    hud->beside = v.at.beside;
    hud->page[local][0] = picture_x(&v, 0);
    hud->page[local][1] = picture_y(&v, 0);
    hud->page[local][2] = picture_x(&v, v.w);
    hud->page[local][3] = picture_y(&v, v.h);

    if (v.edit->sound) {
        in->sound(v.edit->sound);
        v.edit->sound = 0;
    }

    if (in->players_hide && (!hud->visible || !v.edit->open || !v.edit->player)) {
        in->players_hide(local);
    }
    /* The composer is a full page: the game's HUD, whose panels and texts come after this pass,
     * leaves that player's view while it is up. The Players panel is the pause menu's size, made of
     * the same parts, and leaves them. */
    MpBoard board = {0};

    const int scores = hud->visible && !v.edit->open && !openrac_online.ping.selection[local]
                       && !in->lost_connection() && in->scores(local, &board);
    hud->scores[local] = scores;
    in->game_hud(local, !scores && (!hud->visible || !v.edit->open || v.edit->player));

    if (!hud->visible) {
        return;
    }

    const int saved = game->font_now();

    game->font(1);

    if (scores) {
        if (in->look && in->look->scores) {
            in->look->scores(&v, &board);
        } else {
            scoreboard(&v, &board);
        }

        game->font(saved);
        return;
    }

    if (in->radar && !v.edit->open && !openrac_online.ping.selection[local]) {
        in->radar(local, game);
    }

    if (hud->voice && !v.edit->open && !openrac_online.ping.selection[local]) {
        radio(&v);
        notice(&v);
    }

    if (v.edit->open) {
        composer(&v);
    } else if (!openrac_online.ping.selection[local]) {
        const int chat = openrac_game_option("game_chat", 1)
                         && (openrac_online.extended || !openrac_game_option("game_quick_only", 0));

        if (chat) {
            mp_draw_feed(&v, in->feed_bottom(&v.at), v.h * 0.18f);
        }

        if (hud->touch && (chat || openrac_online.count)) {
            button(
                &v,
                OPENRAC_CHAT_OPEN,
                chat ? mp_hud_caption(game, 0xF86, "Chat")
                     : mp_hud_caption(game, 0x1005, "PLAYERS"),
                v.w / 2,
                v.h * 0.09f,
                72,
                36 * v.scale,
                0
            );
        }
    }

    game->font(saved);
}

void mp_match_hud_draw(int local, const MpHud* game, const mp_hud_game* in) {
    draw_view(local, game, in);
    openrac_ui_room(0);
}

unsigned mp_board_page(unsigned pages) {
    return mp_board_page_from(-1, pages, 0);
}

unsigned mp_board_page_from(int local, unsigned pages, unsigned first) {
    static mpui_score_clock shared, views[2];

    if (local >= 2) {
        return 0;
    }

    mpui_score_clock* clock = local < 0 ? &shared : &views[local];

    struct openrac_match_hud* hud = &openrac_online.hud;
    const openrac_input* input = openrac_mp_ui_input();
    const uint32_t tick = input ? input->tick : 0;
    const uint32_t now = (uint32_t)openrac_online.now();

    /* No board was drawn at the last poll. Both halves may reappear on this tick. */
    if (!hud->score_pages || tick - hud->score_tick > 1u) {
        shared.pages = views[0].pages = views[1].pages = 0;
        hud->page_turn = hud->second_turn = 0;
    }

    int* turn = local == 1 ? &hud->second_turn : &hud->page_turn;
    int step = *turn;

    *turn = 0;

    /* A turn belongs to the open board. Ranking changes must not undo a player's choice. */
    if (local >= 0 && (!hud->scores[local] || clock->pages != pages || now < clock->changed)) {
        *clock = (mpui_score_clock){now, first < pages ? first : 0, pages};
        step = 0;
    }

    hud->score_tick = tick;
    hud->score_pages = (int)pages;
    hud->separate_pages = local >= 0;

    return mpui_score_turn(clock, now, pages, step);
}

void mp_board_name(MpBoard* board, int row, const char* name, unsigned size) {
    char clean[129];
    const char* end = memchr(name, 0, size);

    mp_text_clean(
        clean,
        (const uint8_t*)name,
        end ? (size_t)(end - name) : size,
        openrac_game_option("game_chat_filter", 1)
    );
    /* Keep the original accents until the per-view font is selected. */
    const size_t length = strlen(clean);

    if (length < sizeof board->names[row]) {
        memcpy(board->names[row], clean, length + 1);
    }
}

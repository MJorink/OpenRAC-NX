/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See mp_front_input.h. */
#include "openrac/mp_front_input.h"

#include <string.h>

#include "openrac/game_host.h"
#include "openrac/mp_ui.h"
#include "openrac/openrac_mod.h"

enum {
    EDIT_LEFT = 1 << 0,
    EDIT_RIGHT = 1 << 1,
    EDIT_HOME = 1 << 2,
    EDIT_END = 1 << 3,
    EDIT_BACKSPACE = 1 << 4,
    EDIT_DELETE = 1 << 5,
    EDIT_ENTER = 1 << 6,
    EDIT_ESCAPE = 1 << 7,
    EDIT_ALL = 1 << 8,
};

/* The keyboard's keys that are not in the menus' own table (mpui/front/keys.h), by HID usage. */
enum {
    KEY_A = 0x04,
    KEY_BACKSPACE = 0x2A, /* the letters, the digits, Enter and Escape come before it */
    KEY_SPACE = 0x2C,
    KEY_DELETE = 0x4C,
    KEY_CONTROL = 0xE0,
    KEY_SHIFT = 0xE1,
    KEY_COMMAND = 0xE3,
    KEY_RIGHT_CONTROL = 0xE4,
    KEY_RIGHT_SHIFT = 0xE5,
    KEY_RIGHT_COMMAND = 0xE7,
};

/* A held arrow repeats after the first count of frames, then each time the second runs out: the
 * lobby's own pace (func_L39_00686138). */
#define REPEAT_FIRST 24
#define REPEAT_NEXT 6
/* The window's touch and clipboard belong to one owner; the front end's is no game address. */
#define FRONT_OWNER 0x46524E54u
#define TYPED_BYTES 1024

static struct {
    uint32_t pad;      /* presses since the last frame drawn */
    uint32_t held;     /* the pad's button to talk, while it is down */
    uint32_t key_hold; /* keys still held from a press since the pad took over */
    int events;        /* the lobby read its events since then */
    int repeat[4];     /* frames until each arrow key presses again */
    int pad_repeat[4]; /* the same for the pad's directions, while the lobby does not read it */
    uint32_t tick;     /* the last input taken */
    uint32_t pad_tick; /* the last one the pad was looked at */
    int touched;       /* a finger was down */
    int pressed;       /* the mouse's button was down */
    char typed[TYPED_BYTES];
} g_input;

static openrac_mp_ui* g_contacts; /* owns the touch and the clipboard while the front end shows */

static int key_down(const openrac_input* in, int usage) {
    return (in->keys[usage] & OPENRAC_KEY_HELD) != 0;
}

static int key_went_down(const openrac_input* in, int usage) {
    return (in->keys[usage] & OPENRAC_KEY_PRESSED) != 0;
}

/* Returns the presses in `pressed` and those of the four directions in `held` that repeat now. */
static uint32_t repeat_directions(uint32_t pressed, uint32_t held, int left[4]) {
    /* The four directions are the first four bits. */
    for (int n = 0; n < 4; n++) {
        const uint32_t press = 1u << n;

        if (pressed & press) {
            left[n] = REPEAT_FIRST;
        } else if ((held & press) != 0 && --left[n] <= 0) {
            pressed |= press;
            left[n] = REPEAT_NEXT;
        }
    }

    return pressed;
}

/* Turns the pad's buttons, those that went down and those held, into presses. */
static void read_pad(const openrac_front_pad* pad) {
    static const struct {
        uint32_t button;
        uint32_t press;
    } BUTTONS[] = {
        {0x1000, OPENRAC_FRONT_PRESS_UP},
        {0x4000, OPENRAC_FRONT_PRESS_DOWN},
        {0x8000, OPENRAC_FRONT_PRESS_LEFT},
        {0x2000, OPENRAC_FRONT_PRESS_RIGHT},
        {0x40, OPENRAC_FRONT_PRESS_ACCEPT},
        {0x10, OPENRAC_FRONT_PRESS_BACK},
        {0x80, OPENRAC_FRONT_PRESS_SQUARE},
        {0x20, OPENRAC_FRONT_PRESS_CIRCLE},
        {0x4, OPENRAC_FRONT_PRESS_L1},
        {0x8, OPENRAC_FRONT_PRESS_R1},
        {0x1, OPENRAC_FRONT_PRESS_L2},
        {0x2, OPENRAC_FRONT_PRESS_R2},
        {0x800, OPENRAC_FRONT_PRESS_START},
        {0x100, OPENRAC_FRONT_PRESS_SELECT},
    };
    uint32_t pressed = 0;
    uint32_t held = 0;

    for (unsigned n = 0; n < sizeof BUTTONS / sizeof BUTTONS[0]; n++) {
        pressed |= pad->pressed & BUTTONS[n].button ? BUTTONS[n].press : 0;
        held |= pad->held & BUTTONS[n].button ? BUTTONS[n].press : 0;
    }

    g_input.pad = repeat_directions(pressed, held, g_input.pad_repeat);
    g_input.held = held & OPENRAC_FRONT_PRESS_L2;
}

void openrac_front_input_event(uint32_t press, int talk) {
    g_input.events = 1;
    g_input.held = talk ? OPENRAC_FRONT_PRESS_L2 : 0;
    g_input.pad |= press;
}

/* Returns the menu presses the keyboard made this tick, the directions repeated while held, and in
 * `held` those whose key is down. While the player types, the keys that write are left out. */
static uint32_t key_presses(const openrac_input* in, int editing, uint32_t* held) {
    uint32_t out = 0;

    *held = 0;

    for (int usage = KEY_A; usage < KEY_CONTROL; usage++) {
        const uint32_t press = openrac_front_key_press(usage);

        if (press == 0 || (editing && (usage <= KEY_BACKSPACE || usage == KEY_SPACE))) {
            continue;
        }

        out |= key_went_down(in, usage) ? press : 0;
        *held |= key_down(in, usage) ? press : 0;
    }

    /* After a pad press or a focus change, a held key needs a fresh press to repeat. */
    g_input.key_hold = (g_input.key_hold | out) & *held;
    out = repeat_directions(out, g_input.key_hold, g_input.repeat);

    if ((out & OPENRAC_FRONT_PRESS_NEXT) != 0 && (key_down(in, KEY_SHIFT) || key_down(in, KEY_RIGHT_SHIFT))) {
        out = (out & ~(uint32_t)OPENRAC_FRONT_PRESS_NEXT) | OPENRAC_FRONT_PRESS_PREVIOUS;
    }

    return out;
}

/* Reads the keyboard: menu presses, or a text field's keys while the player types. */
static void read_keys(const openrac_input* in, int editing, openrac_front_input* out) {
    uint32_t held;
    const uint32_t presses = key_presses(in, editing, &held);

    out->extend = key_down(in, KEY_SHIFT) || key_down(in, KEY_RIGHT_SHIFT);

    if (editing) {
        const int command = key_down(in, KEY_CONTROL) || key_down(in, KEY_RIGHT_CONTROL)
                            || key_down(in, KEY_COMMAND) || key_down(in, KEY_RIGHT_COMMAND);

        out->edits |= presses & OPENRAC_FRONT_PRESS_LEFT ? EDIT_LEFT : 0;
        out->edits |= presses & OPENRAC_FRONT_PRESS_RIGHT ? EDIT_RIGHT : 0;
        out->edits |= presses & OPENRAC_FRONT_PRESS_HOME ? EDIT_HOME : 0;
        out->edits |= presses & OPENRAC_FRONT_PRESS_END ? EDIT_END : 0;
        out->edits |= key_went_down(in, KEY_DELETE) ? EDIT_DELETE : 0;
        out->edits |= command && key_went_down(in, KEY_A) ? EDIT_ALL : 0;
        out->presses |= presses & (OPENRAC_FRONT_PRESS_UP | OPENRAC_FRONT_PRESS_DOWN | OPENRAC_FRONT_PRESS_NEXT | OPENRAC_FRONT_PRESS_PREVIOUS);
        return;
    }

    out->presses |= presses;
    out->held |= held;
}

/* Reads the text typed since the last frame, with the editing keys that come as characters, and
 * what was pasted. */
static void read_text(openrac_front_input* out) {
    size_t length = 0;

    if (g_contacts != NULL) {
        const int pasted =
            openrac_mp_ui_take_paste(g_contacts, FRONT_OWNER, g_input.typed, TYPED_BYTES);
        length = pasted > 0 ? (size_t)pasted : 0;
    }

    for (uint32_t code; length + 5 < TYPED_BYTES && openrac_game_text_take(&code, 1) == 1;) {
        if (code == 8) {
            out->edits |= EDIT_BACKSPACE;
        } else if (code == 10 || code == 13) {
            out->edits |= EDIT_ENTER;
        } else if (code == 27) {
            out->edits |= EDIT_ESCAPE;
        } else if (code >= 32 && code < 0x80) {
            g_input.typed[length++] = (char)code;
        } else if (code >= 0xA0 && code < 0x800) {
            g_input.typed[length++] = (char)(0xC0u | code >> 6);
            g_input.typed[length++] = (char)(0x80u | (code & 0x3Fu));
        } else if (code >= 0x800 && code <= 0x10FFFF && !(code >= 0xD800 && code <= 0xDFFF)) {
            /* UTF-8 uses four bytes above the basic plane and three below it.
             * UTF-16 surrogates are never characters on their own. */
            if (code >= 0x10000) {
                g_input.typed[length++] = (char)(0xF0u | code >> 18);
                g_input.typed[length++] = (char)(0x80u | (code >> 12 & 0x3Fu));
            } else {
                g_input.typed[length++] = (char)(0xE0u | code >> 12);
            }

            g_input.typed[length++] = (char)(0x80u | (code >> 6 & 0x3Fu));
            g_input.typed[length++] = (char)(0x80u | (code & 0x3Fu));
        }
    }

    g_input.typed[length] = 0;
    out->typed = g_input.typed;
}

/* Reads the mouse, or the finger that is on the picture. */
static void read_pointer(const openrac_input* in, openrac_front_input* out) {
    openrac_mp_ui_contact contact = {0};

    if (g_contacts != NULL && openrac_mp_ui_contact_read(g_contacts, FRONT_OWNER, &contact)) {
        out->touch = out->has_pointer = 1;
        out->x = contact.x;
        out->y = contact.y;
        out->pointer_pressed = contact.pressed;
        out->pointer_down = contact.held;
        out->pointer_released = g_input.touched && !contact.held;
        out->pointer_moved = 1;
        g_input.touched = contact.held;
        return;
    }

    g_input.touched = 0;
    out->x = in->pointer_x;
    out->y = in->pointer_y;
    out->has_pointer = 1;
    /* Resizing the picture changes the coordinates even when the mouse stands still. */
    out->pointer_moved = in->mouse_dx != 0.0f || in->mouse_dy != 0.0f;
    out->pointer_pressed = (in->mouse_pressed & OPENRAC_MOUSE_LEFT) != 0;
    /* A click quicker than a frame was down for this one: it is let go in the next. */
    out->pointer_down = out->pointer_pressed || (in->mouse_held & OPENRAC_MOUSE_LEFT) != 0;
    out->pointer_released = g_input.pressed && !out->pointer_down;
    out->wheel = in->wheel_y;
    out->presses |= in->mouse_pressed & (OPENRAC_MOUSE_RIGHT | OPENRAC_MOUSE_BACK) ? OPENRAC_FRONT_PRESS_BACK : 0;
    g_input.pressed = out->pointer_down;
}

/* Returns the device whose buttons the screens name: the one used last. */
static int prompt_device(void) {
    /* A player card's input numbers: pads, then the keyboard and touch. */
    switch (openrac_online.input) {
        case 1:
            return OPENRAC_FRONT_DEVICE_PLAYSTATION;
        case 4:
            return OPENRAC_FRONT_DEVICE_KEYBOARD;
        case 5:
            return OPENRAC_FRONT_DEVICE_TOUCH;
        default:
            return OPENRAC_FRONT_DEVICE_XBOX;
    }
}

/* Polls once a tick when the lobby has not already supplied its own events. */
static void poll_pad(const openrac_input* in, int (*pad)(openrac_front_pad* out)) {
    /* A second draw can deliver a late event, but must not poll the same buttons again. */
    if (in != NULL && in->tick != g_input.pad_tick) {
        g_input.pad_tick = in->tick;
        openrac_front_pad buttons = {0};

        /* A lobby event already includes the repeat for this direction. */
        if (!g_input.events && pad != NULL && pad(&buttons)) {
            read_pad(&buttons);
        }
    }

    g_input.events = 0;
}

/* Reads one window poll, however often the game draws it. */
static void read_window(
    const openrac_input* in, int editing, int keys_taken, openrac_front_input* out
) {
    /* A second draw may have another pad event or typed text, but the same keys and clicks. */
    if (in->tick == g_input.tick) {
        return;
    }

    g_input.tick = in->tick;

    /* Another player's keys must not start or continue a repeat. */
    if (keys_taken) {
        g_input.key_hold = 0;
    } else {
        read_keys(in, editing, out);
    }

    read_pointer(in, out);
}

openrac_front_input openrac_front_read_input(
    int overlay, int (*pad)(openrac_front_pad* out), int keys_taken
) {
    openrac_front_input out = {0};
    const openrac_input* in = openrac_mp_ui_input();
    const int editing = openrac_front_editing();

    /* A paste can contain recovery words. Keep them only for the frame that takes them. */
    memset(g_input.typed, 0, sizeof g_input.typed);
    out.seconds = 1.0f / 60.0f;
    out.device = prompt_device();
    out.has_keyboard = out.device == OPENRAC_FRONT_DEVICE_KEYBOARD;
    openrac_game_text_input(editing);

    if (g_contacts == NULL) {
        g_contacts = openrac_mp_ui_create();
    }

    /* A pad read here can run the keyboard and mouse mod even on the first frame. */
    openrac_online.front_input = 1;
    poll_pad(in, pad);

    /* The port's own menu, or another window, has the input. */
    if (in == NULL || !in->focused || in->captured || in->overlay) {
        openrac_mp_ui_blur();
        g_input.key_hold = 0;
        g_input.pressed = 0;
        g_input.touched = 0;

        if (in == NULL || !in->overlay) {
            out.presses = g_input.pad;
            out.held = g_input.held;
        }

        g_input.pad = 0;
        return out;
    }

    openrac_mp_ui_bind(g_contacts, overlay, FRONT_OWNER, editing);
    read_window(in, editing, keys_taken, &out);

    if (editing) {
        read_text(&out);
    }

    /* Give a pad press priority over a repeating key, keeping held talk and typed text. */
    if (g_input.pad != 0) {
        g_input.key_hold = 0;
        out.presses = g_input.pad;
    }

    out.held |= g_input.held;
    g_input.pad = 0;

    return out;
}

/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * The open water of the later games (water_plane.h), written out from Up Your Arsenal's, whose
 * addresses are named here; Deadlocked's callback is the same but for its textures.
 *
 * Up Your Arsenal's open water: the rivers and pools of Florana, Marcadia, Daxx and the other
 * levels whose water is a plane at one height, and the sea round the multiplayer maps (class 2871
 * on Florana, rac3-decomp src/levels/shared/gameplay/water_surface_update.c). Its update (func_L02_0030FA80) adds the draw callback
 * func_L02_00310838 to DrawFrame's third list. On the console that callback works out a grid on the
 * plane, sends it to a VU1 program of its own (microprogram 10, the boot program's 0x00116070,
 * 470 instructions) with 0x2B quadwords of parameters and a GS packet (0x0026EC60, built by
 * func_L02_0030FF48: ALPHA_1/2, TEST_1/2, CLAMP_1/2, TEX1, FOGCOL), and the program draws it. The
 * port runs no VU1 program: this file is the callback, the grid and the program's per-vertex
 * arithmetic written out in C, drawn through the liquids' strip routine.
 *
 * What the callback and the program do (read from the program and checked against it vertex for
 * vertex with synthetic parameters):
 *
 * - The grid follows the view; what is on it does not. The callback casts the ray of a bottom
 *   corner of the view (by the camera's roll, in eighths) down onto the plane, runs from that point
 *   along the view's horizontal right axis to the other side plane of the view, and takes the
 *   middle of that line as the grid's first row centre. Rows go away from the camera along the
 *   view's horizontal forward axis: 50 rows 1 unit apart (0x001DC568), 50 rows 2 apart and 5 rows
 *   200 apart, 1150 units in all. Each row has 33 points to either side of its centre, the step
 *   the bottom line's length over 64 (at least 0.5), widened row by row as the view widens (so a
 *   row always spans the view). The waves, the textures and the fog are worked out at each point's
 *   place in the world, so they stay put while the grid moves with the camera.
 * - The height: the plane (pvar +0x4C; half a unit under the camera at most) plus the eight waves
 *   of the table at 0x0026EB80 (amplitude, direction, wavelength, phase, wave vector, speed,
 *   filled from the pvar by func_L02_0030FC68). Waves 4 to 7 fade out over the first 50 rows,
 *   waves 0 to 3 over the next 50, and the last 5 rows are flat.
 * - The first layer (context 1): effect texture +0x00 (none when -1), mapped in the world, one
 *   repeat every +0x24 units, scrolled +0x2C units a second towards +0x28 degrees. Its colour is
 *   bytes +0x30..+0x32 shaded by the waves' slope along the view's forward axis
 *   (1 - 0x001E00D4 * slope; func_L02_003102A8 makes the factor from +0x48 and the steepest slope),
 *   blended by FIX +0x33 (ALPHA 0x64, or 0x68, adding, when +0x39 is set), depth tested and
 *   written.
 * - The second layer (context 2): effect texture +0x04, coloured by bytes +0x34..+0x36 and blended
 *   by FIX +0x37, depth tested but never written (TEST_2's alpha test fails to the frame buffer
 *   only). It is the reflection. The view's ray to the point is reflected by the waves' normal
 *   and that direction is looked up in a paraboloid map: S, T, Q = R.x, R.y, 2(|R| + R.z), the
 *   zenith at ST (0, 0), repeated. Flat water reflects the zenith everywhere; only the waves'
 *   slope moves the lookup, so it does not swim with the camera.
 * - Both are fogged by their row's depth towards FOGCOL (+0x3A..+0x3C), from +0x3D percent at +0x40
 *   to +0x3E percent at +0x44 (func_L02_00310368's line, 0x001E00E0..0x001E00EC), not the level's
 *   fog.
 * - Each row goes to the GS as the reflection's strip and then the surface's over it.
 * - Nothing is drawn while the camera is under the water or the corner ray does not reach the
 *   plane.
 * - Deadlocked's program (the boot program's 0x00116210) stops at the far plane: it tests a point a
 *   quarter of a unit over each row's centre and draws neither a row past it nor those behind. It
 *   drops the fraction of a colour. Up Your Arsenal's was not checked for either, so a game asks
 *   for them (to_clip, cut_colours).
 *
 * In a picture wider than 4:3 the grid is worked out from the view the window shows, not the
 * game's: the view block's tangents (+0xB0 across, +0xB4 up) are the game's 4:3 ones, and the
 * window opens the horizontal one by as much as the picture is wider (view.c) and both by the
 * player's Field of View. Read as they are, the corner ray and the side plane were the 4:3 view's,
 * so every row stopped at the 4:3 sides and the water ended in two straight lines there, with the
 * world drawn on past them. They are opened as the draw callback lists' view tests are (wide_view.c,
 * game fix fix_wide_liquids); a row keeps its 65 points across the view, a little further apart.
 *
 * The console's row ends at the sides of the view. The window draws a list one tick after it was
 * built, from the camera of the tick it draws, so while the camera turned the row ended short of the
 * side it turned to: by 7.4 degrees with the stick held over in multiplayer. Each row goes on for 12
 * points past either side, about 9 degrees.
 *
 * A free camera has four grids, a quarter each, round itself. It moves on while the game waits
 * (photo mode), so its strips carry what lays them again (lay_water): laid once, the reflection
 * stayed that of the place it was laid from and the sea ended round that place.
 *
 * The program's mipmapped surface texture (TEX1 with MIPTBP1/2) is not passed on: its levels are
 * made by the window from the picture (TEX1 asks for them, the effect renderer builds the chain).
 */
#include "water_plane.h"

#include <math.h>
#include <string.h>

#include "openrac/frame.h"
#include "openrac/game_host.h"

/* Reads the float at `at` in guest memory. */
static float f32_at(gaddr at) {
    float v;

    memcpy(&v, G(at), sizeof v);
    return v;
}

/* The wave table's shape, and the grid's size. */
enum {
    WAVES = 8,
    WAVE_SIZE = 0x1C,
    IN_VIEW = 32,        /* points from a row's centre to the side of the view */
    SIDE = IN_VIEW + 12, /* points either side of a row's centre (see the top) */
    COLUMNS = 2 * SIDE + 1,
    STRIP = 2 * COLUMNS, /* a strip joins two rows */
    ROWS = 50 + 50 + 5,
    QUARTERS = 4, /* grids round a free camera */
};

/* The callback's time: the frame count in seconds, at 60 Hz (which rac3's PAL runs at too: pal60.c;
 * its own 50 Hz number is 0.02). */
static const float kSecondsPerFrame = 0.0166667f;
static const float kPi = 3.14159265f;

/* The settings, by the game's names (common/lib/strip_state.h). */
enum {
    GS_TEX0_1 = 0x06,
    GS_CLAMP_1 = 0x08,
    GS_TEX1_1 = 0x14,
    GS_FOGCOL = 0x3D,
    GS_ALPHA_1 = 0x42,
    GS_TEST_1 = 0x47,
};

/* The strip routine draws in the first context, so both layers are given to it there. The
 * surface's TEST_1 is the packet's (0x50000, depth GEQUAL) with an alpha test that passes every
 * pixel (GEQUAL 0), so that the window writes its depth as the console's ZBUF does; the
 * reflection's is the packet's TEST_2 (0x51001: every pixel to the frame buffer only). */
static const uint64_t kTestSurface = 0x5000Bu;
static const uint64_t kTestReflection = 0x51001u;
/* Bilinear in a mipmap chain (MMIN 5, linear mipmap linear, MXL 6): the window makes the surface
 * texture's chain natively, so the distant water is not left to shimmer; the reflection's picture
 * stays at one level (a zenith lookup, not a tiled picture). */
static const uint64_t kTex1 = 0x20u | 5u << 6 | 6u << 2;
static const uint64_t kTex1Reflection = 0x60u; /* bilinear, one level */

/* One wave of the table: the parts of its record the height sum needs. */
typedef struct Wave {
    float amplitude, phase, kx, ky, speed;
} Wave;

/* A point or a direction in the world. */
typedef struct Vec3 {
    float x, y, z;
} Vec3;

/* Reads the three floats from `at` as a vector. */
static Vec3 vec_at(gaddr at) {
    Vec3 v = {f32_at(at), f32_at(at + 4), f32_at(at + 8)};

    return v;
}

/* Returns the sum of two vectors. */
static Vec3 add(Vec3 a, Vec3 b) {
    Vec3 r = {a.x + b.x, a.y + b.y, a.z + b.z};

    return r;
}

/* Returns `a` less `b`. */
static Vec3 sub(Vec3 a, Vec3 b) {
    Vec3 r = {a.x - b.x, a.y - b.y, a.z - b.z};

    return r;
}

/* Returns `a` times `s`. */
static Vec3 scale(Vec3 a, float s) {
    Vec3 r = {a.x * s, a.y * s, a.z * s};

    return r;
}

/* Returns the dot product of two vectors. */
static float dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

/* Returns the length of a vector. */
static float length(Vec3 a) {
    return sqrtf(dot(a, a));
}

/* Returns nonzero when all three lanes are finite. */
static int finite3(Vec3 a) {
    return isfinite(a.x) && isfinite(a.y) && isfinite(a.z);
}

/* A direction in the view (x forward) in the world: the view block's axes as rows. */
static Vec3 to_world(const Vec3* axes, float x, float y, float z) {
    return add(add(scale(axes[0], x), scale(axes[1], y)), scale(axes[2], z));
}

/* Reads the level's eight waves, from `table`, into `waves`. 0 when the table holds junk. */
static int read_waves(gaddr table, Wave* waves) {
    /* The table's records are WAVE_SIZE bytes apart. */
    for (int i = 0; i < WAVES; ++i) {
        const gaddr at = table + (gaddr)(i * WAVE_SIZE);

        Wave w =
            {f32_at(at + 0x00),
             f32_at(at + 0x0C),
             f32_at(at + 0x10),
             f32_at(at + 0x14),
             f32_at(at + 0x18)};

        /* Junk in any wave means the table is not filled yet, so the water is drawn flat (assumed).
         */
        if (!isfinite(w.amplitude) || !isfinite(w.phase) || !isfinite(w.kx) || !isfinite(w.ky)
            || !isfinite(w.speed) || fabsf(w.amplitude) > 16.0f) {
            return 0;
        }

        waves[i] = w;
    }

    return 1;
}

/* Where a row is and how much of the waves it keeps. */
typedef struct Row {
    float distance;            /* from the first row, in unit rows */
    float keep_low, keep_high; /* waves 0-3, 4-7 */
} Row;

/* Fills `rows` with the grid's rows, near to far, and returns how many there are. */
static int make_rows(Row* rows, float apart) {
    int n = 0;
    float distance = 0.0f;

    /* 50 rows a unit apart, all waves, 4-7 fading; 50 two apart, 0-3 fading; 5 flat, 200 apart */
    for (int r = 0; r < 50; ++r, ++n, distance += apart) {
        rows[n] = (Row){distance, 1.0f, (float)(50 - r) / 50.0f};
    }

    /* The next 50 rows, two units apart, where waves 0 to 3 fade. */
    for (int r = 0; r < 50; ++r, ++n, distance += 2.0f * apart) {
        rows[n] = (Row){distance, (float)(50 - r) / 50.0f, 0.0f};
    }

    /* The last 5 rows, 200 units apart and flat, reach the horizon. */
    for (int r = 0; r < 5; ++r, ++n, distance += 200.0f) {
        rows[n] = (Row){distance, 0.0f, 0.0f};
    }

    return n;
}

/* One vertex of the grid, with what each layer draws it with. */
typedef struct Point {
    float position[3];
    float surface_st[2];
    float reflection_st[2];
    uint32_t surface_rgba;
} Point;

/* What every point of one frame's grid shares: the view, the colours and the waves. */
typedef struct Plane {
    Vec3 eye;
    float height; /* the grid's plane */
    float time;
    Vec3 forward;         /* the view's horizontal forward axis (n1, -n0) */
    float shade;          /* 0x001E00D4 */
    uint8_t colour[3];    /* the surface's, +0x30..+0x32 */
    int halved;           /* the surface is drawn with a white texture, which doubles a colour */
    float rounding;       /* added to a colour before its fraction is dropped */
    float surface_repeat; /* +0x24 */
    float scroll[2];      /* the surface's ST at the first row's centre */
    Vec3 centre;
    int wave_count;
    Wave waves[WAVES];
} Plane;

/* Where one grid's points are. A row at `distance` is `row_step` times it from `centre`, and its
 * points are `column_step` times `opening + widen * distance` apart. */
typedef struct Grid {
    Vec3 centre, column_step, row_step;
    float opening, widen;
} Grid;

/* A colour channel as a byte, held within 0 to 255: rounded with a `rounding` of a half, its
 * fraction dropped with 0. */
static uint8_t colour_byte(float v, float rounding) {
    return (uint8_t)(v <= 0.0f ? 0.0f : v >= 255.0f ? 255.0f : v + rounding);
}

/* Where each wave is at one point of a row, and how far it goes on to the next point. Along a row a
 * wave's angle grows by the same step, so each point's sine and cosine follow from those before it
 * by one rotation. */
typedef struct Swell {
    int count;              /* Waves that still reach this row. */
    float amplitude[WAVES]; /* Faded amplitude shared by the row's points. */
    float sine[WAVES], cosine[WAVES];
    float step_sine[WAVES], step_cosine[WAVES];
} Swell;

/* Fills `swell` for the row that starts at `first` and goes on by `step`. */
static void swell_begin(const Plane* p, const Row* row, Vec3 first, Vec3 step, Swell* swell) {
    memset(swell, 0, sizeof *swell);

    /* Each wave of the level. */
    for (int i = 0; i < p->wave_count; ++i) {
        /* The four high waves fade first, so every wave after a faded group is gone too. */
        const float keep = i < 4 ? row->keep_low : row->keep_high;

        /* Flat rows need no wave angles. */
        if (keep <= 0.0f) {
            break;
        }

        const Wave* w = &p->waves[i];
        const float theta = w->kx * first.x + w->ky * first.y + w->speed * p->time + w->phase;
        const float turn = w->kx * step.x + w->ky * step.y;

        swell->count++;
        swell->amplitude[i] = w->amplitude * keep;
        swell->sine[i] = sinf(theta);
        swell->cosine[i] = cosf(theta);
        swell->step_sine[i] = sinf(turn);
        swell->step_cosine[i] = cosf(turn);
    }
}

/* Takes `swell` to the row's next point. */
static void swell_next(Swell* swell) {
    /* Only the waves that contribute to this row need another rotation. */
    for (int i = 0; i < swell->count; ++i) {
        const float sine = swell->sine[i], cosine = swell->cosine[i];

        swell->sine[i] = sine * swell->step_cosine[i] + cosine * swell->step_sine[i];
        swell->cosine[i] = cosine * swell->step_cosine[i] - sine * swell->step_sine[i];
    }
}

/* Works out the grid point at (x, y) where the waves are at `swell`: its height, the
 * surface's ST and colour, and the reflection's ST. */
static void point_at(const Plane* p, const Swell* swell, float x, float y, Point* out) {
    float h = 0.0f, gx = 0.0f, gy = 0.0f;

    /* Sum the waves' heights and slopes at this place in the world. */
    for (int i = 0; i < swell->count; ++i) {
        const Wave* w = &p->waves[i];
        const float a = swell->amplitude[i];

        h += a * swell->sine[i];
        const float c = a * swell->cosine[i];

        gx += c * w->kx;
        gy += c * w->ky;
    }

    out->position[0] = x;
    out->position[1] = y;
    out->position[2] = p->height + h;

    /* the surface: the world mapping (u along -y, v along x), scrolled */
    out->surface_st[0] = p->scroll[0] - (y - p->centre.y) / p->surface_repeat;
    out->surface_st[1] = p->scroll[1] + (x - p->centre.x) / p->surface_repeat;
    const float shade = 1.0f - p->shade * (gx * p->forward.x + gy * p->forward.y);
    float rgb[3];

    /* Each channel of the surface's colour is shaded by the slope. */
    for (int k = 0; k < 3; ++k) {
        rgb[k] = (float)p->colour[k] * shade;

        /* The white texture doubles a colour (0x80 is 1.0). */
        if (p->halved) {
            rgb[k] *= 0.5f;
        }
    }

    out->surface_rgba = (uint32_t)colour_byte(rgb[0], p->rounding)
                        | (uint32_t)colour_byte(rgb[1], p->rounding) << 8
                        | (uint32_t)colour_byte(rgb[2], p->rounding) << 16 | 0x80u << 24;

    /* the reflection: the ray from the eye reflected by the waves' normal, in a paraboloid map
     * (the program's S, T, Q). The eye's height is over the plane, not the wave. */
    const Vec3 e = {p->eye.x - x, p->eye.y - y, p->eye.z - p->height};
    const Vec3 n = {-gx, -gy, 1.0f};
    const float en = dot(e, n), slope = gx * gx + gy * gy;
    const Vec3 r = sub(scale(n, en), scale(e, 0.5f * (1.0f + slope)));
    const float q = 2.0f * (length(r) + r.z);

    /* A ray straight down has no place in the map, so it takes the zenith. */
    if (q > 1e-6f && isfinite(q)) {
        out->reflection_st[0] = r.x / q;
        out->reflection_st[1] = r.y / q;
    } else {
        out->reflection_st[0] = out->reflection_st[1] = 0.0f;
    }
}

/* How many times the window's view is wider than the game's (`picture`: the picture wider than 4:3,
 * and the player's Field of View), returned, and taller (the Field of View alone), in `taller`, as
 * the draw callback lists' view tests are opened (wide_view_lists.h); 1 and 1 with the game fix
 * fix_wide_liquids off, the console's 4:3 grid. */
static float view_opened(float picture, float* taller) {
    static const unsigned char* fix;

    /* The fix's switch is looked up once. */
    if (!fix) {
        fix = openrac_game_fix("fix_wide_liquids");
    }

    const float opened = *fix ? openrac_game_view_opened() : 1.0f;

    *taller = opened;

    return *fix ? picture * opened : 1.0f;
}

/* The callback's set-up: the first row's centre, the steps and the widening, as the console
 * works them out from the view (rac3's func_L02_00310838 up to its parameter block). 0 when the plane
 * is not in view. */
static int frame_grid(
    const openrac_water_plane* w,
    float plane,
    Grid* grid,
    Vec3* forward
) {
    const Vec3 eye = vec_at(w->view + 0x140);
    Vec3 axes[3] = {vec_at(w->view + 0x160), vec_at(w->view + 0x170), vec_at(w->view + 0x180)};

    /* The mirrored view has the view block's second axis negated. */
    if (w->mirrored) {
        axes[1] = scale(axes[1], -1.0f);
    }

    /* A view block with junk in it gives no grid. */
    if (!finite3(eye) || !finite3(axes[0]) || !finite3(axes[1]) || !finite3(axes[2])) {
        return 0;
    }

    float cur = plane;

    /* Nothing is drawn while the camera is under the water. */
    if (eye.z <= cur) {
        return 0; /* under the water */
    }

    /* The grid's plane is half a unit under the camera at most. */
    if (eye.z <= cur + 0.5f) {
        cur = eye.z - 0.5f;
    }

    cur += w->reach;
    /* the view's half-angle tangents, opened to the view the window shows */
    float taller;
    const float wider = view_opened(w->picture_wider, &taller);
    const float tan_x = f32_at(w->context + 0xB0) * wider;
    const float tan_y = f32_at(w->context + 0xB4) * taller;

    /* the roll in eighths (func_0038D160: the angle of (+0x188, +0x178), 0 upright) */
    const float roll = atan2f(axes[1].z, axes[2].z);
    const int k = (int)(roll * 1.2732395f + 8.0f) & 7;
    float n1 = axes[0].x, n0 = -axes[0].y;
    const float l = sqrtf(n1 * n1 + n0 * n0);

    /* A view looking straight up or down has no horizontal forward axis. */
    if (!(l > 1e-6f)) {
        return 0;
    }

    n1 /= l;
    n0 /= l;

    /* the corner ray, down onto the plane (raised by the waves' reach) */
    static const float corner_y[8] = {-1, -1, -1, -1, 1, 1, 1, 1};
    static const float corner_z[8] = {-1, -1, 1, 1, 1, 1, -1, -1};
    const Vec3 ray = to_world(axes, 1.0f, corner_y[k] * tan_x, corner_z[k] * tan_y);

    /* A corner ray that does not point down never reaches the plane. */
    if (!(ray.z < 0.0f)) {
        return 0;
    }

    const Vec3 start = add(eye, scale(ray, (cur - eye.z) / ray.z));
    /* the side plane of the view it runs to */
    Vec3 side_normal;

    /* Each eighth of roll runs the bottom line to a different side plane of the view. */
    switch (k) {
        case 0:
        case 3:
            side_normal = to_world(axes, tan_x, -1.0f, 0.0f);
            break;
        case 1:
        case 6:
            side_normal = to_world(axes, tan_y, 0.0f, -1.0f);
            break;
        case 2:
        case 5:
            side_normal = to_world(axes, tan_y, 0.0f, 1.0f);
            break;
        default:
            side_normal = to_world(axes, tan_x, 1.0f, 0.0f);
            break;
    }

    const Vec3 across = {n0, n1, 0.0f};
    const float meet = dot(side_normal, across);

    /* A line parallel to the side plane never meets it. */
    if (!(fabsf(meet) > 1e-9f)) {
        return 0;
    }

    const Vec3 end = add(start, scale(across, dot(side_normal, sub(eye, start)) / meet));
    float d = length(sub(end, start));
    Vec3 middle = scale(add(start, end), 0.5f);

    /* how the view widens: the line's length at its depth and 650 units further */
    const float near_depth = dot(sub(middle, eye), axes[0]);
    const Vec3 ahead = {n1 * 650.0f, -n0 * 650.0f, 0.0f};
    const float far_depth = dot(add(sub(middle, eye), ahead), axes[0]);
    const float far_length = d * far_depth / near_depth;

    /* The column step is the line's length over 64, at least 0.5. */
    if (d < 32.0f) {
        d = 32.0f;
    }

    grid->opening = 1.0f;
    grid->widen = (far_length - d) * w->row_unit / ((far_depth - near_depth) * d);
    middle.z -= w->reach;

    /* A grid that came out as junk is not drawn. */
    if (!finite3(middle) || !isfinite(grid->widen)) {
        return 0;
    }

    grid->centre = middle;
    grid->column_step = scale(across, d / (2 * IN_VIEW));

    /* the rows' direction: the view's horizontal forward, from the axis the roll leaves level */
    Vec3 f;

    /* The roll's eighth decides which view axis lies level, and so where the rows go. */
    switch (k) {
        case 0:
        case 7:
            f = (Vec3){axes[1].y, -axes[1].x, 0.0f};
            break;
        case 1:
        case 2:
            f = (Vec3){-axes[2].y, axes[2].x, 0.0f};
            break;
        case 3:
        case 4:
            f = (Vec3){-axes[1].y, axes[1].x, 0.0f};
            break;
        default:
            f = (Vec3){axes[2].y, -axes[2].x, 0.0f};
            break;
    }

    const float fl = sqrtf(f.x * f.x + f.y * f.y);

    /* An axis with no horizontal part gives the rows no direction. */
    if (!(fl > 1e-6f)) {
        return 0;
    }

    grid->row_step = scale(f, w->row_unit / fl);
    *forward = (Vec3){n1, -n0, 0.0f};

    return 1;
}

/* A free camera's set-up: the grids of the four quarters round `eye`, and the horizontal part of
 * the way it looks. 0 when the camera is under the water, as for the game's. */
static int grids_around(
    Vec3 eye, Vec3 look, float plane, float row_unit, Grid grids[QUARTERS], Vec3* forward
) {
    /* Nothing is drawn while the camera is under the water. */
    if (!finite3(eye) || !finite3(look) || eye.z <= plane) {
        return 0;
    }

    const float l = sqrtf(look.x * look.x + look.y * look.y);

    /* A camera that looks straight up or down has no horizontal forward axis: any will do. */
    *forward = l > 1e-6f ? (Vec3){look.x / l, look.y / l, 0.0f} : (Vec3){1.0f, 0.0f, 0.0f};

    Vec3 rows = {1.0f, 0.0f, 0.0f};

    /* A quarter turn from each grid to the next. */
    for (int i = 0; i < QUARTERS; ++i) {
        const Vec3 across = {-rows.y, rows.x, 0.0f};

        grids[i] = (Grid){
            /* The plane is half a unit under the camera at most, as for the game's. */
            .centre = {eye.x, eye.y, eye.z <= plane + 0.5f ? eye.z - 0.5f : plane},
            .column_step = across,
            .row_step = scale(rows, row_unit),
            /* A row reaches as far to either side as it is away. */
            .opening = 0.0f,
            .widen = row_unit / SIDE,
        };
        rows = across;
    }

    return 1;
}

/* Nonzero when `row` is past the far plane of the game's view from `eye`: the program's test, of the
 * point a quarter of a unit over the row's centre. The matrix takes places round the eye in 1024ths. */
static int past_far_plane(gaddr to_clip, const Grid* grid, const Row* row, Vec3 eye) {
    Vec3 at = add(grid->centre, scale(grid->row_step, row->distance));

    at.z += 0.25f;
    at = scale(sub(at, eye), 1024.0f);

    const float z = at.x * f32_at(to_clip + 0x08) + at.y * f32_at(to_clip + 0x18)
                    + at.z * f32_at(to_clip + 0x28) + f32_at(to_clip + 0x38);
    const float w = at.x * f32_at(to_clip + 0x0C) + at.y * f32_at(to_clip + 0x1C)
                    + at.z * f32_at(to_clip + 0x2C) + f32_at(to_clip + 0x3C);

    return z > fabsf(w);
}

/* Fills `points` with one row of the grid, its column step widened with its distance. */
static void fill_row(const Plane* p, const Grid* grid, const Row* row, Point points[COLUMNS]) {
    const Vec3 base = add(grid->centre, scale(grid->row_step, row->distance));
    const Vec3 step = scale(grid->column_step, grid->opening + grid->widen * row->distance);

    const Vec3 first = add(base, scale(step, (float)-SIDE));
    Swell swell;

    swell_begin(p, row, first, step, &swell);

    /* From one end of the row to the other, the centre included. */
    for (int j = -SIDE; j <= SIDE; ++j) {
        const Vec3 at = add(base, scale(step, (float)j));

        point_at(p, &swell, at.x, at.y, &points[j + SIDE]);
        swell_next(&swell);
    }
}

/* The water of one frame, wherever it is seen from. It holds no guest address: a free camera's is
 * laid again from it while the game waits (lay_water). */
typedef struct Water {
    Plane plane;    /* its eye, height, forward, scroll and centre are place_plane's */
    float level;    /* the plane's own height */
    float row_unit; /* units between the near rows */
    float drift[2]; /* how far the surface's texture has scrolled, in units */
    uint32_t reflection_rgba;
} Water;

/* Puts the plane of `water` round `centre`, seen from `eye`. */
static void place_plane(Water* water, Vec3 centre, Vec3 eye) {
    Plane* p = &water->plane;

    p->centre = centre;
    p->eye = eye;
    p->height = centre.z;

    const float su = (-centre.y + water->drift[0]) / p->surface_repeat;
    const float sv = (centre.x - water->drift[1]) / p->surface_repeat;

    p->scroll[0] = su - floorf(su);
    p->scroll[1] = sv - floorf(sv);
}

/* Fills `rows` for a free camera at `eye`. The game's grid begins at the bottom of its view, about
 * as far away as the camera is high, and the waves fade from there; a free camera's begins below it,
 * so its rows go as far. */
static int make_rows_around(Row* rows, const Water* water) {
    return make_rows(rows, 1.0f + fminf((water->plane.eye.z - water->plane.height) / 50.0f, 1.0f));
}

/* Returns vertex `n` of the strip joining two rows for the reflection (layer 0) or surface (1).
 * Each column gives two vertices, the nearer row's first, so the strip zigzags between the rows. */
static openrac_frame_strip_vertex strip_vertex(
    const Water* water, const Point* nearer, const Point* farther, int layer, int n
) {
    /* Each column alternates between the two rows. */
    const Point* v = &(n % 2 ? farther : nearer)[n / 2];
    openrac_frame_strip_vertex out;

    memcpy(out.position, v->position, sizeof out.position);
    /* The layers share positions but sample different textures. */
    memcpy(out.st, layer ? v->surface_st : v->reflection_st, sizeof out.st);
    /* Only the surface is shaded by the slope. */
    out.rgba = layer ? v->surface_rgba : water->reflection_rgba;

    return out;
}

/* Lays a free camera's water (`data`, a Water) for another place of that camera: an
 * openrac_frame_lay_strips, on the window's thread. The strips are in the order they were drawn. */
static int lay_water(
    const void* data,
    const float eye[3],
    const float forward[3],
    openrac_frame_strip_vertex* vertices
) {
    Water water;

    memcpy(&water, data, sizeof water);

    const Vec3 from = {eye[0], eye[1], eye[2]}, look = {forward[0], forward[1], forward[2]};
    Grid grids[QUARTERS];

    /* From under the water there is nothing to see of it. */
    if (!grids_around(from, look, water.level, water.row_unit, grids, &water.plane.forward)) {
        return 0;
    }

    place_plane(&water, grids[0].centre, from);

    Row rows[ROWS];
    const int row_count = make_rows_around(rows, &water);

    /* Every quarter, as openrac_water_plane_draw. */
    for (int g = 0; g < QUARTERS; ++g) {
        Point points[2][COLUMNS];

        fill_row(&water.plane, &grids[g], &rows[0], points[0]);

        /* Each pair of rows: the reflection, then the surface over it. */
        for (int r = 1; r < row_count; ++r) {
            const Point* nearer = points[(r - 1) % 2];
            Point* farther = points[r % 2];

            fill_row(&water.plane, &grids[g], &rows[r], farther);

            /* Both layers use the same two rows, in reflection then surface order. */
            for (int n = 0; n < STRIP; ++n) {
                vertices[n] = strip_vertex(&water, nearer, farther, 0, n);
                vertices[STRIP + n] = strip_vertex(&water, nearer, farther, 1, n);
            }

            /* The next pair follows both strips. */
            vertices += 2 * STRIP;
        }
    }

    return 1;
}

/* The texture word of the water's texture `n`, or of the game's white one; none for neither. */
static uint64_t texture_word(const openrac_water_plane* w, int n) {
    /* A texture of its own. */
    if (n >= 0) {
        return w->texture(n + w->texture_base);
    }

    return w->white_texture >= 0 ? w->texture(w->white_texture) : 0;
}

/* Sets one layer's texture, blend, tests and filter. */
static void set_layer(
    const openrac_water_plane* w, uint64_t tex0, uint64_t alpha, uint64_t test, uint64_t tex1
) {
    w->set(GS_ALPHA_1, alpha);
    w->set(GS_CLAMP_1, 0);
    w->set(GS_TEX1_1, tex1);
    w->set(GS_TEST_1, test);
    w->set(GS_TEX0_1, tex0);
}

int openrac_water_plane_draw(const openrac_water_plane* w) {
    const gaddr vars = w->vars;

    /* A moby with no pvar, or one too near the end of guest memory, has nothing to read. */
    if (vars == 0 || vars >= openrac_guest_ram_size - 0x70u) {
        return 0;
    }

    const uint8_t* pv = G(vars);
    Water water;
    Plane* p = &water.plane;

    memset(&water, 0, sizeof water);
    const float plane = f32_at(vars + 0x4C);

    /* Junk in the plane's height or the level's globals means no water this frame. */
    if (!isfinite(plane) || !isfinite(w->row_unit) || !(w->row_unit > 0.0f)
        || !isfinite(w->reach)) {
        return 0;
    }

    Grid grids[QUARTERS];

    Vec3 eye, look;
    const int around = openrac_game_free_camera(&eye.x, &look.x);

    /* A free camera can turn all the way round while the game's picture stands. */
    if (around ? !grids_around(eye, look, plane, w->row_unit, grids, &p->forward)
               : !frame_grid(w, plane, &grids[0], &p->forward)) {
        return 0;
    }

    water.level = plane;
    water.row_unit = w->row_unit;
    p->time = (float)w->frame * kSecondsPerFrame;
    p->wave_count = read_waves(w->waves, p->waves) ? WAVES : 0;
    /* A slope factor that is junk leaves the surface unshaded. */
    p->shade = isfinite(w->shade) ? w->shade : 0.0f;

    memcpy(p->colour, pv + 0x30, 3);

    /* the surface's mapping: one repeat every +0x24 units, scrolled +0x2C units a second towards
     * +0x28 degrees (the callback's 0x130 and 0x134) */
    p->surface_repeat = f32_at(vars + 0x24);

    /* A repeat near 0 or junk would spread the texture's ST without end; one unit stands in. */
    if (!(fabsf(p->surface_repeat) > 1e-3f) || !isfinite(p->surface_repeat)) {
        p->surface_repeat = 1.0f;
    }

    const float angle = f32_at(vars + 0x28) * (kPi / 180.0f), speed = f32_at(vars + 0x2C);

    /* Junk in either leaves the texture where it is. */
    if (isfinite(angle) && isfinite(speed)) {
        water.drift[0] = p->time * speed * sinf(angle);
        water.drift[1] = p->time * speed * cosf(angle);
    }

    place_plane(&water, grids[0].centre, around ? eye : vec_at(w->view + 0x140));

    const int32_t surface_texture = GREF(int32_t, vars + 0x00);
    const int32_t reflection_texture = GREF(int32_t, vars + 0x04);

    p->halved = surface_texture < 0 && w->white_texture >= 0;
    p->rounding = w->cut_colours ? 0.0f : 0.5f;

    Row rows[ROWS];
    int row_count = around ? make_rows_around(rows, &water) : make_rows(rows, 1.0f);

    /* The game's view ends at its far plane; a free camera is not the one the matrix is of. */
    if (!around && w->to_clip != 0) {
        int seen = 0;

        /* Rows go away from the camera, so all behind the first one past it are past it too. */
        while (seen < row_count && !past_far_plane(w->to_clip, &grids[0], &rows[seen], p->eye)) {
            ++seen;
        }

        row_count = seen;
    }

    GFRAME(frame, STRIP * (12 + 4 + 8));
    const gaddr positions = frame;
    const gaddr colours = positions + 12u * STRIP;
    const gaddr uvs = colours + 4u * STRIP;

    /* The strip program's set-up with the level's fog, then the water's own fog and its colour. */
    w->begin();
    w->set(GS_FOGCOL, (uint64_t)pv[0x3A] | (uint64_t)pv[0x3B] << 8 | (uint64_t)pv[0x3C] << 16);
    const uint64_t reflection_tex0 = texture_word(w, reflection_texture);
    const uint64_t surface_tex0 = texture_word(w, surface_texture);

    const uint64_t reflection_alpha = (uint64_t)pv[0x37] << 32 | 0x64u;
    const uint64_t surface_alpha = (uint64_t)pv[0x33] << 32 | (pv[0x39] ? 0x68u : 0x64u);

    water.reflection_rgba =
        (uint32_t)pv[0x34] | (uint32_t)pv[0x35] << 8 | (uint32_t)pv[0x36] << 16 | 0x80u << 24;

    /* The white texture doubles a colour, so with it in a reflection's place the colour is halved. */
    if (reflection_texture < 0 && w->white_texture >= 0) {
        water.reflection_rgba = (uint32_t)(pv[0x34] >> 1) | (uint32_t)(pv[0x35] >> 1) << 8
                                | (uint32_t)(pv[0x36] >> 1) << 16 | 0x80u << 24;
    }

    openrac_strip strip =
        {.count = STRIP,
         .positions = positions,
         .colours = colours,
         .coordinates = uvs,
         .flags = OPENRAC_STRIP_LIQUID,
         .image = w->image};

    /* A free camera moves on while the game waits, so the window lays its water again. */
    if (around) {
        openrac_frame_strips_follow(&(openrac_frame_follow_desc){
            .lay = lay_water,
            .data = &water,
            .size = sizeof water,
            .vertices = QUARTERS * (uint32_t)(row_count - 1) * 2u * STRIP,
            .eye = {eye.x, eye.y, eye.z},
            .forward = {look.x, look.y, look.z},
        });
    }

    /* The game's camera has one grid, a free one four. */
    for (int g = 0; g < (around ? QUARTERS : 1); ++g) {
        Point points[2][COLUMNS];

        fill_row(p, &grids[g], &rows[0], points[0]);

        /* each pair of rows: the reflection, then the surface over it */
        for (int r = 1; r < row_count; ++r) {
            const Point* nearer = points[(r - 1) % 2];
            Point* farther = points[r % 2];

            fill_row(p, &grids[g], &rows[r], farther);

            /* The reflection first, then the surface over it. */
            for (int layer = 0; layer < 2; ++layer) {
                /* Layer 0 is the reflection, layer 1 the surface. */
                if (layer == 0) {
                    set_layer(w, reflection_tex0, reflection_alpha, kTestReflection, kTex1Reflection);
                } else {
                    set_layer(w, surface_tex0, surface_alpha, kTestSurface, kTex1);
                }

                /* The strip routine takes a vertex's three parts apart. */
                for (int n = 0; n < STRIP; ++n) {
                    const openrac_frame_strip_vertex v =
                        strip_vertex(&water, nearer, farther, layer, n);

                    /* The guest arrays hold three floats, two floats and a colour per vertex. */
                    memcpy(G(positions + 12u * (gaddr)n), v.position, sizeof v.position);
                    memcpy(G(uvs + 8u * (gaddr)n), v.st, sizeof v.st);
                    GREF(uint32_t, colours + 4u * (gaddr)n) = v.rgba;
                }

                /* With no texture, and no white one for it, the layer is its colours alone. */
                strip.plain =
                    (layer ? surface_texture : reflection_texture) < 0 && w->white_texture < 0;
                w->strip(&strip);
            }
        }
    }

    /* The strips after these are not the water's. */
    if (around) {
        openrac_frame_strips_follow(NULL);
    }

    w->set(GS_TEST_1, w->tests_after);

    return 1;
}

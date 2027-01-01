/* Generated from sdk/bindings/rac4.json by sdk/tools/gen_binding.py. Do not edit. */

/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The script mods' side of the game's hook points, their names and its fields (docs/port/MODS.md,
 * sections 4 and 11; openrac/script_binding.h). */
#include <stddef.h>
#include <stdint.h>

#include "openrac/script_binding.h"

static const openrac_script_point k_points[49];

/* Shape S0: void(u32,f32) (hero, amount). */
typedef void (*S0_fn)(uint32_t, float);
static const uint8_t k_S0_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_F32};
static const char* const k_S0_names[] = {"hero", "amount"};
static void S0_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S0_fn)original)((uint32_t)v[0].i, (float)v[1].f);
}
#define S0_THUNK(N, I, K) static void N##_##K(uint32_t hero, float amount) { \
    openrac_script_value v[2] = {{0, 0.0}}; \
    v[0].i = (int64_t)hero; \
    v[1].f = (double)amount; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S0_fn)k_##N##_links[K].original)(hero, amount); \
        return; \
    } \
}
#define S0_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S0_THUNK(N, I, 0) S0_THUNK(N, I, 1) S0_THUNK(N, I, 2) S0_THUNK(N, I, 3) S0_THUNK(N, I, 4) S0_THUNK(N, I, 5) S0_THUNK(N, I, 6) S0_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S1: i32(u32,i32) (hero, mode). */
typedef int32_t (*S1_fn)(uint32_t, int32_t);
static const uint8_t k_S1_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_I32};
static const char* const k_S1_names[] = {"hero", "mode"};
static void S1_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    r->i = ((S1_fn)original)((uint32_t)v[0].i, (int32_t)v[1].i);
}
#define S1_THUNK(N, I, K) static int32_t N##_##K(uint32_t hero, int32_t mode) { \
    openrac_script_value v[2] = {{0, 0.0}}; \
    v[0].i = (int64_t)hero; \
    v[1].i = (int64_t)mode; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        return ((S1_fn)k_##N##_links[K].original)(hero, mode); \
    } \
    return (int32_t)r.i; \
}
#define S1_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S1_THUNK(N, I, 0) S1_THUNK(N, I, 1) S1_THUNK(N, I, 2) S1_THUNK(N, I, 3) S1_THUNK(N, I, 4) S1_THUNK(N, I, 5) S1_THUNK(N, I, 6) S1_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S2: void(u32) (hero). */
typedef void (*S2_fn)(uint32_t);
static const uint8_t k_S2_kinds[] = {OPENRAC_SV_U32};
static const char* const k_S2_names[] = {"hero"};
static void S2_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S2_fn)original)((uint32_t)v[0].i);
}
#define S2_THUNK(N, I, K) static void N##_##K(uint32_t hero) { \
    openrac_script_value v[1] = {{0, 0.0}}; \
    v[0].i = (int64_t)hero; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S2_fn)k_##N##_links[K].original)(hero); \
        return; \
    } \
}
#define S2_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S2_THUNK(N, I, 0) S2_THUNK(N, I, 1) S2_THUNK(N, I, 2) S2_THUNK(N, I, 3) S2_THUNK(N, I, 4) S2_THUNK(N, I, 5) S2_THUNK(N, I, 6) S2_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S3: void(u32,f32,f32) (hero, up, down). */
typedef void (*S3_fn)(uint32_t, float, float);
static const uint8_t k_S3_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_F32, OPENRAC_SV_F32};
static const char* const k_S3_names[] = {"hero", "up", "down"};
static void S3_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S3_fn)original)((uint32_t)v[0].i, (float)v[1].f, (float)v[2].f);
}
#define S3_THUNK(N, I, K) static void N##_##K(uint32_t hero, float up, float down) { \
    openrac_script_value v[3] = {{0, 0.0}}; \
    v[0].i = (int64_t)hero; \
    v[1].f = (double)up; \
    v[2].f = (double)down; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S3_fn)k_##N##_links[K].original)(hero, up, down); \
        return; \
    } \
}
#define S3_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S3_THUNK(N, I, 0) S3_THUNK(N, I, 1) S3_THUNK(N, I, 2) S3_THUNK(N, I, 3) S3_THUNK(N, I, 4) S3_THUNK(N, I, 5) S3_THUNK(N, I, 6) S3_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S4: void(u32,i32,f32,f32,f32) (hero, mode, accel, damping, limit). */
typedef void (*S4_fn)(uint32_t, int32_t, float, float, float);
static const uint8_t k_S4_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_I32, OPENRAC_SV_F32, OPENRAC_SV_F32, OPENRAC_SV_F32};
static const char* const k_S4_names[] = {"hero", "mode", "accel", "damping", "limit"};
static void S4_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S4_fn)original)((uint32_t)v[0].i, (int32_t)v[1].i, (float)v[2].f, (float)v[3].f, (float)v[4].f);
}
#define S4_THUNK(N, I, K) static void N##_##K(uint32_t hero, int32_t mode, float accel, float damping, float limit) { \
    openrac_script_value v[5] = {{0, 0.0}}; \
    v[0].i = (int64_t)hero; \
    v[1].i = (int64_t)mode; \
    v[2].f = (double)accel; \
    v[3].f = (double)damping; \
    v[4].f = (double)limit; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S4_fn)k_##N##_links[K].original)(hero, mode, accel, damping, limit); \
        return; \
    } \
}
#define S4_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S4_THUNK(N, I, 0) S4_THUNK(N, I, 1) S4_THUNK(N, I, 2) S4_THUNK(N, I, 3) S4_THUNK(N, I, 4) S4_THUNK(N, I, 5) S4_THUNK(N, I, 6) S4_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S5: void(i32,i32,i32,i32,i32) (inventory, item, level, refill, new_mod). */
typedef void (*S5_fn)(int32_t, int32_t, int32_t, int32_t, int32_t);
static const uint8_t k_S5_kinds[] = {OPENRAC_SV_I32, OPENRAC_SV_I32, OPENRAC_SV_I32, OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S5_names[] = {"inventory", "item", "level", "refill", "new_mod"};
static void S5_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S5_fn)original)((int32_t)v[0].i, (int32_t)v[1].i, (int32_t)v[2].i, (int32_t)v[3].i, (int32_t)v[4].i);
}
#define S5_THUNK(N, I, K) static void N##_##K(int32_t inventory, int32_t item, int32_t level, int32_t refill, int32_t new_mod) { \
    openrac_script_value v[5] = {{0, 0.0}}; \
    v[0].i = (int64_t)inventory; \
    v[1].i = (int64_t)item; \
    v[2].i = (int64_t)level; \
    v[3].i = (int64_t)refill; \
    v[4].i = (int64_t)new_mod; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S5_fn)k_##N##_links[K].original)(inventory, item, level, refill, new_mod); \
        return; \
    } \
}
#define S5_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S5_THUNK(N, I, 0) S5_THUNK(N, I, 1) S5_THUNK(N, I, 2) S5_THUNK(N, I, 3) S5_THUNK(N, I, 4) S5_THUNK(N, I, 5) S5_THUNK(N, I, 6) S5_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S6: void(i32,i32) (inventory, item). */
typedef void (*S6_fn)(int32_t, int32_t);
static const uint8_t k_S6_kinds[] = {OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S6_names[] = {"inventory", "item"};
static void S6_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S6_fn)original)((int32_t)v[0].i, (int32_t)v[1].i);
}
#define S6_THUNK(N, I, K) static void N##_##K(int32_t inventory, int32_t item) { \
    openrac_script_value v[2] = {{0, 0.0}}; \
    v[0].i = (int64_t)inventory; \
    v[1].i = (int64_t)item; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S6_fn)k_##N##_links[K].original)(inventory, item); \
        return; \
    } \
}
#define S6_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S6_THUNK(N, I, 0) S6_THUNK(N, I, 1) S6_THUNK(N, I, 2) S6_THUNK(N, I, 3) S6_THUNK(N, I, 4) S6_THUNK(N, I, 5) S6_THUNK(N, I, 6) S6_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S7: void(i32,i32,u32,i32,i32,i32) (inventory, item, moby, effect, player, screen). */
typedef void (*S7_fn)(int32_t, int32_t, uint32_t, int32_t, int32_t, int32_t);
static const uint8_t k_S7_kinds[] = {OPENRAC_SV_I32, OPENRAC_SV_I32, OPENRAC_SV_U32, OPENRAC_SV_I32, OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S7_names[] = {"inventory", "item", "moby", "effect", "player", "screen"};
static void S7_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S7_fn)original)((int32_t)v[0].i, (int32_t)v[1].i, (uint32_t)v[2].i, (int32_t)v[3].i, (int32_t)v[4].i, (int32_t)v[5].i);
}
#define S7_THUNK(N, I, K) static void N##_##K(int32_t inventory, int32_t item, uint32_t moby, int32_t effect, int32_t player, int32_t screen) { \
    openrac_script_value v[6] = {{0, 0.0}}; \
    v[0].i = (int64_t)inventory; \
    v[1].i = (int64_t)item; \
    v[2].i = (int64_t)moby; \
    v[3].i = (int64_t)effect; \
    v[4].i = (int64_t)player; \
    v[5].i = (int64_t)screen; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S7_fn)k_##N##_links[K].original)(inventory, item, moby, effect, player, screen); \
        return; \
    } \
}
#define S7_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S7_THUNK(N, I, 0) S7_THUNK(N, I, 1) S7_THUNK(N, I, 2) S7_THUNK(N, I, 3) S7_THUNK(N, I, 4) S7_THUNK(N, I, 5) S7_THUNK(N, I, 6) S7_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S8: i32(u32,i32,i32) (inventory, item, amount). */
typedef int32_t (*S8_fn)(uint32_t, int32_t, int32_t);
static const uint8_t k_S8_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S8_names[] = {"inventory", "item", "amount"};
static void S8_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    r->i = ((S8_fn)original)((uint32_t)v[0].i, (int32_t)v[1].i, (int32_t)v[2].i);
}
#define S8_THUNK(N, I, K) static int32_t N##_##K(uint32_t inventory, int32_t item, int32_t amount) { \
    openrac_script_value v[3] = {{0, 0.0}}; \
    v[0].i = (int64_t)inventory; \
    v[1].i = (int64_t)item; \
    v[2].i = (int64_t)amount; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        return ((S8_fn)k_##N##_links[K].original)(inventory, item, amount); \
    } \
    return (int32_t)r.i; \
}
#define S8_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S8_THUNK(N, I, 0) S8_THUNK(N, I, 1) S8_THUNK(N, I, 2) S8_THUNK(N, I, 3) S8_THUNK(N, I, 4) S8_THUNK(N, I, 5) S8_THUNK(N, I, 6) S8_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S9: i32(i32,i32) (item, level). */
typedef int32_t (*S9_fn)(int32_t, int32_t);
static const uint8_t k_S9_kinds[] = {OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S9_names[] = {"item", "level"};
static void S9_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    r->i = ((S9_fn)original)((int32_t)v[0].i, (int32_t)v[1].i);
}
#define S9_THUNK(N, I, K) static int32_t N##_##K(int32_t item, int32_t level) { \
    openrac_script_value v[2] = {{0, 0.0}}; \
    v[0].i = (int64_t)item; \
    v[1].i = (int64_t)level; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        return ((S9_fn)k_##N##_links[K].original)(item, level); \
    } \
    return (int32_t)r.i; \
}
#define S9_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S9_THUNK(N, I, 0) S9_THUNK(N, I, 1) S9_THUNK(N, I, 2) S9_THUNK(N, I, 3) S9_THUNK(N, I, 4) S9_THUNK(N, I, 5) S9_THUNK(N, I, 6) S9_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S10: i32(i32,i32,i32) (inventory, item, amount). */
typedef int32_t (*S10_fn)(int32_t, int32_t, int32_t);
static const uint8_t k_S10_kinds[] = {OPENRAC_SV_I32, OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S10_names[] = {"inventory", "item", "amount"};
static void S10_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    r->i = ((S10_fn)original)((int32_t)v[0].i, (int32_t)v[1].i, (int32_t)v[2].i);
}
#define S10_THUNK(N, I, K) static int32_t N##_##K(int32_t inventory, int32_t item, int32_t amount) { \
    openrac_script_value v[3] = {{0, 0.0}}; \
    v[0].i = (int64_t)inventory; \
    v[1].i = (int64_t)item; \
    v[2].i = (int64_t)amount; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        return ((S10_fn)k_##N##_links[K].original)(inventory, item, amount); \
    } \
    return (int32_t)r.i; \
}
#define S10_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S10_THUNK(N, I, 0) S10_THUNK(N, I, 1) S10_THUNK(N, I, 2) S10_THUNK(N, I, 3) S10_THUNK(N, I, 4) S10_THUNK(N, I, 5) S10_THUNK(N, I, 6) S10_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S11: void(u32,i32,i32) (inventory, item, amount). */
typedef void (*S11_fn)(uint32_t, int32_t, int32_t);
static const uint8_t k_S11_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S11_names[] = {"inventory", "item", "amount"};
static void S11_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S11_fn)original)((uint32_t)v[0].i, (int32_t)v[1].i, (int32_t)v[2].i);
}
#define S11_THUNK(N, I, K) static void N##_##K(uint32_t inventory, int32_t item, int32_t amount) { \
    openrac_script_value v[3] = {{0, 0.0}}; \
    v[0].i = (int64_t)inventory; \
    v[1].i = (int64_t)item; \
    v[2].i = (int64_t)amount; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S11_fn)k_##N##_links[K].original)(inventory, item, amount); \
        return; \
    } \
}
#define S11_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S11_THUNK(N, I, 0) S11_THUNK(N, I, 1) S11_THUNK(N, I, 2) S11_THUNK(N, I, 3) S11_THUNK(N, I, 4) S11_THUNK(N, I, 5) S11_THUNK(N, I, 6) S11_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S12: i16(i32,i32) (inventory, item). */
typedef int16_t (*S12_fn)(int32_t, int32_t);
static const uint8_t k_S12_kinds[] = {OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S12_names[] = {"inventory", "item"};
static void S12_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    r->i = ((S12_fn)original)((int32_t)v[0].i, (int32_t)v[1].i);
}
#define S12_THUNK(N, I, K) static int16_t N##_##K(int32_t inventory, int32_t item) { \
    openrac_script_value v[2] = {{0, 0.0}}; \
    v[0].i = (int64_t)inventory; \
    v[1].i = (int64_t)item; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        return ((S12_fn)k_##N##_links[K].original)(inventory, item); \
    } \
    return (int16_t)r.i; \
}
#define S12_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S12_THUNK(N, I, 0) S12_THUNK(N, I, 1) S12_THUNK(N, I, 2) S12_THUNK(N, I, 3) S12_THUNK(N, I, 4) S12_THUNK(N, I, 5) S12_THUNK(N, I, 6) S12_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S13: void(u32,i32,i32,i32) (inventory, mod, popup, item). */
typedef void (*S13_fn)(uint32_t, int32_t, int32_t, int32_t);
static const uint8_t k_S13_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_I32, OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S13_names[] = {"inventory", "mod", "popup", "item"};
static void S13_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S13_fn)original)((uint32_t)v[0].i, (int32_t)v[1].i, (int32_t)v[2].i, (int32_t)v[3].i);
}
#define S13_THUNK(N, I, K) static void N##_##K(uint32_t inventory, int32_t mod, int32_t popup, int32_t item) { \
    openrac_script_value v[4] = {{0, 0.0}}; \
    v[0].i = (int64_t)inventory; \
    v[1].i = (int64_t)mod; \
    v[2].i = (int64_t)popup; \
    v[3].i = (int64_t)item; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S13_fn)k_##N##_links[K].original)(inventory, mod, popup, item); \
        return; \
    } \
}
#define S13_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S13_THUNK(N, I, 0) S13_THUNK(N, I, 1) S13_THUNK(N, I, 2) S13_THUNK(N, I, 3) S13_THUNK(N, I, 4) S13_THUNK(N, I, 5) S13_THUNK(N, I, 6) S13_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S14: i32(i32,i32,i32) (inventory, item, mod). */
typedef int32_t (*S14_fn)(int32_t, int32_t, int32_t);
static const uint8_t k_S14_kinds[] = {OPENRAC_SV_I32, OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S14_names[] = {"inventory", "item", "mod"};
static void S14_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    r->i = ((S14_fn)original)((int32_t)v[0].i, (int32_t)v[1].i, (int32_t)v[2].i);
}
#define S14_THUNK(N, I, K) static int32_t N##_##K(int32_t inventory, int32_t item, int32_t mod) { \
    openrac_script_value v[3] = {{0, 0.0}}; \
    v[0].i = (int64_t)inventory; \
    v[1].i = (int64_t)item; \
    v[2].i = (int64_t)mod; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        return ((S14_fn)k_##N##_links[K].original)(inventory, item, mod); \
    } \
    return (int32_t)r.i; \
}
#define S14_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S14_THUNK(N, I, 0) S14_THUNK(N, I, 1) S14_THUNK(N, I, 2) S14_THUNK(N, I, 3) S14_THUNK(N, I, 4) S14_THUNK(N, I, 5) S14_THUNK(N, I, 6) S14_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S15: i32(u32,i32,i32) (inventory, item, mod). */
typedef int32_t (*S15_fn)(uint32_t, int32_t, int32_t);
static const uint8_t k_S15_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S15_names[] = {"inventory", "item", "mod"};
static void S15_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    r->i = ((S15_fn)original)((uint32_t)v[0].i, (int32_t)v[1].i, (int32_t)v[2].i);
}
#define S15_THUNK(N, I, K) static int32_t N##_##K(uint32_t inventory, int32_t item, int32_t mod) { \
    openrac_script_value v[3] = {{0, 0.0}}; \
    v[0].i = (int64_t)inventory; \
    v[1].i = (int64_t)item; \
    v[2].i = (int64_t)mod; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        return ((S15_fn)k_##N##_links[K].original)(inventory, item, mod); \
    } \
    return (int32_t)r.i; \
}
#define S15_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S15_THUNK(N, I, 0) S15_THUNK(N, I, 1) S15_THUNK(N, I, 2) S15_THUNK(N, I, 3) S15_THUNK(N, I, 4) S15_THUNK(N, I, 5) S15_THUNK(N, I, 6) S15_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S16: i32(u32,i32,i32,i32) (rows, max, vehicles, missions). */
typedef int32_t (*S16_fn)(uint32_t, int32_t, int32_t, int32_t);
static const uint8_t k_S16_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_I32, OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S16_names[] = {"rows", "max", "vehicles", "missions"};
static void S16_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    r->i = ((S16_fn)original)((uint32_t)v[0].i, (int32_t)v[1].i, (int32_t)v[2].i, (int32_t)v[3].i);
}
#define S16_THUNK(N, I, K) static int32_t N##_##K(uint32_t rows, int32_t max, int32_t vehicles, int32_t missions) { \
    openrac_script_value v[4] = {{0, 0.0}}; \
    v[0].i = (int64_t)rows; \
    v[1].i = (int64_t)max; \
    v[2].i = (int64_t)vehicles; \
    v[3].i = (int64_t)missions; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        return ((S16_fn)k_##N##_links[K].original)(rows, max, vehicles, missions); \
    } \
    return (int32_t)r.i; \
}
#define S16_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S16_THUNK(N, I, 0) S16_THUNK(N, I, 1) S16_THUNK(N, I, 2) S16_THUNK(N, I, 3) S16_THUNK(N, I, 4) S16_THUNK(N, I, 5) S16_THUNK(N, I, 6) S16_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S17: i32(u32,i32,i32) (row, player, variant). */
typedef int32_t (*S17_fn)(uint32_t, int32_t, int32_t);
static const uint8_t k_S17_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S17_names[] = {"row", "player", "variant"};
static void S17_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    r->i = ((S17_fn)original)((uint32_t)v[0].i, (int32_t)v[1].i, (int32_t)v[2].i);
}
#define S17_THUNK(N, I, K) static int32_t N##_##K(uint32_t row, int32_t player, int32_t variant) { \
    openrac_script_value v[3] = {{0, 0.0}}; \
    v[0].i = (int64_t)row; \
    v[1].i = (int64_t)player; \
    v[2].i = (int64_t)variant; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        return ((S17_fn)k_##N##_links[K].original)(row, player, variant); \
    } \
    return (int32_t)r.i; \
}
#define S17_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S17_THUNK(N, I, 0) S17_THUNK(N, I, 1) S17_THUNK(N, I, 2) S17_THUNK(N, I, 3) S17_THUNK(N, I, 4) S17_THUNK(N, I, 5) S17_THUNK(N, I, 6) S17_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S18: void(u32) (moby). */
typedef void (*S18_fn)(uint32_t);
static const uint8_t k_S18_kinds[] = {OPENRAC_SV_U32};
static const char* const k_S18_names[] = {"moby"};
static void S18_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S18_fn)original)((uint32_t)v[0].i);
}
#define S18_THUNK(N, I, K) static void N##_##K(uint32_t moby) { \
    openrac_script_value v[1] = {{0, 0.0}}; \
    v[0].i = (int64_t)moby; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S18_fn)k_##N##_links[K].original)(moby); \
        return; \
    } \
}
#define S18_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S18_THUNK(N, I, 0) S18_THUNK(N, I, 1) S18_THUNK(N, I, 2) S18_THUNK(N, I, 3) S18_THUNK(N, I, 4) S18_THUNK(N, I, 5) S18_THUNK(N, I, 6) S18_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S19: void(u32,u32) (victim, record). */
typedef void (*S19_fn)(uint32_t, uint32_t);
static const uint8_t k_S19_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_U32};
static const char* const k_S19_names[] = {"victim", "record"};
static void S19_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S19_fn)original)((uint32_t)v[0].i, (uint32_t)v[1].i);
}
#define S19_THUNK(N, I, K) static void N##_##K(uint32_t victim, uint32_t record) { \
    openrac_script_value v[2] = {{0, 0.0}}; \
    v[0].i = (int64_t)victim; \
    v[1].i = (int64_t)record; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S19_fn)k_##N##_links[K].original)(victim, record); \
        return; \
    } \
}
#define S19_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S19_THUNK(N, I, 0) S19_THUNK(N, I, 1) S19_THUNK(N, I, 2) S19_THUNK(N, I, 3) S19_THUNK(N, I, 4) S19_THUNK(N, I, 5) S19_THUNK(N, I, 6) S19_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S20: void(u32,u32,u32,u32,u32,u32) (moby, damage, friendly, push, reaction, hit). */
typedef void (*S20_fn)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
static const uint8_t k_S20_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_U32, OPENRAC_SV_U32, OPENRAC_SV_U32, OPENRAC_SV_U32, OPENRAC_SV_U32};
static const char* const k_S20_names[] = {"moby", "damage", "friendly", "push", "reaction", "hit"};
static void S20_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S20_fn)original)((uint32_t)v[0].i, (uint32_t)v[1].i, (uint32_t)v[2].i, (uint32_t)v[3].i, (uint32_t)v[4].i, (uint32_t)v[5].i);
}
#define S20_THUNK(N, I, K) static void N##_##K(uint32_t moby, uint32_t damage, uint32_t friendly, uint32_t push, uint32_t reaction, uint32_t hit) { \
    openrac_script_value v[6] = {{0, 0.0}}; \
    v[0].i = (int64_t)moby; \
    v[1].i = (int64_t)damage; \
    v[2].i = (int64_t)friendly; \
    v[3].i = (int64_t)push; \
    v[4].i = (int64_t)reaction; \
    v[5].i = (int64_t)hit; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S20_fn)k_##N##_links[K].original)(moby, damage, friendly, push, reaction, hit); \
        return; \
    } \
}
#define S20_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S20_THUNK(N, I, 0) S20_THUNK(N, I, 1) S20_THUNK(N, I, 2) S20_THUNK(N, I, 3) S20_THUNK(N, I, 4) S20_THUNK(N, I, 5) S20_THUNK(N, I, 6) S20_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S21: i32(u32,i32,i32) (moby, amount, count). */
typedef int32_t (*S21_fn)(uint32_t, int32_t, int32_t);
static const uint8_t k_S21_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S21_names[] = {"moby", "amount", "count"};
static void S21_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    r->i = ((S21_fn)original)((uint32_t)v[0].i, (int32_t)v[1].i, (int32_t)v[2].i);
}
#define S21_THUNK(N, I, K) static int32_t N##_##K(uint32_t moby, int32_t amount, int32_t count) { \
    openrac_script_value v[3] = {{0, 0.0}}; \
    v[0].i = (int64_t)moby; \
    v[1].i = (int64_t)amount; \
    v[2].i = (int64_t)count; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        return ((S21_fn)k_##N##_links[K].original)(moby, amount, count); \
    } \
    return (int32_t)r.i; \
}
#define S21_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S21_THUNK(N, I, 0) S21_THUNK(N, I, 1) S21_THUNK(N, I, 2) S21_THUNK(N, I, 3) S21_THUNK(N, I, 4) S21_THUNK(N, I, 5) S21_THUNK(N, I, 6) S21_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S22: void() (no parameters). */
typedef void (*S22_fn)(void);
static const uint8_t k_S22_kinds[] = {OPENRAC_SV_VOID};
static const char* const k_S22_names[] = {NULL};
static void S22_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)v;
    (void)r;
    ((S22_fn)original)();
}
#define S22_THUNK(N, I, K) static void N##_##K(void) { \
    openrac_script_value v[1] = {{0, 0.0}}; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S22_fn)k_##N##_links[K].original)(); \
        return; \
    } \
}
#define S22_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S22_THUNK(N, I, 0) S22_THUNK(N, I, 1) S22_THUNK(N, I, 2) S22_THUNK(N, I, 3) S22_THUNK(N, I, 4) S22_THUNK(N, I, 5) S22_THUNK(N, I, 6) S22_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S23: void(i32) (mission). */
typedef void (*S23_fn)(int32_t);
static const uint8_t k_S23_kinds[] = {OPENRAC_SV_I32};
static const char* const k_S23_names[] = {"mission"};
static void S23_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S23_fn)original)((int32_t)v[0].i);
}
#define S23_THUNK(N, I, K) static void N##_##K(int32_t mission) { \
    openrac_script_value v[1] = {{0, 0.0}}; \
    v[0].i = (int64_t)mission; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S23_fn)k_##N##_links[K].original)(mission); \
        return; \
    } \
}
#define S23_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S23_THUNK(N, I, 0) S23_THUNK(N, I, 1) S23_THUNK(N, I, 2) S23_THUNK(N, I, 3) S23_THUNK(N, I, 4) S23_THUNK(N, I, 5) S23_THUNK(N, I, 6) S23_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S24: i32(u32) (requirement). */
typedef int32_t (*S24_fn)(uint32_t);
static const uint8_t k_S24_kinds[] = {OPENRAC_SV_U32};
static const char* const k_S24_names[] = {"requirement"};
static void S24_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    r->i = ((S24_fn)original)((uint32_t)v[0].i);
}
#define S24_THUNK(N, I, K) static int32_t N##_##K(uint32_t requirement) { \
    openrac_script_value v[1] = {{0, 0.0}}; \
    v[0].i = (int64_t)requirement; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        return ((S24_fn)k_##N##_links[K].original)(requirement); \
    } \
    return (int32_t)r.i; \
}
#define S24_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S24_THUNK(N, I, 0) S24_THUNK(N, I, 1) S24_THUNK(N, I, 2) S24_THUNK(N, I, 3) S24_THUNK(N, I, 4) S24_THUNK(N, I, 5) S24_THUNK(N, I, 6) S24_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S25: i32(i32,i32) (level, mission). */
typedef int32_t (*S25_fn)(int32_t, int32_t);
static const uint8_t k_S25_kinds[] = {OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S25_names[] = {"level", "mission"};
static void S25_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    r->i = ((S25_fn)original)((int32_t)v[0].i, (int32_t)v[1].i);
}
#define S25_THUNK(N, I, K) static int32_t N##_##K(int32_t level, int32_t mission) { \
    openrac_script_value v[2] = {{0, 0.0}}; \
    v[0].i = (int64_t)level; \
    v[1].i = (int64_t)mission; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        return ((S25_fn)k_##N##_links[K].original)(level, mission); \
    } \
    return (int32_t)r.i; \
}
#define S25_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S25_THUNK(N, I, 0) S25_THUNK(N, I, 1) S25_THUNK(N, I, 2) S25_THUNK(N, I, 3) S25_THUNK(N, I, 4) S25_THUNK(N, I, 5) S25_THUNK(N, I, 6) S25_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S26: void(i32,i32) (level, key). */
typedef void (*S26_fn)(int32_t, int32_t);
static const uint8_t k_S26_kinds[] = {OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S26_names[] = {"level", "key"};
static void S26_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S26_fn)original)((int32_t)v[0].i, (int32_t)v[1].i);
}
#define S26_THUNK(N, I, K) static void N##_##K(int32_t level, int32_t key) { \
    openrac_script_value v[2] = {{0, 0.0}}; \
    v[0].i = (int64_t)level; \
    v[1].i = (int64_t)key; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S26_fn)k_##N##_links[K].original)(level, key); \
        return; \
    } \
}
#define S26_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S26_THUNK(N, I, 0) S26_THUNK(N, I, 1) S26_THUNK(N, I, 2) S26_THUNK(N, I, 3) S26_THUNK(N, I, 4) S26_THUNK(N, I, 5) S26_THUNK(N, I, 6) S26_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S27: i32() (no parameters). */
typedef int32_t (*S27_fn)(void);
static const uint8_t k_S27_kinds[] = {OPENRAC_SV_VOID};
static const char* const k_S27_names[] = {NULL};
static void S27_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)v;
    r->i = ((S27_fn)original)();
}
#define S27_THUNK(N, I, K) static int32_t N##_##K(void) { \
    openrac_script_value v[1] = {{0, 0.0}}; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        return ((S27_fn)k_##N##_links[K].original)(); \
    } \
    return (int32_t)r.i; \
}
#define S27_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S27_THUNK(N, I, 0) S27_THUNK(N, I, 1) S27_THUNK(N, I, 2) S27_THUNK(N, I, 3) S27_THUNK(N, I, 4) S27_THUNK(N, I, 5) S27_THUNK(N, I, 6) S27_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S28: void(i32,i32,i32) (level, prepare, param). */
typedef void (*S28_fn)(int32_t, int32_t, int32_t);
static const uint8_t k_S28_kinds[] = {OPENRAC_SV_I32, OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S28_names[] = {"level", "prepare", "param"};
static void S28_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S28_fn)original)((int32_t)v[0].i, (int32_t)v[1].i, (int32_t)v[2].i);
}
#define S28_THUNK(N, I, K) static void N##_##K(int32_t level, int32_t prepare, int32_t param) { \
    openrac_script_value v[3] = {{0, 0.0}}; \
    v[0].i = (int64_t)level; \
    v[1].i = (int64_t)prepare; \
    v[2].i = (int64_t)param; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S28_fn)k_##N##_links[K].original)(level, prepare, param); \
        return; \
    } \
}
#define S28_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S28_THUNK(N, I, 0) S28_THUNK(N, I, 1) S28_THUNK(N, I, 2) S28_THUNK(N, I, 3) S28_THUNK(N, I, 4) S28_THUNK(N, I, 5) S28_THUNK(N, I, 6) S28_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S29: void(i32) (moby). */
typedef void (*S29_fn)(int32_t);
static const uint8_t k_S29_kinds[] = {OPENRAC_SV_I32};
static const char* const k_S29_names[] = {"moby"};
static void S29_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S29_fn)original)((int32_t)v[0].i);
}
#define S29_THUNK(N, I, K) static void N##_##K(int32_t moby) { \
    openrac_script_value v[1] = {{0, 0.0}}; \
    v[0].i = (int64_t)moby; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S29_fn)k_##N##_links[K].original)(moby); \
        return; \
    } \
}
#define S29_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S29_THUNK(N, I, 0) S29_THUNK(N, I, 1) S29_THUNK(N, I, 2) S29_THUNK(N, I, 3) S29_THUNK(N, I, 4) S29_THUNK(N, I, 5) S29_THUNK(N, I, 6) S29_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S30: void(u32,u32) (vehicle, hero). */
typedef void (*S30_fn)(uint32_t, uint32_t);
static const uint8_t k_S30_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_U32};
static const char* const k_S30_names[] = {"vehicle", "hero"};
static void S30_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S30_fn)original)((uint32_t)v[0].i, (uint32_t)v[1].i);
}
#define S30_THUNK(N, I, K) static void N##_##K(uint32_t vehicle, uint32_t hero) { \
    openrac_script_value v[2] = {{0, 0.0}}; \
    v[0].i = (int64_t)vehicle; \
    v[1].i = (int64_t)hero; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S30_fn)k_##N##_links[K].original)(vehicle, hero); \
        return; \
    } \
}
#define S30_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S30_THUNK(N, I, 0) S30_THUNK(N, I, 1) S30_THUNK(N, I, 2) S30_THUNK(N, I, 3) S30_THUNK(N, I, 4) S30_THUNK(N, I, 5) S30_THUNK(N, I, 6) S30_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S31: void(u32,u32,i32,i32) (vehicle, hero, keep, swap). */
typedef void (*S31_fn)(uint32_t, uint32_t, int32_t, int32_t);
static const uint8_t k_S31_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_U32, OPENRAC_SV_I32, OPENRAC_SV_I32};
static const char* const k_S31_names[] = {"vehicle", "hero", "keep", "swap"};
static void S31_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S31_fn)original)((uint32_t)v[0].i, (uint32_t)v[1].i, (int32_t)v[2].i, (int32_t)v[3].i);
}
#define S31_THUNK(N, I, K) static void N##_##K(uint32_t vehicle, uint32_t hero, int32_t keep, int32_t swap) { \
    openrac_script_value v[4] = {{0, 0.0}}; \
    v[0].i = (int64_t)vehicle; \
    v[1].i = (int64_t)hero; \
    v[2].i = (int64_t)keep; \
    v[3].i = (int64_t)swap; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S31_fn)k_##N##_links[K].original)(vehicle, hero, keep, swap); \
        return; \
    } \
}
#define S31_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S31_THUNK(N, I, 0) S31_THUNK(N, I, 1) S31_THUNK(N, I, 2) S31_THUNK(N, I, 3) S31_THUNK(N, I, 4) S31_THUNK(N, I, 5) S31_THUNK(N, I, 6) S31_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S32: void(u32) (vehicle). */
typedef void (*S32_fn)(uint32_t);
static const uint8_t k_S32_kinds[] = {OPENRAC_SV_U32};
static const char* const k_S32_names[] = {"vehicle"};
static void S32_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S32_fn)original)((uint32_t)v[0].i);
}
#define S32_THUNK(N, I, K) static void N##_##K(uint32_t vehicle) { \
    openrac_script_value v[1] = {{0, 0.0}}; \
    v[0].i = (int64_t)vehicle; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S32_fn)k_##N##_links[K].original)(vehicle); \
        return; \
    } \
}
#define S32_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S32_THUNK(N, I, 0) S32_THUNK(N, I, 1) S32_THUNK(N, I, 2) S32_THUNK(N, I, 3) S32_THUNK(N, I, 4) S32_THUNK(N, I, 5) S32_THUNK(N, I, 6) S32_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S33: void(u32,u32,u32) (camera, turn, tilt). */
typedef void (*S33_fn)(uint32_t, uint32_t, uint32_t);
static const uint8_t k_S33_kinds[] = {OPENRAC_SV_U32, OPENRAC_SV_U32, OPENRAC_SV_U32};
static const char* const k_S33_names[] = {"camera", "turn", "tilt"};
static void S33_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S33_fn)original)((uint32_t)v[0].i, (uint32_t)v[1].i, (uint32_t)v[2].i);
}
#define S33_THUNK(N, I, K) static void N##_##K(uint32_t camera, uint32_t turn, uint32_t tilt) { \
    openrac_script_value v[3] = {{0, 0.0}}; \
    v[0].i = (int64_t)camera; \
    v[1].i = (int64_t)turn; \
    v[2].i = (int64_t)tilt; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S33_fn)k_##N##_links[K].original)(camera, turn, tilt); \
        return; \
    } \
}
#define S33_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S33_THUNK(N, I, 0) S33_THUNK(N, I, 1) S33_THUNK(N, I, 2) S33_THUNK(N, I, 3) S33_THUNK(N, I, 4) S33_THUNK(N, I, 5) S33_THUNK(N, I, 6) S33_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S34: u32(i32) (id). */
typedef uint32_t (*S34_fn)(int32_t);
static const uint8_t k_S34_kinds[] = {OPENRAC_SV_I32};
static const char* const k_S34_names[] = {"id"};
static void S34_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    r->i = ((S34_fn)original)((int32_t)v[0].i);
}
#define S34_THUNK(N, I, K) static uint32_t N##_##K(int32_t id) { \
    openrac_script_value v[1] = {{0, 0.0}}; \
    v[0].i = (int64_t)id; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        return ((S34_fn)k_##N##_links[K].original)(id); \
    } \
    return (uint32_t)r.i; \
}
#define S34_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S34_THUNK(N, I, 0) S34_THUNK(N, I, 1) S34_THUNK(N, I, 2) S34_THUNK(N, I, 3) S34_THUNK(N, I, 4) S34_THUNK(N, I, 5) S34_THUNK(N, I, 6) S34_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

/* Shape S35: void(u32) (output). */
typedef void (*S35_fn)(uint32_t);
static const uint8_t k_S35_kinds[] = {OPENRAC_SV_U32};
static const char* const k_S35_names[] = {"output"};
static void S35_call(void* original, const openrac_script_value* v, openrac_script_value* r) {
    (void)r;
    ((S35_fn)original)((uint32_t)v[0].i);
}
#define S35_THUNK(N, I, K) static void N##_##K(uint32_t output) { \
    openrac_script_value v[1] = {{0, 0.0}}; \
    v[0].i = (int64_t)output; \
    openrac_script_value r = {0, 0.0}; \
    if (!openrac_script_dispatch(&k_points[I], &k_##N##_links[K], v, &r)) { \
        ((S35_fn)k_##N##_links[K].original)(output); \
        return; \
    } \
}
#define S35_POINT(N, I) static openrac_script_link k_##N##_links[OPENRAC_SCRIPT_LINKS]; S35_THUNK(N, I, 0) S35_THUNK(N, I, 1) S35_THUNK(N, I, 2) S35_THUNK(N, I, 3) S35_THUNK(N, I, 4) S35_THUNK(N, I, 5) S35_THUNK(N, I, 6) S35_THUNK(N, I, 7) static void* const k_##N##_thunks[OPENRAC_SCRIPT_LINKS] = {(void*)N##_0, (void*)N##_1, (void*)N##_2, (void*)N##_3, (void*)N##_4, (void*)N##_5, (void*)N##_6, (void*)N##_7};

S0_POINT(Hero_TakeDamage, 0) /* rac4.player.take_damage */
S0_POINT(Hero_Heal, 1) /* rac4.player.heal */
S1_POINT(Hero_HandleHit, 2) /* rac4.player.handle_hit */
S2_POINT(Hero_Respawn, 3) /* rac4.player.respawn */
S2_POINT(Hero_Update, 4) /* rac4.player.update */
S3_POINT(Hero_ApproachSpeed, 5) /* rac4.player.approach_speed */
S4_POINT(Hero_TurnToHeading, 6) /* rac4.player.turn_to_heading */
S2_POINT(Hero_InitInventory, 7) /* rac4.player.init_inventory */
S5_POINT(Item_Give, 8) /* rac4.item.give */
S6_POINT(Item_Remove, 9) /* rac4.item.remove */
S7_POINT(Weapon_LevelUp, 10) /* rac4.weapon.level_up */
S8_POINT(Weapon_AddExperience, 11) /* rac4.weapon.add_experience */
S9_POINT(Weapon_LevelExperience, 12) /* rac4.weapon.level_experience */
S10_POINT(Weapon_AddAmmo, 13) /* rac4.weapon.add_ammo */
S11_POINT(Weapon_TakeAmmo, 14) /* rac4.weapon.take_ammo */
S12_POINT(Weapon_MaxAmmo, 15) /* rac4.weapon.max_ammo */
S13_POINT(WeaponMod_GiveAlpha, 16) /* rac4.weapon_mod.give_alpha */
S14_POINT(WeaponMod_FitAlpha, 17) /* rac4.weapon_mod.fit_alpha */
S13_POINT(WeaponMod_UnlockOmega, 18) /* rac4.weapon_mod.unlock_omega */
S15_POINT(WeaponMod_FitOmega, 19) /* rac4.weapon_mod.fit_omega */
S16_POINT(Vendor_BuildList, 20) /* rac4.vendor.build_list */
S17_POINT(Vendor_Buy, 21) /* rac4.vendor.buy */
S18_POINT(Moby_RecordDeath, 22) /* rac4.moby.record_death */
S19_POINT(Moby_PostHit, 23) /* rac4.combat.post_hit */
S20_POINT(Moby_ResolveHit, 24) /* rac4.combat.resolve_hit */
S21_POINT(Bolt_SpawnPickups, 25) /* rac4.bolt.spawn_pickups */
S18_POINT(Bolt_Collect, 26) /* rac4.bolt.collect */
S22_POINT(Bolt_RaiseMultiplier, 27) /* rac4.bolt.raise_multiplier */
S23_POINT(Mission_Start, 28) /* rac4.mission.start */
S24_POINT(Mission_IsAvailable, 29) /* rac4.mission.is_available */
S25_POINT(Mission_BoltReward, 30) /* rac4.mission.bolt_reward */
S25_POINT(Mission_PointsReward, 31) /* rac4.mission.points_reward */
S26_POINT(SkillPoint_Complete, 32) /* rac4.skill_point.complete */
S22_POINT(Mission_Complete, 33) /* rac4.mission.complete */
S27_POINT(Level_Load, 34) /* rac4.level.load */
S28_POINT(Level_Request, 35) /* rac4.level.request */
S22_POINT(Level_RestoreCheckpoint, 36) /* rac4.level.restore_checkpoint */
S29_POINT(Squad_UpdateBot, 37) /* rac4.squad.update_bot */
S18_POINT(Squad_RunOrder, 38) /* rac4.squad.run_order */
S18_POINT(Squad_Revive, 39) /* rac4.squad.revive */
S30_POINT(Vehicle_EnterDriver, 40) /* rac4.vehicle.enter_driver */
S30_POINT(Vehicle_EnterPassenger, 41) /* rac4.vehicle.enter_passenger */
S31_POINT(Vehicle_ExitDriver, 42) /* rac4.vehicle.exit_driver */
S32_POINT(Vehicle_UpdateDamage, 43) /* rac4.vehicle.update_damage */
S22_POINT(Hud_QuickSelect_Init, 44) /* rac4.hud.quick_select.init */
S22_POINT(Hud_QuickSelect_Update, 45) /* rac4.hud.quick_select.update */
S33_POINT(FollowCamera_ReadStick, 46) /* rac4.camera.follow.read_stick */
S34_POINT(Text_ById, 47) /* rac4.text.by_id */
S35_POINT(Save_Serialize, 48) /* rac4.save.serialize */

static const openrac_script_point k_points[49] = {
    {"rac4.player.take_damage", "void(u32,f32)", 2, k_S0_kinds, k_S0_names, OPENRAC_SV_VOID, k_Hero_TakeDamage_links, k_Hero_TakeDamage_thunks, S0_call},
    {"rac4.player.heal", "void(u32,f32)", 2, k_S0_kinds, k_S0_names, OPENRAC_SV_VOID, k_Hero_Heal_links, k_Hero_Heal_thunks, S0_call},
    {"rac4.player.handle_hit", "i32(u32,i32)", 2, k_S1_kinds, k_S1_names, OPENRAC_SV_I32, k_Hero_HandleHit_links, k_Hero_HandleHit_thunks, S1_call},
    {"rac4.player.respawn", "void(u32)", 1, k_S2_kinds, k_S2_names, OPENRAC_SV_VOID, k_Hero_Respawn_links, k_Hero_Respawn_thunks, S2_call},
    {"rac4.player.update", "void(u32)", 1, k_S2_kinds, k_S2_names, OPENRAC_SV_VOID, k_Hero_Update_links, k_Hero_Update_thunks, S2_call},
    {"rac4.player.approach_speed", "void(u32,f32,f32)", 3, k_S3_kinds, k_S3_names, OPENRAC_SV_VOID, k_Hero_ApproachSpeed_links, k_Hero_ApproachSpeed_thunks, S3_call},
    {"rac4.player.turn_to_heading", "void(u32,i32,f32,f32,f32)", 5, k_S4_kinds, k_S4_names, OPENRAC_SV_VOID, k_Hero_TurnToHeading_links, k_Hero_TurnToHeading_thunks, S4_call},
    {"rac4.player.init_inventory", "void(u32)", 1, k_S2_kinds, k_S2_names, OPENRAC_SV_VOID, k_Hero_InitInventory_links, k_Hero_InitInventory_thunks, S2_call},
    {"rac4.item.give", "void(i32,i32,i32,i32,i32)", 5, k_S5_kinds, k_S5_names, OPENRAC_SV_VOID, k_Item_Give_links, k_Item_Give_thunks, S5_call},
    {"rac4.item.remove", "void(i32,i32)", 2, k_S6_kinds, k_S6_names, OPENRAC_SV_VOID, k_Item_Remove_links, k_Item_Remove_thunks, S6_call},
    {"rac4.weapon.level_up", "void(i32,i32,u32,i32,i32,i32)", 6, k_S7_kinds, k_S7_names, OPENRAC_SV_VOID, k_Weapon_LevelUp_links, k_Weapon_LevelUp_thunks, S7_call},
    {"rac4.weapon.add_experience", "i32(u32,i32,i32)", 3, k_S8_kinds, k_S8_names, OPENRAC_SV_I32, k_Weapon_AddExperience_links, k_Weapon_AddExperience_thunks, S8_call},
    {"rac4.weapon.level_experience", "i32(i32,i32)", 2, k_S9_kinds, k_S9_names, OPENRAC_SV_I32, k_Weapon_LevelExperience_links, k_Weapon_LevelExperience_thunks, S9_call},
    {"rac4.weapon.add_ammo", "i32(i32,i32,i32)", 3, k_S10_kinds, k_S10_names, OPENRAC_SV_I32, k_Weapon_AddAmmo_links, k_Weapon_AddAmmo_thunks, S10_call},
    {"rac4.weapon.take_ammo", "void(u32,i32,i32)", 3, k_S11_kinds, k_S11_names, OPENRAC_SV_VOID, k_Weapon_TakeAmmo_links, k_Weapon_TakeAmmo_thunks, S11_call},
    {"rac4.weapon.max_ammo", "i16(i32,i32)", 2, k_S12_kinds, k_S12_names, OPENRAC_SV_I16, k_Weapon_MaxAmmo_links, k_Weapon_MaxAmmo_thunks, S12_call},
    {"rac4.weapon_mod.give_alpha", "void(u32,i32,i32,i32)", 4, k_S13_kinds, k_S13_names, OPENRAC_SV_VOID, k_WeaponMod_GiveAlpha_links, k_WeaponMod_GiveAlpha_thunks, S13_call},
    {"rac4.weapon_mod.fit_alpha", "i32(i32,i32,i32)", 3, k_S14_kinds, k_S14_names, OPENRAC_SV_I32, k_WeaponMod_FitAlpha_links, k_WeaponMod_FitAlpha_thunks, S14_call},
    {"rac4.weapon_mod.unlock_omega", "void(u32,i32,i32,i32)", 4, k_S13_kinds, k_S13_names, OPENRAC_SV_VOID, k_WeaponMod_UnlockOmega_links, k_WeaponMod_UnlockOmega_thunks, S13_call},
    {"rac4.weapon_mod.fit_omega", "i32(u32,i32,i32)", 3, k_S15_kinds, k_S15_names, OPENRAC_SV_I32, k_WeaponMod_FitOmega_links, k_WeaponMod_FitOmega_thunks, S15_call},
    {"rac4.vendor.build_list", "i32(u32,i32,i32,i32)", 4, k_S16_kinds, k_S16_names, OPENRAC_SV_I32, k_Vendor_BuildList_links, k_Vendor_BuildList_thunks, S16_call},
    {"rac4.vendor.buy", "i32(u32,i32,i32)", 3, k_S17_kinds, k_S17_names, OPENRAC_SV_I32, k_Vendor_Buy_links, k_Vendor_Buy_thunks, S17_call},
    {"rac4.moby.record_death", "void(u32)", 1, k_S18_kinds, k_S18_names, OPENRAC_SV_VOID, k_Moby_RecordDeath_links, k_Moby_RecordDeath_thunks, S18_call},
    {"rac4.combat.post_hit", "void(u32,u32)", 2, k_S19_kinds, k_S19_names, OPENRAC_SV_VOID, k_Moby_PostHit_links, k_Moby_PostHit_thunks, S19_call},
    {"rac4.combat.resolve_hit", "void(u32,u32,u32,u32,u32,u32)", 6, k_S20_kinds, k_S20_names, OPENRAC_SV_VOID, k_Moby_ResolveHit_links, k_Moby_ResolveHit_thunks, S20_call},
    {"rac4.bolt.spawn_pickups", "i32(u32,i32,i32)", 3, k_S21_kinds, k_S21_names, OPENRAC_SV_I32, k_Bolt_SpawnPickups_links, k_Bolt_SpawnPickups_thunks, S21_call},
    {"rac4.bolt.collect", "void(u32)", 1, k_S18_kinds, k_S18_names, OPENRAC_SV_VOID, k_Bolt_Collect_links, k_Bolt_Collect_thunks, S18_call},
    {"rac4.bolt.raise_multiplier", "void()", 0, k_S22_kinds, k_S22_names, OPENRAC_SV_VOID, k_Bolt_RaiseMultiplier_links, k_Bolt_RaiseMultiplier_thunks, S22_call},
    {"rac4.mission.start", "void(i32)", 1, k_S23_kinds, k_S23_names, OPENRAC_SV_VOID, k_Mission_Start_links, k_Mission_Start_thunks, S23_call},
    {"rac4.mission.is_available", "i32(u32)", 1, k_S24_kinds, k_S24_names, OPENRAC_SV_I32, k_Mission_IsAvailable_links, k_Mission_IsAvailable_thunks, S24_call},
    {"rac4.mission.bolt_reward", "i32(i32,i32)", 2, k_S25_kinds, k_S25_names, OPENRAC_SV_I32, k_Mission_BoltReward_links, k_Mission_BoltReward_thunks, S25_call},
    {"rac4.mission.points_reward", "i32(i32,i32)", 2, k_S25_kinds, k_S25_names, OPENRAC_SV_I32, k_Mission_PointsReward_links, k_Mission_PointsReward_thunks, S25_call},
    {"rac4.skill_point.complete", "void(i32,i32)", 2, k_S26_kinds, k_S26_names, OPENRAC_SV_VOID, k_SkillPoint_Complete_links, k_SkillPoint_Complete_thunks, S26_call},
    {"rac4.mission.complete", "void()", 0, k_S22_kinds, k_S22_names, OPENRAC_SV_VOID, k_Mission_Complete_links, k_Mission_Complete_thunks, S22_call},
    {"rac4.level.load", "i32()", 0, k_S27_kinds, k_S27_names, OPENRAC_SV_I32, k_Level_Load_links, k_Level_Load_thunks, S27_call},
    {"rac4.level.request", "void(i32,i32,i32)", 3, k_S28_kinds, k_S28_names, OPENRAC_SV_VOID, k_Level_Request_links, k_Level_Request_thunks, S28_call},
    {"rac4.level.restore_checkpoint", "void()", 0, k_S22_kinds, k_S22_names, OPENRAC_SV_VOID, k_Level_RestoreCheckpoint_links, k_Level_RestoreCheckpoint_thunks, S22_call},
    {"rac4.squad.update_bot", "void(i32)", 1, k_S29_kinds, k_S29_names, OPENRAC_SV_VOID, k_Squad_UpdateBot_links, k_Squad_UpdateBot_thunks, S29_call},
    {"rac4.squad.run_order", "void(u32)", 1, k_S18_kinds, k_S18_names, OPENRAC_SV_VOID, k_Squad_RunOrder_links, k_Squad_RunOrder_thunks, S18_call},
    {"rac4.squad.revive", "void(u32)", 1, k_S18_kinds, k_S18_names, OPENRAC_SV_VOID, k_Squad_Revive_links, k_Squad_Revive_thunks, S18_call},
    {"rac4.vehicle.enter_driver", "void(u32,u32)", 2, k_S30_kinds, k_S30_names, OPENRAC_SV_VOID, k_Vehicle_EnterDriver_links, k_Vehicle_EnterDriver_thunks, S30_call},
    {"rac4.vehicle.enter_passenger", "void(u32,u32)", 2, k_S30_kinds, k_S30_names, OPENRAC_SV_VOID, k_Vehicle_EnterPassenger_links, k_Vehicle_EnterPassenger_thunks, S30_call},
    {"rac4.vehicle.exit_driver", "void(u32,u32,i32,i32)", 4, k_S31_kinds, k_S31_names, OPENRAC_SV_VOID, k_Vehicle_ExitDriver_links, k_Vehicle_ExitDriver_thunks, S31_call},
    {"rac4.vehicle.update_damage", "void(u32)", 1, k_S32_kinds, k_S32_names, OPENRAC_SV_VOID, k_Vehicle_UpdateDamage_links, k_Vehicle_UpdateDamage_thunks, S32_call},
    {"rac4.hud.quick_select.init", "void()", 0, k_S22_kinds, k_S22_names, OPENRAC_SV_VOID, k_Hud_QuickSelect_Init_links, k_Hud_QuickSelect_Init_thunks, S22_call},
    {"rac4.hud.quick_select.update", "void()", 0, k_S22_kinds, k_S22_names, OPENRAC_SV_VOID, k_Hud_QuickSelect_Update_links, k_Hud_QuickSelect_Update_thunks, S22_call},
    {"rac4.camera.follow.read_stick", "void(u32,u32,u32)", 3, k_S33_kinds, k_S33_names, OPENRAC_SV_VOID, k_FollowCamera_ReadStick_links, k_FollowCamera_ReadStick_thunks, S33_call},
    {"rac4.text.by_id", "u32(i32)", 1, k_S34_kinds, k_S34_names, OPENRAC_SV_U32, k_Text_ById_links, k_Text_ById_thunks, S34_call},
    {"rac4.save.serialize", "void(u32)", 1, k_S35_kinds, k_S35_names, OPENRAC_SV_VOID, k_Save_Serialize_links, k_Save_Serialize_thunks, S35_call},
};

static const openrac_script_alias k_aliases[98] = {
    {"Bolt_Collect", "rac4.bolt.collect"},
    {"Bolt_RaiseMultiplier", "rac4.bolt.raise_multiplier"},
    {"Bolt_SpawnPickups", "rac4.bolt.spawn_pickups"},
    {"FollowCamera_ReadStick", "rac4.camera.follow.read_stick"},
    {"Hero_ApproachSpeed", "rac4.player.approach_speed"},
    {"Hero_HandleHit", "rac4.player.handle_hit"},
    {"Hero_Heal", "rac4.player.heal"},
    {"Hero_InitInventory", "rac4.player.init_inventory"},
    {"Hero_Respawn", "rac4.player.respawn"},
    {"Hero_TakeDamage", "rac4.player.take_damage"},
    {"Hero_TurnToHeading", "rac4.player.turn_to_heading"},
    {"Hero_Update", "rac4.player.update"},
    {"Hud_QuickSelect_Init", "rac4.hud.quick_select.init"},
    {"Hud_QuickSelect_Update", "rac4.hud.quick_select.update"},
    {"Item_Give", "rac4.item.give"},
    {"Item_Remove", "rac4.item.remove"},
    {"Level_Load", "rac4.level.load"},
    {"Level_Request", "rac4.level.request"},
    {"Level_RestoreCheckpoint", "rac4.level.restore_checkpoint"},
    {"Mission_BoltReward", "rac4.mission.bolt_reward"},
    {"Mission_Complete", "rac4.mission.complete"},
    {"Mission_IsAvailable", "rac4.mission.is_available"},
    {"Mission_PointsReward", "rac4.mission.points_reward"},
    {"Mission_Start", "rac4.mission.start"},
    {"Moby_PostHit", "rac4.combat.post_hit"},
    {"Moby_RecordDeath", "rac4.moby.record_death"},
    {"Moby_ResolveHit", "rac4.combat.resolve_hit"},
    {"Save_Serialize", "rac4.save.serialize"},
    {"SkillPoint_Complete", "rac4.skill_point.complete"},
    {"Squad_Revive", "rac4.squad.revive"},
    {"Squad_RunOrder", "rac4.squad.run_order"},
    {"Squad_UpdateBot", "rac4.squad.update_bot"},
    {"Text_ById", "rac4.text.by_id"},
    {"Vehicle_EnterDriver", "rac4.vehicle.enter_driver"},
    {"Vehicle_EnterPassenger", "rac4.vehicle.enter_passenger"},
    {"Vehicle_ExitDriver", "rac4.vehicle.exit_driver"},
    {"Vehicle_UpdateDamage", "rac4.vehicle.update_damage"},
    {"Vendor_BuildList", "rac4.vendor.build_list"},
    {"Vendor_Buy", "rac4.vendor.buy"},
    {"WeaponMod_FitAlpha", "rac4.weapon_mod.fit_alpha"},
    {"WeaponMod_FitOmega", "rac4.weapon_mod.fit_omega"},
    {"WeaponMod_GiveAlpha", "rac4.weapon_mod.give_alpha"},
    {"WeaponMod_UnlockOmega", "rac4.weapon_mod.unlock_omega"},
    {"Weapon_AddAmmo", "rac4.weapon.add_ammo"},
    {"Weapon_AddExperience", "rac4.weapon.add_experience"},
    {"Weapon_LevelExperience", "rac4.weapon.level_experience"},
    {"Weapon_LevelUp", "rac4.weapon.level_up"},
    {"Weapon_MaxAmmo", "rac4.weapon.max_ammo"},
    {"Weapon_TakeAmmo", "rac4.weapon.take_ammo"},
    {"func_0045CA60", "rac4.level.request"},
    {"func_0045E038", "rac4.text.by_id"},
    {"func_00468A78", "rac4.save.serialize"},
    {"func_0046A290", "rac4.mission.start"},
    {"func_0046B330", "rac4.mission.points_reward"},
    {"func_0046B3B8", "rac4.mission.bolt_reward"},
    {"func_004729D8", "rac4.moby.record_death"},
    {"func_00473650", "rac4.bolt.spawn_pickups"},
    {"func_00473778", "rac4.bolt.raise_multiplier"},
    {"func_00474488", "rac4.combat.post_hit"},
    {"func_00481298", "rac4.combat.resolve_hit"},
    {"func_004A9568", "rac4.hud.quick_select.update"},
    {"func_004A9990", "rac4.hud.quick_select.init"},
    {"func_004E6048", "rac4.vendor.build_list"},
    {"func_004E7000", "rac4.vendor.buy"},
    {"func_004F3DA8", "rac4.level.load"},
    {"func_005127A8", "rac4.player.take_damage"},
    {"func_005128B0", "rac4.player.heal"},
    {"func_005185D0", "rac4.player.handle_hit"},
    {"func_0051A110", "rac4.player.respawn"},
    {"func_0051BB40", "rac4.player.turn_to_heading"},
    {"func_0051BEC0", "rac4.player.approach_speed"},
    {"func_00527050", "rac4.player.init_inventory"},
    {"func_0053CDA8", "rac4.vehicle.enter_passenger"},
    {"func_0053D1D0", "rac4.vehicle.enter_driver"},
    {"func_0053D450", "rac4.vehicle.exit_driver"},
    {"func_0053E160", "rac4.vehicle.update_damage"},
    {"func_00547E30", "rac4.weapon.max_ammo"},
    {"func_00547F58", "rac4.weapon.add_ammo"},
    {"func_00547FF8", "rac4.weapon.take_ammo"},
    {"func_005480A8", "rac4.weapon.level_experience"},
    {"func_005481A8", "rac4.weapon.add_experience"},
    {"func_00548DF8", "rac4.item.give"},
    {"func_00548F48", "rac4.item.remove"},
    {"func_00549100", "rac4.weapon.level_up"},
    {"func_00549D20", "rac4.weapon_mod.give_alpha"},
    {"func_00549DC0", "rac4.weapon_mod.unlock_omega"},
    {"func_0054A290", "rac4.weapon_mod.fit_alpha"},
    {"func_0054A370", "rac4.weapon_mod.fit_omega"},
    {"func_0054ACE8", "rac4.mission.is_available"},
    {"func_L00_0058E6A8", "rac4.camera.follow.read_stick"},
    {"func_L00_00664CF8", "rac4.level.restore_checkpoint"},
    {"func_L00_006BF300", "rac4.player.update"},
    {"func_L01_0046AE78", "rac4.bolt.collect"},
    {"func_L01_0049CF70", "rac4.squad.update_bot"},
    {"func_L01_0049DE60", "rac4.squad.run_order"},
    {"func_L01_004A6908", "rac4.squad.revive"},
    {"func_L01_00584568", "rac4.mission.complete"},
    {"func_L01_0064FAF0", "rac4.skill_point.complete"},
};

static const char* const k_discs[] = {"ntsc"};
static const uint32_t k_field_0[] = {0x00171B40u}; /* progress.bolts */
static const uint32_t k_field_1[] = {0x00171B48u}; /* progress.experience */
static const uint32_t k_field_2[] = {0x00171B4Cu}; /* progress.dread_points */
static const uint32_t k_field_3[] = {0x00171B50u}; /* progress.level */
static const uint32_t k_field_4[] = {0x00171B5Cu}; /* progress.skin_points_spent */
static const uint32_t k_field_5[] = {0x00171B5Eu}; /* progress.bolt_multiplier */
static const uint32_t k_field_6[] = {0x00171B66u}; /* progress.challenge_mode */
static const uint32_t k_field_7[] = {0x0021DE10u}; /* game.level */
static const uint32_t k_field_8[] = {0x0021DDB4u}; /* game.mode */
static const uint32_t k_field_9[] = {0x0021DF64u}; /* game.difficulty */
static const uint32_t k_field_10[] = {0x0021DDB8u}; /* game.frame */
static const openrac_script_field k_fields[11] = {
    {"progress.bolts", OPENRAC_SV_I32, 0, k_field_0},
    {"progress.experience", OPENRAC_SV_I32, 0, k_field_1},
    {"progress.dread_points", OPENRAC_SV_I32, 0, k_field_2},
    {"progress.level", OPENRAC_SV_I16, 1, k_field_3},
    {"progress.skin_points_spent", OPENRAC_SV_I16, 0, k_field_4},
    {"progress.bolt_multiplier", OPENRAC_SV_U8, 0, k_field_5},
    {"progress.challenge_mode", OPENRAC_SV_U8, 0, k_field_6},
    {"game.level", OPENRAC_SV_I32, 1, k_field_7},
    {"game.mode", OPENRAC_SV_I32, 1, k_field_8},
    {"game.difficulty", OPENRAC_SV_I32, 0, k_field_9},
    {"game.frame", OPENRAC_SV_I32, 1, k_field_10},
};

static const openrac_script_binding k_binding = {
    "rac4", 1, k_discs, 49, k_points, 11, k_fields, NULL,
    98, k_aliases,
};

const openrac_script_binding* openrac_game_script_binding(void) {
    return &k_binding;
}

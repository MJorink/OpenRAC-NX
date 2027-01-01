/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters' matrix products. The console's are written by hand for its vector unit, so the
 * decompilation has no C for them. A matrix is four rows of four floats, and a vector is
 * multiplied from the left. Each sum adds its products in the order of the vector unit's
 * instructions, which decides its last bit. */
#include "ee_helpers.h"

typedef struct {
    float m[4][4];
} Matrix;

typedef struct {
    float x, y, z;
} Vector;

/* scee::Psp::Gum's state: the matrix that the calls change, and which one that is. */
typedef struct {
    int unused;
    int mode;
    unsigned char dirty[8];
    Matrix* current;
} GumState;

extern GumState gGumState;

extern float sqrtf(float x);

/* Shorter vectors than this keep their length. */
#define SHORTEST_SQUARE 0.00048828125f

/* out = a * b. `out` can be either of the two. */
static __inline__ void Multiply(Matrix* out, const Matrix* a, const Matrix* b) {
    Matrix left = *a;
    Matrix right = *b;
    int row, column;

    for (row = 0; row < 4; row++) {
        const float x = left.m[row][0];
        const float y = left.m[row][1];
        const float z = left.m[row][2];
        const float w = left.m[row][3];

        for (column = 0; column < 4; column++) {
            out->m[row][column] = right.m[0][column] * x + right.m[1][column] * y
                                  + right.m[2][column] * z + right.m[3][column] * w;
        }
    }
}

static __inline__ void MultiplyCurrent(const Matrix* matrix) {
    Multiply(gGumState.current, matrix, gGumState.current);
    gGumState.dirty[gGumState.mode] = 1;
}

static __inline__ void Normalize(Vector* v) {
    const float square = v->x * v->x + v->y * v->y + v->z * v->z;

    if (SHORTEST_SQUARE < square) {
        const float scale = 1.0f / sqrtf(square);

        v->x *= scale;
        v->y *= scale;
        v->z *= scale;
    }
}

static __inline__ void Cross(Vector* out, const Vector* a, const Vector* b) {
    out->x = a->y * b->z - a->z * b->y;
    out->y = a->z * b->x - a->x * b->z;
    out->z = a->x * b->y - a->y * b->x;
}

static __inline__ float Dot(const Vector* a, const Vector* b) {
    return a->x * b->x + a->y * b->y + a->z * b->z;
}

/* VEC_MultiplyMatrix4 (0x01E76FE0) */
void VEC_MultiplyMatrix4__FP7MATRIX4PC7MATRIX4T1(Matrix* out, const Matrix* a, const Matrix* b) {
    Multiply(out, a, b);
}

/* The level modules' copy of it (LEVEL_01.REL + 0x125128). */
void func_L01_00E704A8(Matrix* out, const Matrix* a, const Matrix* b) {
    Multiply(out, a, b);
}

/* scee::Psp::Gum::MultMatrix (0x01E81DE8) */
void MultMatrix__Q34scee3Psp3GumPC14ScePspFMatrix4(const Matrix* matrix) {
    MultiplyCurrent(matrix);
}

/* scee::Psp::Gum::LookAt (0x01E82410): the view from `eye` to `centre`. */
void LookAt__Q34scee3Psp3GumPC14ScePspFVector3N21(
    const Vector* eye, const Vector* centre, const Vector* up
) {
    Matrix view;
    Vector back, side, above;
    Vector upward = *up;

    back.x = eye->x - centre->x;
    back.y = eye->y - centre->y;
    back.z = eye->z - centre->z;
    Normalize(&back);
    Cross(&side, &upward, &back);
    Normalize(&side);
    Cross(&above, &back, &side);

    view.m[0][0] = side.x;
    view.m[0][1] = above.x;
    view.m[0][2] = back.x;
    view.m[0][3] = 0.0f;
    view.m[1][0] = side.y;
    view.m[1][1] = above.y;
    view.m[1][2] = back.y;
    view.m[1][3] = 0.0f;
    view.m[2][0] = side.z;
    view.m[2][1] = above.z;
    view.m[2][2] = back.z;
    view.m[2][3] = 0.0f;
    view.m[3][0] = -Dot(&side, eye);
    view.m[3][1] = -Dot(&above, eye);
    view.m[3][2] = -Dot(&back, eye);
    view.m[3][3] = 1.0f;
    MultiplyCurrent(&view);
}

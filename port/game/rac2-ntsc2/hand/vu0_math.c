/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Going Commando: the game's arctangent, lengths, reflection and quaternions, in C.
 *
 * Retail runs these on the vector unit. The decompilation's own C for them
 * gives the same numbers to a last bit; here every product and sum is the
 * retail one, in its order, so the bits agree too. A sum's third and later
 * terms go in as 1 * term (vmaddbc with a lane of ones), and on the EE that
 * product can be one place below the term: the ones are not to be tidied away.
 */
#include "common.h"

/* The console's square root, and `a` over the square root of `b`: vrsqrt is the two in one step. */
#define vu_sqrt(x) __builtin_sqrtf(x)
#define vu_rsqrt(a, b) ((a) / __builtin_sqrtf(b))

extern float D_001AC460[]; /* the arctangent's eight coefficients, for t to t^15 */
extern float D_001AC480[]; /* a (factor, offset) pair per octant */

/* The sign bit of a float, which retail's bltz on the word tests: set for -0 too. */
static __inline__ unsigned sign_of(float f) {
    return *(unsigned *)&f >> 31;
}

/* x + y + z as the vector unit adds the lanes of a product. */
static __inline__ float lanes_sum(float x, float y, float z) {
    return (x + y) + 1.0f * z;
}

/* The angle of (x, y): pi/4 plus an odd series in (small - big) / (small + big), then turned into
 * the octant; 0 for (0, 0). */
float func_00283BF8(float x, float y) {
    const float ax = __builtin_fabsf(x), ay = __builtin_fabsf(y);
    const unsigned swapped = sign_of(ax - ay);
    const float small = swapped ? ax : ay, big = swapped ? ay : ax;
    const float *low = D_001AC460, *high = D_001AC460 + 4;
    const float *octant = D_001AC480 + 2 * (swapped + 2 * sign_of(y) + 4 * sign_of(x));
    float t, t2, t3, t4, t5, t8;
    float w, w2, w4, t7;
    float sum;

    if (big <= 0.0f) {
        return 0.0f;
    }

    t = (small - big) / (small + big);
    t2 = t * t;
    t4 = t2 * t2;
    t8 = t4 * t4;
    t3 = (0.0f + t) * t2;
    t5 = (0.0f + t) * t4;

    /* The fourth lane starts from 1 * t, which is not always t, and has its own powers. */
    w = 1.0f * t;
    w2 = w * w;
    w4 = w2 * w2;
    t7 = w * w4 * w2;

    sum = t * low[0] + t3 * low[1];
    sum = sum + 1.0f * (t5 * low[2]);
    sum = sum + 1.0f * (t7 * low[3]);
    sum = sum + 1.0f * (t * t8 * high[0]);
    sum = sum + 1.0f * (t3 * t8 * high[1]);
    sum = sum + 1.0f * (t5 * t8 * high[2]);
    sum = sum + 1.0f * (t7 * (w4 * w4) * high[3]);

    return (0.78539819f + sum) * octant[0] + octant[1];
}

/* out = a / s in x, y and z, through 1 / s (vdiv, vmulq); w is a's. */
void func_00283740(float *out, float *a, float s) {
    const float scale = 1.0f / s;
    const float x = a[0], y = a[1], z = a[2];
    const unsigned w = ((unsigned *)a)[3];

    out[0] = x * scale;
    out[1] = y * scale;
    out[2] = z * scale;
    ((unsigned *)out)[3] = w;
}

/* The length of v. */
float func_002837A0(float *v) {
    return vu_sqrt(lanes_sum(v[0] * v[0], v[1] * v[1], v[2] * v[2]));
}

/* How far apart a and b are. */
float func_002837F8(float *a, float *b) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];

    return vu_sqrt(lanes_sum(dx * dx, dy * dy, dz * dz));
}

/* out = a scaled to `length` (vrsqrt); a zero vector gives zeros. w is a's. */
void func_002838D0(float *out, float *a, float length) {
    const float x = a[0], y = a[1], z = a[2];
    const unsigned w = ((unsigned *)a)[3];
    const float squares = lanes_sum(x * x, y * y, z * z);
    const float scale = squares == 0.0f ? 0.0f : vu_rsqrt(length, squares);

    out[0] = squares == 0.0f ? 0.0f : x * scale;
    out[1] = squares == 0.0f ? 0.0f : y * scale;
    out[2] = squares == 0.0f ? 0.0f : z * scale;
    ((unsigned *)out)[3] = w;
}

/* out = a shortened to the length `longest`, and 1; when a is zero or shorter already, out is left
 * alone and the result is 0. */
int func_00283968(float *out, float *a, float longest) {
    const float x = a[0], y = a[1], z = a[2];
    const unsigned w = ((unsigned *)a)[3];
    const float length = vu_sqrt(lanes_sum(x * x, y * y, z * z));
    float scale;

    if (length == 0.0f || longest - length > 0.0f) {
        return 0;
    }

    scale = longest / length;
    out[0] = x * scale;
    out[1] = y * scale;
    out[2] = z * scale;
    ((unsigned *)out)[3] = w;

    return 1;
}

/* out = a mirrored by the plane whose normal is b (any length), when a goes into the plane;
 * otherwise out = a. */
void func_002839D8(float *out, float *a, float *b) {
    const float nx = 0.0f - a[0], ny = 0.0f - a[1], nz = 0.0f - a[2];
    const float scale =
        vu_rsqrt(1.0f, lanes_sum(b[0] * b[0], b[1] * b[1], b[2] * b[2]));
    const float bx = b[0] * scale, by = b[1] * scale, bz = b[2] * scale;
    const float along = lanes_sum(nx * bx, ny * by, nz * bz);
    const unsigned w = ((unsigned *)a)[3];
    float x, y, z;

    if (sign_of(along)) {
        x = a[0];
        y = a[1];
        z = a[2];
    } else {
        x = bx * along - nx;
        y = by * along - ny;
        z = bz * along - nz;
        x = nx + (x + x);
        y = ny + (y + y);
        z = nz + (z + z);
    }

    out[0] = x;
    out[1] = y;
    out[2] = z;
    ((unsigned *)out)[3] = w;
}

/* The gap between two spheres (x, y, z, radius), over 1024: negative when they overlap. */
float func_002A1390(float *a, float *b) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    const float apart = vu_sqrt(lanes_sum(dx * dx, dy * dy, dz * dz));

    return 0.0009765625f * apart - 0.0009765625f * (a[3] + b[3]);
}

/* The point of the segment a to b nearest to c, in x, y and z; w is a's. Returns how far along the
 * segment it is, before the ends cut it: 0 is a, 1 is b. */
float func_002814E0(float *out, float *a, float *b, float *c) {
    const float ax = a[0], ay = a[1], az = a[2];
    const float bx = b[0] - ax, by = b[1] - ay, bz = b[2] - az;
    const float cx = c[0] - ax, cy = c[1] - ay, cz = c[2] - az;
    const unsigned w = ((unsigned *)a)[3];
    const float squares = lanes_sum(bx * bx, by * by, bz * bz);
    const float along = 0.0f + lanes_sum(bx * cx, by * cy, bz * cz) / squares;
    float cut = along;

    if (cut > 1.0f) {
        cut = 1.0f;
    }

    if (cut < 0.0f) {
        cut = 0.0f;
    }

    out[0] = bx * cut + ax;
    out[1] = by * cut + ay;
    out[2] = bz * cut + az;
    ((unsigned *)out)[3] = w;

    return along;
}

/* The product b a of two quaternions (x, y, z, w). */
void func_00284180(float *out, float *a, float *b) {
    const float ax = a[0], ay = a[1], az = a[2], aw = a[3];
    const float bx = b[0], by = b[1], bz = b[2], bw = b[3];

    out[0] = (bx * aw + ax * bw) + (ay * bz - by * az);
    out[1] = (by * aw + ay * bw) + (az * bx - bz * ax);
    out[2] = (bz * aw + az * bw) + (ax * by - bx * ay);
    out[3] = bw * aw - lanes_sum(bx * ax, by * ay, bz * az);
}

/* The quaternion t of the way from a to b, the short way round (b negated when a and b point
 * apart, by the sign bit of their product), normalised. */
void func_002841C0(float *out, float *a, float *b, float t) {
    const float s = 1.0f - t;
    float p[4], q[4], v[4], d[4], sq[4];
    float dot, len, scale;
    int i;
    for (i = 0; i < 4; i++) {
        p[i] = a[i] * s;
        q[i] = b[i] * t;
    }
    for (i = 0; i < 4; i++) {
        v[i] = p[i] + q[i];
        d[i] = p[i] * q[i];
        sq[i] = v[i] * v[i];
    }
    dot = d[1] + d[0];
    dot = dot + 1.0f * d[2];
    dot = dot + 1.0f * d[3];
    if (sign_of(dot)) {
        for (i = 0; i < 4; i++) {
            v[i] = p[i] - q[i];
            sq[i] = v[i] * v[i];
        }
    }
    len = sq[0] + sq[1];
    len = len + 1.0f * sq[2];
    len = len + 1.0f * sq[3];
    scale = vu_rsqrt(1.0f, len);
    for (i = 0; i < 4; i++) {
        out[i] = v[i] * scale;
    }
}

/* The rotation of the quaternion q (x, y, z, w) as a matrix's four rows. */
void func_00284380(float *q, float *out) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    const float x2 = x + x, y2 = y + y, z2 = z + z;
    const float wx = x2 * w, wy = y2 * w, wz = z2 * w;
    const float xx = x2 * x, xy = y2 * x, xz = z2 * x;
    const float yy = y2 * y, yz = z2 * y, zz = z2 * z;
    out[0] = 1.0f - yy - zz;
    out[1] = xy - wz;
    out[2] = xz + wy;
    out[3] = 0.0f;
    out[4] = (0.0f + wz) + xy;
    out[5] = 1.0f - xx - zz;
    out[6] = yz - wx;
    out[7] = 0.0f;
    out[8] = (0.0f - wy) + xz;
    out[9] = (0.0f + wx) + yz;
    out[10] = 1.0f - xx - yy;
    out[11] = 0.0f;
    out[12] = 0.0f;
    out[13] = 0.0f;
    out[14] = 0.0f;
    out[15] = 1.0f;
}

/* The scale s as a matrix's four rows. */
void func_00283D68(float *m, float s) {
    int i;

    for (i = 0; i < 16; i++) {
        m[i] = 0.0f;
    }

    m[0] = 0.0f + s;
    m[5] = 0.0f + s;
    m[10] = 0.0f + s;
    m[15] = 1.0f;
}

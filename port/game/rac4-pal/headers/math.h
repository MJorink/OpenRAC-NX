// Generated from rac4-ntsc/headers/math.h. Do not edit.
// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
// What the maths library's C (rac4-decomp src/libm) needs of <math.h>, with the console's objects in the place of the
// C library's: the error record, the convention the library was built for and its infinity. The functions are declared
// by their addresses, as hostgen's copy of the sources calls them (rac4_view.py, library_names).
#pragma once

// macOS's <math.h>, which the generated C includes, has a struct exception of its own.
#define exception openrac_math_exception

struct exception {
    int type;
    char* name;
    double arg1;
    double arg2;
    double retval;
    int err;
};

#define DOMAIN 1
#define SING 2
#define OVERFLOW 3
#define UNDERFLOW 4
#define TLOSS 5
#define PLOSS 6

#define _IEEE_ (-1)
#define _SVID_ 0
#define _XOPEN_ 1
#define _POSIX_ 2
extern const int D_00193F58;
#define _LIB_VERSION D_00193F58

extern const double D_00193F50;
#define HUGE_VAL D_00193F50

double func_001352B8(double, double);  // copysign
double func_00135300(double);          // fabs
double func_00135C18(double, double);  // fmod
double func_001353B8(double);          // rint
double func_001355B8(double, int);     // scalbn
double func_00136168(double);          // sqrt
int func_00135338(double);             // finite
int func_00135358(double);             // isnan
int func_00135390(struct exception*);  // matherr

float func_00136278(float);         // acosf
float func_00135770(float);         // ceilf
float func_00135848(float, float);  // copysignf
float func_00135878(float);         // cosf
float func_00136378(float);         // expf
float func_00135960(float);         // fabsf
float func_001359A8(float);         // floorf
float func_00136638(float);         // log10f
float func_001364F0(float);         // logf
float func_00136788(float, float);  // powf
float func_00135AB8(float, int);    // scalbnf
float func_00136C90(float);         // sqrtf
int func_00135980(float);           // finitef
int func_00135A90(float);           // isnanf

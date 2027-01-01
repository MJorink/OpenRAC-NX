/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Included first in every unit hostgen reads (clangast.py). An inline
 * assembly statement that Clang cannot read (a register constraint only GCC
 * knows) is replaced by a call to this function in the prepared copy, so the
 * unit still reads; hostgen makes the function that contained it a stub.
 *
 * openrac_ti and openrac_uti are the 128-bit integers of `int __attribute__((mode(TI)))`
 * written inside a cast, where Clang drops the attribute and leaves an int; the prepared
 * copy names these instead (prep.py, name_wide_casts). */
#ifndef OPENRAC_HOSTGEN_H
#define OPENRAC_HOSTGEN_H
void openrac_hostgen_asm(void);
/* An argument a call to a K&R function leaves out (clangast.py): 0, or the caller's own register. */
int openrac_hostgen_unset(void);
typedef int openrac_ti __attribute__((mode(TI)));
typedef unsigned int openrac_uti __attribute__((mode(TI)));
#ifdef OPENRAC_VU0_STATE_PROGRAM
/* A variable the C pins to $vfN is `*openrac_vu0_register(N)` in the prepared copy (prep.py,
 * pinned_registers): the program's vector register itself (lower.py). */
openrac_ti* openrac_vu0_register(int n);
/* The parallel instructions rac4-decomp's C names as its compiler's builtins, on quadwords. */
#define OPENRAC_LOW(q) ((unsigned long long)(openrac_uti)(q))
#define OPENRAC_HIGH(q) ((unsigned long long)((openrac_uti)(q) >> 64))

static __inline__ openrac_ti openrac_quad(unsigned long long high, unsigned long long low) {
    return (openrac_ti)(((openrac_uti)high << 64) | (openrac_uti)low);
}

/* prot3w: words 1, 2 and 0 of `t`, and its word 3. */
static __inline__ openrac_ti openrac_prot3w(openrac_ti t) {
    unsigned long long low = OPENRAC_LOW(t), high = OPENRAC_HIGH(t);
    return openrac_quad(
        (low & 0xFFFFFFFFull) | (high & 0xFFFFFFFF00000000ull), (low >> 32) | (high << 32)
    );
}

/* pextlw, pextuw: the two low (or high) words of `t` and `s`, interleaved, t's first. */
static __inline__ openrac_ti openrac_pextlw(openrac_ti s, openrac_ti t) {
    unsigned long long a = OPENRAC_LOW(s), b = OPENRAC_LOW(t);
    return openrac_quad((b >> 32) | (a & 0xFFFFFFFF00000000ull), (b & 0xFFFFFFFFull) | (a << 32));
}

static __inline__ openrac_ti openrac_pextuw(openrac_ti s, openrac_ti t) {
    unsigned long long a = OPENRAC_HIGH(s), b = OPENRAC_HIGH(t);
    return openrac_quad((b >> 32) | (a & 0xFFFFFFFF00000000ull), (b & 0xFFFFFFFFull) | (a << 32));
}

/* pcpyld: the low half of `s` over the low half of `t`; pcpyud: the high half of `t` over s's. */
static __inline__ openrac_ti openrac_pcpyld(openrac_ti s, openrac_ti t) {
    return openrac_quad(OPENRAC_LOW(s), OPENRAC_LOW(t));
}

static __inline__ openrac_ti openrac_pcpyud(openrac_ti s, openrac_ti t) {
    return openrac_quad(OPENRAC_HIGH(t), OPENRAC_HIGH(s));
}

/* psubb: sixteen bytes, each `s` less `t`. */
static __inline__ openrac_ti openrac_psubb(openrac_ti s, openrac_ti t) {
    openrac_uti r = 0;
    int k;
    for (k = 0; k < 128; k += 8) {
        r |= (((openrac_uti)s >> k) - ((openrac_uti)t >> k) & 0xFF) << k;
    }
    return (openrac_ti)r;
}

#define __builtin_prot3w(t) openrac_prot3w((openrac_ti)(t))
#define __builtin_pextlw(s, t) openrac_pextlw((openrac_ti)(s), (openrac_ti)(t))
#define __builtin_pextuw(s, t) openrac_pextuw((openrac_ti)(s), (openrac_ti)(t))
#define __builtin_pcpyld(s, t) openrac_pcpyld((openrac_ti)(s), (openrac_ti)(t))
#define __builtin_pcpyud(s, t) openrac_pcpyud((openrac_ti)(s), (openrac_ti)(t))
#define __builtin_psubb(s, t) openrac_psubb((openrac_ti)(s), (openrac_ti)(t))
#define __builtin_pand(s, t) ((openrac_ti)(s) & (openrac_ti)(t))
#define __builtin_por(s, t) ((openrac_ti)(s) | (openrac_ti)(t))
#endif
#endif

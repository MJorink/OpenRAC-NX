/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * sscanf (0x01EC7458). The matching C finds its arguments at a fixed distance from a local, which only
 * the console's compiler gives; here they are the host compiler's own list of arguments, which
 * __svfscanf's C takes. The declarations above it are the matching C's. */
extern int scan(struct _FILE* fp, const char* fmt, __builtin_va_list arguments) __asm__(
    "__svfscanf"
);

int sscanf(const char* str, const char* fmt, ...) {
    struct _FILE f;
    __builtin_va_list arguments;
    int found;

    f._flags = 4;
    f._bf._base = f._p = (unsigned char*)str;
    f._bf._size = f._r = strlen(str);
    f._read = func_01EC7450;
    f._ub._base = 0;
    f._lb._base = 0;
    f._data = _impure_ptr;

    __builtin_va_start(arguments, fmt);
    found = scan(&f, fmt, arguments);
    __builtin_va_end(arguments);

    return found;
}

/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * INFINITY and NAN for macOS SDK 27 with an older Clang (cmake/MacSdk.cmake). The SDK's math.h asks the
 * compiler's float.h for the two by defining __need_infinity_nan; Clang 19's float.h does not know that and
 * defines neither, so libc++'s <random> does not compile. No include guard: math.h may ask after float.h was
 * already read. */
#include_next <float.h>
#ifdef __need_infinity_nan
#undef INFINITY
#undef NAN
#define INFINITY (__builtin_inff())
#define NAN (__builtin_nanf(""))
#endif

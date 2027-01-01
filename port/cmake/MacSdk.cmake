# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
#
# macOS SDK 27 with a Clang older than it. In C++20 the SDK's math.h leaves INFINITY and NAN to the
# compiler's float.h, which gives them only in newer Clangs, not in pixi's Clang 19 (pixi.toml).
# macos-sdk27/float.h fills them in. Not used where the compiler and the SDK already agree.
include(CheckCXXSourceCompiles)
set(openrac_infinity_test "#include <cmath>\nfloat a = INFINITY, b = NAN;\nint main() { return a == b; }\n")
check_cxx_source_compiles("${openrac_infinity_test}" OPENRAC_SDK_HAS_INFINITY)
if(NOT OPENRAC_SDK_HAS_INFINITY)
  include_directories(BEFORE SYSTEM "${CMAKE_CURRENT_LIST_DIR}/macos-sdk27")
endif()

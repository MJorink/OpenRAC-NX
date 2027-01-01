# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
#
# cmake -DLIBRARY=<file> -P MoveAside.cmake: frees LIBRARY's name for the linker. Windows does not
# let a library a program has loaded be written or deleted, only renamed: the program keeps the
# renamed one. Those left by programs that have ended since are deleted.
file(GLOB old "${LIBRARY}.*.old")
foreach(path IN LISTS old)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E rm -f "${path}" OUTPUT_QUIET ERROR_QUIET)
endforeach()
if(EXISTS "${LIBRARY}")
  string(RANDOM LENGTH 8 unique)
  # Not moved: the linker says why it cannot write it.
  file(RENAME "${LIBRARY}" "${LIBRARY}.${unique}.old" RESULT ignored)
endif()

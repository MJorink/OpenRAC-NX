# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
#
# miniaudio, pinned: the playback device of Taunter (taunter/output/) and the voice chat's devices and
# spatial maths. No second engine and no file codecs.
#
# Included from cmake/Window.cmake.

include_guard(GLOBAL)

include(FetchContent)
FetchContent_Declare(miniaudio
  URL https://raw.githubusercontent.com/mackron/miniaudio/877ea4a7c2601c7b0f2a44e83dfac42e6470fea6/miniaudio.h
  URL_HASH SHA256=6b376c7fbb1352ba1e0e432ab66069b335ea9405e45cb6c30b97ef0f3c9c3e0e
  DOWNLOAD_NAME miniaudio.h DOWNLOAD_NO_EXTRACT TRUE)
FetchContent_MakeAvailable(miniaudio)
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/miniaudio.c"
     CONTENT "#define MINIAUDIO_IMPLEMENTATION\n#include <miniaudio.h>\n" @ONLY)
add_library(openrac_miniaudio STATIC "${CMAKE_CURRENT_BINARY_DIR}/generated/miniaudio.c")
target_include_directories(openrac_miniaudio SYSTEM PUBLIC "${miniaudio_SOURCE_DIR}")
target_compile_definitions(openrac_miniaudio PUBLIC MA_NO_ENGINE MA_NO_RESOURCE_MANAGER
  MA_NO_NODE_GRAPH MA_NO_DECODING MA_NO_ENCODING MA_NO_GENERATION)
target_link_libraries(openrac_miniaudio PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
if(APPLE)
  target_link_libraries(openrac_miniaudio PUBLIC "-framework CoreAudio" "-framework AudioToolbox"
    "-framework CoreFoundation")
endif()

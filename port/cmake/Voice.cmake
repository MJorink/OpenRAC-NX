# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
#
# Voice input and DSP are separate from the game's SDL output. No second engine or file codecs.
include(FetchContent)
include(Miniaudio)

option(OPENRAC_SYSTEM_OPUS "Use a locally installed Opus 1.6.1 for voice" OFF)
if(OPENRAC_SYSTEM_OPUS)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(VOICE_OPUS REQUIRED IMPORTED_TARGET opus=1.6.1)
  set(voice_codec PkgConfig::VOICE_OPUS)
else()
  FetchContent_Declare(opus
    URL https://downloads.xiph.org/releases/opus/opus-1.6.1.tar.gz
    URL_HASH SHA256=6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  function(openrac_voice_codec)
    set(OPUS_BUILD_TESTING OFF)
    set(OPUS_BUILD_PROGRAMS OFF)
    set(OPUS_BUILD_SHARED_LIBRARY OFF)
    set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF)
    set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF)
    FetchContent_MakeAvailable(opus)
    configure_file("${opus_SOURCE_DIR}/COPYING" "${CMAKE_BINARY_DIR}/licenses/opus/LICENSE.txt" COPYONLY)
  endfunction()
  openrac_voice_codec()
  set(voice_codec opus)
endif()

# The chat's own devices, the half of Taunter's output that rac3 alone needs.
add_library(openrac_taunter_voice STATIC taunter/output/capture.cpp)
target_include_directories(openrac_taunter_voice PUBLIC "${PROJECT_SOURCE_DIR}")
target_link_libraries(openrac_taunter_voice PRIVATE openrac_miniaudio)
if(ANDROID)
  target_link_libraries(openrac_taunter_voice PRIVATE openrac_sdl3 log android)
endif()
openrac_warnings(openrac_taunter_voice)

add_library(openrac_voice STATIC voice/codec.cpp voice/datagram.cpp voice/jitter.cpp
  voice/mixer.cpp voice/permission.cpp voice/session.cpp voice/spatial.cpp voice/transport.cpp)
target_include_directories(openrac_voice PUBLIC "${PROJECT_SOURCE_DIR}" game/common/include)
target_link_libraries(openrac_voice PUBLIC openrac_taunter_voice openrac_miniaudio ${voice_codec}
  PRIVATE MbedTLS::mbedcrypto Threads::Threads)
if(APPLE)
  target_sources(openrac_voice PRIVATE voice/permission.mm)
  set_target_properties(openrac_voice PROPERTIES OBJCXX_STANDARD 20)
  target_link_libraries(openrac_voice PRIVATE "-framework AVFoundation" "-framework Foundation")
elseif(ANDROID)
  target_link_libraries(openrac_voice PRIVATE openrac_sdl3 log android)
elseif(WIN32)
  target_compile_definitions(openrac_voice PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(openrac_voice PRIVATE ws2_32)
endif()
openrac_warnings(openrac_voice)
openrac_add_test(voice LIBS openrac_voice)
# The voices in the sound engine, whose tests cmake/Games.cmake has the parts of.
if(TARGET openrac_audio_bench_sounds)
  openrac_add_test(taunter_chat SOURCES tests/taunter/chat.cpp
    LIBS openrac_voice openrac_audio_bench_sounds openrac_taunter_guard)
  # Both ask for the one microphone lease a computer has.
  set_tests_properties(voice taunter_chat PROPERTIES RESOURCE_LOCK microphone_lease)
  # The longest test, almost two minutes: started last, it runs on alone.
  set_tests_properties(taunter_chat PROPERTIES COST 110)
endif()

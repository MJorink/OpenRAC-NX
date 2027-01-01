# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
#
# Taunter, the port's audio (taunter/README.md), and its tests:
#
#   openrac_taunter_formats   the readers of the games' sound data: taunter/formats/
#   openrac_taunter           the engine and the port's own sounds: the rest of taunter/ but the output
#   openrac_taunter_output    the playback device (miniaudio, SDL3 on iOS): cmake/Window.cmake makes it, for a
#                             build with a window
#
# The voice chat keeps its own library (cmake/Voice.cmake) until its sound half moves here.
#
# Included from port/CMakeLists.txt.

include_guard(GLOBAL)

add_library(openrac_taunter_formats STATIC
  taunter/formats/adpcm.cpp
  taunter/formats/level_sounds_rac1.cpp
  taunter/formats/sound_bank.cpp
  taunter/formats/vag.cpp
  taunter/formats/wav.cpp
)
target_link_libraries(openrac_taunter_formats PUBLIC openrac_common openrac_assets_core)
openrac_warnings(openrac_taunter_formats)

add_library(openrac_taunter STATIC
  taunter/control/bank_loader.cpp
  taunter/control/engine.cpp
  taunter/control/events.cpp
  taunter/control/game_calls.cpp
  taunter/control/handles.cpp
  taunter/control/hold.cpp
  taunter/control/lanes.cpp
  taunter/control/lent_objects.cpp
  taunter/control/loaded_bank.cpp
  taunter/control/menu_sounds.cpp
  taunter/control/mod_sounds.cpp
  taunter/control/movie_feed.cpp
  taunter/control/playing_engine.cpp
  taunter/control/recordings.cpp
  taunter/control/registry.cpp
  taunter/control/scene_lock.cpp
  taunter/control/silent_engine.cpp
  taunter/control/snapshot.cpp
  taunter/control/timeline.cpp
  taunter/control/waiting_commands.cpp
  taunter/dsp/envelope.cpp
  taunter/dsp/resampler.cpp
  taunter/dsp/sample.cpp
  taunter/dsp/sinc.cpp
  taunter/dsp/sinc_neon.cpp
  taunter/dsp/sinc_x86.cpp
  taunter/dsp/stretch.cpp
  taunter/dsp/voice.cpp
  taunter/effects/effect_rack.cpp
  taunter/effects/effect_table.cpp
  taunter/effects/reverb.cpp
  taunter/effects/reverb_network.cpp
  taunter/library/bank_replacements.cpp
  taunter/library/sound_replacements.cpp
  taunter/library/ui_sounds.cpp
  taunter/mix/limiter.cpp
  taunter/mix/master.cpp
  taunter/mix/mix_report.cpp
  taunter/mix/mixer.cpp
  taunter/mix/port_board.cpp
  taunter/mix/renderer.cpp
  taunter/output/clock.cpp
  taunter/output/output.cpp
  taunter/output/output_core.cpp
  taunter/output/thread_priority.cpp
  taunter/sequencer/duckers.cpp
  taunter/sequencer/grains.cpp
  taunter/sequencer/lfo.cpp
  taunter/sequencer/library.cpp
  taunter/sequencer/pitch.cpp
  taunter/sequencer/script.cpp
  taunter/sequencer/sequencer.cpp
  taunter/sequencer/voices.cpp
  taunter/sequencer/volume.cpp
  taunter/spatial/field.cpp
  taunter/spatial/hrtf.cpp
  taunter/spatial/panner.cpp
  taunter/streams/chat_player.cpp
  taunter/streams/decode_worker.cpp
  taunter/streams/movie_player.cpp
  taunter/streams/scene_sync.cpp
  taunter/streams/stream_player.cpp
  taunter/streams/stream_voice.cpp
  taunter/streams/track.cpp
)
target_link_libraries(openrac_taunter PUBLIC openrac_common openrac_taunter_formats
                                      PRIVATE openrac_assets_disc)
openrac_warnings(openrac_taunter)
# Of the data in taunter/spatial/hrtf_data.inc (THIRD_PARTY_NOTICES.md).
configure_file(taunter/spatial/sadie-LICENSE.txt
  "${CMAKE_BINARY_DIR}/licenses/sadie/LICENSE.txt" COPYONLY)

# One test a file: tests/taunter/<name>.cpp is taunter_<name>. The tests of the whole engine, which
# go through the games' contract, are in cmake/Games.cmake.
foreach(name adpcm level_sounds_rac1 sound_bank vag wav)
  openrac_add_test(taunter_${name} SOURCES tests/taunter/${name}.cpp LIBS openrac_taunter_formats)
endforeach()
foreach(name handles pitch snapshot ui_sounds
             ui_sounds_characterisation waiting_commands)
  openrac_add_test(taunter_${name} SOURCES tests/taunter/${name}.cpp LIBS openrac_taunter)
endforeach()
# What watches the mixer thread in every test of the engine (tests/taunter/realtime_guard.h). An
# object library: its operator new and functions of the C library's names are to be in the programs
# that name it, and in no other.
add_library(openrac_taunter_guard OBJECT
  tests/taunter/realtime_guard.cpp
  tests/taunter/realtime_guard_linux.cpp
  tests/taunter/realtime_guard_windows.cpp
)
target_include_directories(openrac_taunter_guard PUBLIC .)
target_link_libraries(openrac_taunter_guard PUBLIC ${CMAKE_DL_LIBS})
openrac_warnings(openrac_taunter_guard)
# A command or an event lost leaves one waiting for it: the limit ends the test.
foreach(name events lanes)
  openrac_add_test(taunter_${name} SOURCES tests/taunter/${name}.cpp
                                   LIBS openrac_taunter openrac_taunter_guard)
  set_tests_properties(taunter_${name} PROPERTIES TIMEOUT 60)
endforeach()

# Every bank of a disc, for whoever has one (tests/taunter/disc_banks.cpp): no test
# of the suite, and built only when it is asked for.
add_executable(openrac_taunter_disc_banks EXCLUDE_FROM_ALL
  tests/taunter/disc_banks.cpp tests/taunter/bank_player.cpp)
target_link_libraries(openrac_taunter_disc_banks PRIVATE openrac_taunter openrac_assets_disc
                                                         openrac_taunter_guard)
openrac_warnings(openrac_taunter_disc_banks)
# Every recording of a disc in pieces and decoded whole, for the same people.
add_executable(openrac_taunter_disc_recordings EXCLUDE_FROM_ALL tests/taunter/disc_recordings.cpp)
target_link_libraries(openrac_taunter_disc_recordings PRIVATE openrac_taunter)
openrac_warnings(openrac_taunter_disc_recordings)

# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
#
# The games, each built from its decompilation's C: trespasser writes the C
# again for the port (game memory, calls by code address), the build compiles
# it with the game's own host code and the library replacements every game
# shares, and links it into the game's program, openrac-<id>.
#
# A game is a directory port/game/<id>/ with a hostgen.json (its id, title,
# serial, decompilation, entry...), a libraries.tsv and, if it needs any, host
# C of its own in host/. Every such game whose decompilation is present is
# built; OPENRAC_<ID>_SOURCE (OPENRAC_RAC1_PAL_SOURCE, ...) points one at
# another copy of its decompilation (your own checkout, further along).
# A port that is only being tried has a hostgen.trial.json instead: nothing
# builds it but a folder that names it in OPENRAC_TRIAL_GAMES.
#
# The decompilations are only read: hostgen works on copies in the build tree.

find_package(Python3 COMPONENTS Interpreter REQUIRED)
if(SWITCH AND CMAKE_HOST_SYSTEM_NAME STREQUAL "MSYS")
  find_program(OPENRAC_HOST_CLANG NAMES clang
    HINTS /mingw64/bin /clang64/bin NO_CMAKE_FIND_ROOT_PATH REQUIRED)
  execute_process(COMMAND /usr/bin/cygpath -m "${OPENRAC_HOST_CLANG}"
    OUTPUT_VARIABLE openrac_clang_native OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)
  set(openrac_hostgen_env "OPENRAC_CLANG=${openrac_clang_native}")
endif()
include(MacApp)
include(Transport)
if(OPENRAC_IOS)
  include(IosApp)
endif()
include(Differences)
set(OPENRAC_GAME_IDS "" CACHE STRING "Game IDs to build (semicolon-separated; empty builds all available games)")

# How many hostgen translations Ninja runs at once. Their reading and writing of the C use every
# core, but their assembly stage is one process, and a second executable's translation (Up Your
# Arsenal's multiplayer game) is nothing else: one at a time, a game's two translations took as
# long as both. As many run side by side as the memory holds (BuildMemory.cmake), from one to four;
# OPENRAC_HOSTGEN_PARALLEL says otherwise. Each run picks its worker count when it starts, from the
# memory left then (hostgen --share, --reserve-mb).
set(OPENRAC_HOSTGEN_PARALLEL "" CACHE STRING "How many hostgen translations run at once (empty: as many as the memory holds, up to 4)")
if(OPENRAC_HOSTGEN_PARALLEL MATCHES "^[1-9][0-9]*$")
  set(openrac_hostgen_depth ${OPENRAC_HOSTGEN_PARALLEL})
else()
  set(openrac_hostgen_depth ${OPENRAC_HOSTGEN_POOL})
endif()
set_property(GLOBAL APPEND PROPERTY JOB_POOLS openrac_hostgen=${openrac_hostgen_depth})
# The memory the compiles beside a translation may take, at 0.5 GB each (resources.py COMPILE_MB).
math(EXPR openrac_hostgen_reserve "${OPENRAC_COMPILE_POOL} * 512")
set(openrac_hostgen_memory --share ${openrac_hostgen_depth} --reserve-mb ${openrac_hostgen_reserve})

set(OPENRAC_HOSTGEN  "${CMAKE_CURRENT_LIST_DIR}/../trespasser/translate.py")
set(OPENRAC_PARITY   "${CMAKE_CURRENT_LIST_DIR}/../trespasser/translator/match/parity.py")
set(OPENRAC_GAME_DIR "${CMAKE_CURRENT_LIST_DIR}/../game")
set(OPENRAC_REPO_DIR "${CMAKE_CURRENT_LIST_DIR}/../..")

# Each game is up to eighteen thousand files to list and write rules for: all of them made every configure
# minutes long. A folder that named fewer games than it has built would have Ninja delete the others' files
# (its cleandead), so tools/build_port.py names those as well.
set(OPENRAC_GAMES "" CACHE STRING "The games to configure, of port/game (empty: all)")
set(OPENRAC_TRIAL_GAMES "" CACHE STRING "Games to build as well whose port is being tried (port/game/<id>/hostgen.trial.json)")

# How the games' C is compiled: as the console's C expects (wrapping integers,
# signed char, no type-based aliasing, no fused multiply-add).
set(OPENRAC_GAME_C_FLAGS -fno-strict-aliasing -fwrapv -fsigned-char -ffp-contract=off)

# The library replacements every game shares (port/game/common/lib).
file(GLOB openrac_game_common_sources CONFIGURE_DEPENDS "${OPENRAC_GAME_DIR}/common/lib/*.c"
     "${OPENRAC_GAME_DIR}/common/lib/*.cpp")
add_library(openrac_game_common STATIC ${openrac_game_common_sources})
# The 2D layer every game shares (port/ui, openrac/ui.h): built in, as its quads go through the
# recorder these replacements hold.
target_sources(openrac_game_common PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../ui/ui.cpp")
target_include_directories(openrac_game_common PUBLIC "${OPENRAC_GAME_DIR}/common/include")
# lib/mp_front_input.c includes the SDK's header.
target_include_directories(openrac_game_common PRIVATE "${PROJECT_SOURCE_DIR}/../sdk/include")
# openrac_ps2float: the console's float arithmetic, for the functions hostgen.json "ps2_float" names
# and the port's own C that computes as the console does (openrac/ps2float.h).
target_link_libraries(openrac_game_common PUBLIC openrac_runtime openrac_ps2float)
# The asset readers the library replacements use (the WAD decompressor).
if(TARGET openrac_assets_disc)
  target_link_libraries(openrac_game_common PUBLIC openrac_assets_disc)
  # program/levels.cpp reads a level's program from the player's image (load_level_program).
  target_compile_definitions(openrac_game_common PUBLIC OPENRAC_HAS_DISC=1)
endif()
# The multiplayer menus behind openrac/mp_front.h and openrac/mp_ui.h (lib/mp_front.cpp, mp_ui.cpp).
target_link_libraries(openrac_game_common PUBLIC openrac_mpui)
# Only the disposable profile walk needs the pad driver (tools/game_checks/rac3/profile_walk.py).
if(OPENRAC_PROFILE_CHECK)
  set_property(SOURCE "${OPENRAC_GAME_DIR}/common/lib/mp_front.cpp"
               APPEND PROPERTY COMPILE_DEFINITIONS OPENRAC_PROFILE_CHECK)
endif()
# The sound engine behind the games' contract (lib/sound_engine.cpp), and the readers of
# the disc's data the host program uses.
target_link_libraries(openrac_game_common PUBLIC openrac_taunter openrac_assets)
# The moby animation code the blend snapshot runs (lib/moby_snapshot.cpp).
if(TARGET openrac_assets_geometry)
  target_link_libraries(openrac_game_common PUBLIC openrac_assets_geometry)
endif()
target_compile_options(openrac_game_common PRIVATE ${OPENRAC_GAME_C_FLAGS})
openrac_warnings(openrac_game_common)

# The native UI core can be checked without game code, a window or the runtime library.
openrac_add_test(ui_core SOURCES tests/ui_core_test.cpp ui/ui.cpp
  INCLUDES . game/common/include runtime/include)

# The VAG streams of the sound engine, on a disc image the test writes.
openrac_add_test(sound_engine SOURCES "${CMAKE_CURRENT_LIST_DIR}/../tests/sound_engine_test.cpp"
  INCLUDES "${CMAKE_CURRENT_LIST_DIR}/.." LIBS openrac_game_common)

# The sound engine measured and pinned on made-up sounds (docs/taunter/): the bench, and what the
# games get back from each call. The bench runs without its times as a test, to keep it working.
add_library(openrac_audio_bench_sounds STATIC tests/taunter/made_up_sounds.cpp)
target_include_directories(openrac_audio_bench_sounds PUBLIC .)
target_link_libraries(openrac_audio_bench_sounds PUBLIC openrac_game_common)
openrac_warnings(openrac_audio_bench_sounds)
add_executable(openrac_audio_bench tests/taunter/audio_bench.cpp)
target_link_libraries(openrac_audio_bench PRIVATE openrac_audio_bench_sounds)
openrac_warnings(openrac_audio_bench)
# A build of the *_test targets alone builds the bench too, which taunter_bench_smoke runs.
add_custom_target(taunter_bench_test)
add_dependencies(taunter_bench_test openrac_audio_bench)
add_test(NAME taunter_bench_smoke COMMAND openrac_audio_bench --no-time)
# The game's side of it: what the calls answer on a made-up day (tests/taunter/record.h).
openrac_add_test(taunter_registry SOURCES tests/taunter/registry.cpp
                                  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
set_tests_properties(taunter_registry PROPERTIES TIMEOUT 300)
# The sequencer: each grain by itself, random scripts, and the library as the game knows it.
openrac_add_test(taunter_grains SOURCES tests/taunter/grains.cpp LIBS openrac_audio_bench_sounds)
openrac_add_test(taunter_sequencer
  SOURCES tests/taunter/sequencer.cpp tests/taunter/bank_player.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
set_tests_properties(taunter_sequencer PROPERTIES TIMEOUT 300)
openrac_add_test(taunter_library_sounds SOURCES tests/taunter/library_sounds.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
openrac_add_test(taunter_duckers SOURCES tests/taunter/duckers.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
# The voice, its filters, and the mixer's pools and buses.
openrac_add_test(taunter_voices SOURCES tests/taunter/voices.cpp LIBS openrac_audio_bench_sounds)
openrac_add_test(taunter_resampler SOURCES tests/taunter/resampler.cpp
  LIBS openrac_audio_bench_sounds)
openrac_add_test(taunter_buses
  SOURCES tests/taunter/buses.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
# The banks from a disc and with packs, all of it made up.
openrac_add_test(taunter_bank_loader
  SOURCES tests/taunter/bank_loader.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
openrac_add_test(taunter_sound_replacements SOURCES tests/taunter/sound_replacements.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
# When a sound begins after the call, on a made-up device; and runs that repeat.
openrac_add_test(taunter_timeline SOURCES tests/taunter/timeline.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
set_tests_properties(taunter_timeline PROPERTIES TIMEOUT 120)
openrac_add_test(taunter_repeatable SOURCES tests/taunter/repeatable.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
# The reverb and the limiter; and what the mixer thread may do.
openrac_add_test(taunter_effect_table SOURCES tests/taunter/effect_table.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
openrac_add_test(taunter_effects SOURCES tests/taunter/effects.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
openrac_add_test(taunter_realtime SOURCES tests/taunter/realtime.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
# The recordings: in pieces as decoded whole, and through a made-up game.
openrac_add_test(taunter_streams SOURCES tests/taunter/streams.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
set_tests_properties(taunter_streams PROPERTIES TIMEOUT 300)
# The output on a device that fails in every way, and the clock of what is heard; in made-up time.
openrac_add_test(taunter_device SOURCES tests/taunter/device.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
openrac_add_test(taunter_clock SOURCES tests/taunter/clock.cpp LIBS openrac_taunter)
openrac_add_test(taunter_tick_feed SOURCES tests/taunter/tick_feed.cpp LIBS openrac_taunter)
# Places in the four outputs, and what eight moving voices cost.
openrac_add_test(taunter_space SOURCES tests/taunter/space.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
# The mods' and the menu's sounds on the new mixer.
openrac_add_test(taunter_port_sounds SOURCES tests/taunter/port_sounds.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
# A movie's flash and click, on a made-up device in made-up time.
openrac_add_test(taunter_movie SOURCES tests/taunter/movie.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
# The engine and its output on real threads, for the thread sanitizer above all.
openrac_add_test(taunter_output_threads SOURCES tests/taunter/output_threads.cpp LIBS openrac_audio_bench_sounds openrac_taunter)
# What keeps a scene's recording with its picture: the arithmetic alone, as the plan simulated it.
openrac_add_test(taunter_scene_lock SOURCES tests/taunter/scene_lock.cpp LIBS openrac_taunter)
# What makes a recording slower at its own pitch, by itself.
openrac_add_test(taunter_stretch SOURCES tests/taunter/stretch.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
# The same from the tick to the speaker: S1 to S7, on a made-up device in made-up time.
openrac_add_test(taunter_scene_sync SOURCES tests/taunter/scene_sync.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
# The player's volume of each kind of sound, and what comes after the mix.
openrac_add_test(taunter_volumes SOURCES tests/taunter/volumes.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
# How loud each version of the console's sound library plays.
openrac_add_test(taunter_console_levels SOURCES tests/taunter/console_levels.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
# That nothing clicks, and that a sound's start is as sharp as ever.
openrac_add_test(taunter_clicks SOURCES tests/taunter/clicks.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
# What a program nobody hears answers its game.
openrac_add_test(taunter_silent SOURCES tests/taunter/silent.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
# What the game's thread may wait for in the engine: nothing but the disc.
openrac_add_test(taunter_game_thread SOURCES tests/taunter/game_thread.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
# What the games get back from each call. tests/taunter/watched_engine.cpp puts an engine whose mixer is
# watched in place of the one the library makes; the test sound_engine above has that one.
openrac_add_test(taunter_contract
  SOURCES tests/taunter/contract.cpp tests/taunter/watched_engine.cpp
  LIBS openrac_audio_bench_sounds openrac_taunter_guard)
openrac_add_test(taunter_sound_engine_watched
  SOURCES tests/sound_engine_test.cpp tests/taunter/watched_engine.cpp
  INCLUDES . LIBS openrac_game_common openrac_taunter_guard)
openrac_add_test(taunter_scene_sound
  SOURCES tests/taunter/scene_sound.cpp game/common/program/scene_sound.cpp
          game/common/program/scene_report.cpp
  INCLUDES . game/common game/common/include)

# The native sound client's answer/callback order, without a game or audio device.
openrac_add_test(snd_client SOURCES tests/snd_client_test.cpp tests/snd_client_rac2.c
                 tests/snd_client_rac3.c
                 INCLUDES . game/rac2-ntsc/host game/rac3-ntsc/host LIBS openrac_game_common)

# The decomps are git submodules (docs/SOURCES.md). A build folder made before that keeps its old
# cached OPENRAC_<ID>_SOURCE; a submodule is empty until it is checked out, and upstream's own
# until OpenRAC's patches go on. hostgen then fails far from the cause (no units read: every
# libraries.tsv row "no function of this program"). Each is put right here: the path reset to the
# default, and the one tree checked out and patched as tools/sources.py init does (init itself
# also unapplies every other tree, which would undo work in progress in them).
function(openrac_fix_source id ID default)
  # OPENRAC_REPO_DIR ends in "/../..": compare normalized paths.
  cmake_path(SET default NORMALIZE "${default}")
  cmake_path(SET actual NORMALIZE "${OPENRAC_${ID}_SOURCE}")
  cmake_path(SET games NORMALIZE "${OPENRAC_REPO_DIR}/games")
  if(NOT EXISTS "${actual}/src" AND NOT actual STREQUAL default)
    message(STATUS "openrac-${id}: OPENRAC_${ID}_SOURCE was ${actual}, a path from before the decomps "
                   "became submodules: now ${default}")
    set(OPENRAC_${ID}_SOURCE "${default}" CACHE PATH "The decompilation openrac-${id} is built from" FORCE)
    set(actual "${default}")
  endif()
  file(RELATIVE_PATH rel "${games}" "${actual}")
  if(rel MATCHES "^\\.\\.")
    return()  # a decomp outside the checkout: the player's own, set up their way
  endif()
  cmake_path(GET games PARENT_PATH repo)
  if(NOT EXISTS "${actual}/.git")
    message(STATUS "openrac-${id}: checking out games/${rel}")
    execute_process(COMMAND git -c core.autocrlf=false submodule update --init --depth 1 -- "games/${rel}"
                    WORKING_DIRECTORY "${repo}" RESULT_VARIABLE failed OUTPUT_QUIET ERROR_VARIABLE err)
    if(failed)
      message(WARNING "openrac-${id}: could not check out games/${rel} (python3 tools/sources.py init): ${err}")
      return()
    endif()
  endif()
  file(GLOB patches "${actual}-patches/*.patch")
  if(NOT patches AND NOT IS_DIRECTORY "${actual}-patches/files")
    return()
  endif()
  # tools/sources.py apply records what it changed in the submodule's git folder.
  set(git_dir "${actual}/.git")
  if(NOT IS_DIRECTORY "${git_dir}")
    file(READ "${git_dir}" git_file)
    string(REGEX REPLACE "^gitdir: *([^\n]*).*" "\\1" git_dir "${git_file}")
    if(NOT IS_ABSOLUTE "${git_dir}")
      set(git_dir "${actual}/${git_dir}")
    endif()
  endif()
  if(EXISTS "${git_dir}/openrac-patches.json")
    file(READ "${git_dir}/openrac-patches.json" state)
    string(JSON files ERROR_VARIABLE no_files TYPE "${state}" files)
    string(JSON edit ERROR_VARIABLE no_edit GET "${state}" edit)
    if((NOT no_files AND files STREQUAL "ARRAY") OR (NOT no_edit AND edit))
      return()
    endif()
  endif()
  message(STATUS "openrac-${id}: applying OpenRAC's patches to games/${rel}")
  execute_process(COMMAND "${Python3_EXECUTABLE}" tools/sources.py apply "${rel}"
                  WORKING_DIRECTORY "${repo}" RESULT_VARIABLE failed OUTPUT_QUIET ERROR_VARIABLE err)
  if(failed)
    message(WARNING "openrac-${id}: could not apply the patches to games/${rel}: ${err}")
  endif()
endfunction()

# The port's own copies of headers of the decompilation that a hostgen.json names ("headers", which
# hostgen finds before the decompilation's), in OUT: an edit there changes the C hostgen writes, so
# hostgen runs again. The folder can be another version's (rac3-ntsc: ../rac3-pal/headers).
function(openrac_port_headers out json config_dir)
  string(JSON headers ERROR_VARIABLE no_headers GET "${json}" headers)
  set(files "")
  if(NOT no_headers)
    file(GLOB_RECURSE files CONFIGURE_DEPENDS "${config_dir}/${headers}/*.h")
  endif()
  set(${out} ${files} PARENT_SCOPE)
endfunction()

# openrac_link_proof(<id> <hostgen.json> <generated C> [<name>]): the test that each copy of a function
# calls what its instructions on the disc call (link_proof.py), for a program whose links are known
# (rac4's are not). NAME: the game's other program it is.
function(openrac_link_proof id config gen)
  get_filename_component(folder "${config}" DIRECTORY)
  file(RELATIVE_PATH folder "${OPENRAC_GAME_DIR}" "${folder}")
  get_filename_component(trespasser "${OPENRAC_HOSTGEN}" DIRECTORY)
  if(EXISTS "${trespasser}/games/${folder}/links.tsv")
    string(REPLACE "/" "_" name "${id}/${ARGN}")
    string(REGEX REPLACE "_$" "" name "${name}")
    add_test(NAME ${name}_link_proof
             COMMAND "${Python3_EXECUTABLE}" "${trespasser}/translator/proof/link_proof.py"
                     --game "${config}" "${gen}")
    set_tests_properties(${name}_link_proof PROPERTIES SKIP_RETURN_CODE 77 LABELS game-${id})
  endif()
endfunction()

function(openrac_add_game config)
  file(READ "${config}" json)
  string(JSON id GET "${json}" id)
  if(OPENRAC_GAME_IDS AND NOT id IN_LIST OPENRAC_GAME_IDS)
    return()
  endif()
  string(JSON source GET "${json}" source)
  get_filename_component(config_dir "${config}" DIRECTORY)
  string(TOUPPER "${id}" ID)
  string(REPLACE "-" "_" ID "${ID}")
  string(REPLACE "-" "_" target_id "${id}")
  set(OPENRAC_${ID}_SOURCE "${OPENRAC_REPO_DIR}/${source}" CACHE PATH
      "The decompilation openrac-${id} is built from")
  openrac_fix_source("${id}" "${ID}" "${OPENRAC_REPO_DIR}/${source}")
  set(game_source "${OPENRAC_${ID}_SOURCE}")
  # Where the game's setup wrote the assembly, if not in that decompilation (another copy of it).
  set(OPENRAC_${ID}_ASM_SOURCE "" CACHE PATH "Where openrac-${id}'s assembly is, if not in its decompilation")
  # The player's disc image, read for the instructions of the functions with no C (retail.py).
  set(OPENRAC_${ID}_RETAIL_IMAGE "" CACHE FILEPATH "The disc image openrac-${id}'s functions with no C are translated from")
  set(asm_source "${game_source}")
  set(asm_args "")
  if(OPENRAC_${ID}_ASM_SOURCE)
    set(asm_source "${OPENRAC_${ID}_ASM_SOURCE}")
    set(asm_args --asm-source "${asm_source}")
  endif()
  set(gen "${CMAKE_CURRENT_BINARY_DIR}/games/${id}/gen")

  if(NOT EXISTS "${game_source}")
    message(STATUS "openrac-${id}: not built, no decompilation at ${game_source}")
    return()
  endif()

  # What hostgen will write, known now so the build can depend on it. The listing follows
  # hostgen.json (its sources and skips), so a change there configures again.
  set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${config}")
  # So does rac3-pal's tables/frontbin_copies.tsv: a unit of its own for each row.
  get_filename_component(config_dir "${config}" DIRECTORY)
  if(EXISTS "${config_dir}/tables/frontbin_copies.tsv")
    set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                 "${config_dir}/tables/frontbin_copies.tsv")
  endif()
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env ${openrac_hostgen_env}
            "${Python3_EXECUTABLE}" "${OPENRAC_HOSTGEN}" --game "${config}"
            --source "${game_source}" --out "${gen}" --list
    OUTPUT_VARIABLE listing
    RESULT_VARIABLE status)
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "hostgen could not list the sources of ${id}")
  endif()
  string(REPLACE "\n" ";" listing "${listing}")
  # (At once: to append eighteen thousand names one by one took ten seconds a list.)
  set(outputs ${listing})
  list(TRANSFORM outputs PREPEND "${gen}/")
  set(sources ${outputs})
  list(FILTER sources INCLUDE REGEX "\\.c$")

  file(GLOB_RECURSE inputs CONFIGURE_DEPENDS
    "${game_source}/src/*.c" "${game_source}/src/*.h" "${game_source}/include/*.h"
    "${game_source}/candidates/*.c" "${game_source}/nonmatching/*.tsv" "${game_source}/nonmatching/*.c")
  # rac3-decomp's optional address view reads these in addition to src/ and include/.
  # Track the appearance of the exporter when switching from an address-named pin.
  if(id MATCHES "^rac3-")
    file(GLOB address_inputs CONFIGURE_DEPENDS
      "${game_source}/config/names.tsv" "${game_source}/config/mp_core/*.txt" "${game_source}/tests/mp_*.c"
      "${game_source}/tools/rename.py" "${game_source}/tools/symbols.py" "${game_source}/tools/names.py"
      "${game_source}/tools/srcfiles.py" "${game_source}/tools/targets.py" "${game_source}/tools/gp.py")
    list(APPEND inputs ${address_inputs})
  endif()
  # What the view of rac4-decomp is written from (rac4_view.py).
  if(id MATCHES "^rac4-")
    file(GLOB address_inputs CONFIGURE_DEPENDS "${game_source}/config/us/*.tsv" "${game_source}/config/pal/*.tsv"
      "${game_source}/config/names.tsv" "${game_source}/config/file_names.tsv" "${game_source}/tools/names.py")
    list(APPEND inputs ${address_inputs})
  endif()
  # The decompilation's own tables that hostgen.json names.
  string(JSON catalogue_count ERROR_VARIABLE no_catalogues LENGTH "${json}" catalogues)
  if(NOT no_catalogues AND catalogue_count GREATER 0)
    math(EXPR last "${catalogue_count} - 1")
    foreach(i RANGE ${last})
      string(JSON catalogue GET "${json}" catalogues ${i})
      # A table of hostgen's view of rac4-decomp (rac4_view.py) is not in the decompilation.
      if(EXISTS "${game_source}/${catalogue}")
        list(APPEND inputs "${game_source}/${catalogue}")
      endif()
    endforeach()
  endif()
  # Alias tables ("aliases"): headers, or a build's table of derived values outside include/.
  string(JSON alias_count ERROR_VARIABLE no_aliases LENGTH "${json}" aliases)
  if(NOT no_aliases AND alias_count GREATER 0)
    math(EXPR last "${alias_count} - 1")
    foreach(i RANGE ${last})
      string(JSON alias_table GET "${json}" aliases ${i})
      if(EXISTS "${game_source}/${alias_table}")
        list(APPEND inputs "${game_source}/${alias_table}")
      endif()
    endforeach()
  endif()
  # The bodies of relocatable modules ("modules", hostgen's modules.py): the decompilation's tables of them, its
  # C++ sources, and the port's tables of their names.
  string(JSON module_names ERROR_VARIABLE no_modules GET "${json}" modules names)
  if(NOT no_modules)
    file(GLOB_RECURSE module_inputs CONFIGURE_DEPENDS "${game_source}/src/*.cc" "${config_dir}/${module_names}/*.tsv")
    list(APPEND inputs ${module_inputs} "${game_source}/config/levels/bodies.tsv"
         "${game_source}/config/levels/code_intervals.tsv" "${game_source}/config/boot/symbols.tsv")
  endif()
  string(JSON places ERROR_VARIABLE no_places GET "${json}" places)
  if(NOT no_places AND EXISTS "${game_source}/${places}")
    list(APPEND inputs "${game_source}/${places}")
  endif()
  string(JSON symbol_count ERROR_VARIABLE no_symbols LENGTH "${json}" symbols)
  if(NOT no_symbols AND symbol_count GREATER 0)
    math(EXPR last "${symbol_count} - 1")
    foreach(i RANGE ${last})
      string(JSON symbols GET "${json}" symbols ${i})
      if(EXISTS "${game_source}/${symbols}")
        list(APPEND inputs "${game_source}/${symbols}")
      endif()
    endforeach()
  endif()
  # The names the decompilation's build derives ("derived"): its build's table when that checkout
  # was built (the port's copy beside hostgen.json is among the tables below).
  string(JSON derived_build ERROR_VARIABLE no_derived GET "${json}" derived build)
  if(NOT no_derived AND EXISTS "${game_source}/${derived_build}")
    list(APPEND inputs "${game_source}/${derived_build}")
  endif()
  # The assembly the game's setup wrote (hostgen.json "asm", when enabled): functions with no C are
  # translated from it (asmc.py), so hostgen runs again when it changes. Missing directories (no
  # disc set up, as in CI) add nothing.
  string(JSON asm_enabled ERROR_VARIABLE no_asm GET "${json}" asm enabled)
  if(NOT no_asm AND asm_enabled)
    string(JSON asm_dirs LENGTH "${json}" asm dirs)
    if(asm_dirs GREATER 0)
      math(EXPR last "${asm_dirs} - 1")
      foreach(i RANGE ${last})
        string(JSON asm_dir GET "${json}" asm dirs ${i})
        if(IS_DIRECTORY "${asm_source}/${asm_dir}")
          file(GLOB_RECURSE asm_files CONFIGURE_DEPENDS "${asm_source}/${asm_dir}/*.s")
          list(APPEND inputs ${asm_files})
        endif()
      endforeach()
    endif()
    # The retail program itself (retail.py): the player's disc image (OPENRAC_<ID>_RETAIL_IMAGE,
    # which tools/build_port.py --disc sets), else the executable and level dumps the
    # decompilation's setup placed ("asm" "retail"). Where none is there, only the assembly counts.
    if(OPENRAC_${ID}_RETAIL_IMAGE)
      list(APPEND asm_args --retail-image "${OPENRAC_${ID}_RETAIL_IMAGE}")
      if(EXISTS "${OPENRAC_${ID}_RETAIL_IMAGE}")
        list(APPEND inputs "${OPENRAC_${ID}_RETAIL_IMAGE}")
      endif()
    else()
      string(JSON retail_exe ERROR_VARIABLE no_retail GET "${json}" asm retail exe)
      if(NOT no_retail AND EXISTS "${asm_source}/${retail_exe}")
        list(APPEND inputs "${asm_source}/${retail_exe}")
      endif()
      # The disc image the decompilation's setup links ("asm" "retail" "image"): hostgen runs again
      # when it appears or changes, so a build configured before it was linked is not left with
      # the stubs it wrote without it.
      string(JSON retail_image ERROR_VARIABLE no_retail GET "${json}" asm retail image)
      if(NOT no_retail)
        if(EXISTS "${asm_source}/${retail_image}")
          list(APPEND inputs "${asm_source}/${retail_image}")
        endif()
        get_filename_component(retail_image_dir "${asm_source}/${retail_image}" DIRECTORY)
        if(IS_DIRECTORY "${retail_image_dir}")
          list(APPEND inputs "${retail_image_dir}")
        endif()
      endif()
      string(JSON retail_dump ERROR_VARIABLE no_retail GET "${json}" asm retail dump)
      if(NOT no_retail AND IS_DIRECTORY "${asm_source}/${retail_dump}")
        file(GLOB retail_manifests CONFIGURE_DEPENDS "${asm_source}/${retail_dump}/level_*/manifest.json")
        list(APPEND inputs ${retail_manifests})
      endif()
    endif()
  endif()
  # hostgen's own code (in a function, CMAKE_CURRENT_LIST_DIR is the caller's directory, so the
  # tool's is taken from OPENRAC_HOSTGEN, set where this file was read), and the headers it reads
  # the decompilation with.
  get_filename_component(hostgen_dir "${OPENRAC_HOSTGEN}" DIRECTORY)
  file(GLOB_RECURSE tool CONFIGURE_DEPENDS "${hostgen_dir}/translator/*.py"
       "${hostgen_dir}/translator/include/*.h")
  file(GLOB tables CONFIGURE_DEPENDS "${config_dir}/*.json" "${config_dir}/*.tsv" "${config_dir}/tables/*"
       "${config_dir}/release/*" "${config_dir}/checks/*"
       "${config_dir}/hand/*" "${OPENRAC_GAME_DIR}/common/*.tsv")
  string(JSON query_points ERROR_VARIABLE no_query_points GET "${json}" play_queries)
  if(NOT no_query_points)
    list(APPEND tables "${config_dir}/${query_points}")
  endif()
  openrac_port_headers(port_headers "${json}" "${config_dir}")
  list(APPEND tables ${port_headers})
  # What the calls of the game and its other programs reach on the disc.
  file(GLOB_RECURSE links CONFIGURE_DEPENDS "${hostgen_dir}/games/${id}/*.tsv")
  list(APPEND tables ${links})
  # hostgen rewrites only the files whose text changed, so after an edit only
  # those recompile: the stamp says when it last ran, the files are byproducts
  # whose times the build looks at again.
  # Handwritten replacements can live below hand/functional and other subfolders.
  # Track their contents, not only the immediate directory entry, on edits.
  file(GLOB_RECURSE hand_inputs CONFIGURE_DEPENDS "${config_dir}/hand/*")
  # The primary release's, which this one reads in its own names ("hand_shared", release_hand.py).
  string(JSON hand_shared ERROR_VARIABLE no_hand_shared GET "${json}" hand_shared dir)
  if(NOT no_hand_shared)
    file(GLOB_RECURSE shared_hand CONFIGURE_DEPENDS "${config_dir}/${hand_shared}/*")
    list(APPEND hand_inputs ${shared_hand})
  endif()
  # The parity check reads the tables, headers and release names of the game's programs and the
  # game's reasons.
  string(REGEX REPLACE "-.*" "" parity_game "${id}")
  file(GLOB parity_inputs CONFIGURE_DEPENDS "${OPENRAC_GAME_DIR}/${parity_game}-*/libraries.tsv"
       "${OPENRAC_GAME_DIR}/${parity_game}-*/host/${parity_game}_version.h"
       "${OPENRAC_GAME_DIR}/${parity_game}-*/release/release_names.json"
       "${OPENRAC_GAME_DIR}/${parity_game}-*/release/release_carry.json"
       "${OPENRAC_GAME_DIR}/${parity_game}-*/release/data_moves.tsv"
       "${OPENRAC_GAME_DIR}/${parity_game}/parity.tsv")
  get_filename_component(parity_dir "${OPENRAC_PARITY}" DIRECTORY)
  list(APPEND parity_inputs "${OPENRAC_PARITY}" "${parity_dir}/data_moves.py")

  add_custom_command(
    OUTPUT "${gen}/hostgen.stamp"
    BYPRODUCTS ${outputs}
    # Every version of the game binds each function alike, or port/game/<game>/parity.tsv says
    # why not (trespasser/translator/match/parity.py): a version that runs other code does not build.
    COMMAND "${Python3_EXECUTABLE}" "${OPENRAC_PARITY}" --program "${id}"
    COMMAND "${CMAKE_COMMAND}" -E env ${openrac_hostgen_env}
            "${Python3_EXECUTABLE}" "${OPENRAC_HOSTGEN}" --game "${config}"
            --source "${game_source}" --out "${gen}" --quiet ${asm_args} ${openrac_hostgen_memory}
    COMMAND "${CMAKE_COMMAND}" -E touch "${gen}/hostgen.stamp"
    DEPENDS ${inputs} ${tool} ${tables} ${hand_inputs} ${parity_inputs}
    COMMENT "hostgen: ${id} from ${game_source}"
    JOB_POOL openrac_hostgen
    VERBATIM)
  # Other executables of the disc built into the same program ("executables": each a hostgen.json
  # in a folder beside the game's, whose "prefix" starts every C name it writes): Up Your Arsenal's
  # multiplayer game, I5BOOTN.ELF, which the boot program starts by LoadExecPS2. Each is translated
  # into gen/<folder> and compiled into the game's library with the first.
  set(stamps "${gen}/hostgen.stamp")
  string(JSON exe_count ERROR_VARIABLE no_exes LENGTH "${json}" executables)
  if(NOT no_exes AND exe_count GREATER 0)
    math(EXPR last "${exe_count} - 1")
    foreach(i RANGE ${last})
      string(JSON exe_config GET "${json}" executables ${i})
      set(exe_config "${config_dir}/${exe_config}")
      get_filename_component(exe_dir "${exe_config}" DIRECTORY)
      get_filename_component(exe_name "${exe_dir}" NAME)
      set(exe_gen "${gen}/${exe_name}")
      set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${exe_config}")
      execute_process(
        COMMAND "${Python3_EXECUTABLE}" "${OPENRAC_HOSTGEN}" --game "${exe_config}"
                --source "${game_source}" --out "${exe_gen}" --list
        OUTPUT_VARIABLE exe_listing
        RESULT_VARIABLE status)
      if(NOT status EQUAL 0)
        message(FATAL_ERROR "hostgen could not list the sources of ${id}'s ${exe_name}")
      endif()
      string(REPLACE "\n" ";" exe_listing "${exe_listing}")
      set(exe_outputs "")
      foreach(file IN LISTS exe_listing)
        if(file)
          list(APPEND exe_outputs "${exe_gen}/${file}")
          if(file MATCHES "\\.c$")
            list(APPEND sources "${exe_gen}/${file}")
          endif()
        endif()
      endforeach()
      file(GLOB exe_tables CONFIGURE_DEPENDS "${exe_dir}/*.json" "${exe_dir}/*.tsv")
      file(READ "${exe_config}" exe_json)
      openrac_port_headers(exe_headers "${exe_json}" "${exe_dir}")
      list(APPEND exe_tables ${exe_headers} ${links})
      # Its copies of the first program's functions run that program's C ("frontbin_copies_of"), so an
      # edit there, handwritten C included, writes this one again too.
      string(JSON first_program ERROR_VARIABLE no_first_program GET "${exe_json}" frontbin_copies_of)
      if(NOT no_first_program)
        list(APPEND exe_tables ${tables} ${hand_inputs})
      endif()
      add_custom_command(
        OUTPUT "${exe_gen}/hostgen.stamp"
        BYPRODUCTS ${exe_outputs}
        COMMAND "${Python3_EXECUTABLE}" "${OPENRAC_HOSTGEN}" --game "${exe_config}"
                --source "${game_source}" --out "${exe_gen}" --quiet ${asm_args} ${openrac_hostgen_memory}
        COMMAND "${CMAKE_COMMAND}" -E touch "${exe_gen}/hostgen.stamp"
        DEPENDS ${inputs} ${tool} ${exe_tables} "${OPENRAC_GAME_DIR}/common/libraries.tsv"
        COMMENT "hostgen: ${id}'s ${exe_name} from ${game_source}"
        JOB_POOL openrac_hostgen
        VERBATIM)
      openrac_link_proof(${id} "${exe_config}" "${exe_gen}" ${exe_name})
      list(APPEND stamps "${exe_gen}/hostgen.stamp")
    endforeach()
  endif()
  add_custom_target(openrac_${target_id}_hostgen DEPENDS ${stamps})
  # Every call through a known code address passes its arguments as the function there takes them,
  # by position (Windows x64) as well as by kind (trespasser/translator/checks/abicheck.py), and the game's host C
  # declares the game functions it calls or replaces as game_protos.h has them.
  # Labelled with its program (game-rac1-pal, game-rac2-ntsc...): CI runs a program's tests in that
  # program's job (.crow/port-linux.yaml).
  string(JSON game_name GET "${json}" game)
  add_test(NAME ${id}_call_abi COMMAND "${Python3_EXECUTABLE}" "${hostgen_dir}/translator/checks/abicheck.py" "${gen}"
           --host "${config_dir}/host")
  set_tests_properties(${id}_call_abi PROPERTIES SKIP_RETURN_CODE 77 LABELS game-${id})

  openrac_link_proof(${id} "${config}" "${gen}")

  # The game: generated C, and the game's own host C if it has any.
  file(GLOB host CONFIGURE_DEPENDS "${config_dir}/host/*.c")
  # The C++ that its host C calls.
  file(GLOB host_cpp CONFIGURE_DEPENDS "${config_dir}/host/*.cpp")
  # The host C as written, for the check that each fix it reads is listed for this disc.
  set(fix_readers ${host})
  # Host C one game shares between its versions ("host_shared": directories relative to the game's,
  # rac1's ../rac1/host): compiled into each version's program on its own, finding that version's
  # names and addresses in the version's host/ (rac1_version.h).
  set(shared_includes "")
  string(JSON shared_count ERROR_VARIABLE no_shared LENGTH "${json}" host_shared)
  if(NOT no_shared AND shared_count GREATER 0)
    math(EXPR last "${shared_count} - 1")
    foreach(i RANGE ${last})
      string(JSON shared_dir GET "${json}" host_shared ${i})
      file(GLOB shared_host CONFIGURE_DEPENDS "${config_dir}/${shared_dir}/*.c")
      # Its C++ names nothing of the game: each version's program has the same files, with the
      # version's headers.
      file(GLOB shared_cpp CONFIGURE_DEPENDS "${config_dir}/${shared_dir}/*.cpp")
      list(APPEND host_cpp ${shared_cpp})
      list(APPEND fix_readers ${shared_host})
      list(APPEND shared_includes "${config_dir}/${shared_dir}")
      # Another release of one decompilation (hostgen.json "release"): the shared C in the
      # release's function names, written in one pass from its table (trespasser/translator/match/release_host.py).
      string(JSON release_table ERROR_VARIABLE no_release GET "${json}" release table)
      string(JSON release_game GET "${json}" game)
      set(release_names "${config_dir}/host/${release_game}_names.tsv")
      if(NOT no_release AND EXISTS "${release_names}")
        set(renamed_dir "${gen}/host_shared")
        set(renamed "")
        foreach(file IN LISTS shared_host)
          get_filename_component(file_name "${file}" NAME)
          list(APPEND renamed "${renamed_dir}/${file_name}")
        endforeach()
        add_custom_command(
          OUTPUT ${renamed}
          COMMAND "${Python3_EXECUTABLE}" "${hostgen_dir}/translator/match/release_host.py"
                  --names "${release_names}" --out "${renamed_dir}" ${shared_host}
          DEPENDS ${shared_host} "${release_names}" "${hostgen_dir}/translator/match/release_host.py"
          COMMENT "release_host: ${id}'s shared host C"
          VERBATIM)
        set(shared_host ${renamed})
        # rac4's shared host C writes addresses plainly, so the table has those too, and the headers
        # beside it are rewritten as well, but for the ones this version has a copy of its own of.
        file(STRINGS "${release_names}" release_addresses REGEX "^0x" LIMIT_COUNT 1)
        if(release_addresses)
          file(GLOB headers CONFIGURE_DEPENDS "${config_dir}/${shared_dir}/*.h")
          set(shared_headers "")
          set(renamed "")
          foreach(file IN LISTS headers)
            get_filename_component(file_name "${file}" NAME)
            if(NOT EXISTS "${config_dir}/host/${file_name}")
              list(APPEND shared_headers "${file}")
              list(APPEND renamed "${renamed_dir}/${file_name}")
            endif()
          endforeach()
          add_custom_command(
            OUTPUT ${renamed}
            COMMAND "${Python3_EXECUTABLE}" "${hostgen_dir}/translator/match/release_host.py"
                    --names "${release_names}" --out "${renamed_dir}" ${shared_headers}
            DEPENDS ${shared_headers} "${release_names}" "${hostgen_dir}/translator/match/release_host.py"
            COMMENT "release_host: ${id}'s shared headers"
            VERBATIM)
          list(APPEND host ${renamed})
          list(PREPEND shared_includes "${renamed_dir}")
        endif()
      endif()
      list(APPEND host ${shared_host})
    endforeach()
  endif()
  if(OPENRAC_PROFILE_CHECK AND id MATCHES "^rac3-")
    set(walk_sources ${host})
    list(FILTER walk_sources INCLUDE REGEX "/(pad|mp_standins|mp_ui)[.]c$")
    set_property(SOURCE ${walk_sources} APPEND PROPERTY COMPILE_DEFINITIONS OPENRAC_PROFILE_CHECK)
  endif()
  # Script mods: the game's binding (port/game/<game>/script_binding.c, generated by
  # sdk/tools/gen_binding.py, beside its host C rather than in it: it holds every disc's addresses)
  # or, for a game with none, the one that refuses them.
  set(binding "${OPENRAC_GAME_DIR}/${game_name}/script_binding.c")
  if(NOT EXISTS "${binding}")
    set(binding "${OPENRAC_GAME_DIR}/common/script_binding_none.c")
  endif()
  add_library(openrac_${target_id}_game STATIC ${sources} ${host} ${binding})
  if(OPENRAC_CHECK_GUEST_ACCESS)
    target_compile_definitions(openrac_${target_id}_game PRIVATE OPENRAC_CHECK_GUEST_ACCESS=1)
  endif()
  target_include_directories(openrac_${target_id}_game PUBLIC "${gen}")
  target_include_directories(openrac_${target_id}_game PRIVATE "${config_dir}/host" ${shared_includes}
                             "${PROJECT_SOURCE_DIR}/../sdk/include")
  target_link_libraries(openrac_${target_id}_game PUBLIC openrac_game_common)
  if(host_cpp)
    add_library(openrac_${target_id}_host_cpp STATIC ${host_cpp})
    target_link_libraries(openrac_${target_id}_host_cpp PRIVATE openrac_game_common openrac_assets_geometry)
    target_include_directories(openrac_${target_id}_host_cpp PRIVATE "${config_dir}/host" ${shared_includes})
    target_link_libraries(openrac_${target_id}_game PUBLIC openrac_${target_id}_host_cpp)
  endif()
  # The PAL host and the NTSC release generated from it both carry the server wire.
  # A game played in step (coop.c) takes its link from there too.
  if(host MATCHES "(^|/|;)(mp_net|coop)[.]c(;|$)")
    target_link_libraries(openrac_${target_id}_game PUBLIC openrac_transport)
    # Supply the build target only to the card writer, including its generated regional copy.
    foreach(source IN LISTS host)
      if(source MATCHES "(^|/)mp_chat[.]c$")
        set_property(SOURCE "${source}" APPEND PROPERTY COMPILE_DEFINITIONS
          "OPENRAC_CARD_TARGET=\"${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR}\""
          "OPENRAC_CARD_OFFICIAL=$<BOOL:${OPENRAC_OFFICIAL_BUILD}>")
      endif()
    endforeach()
  endif()
  if(UNIX)
    target_link_libraries(openrac_${target_id}_game PUBLIC m)  # host maths the games call (fabsf...)
  endif()
  target_compile_options(openrac_${target_id}_game PRIVATE ${OPENRAC_GAME_C_FLAGS})
  add_dependencies(openrac_${target_id}_game openrac_${target_id}_hostgen)
  # The decompilation's C is read as it is: its warnings are its own.
  # It runs on the game's thread alone, which is in the EE's float mode: ps2float.h's inline
  # functions can be used.
  set(source_options "-w")
  set(source_definitions OPENRAC_PS2FLOAT_FAST=1)
  # A local that the game reads before it sets it is 0 with every compiler and system, in the host's
  # stack and the game's, for a game that two computers play in step (hostgen.json "locals_from_zero").
  string(JSON locals_from_zero ERROR_VARIABLE no_locals_from_zero GET "${json}" locals_from_zero)
  if(NOT no_locals_from_zero AND locals_from_zero)
    list(APPEND source_options "-ftrivial-auto-var-init=zero")
    list(APPEND source_definitions OPENRAC_LOCALS_FROM_ZERO=1)
  endif()
  set_source_files_properties(${sources} PROPERTIES COMPILE_OPTIONS "${source_options}"
                              COMPILE_DEFINITIONS "${source_definitions}")
  if(host)
    set_source_files_properties(${host} PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;${OPENRAC_C_FORMAT_CHECK}")
  endif()

  # On Android the game is the library SDL's activity loads and whose main it calls
  # (libopenrac-<id>.so). The launcher runs what needs no window (--check-levels) as a program,
  # libopenrac-<id>-cli.so below: a few lines that call the library's main.
  if(ANDROID)
    add_library(openrac-${id} SHARED "${OPENRAC_GAME_DIR}/common/main.cpp")
    target_compile_definitions(openrac-${id} PRIVATE OPENRAC_ANDROID_ACTIVITY=1)
    # Its calls to its own functions bound inside it, as in a program (cmake/Android.cmake).
    target_link_options(openrac-${id} PRIVATE LINKER:-Bsymbolic-functions)
    set(targets openrac-${id})
  else()
    add_executable(openrac-${id} "${OPENRAC_GAME_DIR}/common/main.cpp")
    set(targets openrac-${id})
    # The functions a profile of play hit, linked side by side. The loader puts the program at another
    # address every start, and with them spread over 37 MB some addresses made the game's code 6 %
    # slower for the whole session. Link order only; a name the program lacks is ignored. Made by
    # tools/switch/function_order.py.
    set(function_order "${PROJECT_SOURCE_DIR}/platform/switch/function_order/${id}.ld")
    if(SWITCH AND EXISTS "${function_order}")
      include(CheckLinkerFlag)
      check_linker_flag(CXX "LINKER:--section-ordering-file,${function_order}" OPENRAC_HAS_SECTION_ORDERING_${id})
      if(OPENRAC_HAS_SECTION_ORDERING_${id})
        target_link_options(openrac-${id} PRIVATE "LINKER:--section-ordering-file,${function_order}")
        set_property(TARGET openrac-${id} APPEND PROPERTY LINK_DEPENDS "${function_order}")
      endif()
    endif()
    # openrac-<id>-states: the same program without the window (no renderer, sound output or
    # input), for tools that only need the game's state: the editor's moby start states
    # (--moby-states, program/moby_states.h).
    add_executable(openrac-${id}-states "${OPENRAC_GAME_DIR}/common/main.cpp")
    list(APPEND targets openrac-${id}-states)
    if(SWITCH)
      set(switch_package_name "OpenRAC - ${id}")
      target_compile_definitions(openrac-${id} PRIVATE OPENRAC_SWITCH_DEKO3D_BUILD=1)
      # Opened by itself, a game hands over to the launcher (cmake/SwitchLauncher.cmake).
      foreach(target openrac-${id} openrac-${id}-states)
        target_sources(${target} PRIVATE "${PROJECT_SOURCE_DIR}/platform/switch/open_launcher.cpp")
      endforeach()
      target_sources(openrac-${id} PRIVATE "${PROJECT_SOURCE_DIR}/platform/switch/pad.cpp")
      if(id MATCHES "^rac1-")
        include(SwitchStrafe)
        target_link_libraries(openrac-${id} PRIVATE openrac_switch_strafe)
        target_compile_definitions(openrac-${id} PRIVATE OPENRAC_SWITCH_LOCK_STRAFE=1)
      endif()
      if(NOT OPENRAC_PORT_WINDOW)
        target_sources(openrac-${id} PRIVATE "${PROJECT_SOURCE_DIR}/platform/pad.cpp")
      endif()
      if(COMMAND nx_create_nro)
        set(nacp "${CMAKE_CURRENT_BINARY_DIR}/openrac-${id}.nacp")
        nx_generate_nacp(OUTPUT "${nacp}" NAME "${switch_package_name}"
          AUTHOR "OpenRAC contributors" VERSION "${OPENRAC_NX_VERSION}")
        if(OPENRAC_SWITCH_DEKO3D)
          # The precompiled shader pack dkgl reads (romfs:/dkgl, polaris/backends/dkgl/dkgl.h).
          set(dkgl_romfs "${CMAKE_CURRENT_BINARY_DIR}/generated/dkgl-romfs-${id}")
          file(GLOB dkgl_pack CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/polaris/backends/dkgl/pack/*")
          # GLOB CONFIGURE_DEPENDS notices added/removed names, not changed
          # shader bytes. Re-run the copy when an existing stage is rebuilt.
          set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${dkgl_pack})
          file(REMOVE_RECURSE "${dkgl_romfs}")
          file(MAKE_DIRECTORY "${dkgl_romfs}/dkgl")
          file(COPY ${dkgl_pack} DESTINATION "${dkgl_romfs}/dkgl")
          # The same programs from devkitPro's unpatched uam (romfs:/dkgl-stock, OPENRAC_DK_PACK=stock),
          # kept to compare on hardware with the scheduling-fixed pack above.
          file(GLOB dkgl_stock_pack CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/polaris/backends/dkgl/pack-stock-uam/*")
          if(dkgl_stock_pack)
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${dkgl_stock_pack})
            file(MAKE_DIRECTORY "${dkgl_romfs}/dkgl-stock")
            file(COPY ${dkgl_stock_pack} DESTINATION "${dkgl_romfs}/dkgl-stock")
          endif()
          nx_create_nro(openrac-${id} NACP "${nacp}" ROMFS "${dkgl_romfs}")
        else()
          nx_create_nro(openrac-${id} NACP "${nacp}")
        endif()
      endif()
    endif()
  endif()
  # The game fixes of this disc (cmake/Differences.cmake), which the game's host C reads through
  # openrac_game_fix: in every program, with a window or without.
  string(JSON game GET "${json}" game)
  string(REGEX REPLACE "^${game}-" "" version "${id}")
  set(fixes_cpp "${CMAKE_BINARY_DIR}/generated/openrac_fixes_${target_id}.cpp")
  openrac_write_fixes("${game}" "${version}" "${fixes_cpp}" READERS ${fix_readers})
  # The host program's source folders in game/common (port/game/README.md), globbed like the
  # library replacements so that a new file there adds no line here.
  # program/: the program itself (its options, vsync, levels, sound, movies, the host side of
  # game_host.h), in every program, with a window or without.
  file(GLOB program_sources CONFIGURE_DEPENDS "${OPENRAC_GAME_DIR}/common/program/*.cpp")
  # frontend/: the window, frame pacing, interpolation, world submission, input; with a window only.
  file(GLOB frontend_sources CONFIGURE_DEPENDS "${OPENRAC_GAME_DIR}/common/frontend/*.cpp")
  # debug/: the debug overlay's panels and the menu; with a window only.
  file(GLOB debug_sources CONFIGURE_DEPENDS "${OPENRAC_GAME_DIR}/common/debug/*.cpp")
  string(JSON program_title GET "${json}" title)
  foreach(target IN LISTS targets)
    openrac_windows_version_info(${target} "OpenRAC - ${program_title}")
    target_link_libraries(${target} PRIVATE openrac_${target_id}_game openrac_runtime openrac_mods)
    target_sources(${target} PRIVATE "${OPENRAC_GAME_DIR}/common/fixes.cpp" "${fixes_cpp}"
                                     ${program_sources} "${OPENRAC_GAME_DIR}/common/lib/kernel.c")
    target_include_directories(${target} PRIVATE "${OPENRAC_GAME_DIR}/common")
    if(MINGW)
      target_link_libraries(${target} PRIVATE winmm)
    endif()
    # Up Your Arsenal's custom online maps, which its host C asks for (mp_map_store.h).
    if(host MATCHES "(^|/|;)mp_custom_map[.]c(;|$)")
      target_sources(${target} PRIVATE "${OPENRAC_GAME_DIR}/rac3-pal/mp_map_store.cpp"
                                       "${OPENRAC_GAME_DIR}/rac3-pal/mp_map_borrowed.cpp")
      target_link_libraries(${target} PRIVATE openrac_online_map)
    endif()
    # The window: the renderer draws what the game holds in memory (game/common/frontend.h).
    if(TARGET openrac_scene_renderer AND TARGET openrac_platform AND NOT target MATCHES "-states$")
      if(SWITCH)
        set(openrac_debug_overlay "${PROJECT_SOURCE_DIR}/platform/switch/debug_overlay.cpp")
        # The game's Video page rows (options_menu.cpp), which the desktop's debug menu gives elsewhere.
        set(debug_sources "${PROJECT_SOURCE_DIR}/platform/switch/video_page.cpp"
                          "${PROJECT_SOURCE_DIR}/platform/switch/settings_rows.cpp")
      else()
        set(openrac_debug_overlay "${OPENRAC_GAME_DIR}/common/debug_overlay.cpp")
      endif()
      target_sources(${target} PRIVATE "${OPENRAC_GAME_DIR}/common/frontend.cpp"
                                       "${OPENRAC_GAME_DIR}/common/controls_store.cpp"
                                       "${OPENRAC_GAME_DIR}/common/debug_menu.cpp"
                                       "${openrac_debug_overlay}"
                                       "${OPENRAC_GAME_DIR}/common/exit_menu.cpp"
                                       "${OPENRAC_GAME_DIR}/common/match_room_page.cpp"
                                       "${OPENRAC_GAME_DIR}/common/menu_catalog.cpp"
                                       "${OPENRAC_GAME_DIR}/common/mod_menu.cpp"
                                       "${OPENRAC_GAME_DIR}/common/mod_overlay.cpp"
                                       "${OPENRAC_GAME_DIR}/common/mod_ui.cpp"
                                       "${OPENRAC_GAME_DIR}/common/options_menu.cpp"
                                       "${OPENRAC_GAME_DIR}/common/settings.cpp"
                                       "${OPENRAC_GAME_DIR}/common/ui_colors.cpp"
                                       ${frontend_sources} ${debug_sources})
      # The scene draws the level and the live mobys.
      # frame.cpp's freecam check (game/common/moby_proc.cpp) is every game's, not only a profile's.
      target_link_libraries(${target} PRIVATE openrac_scene_renderer openrac_viewer_lib
                                              openrac_renderer_ui openrac_platform openrac_taunter_output openrac_imgui
                                              openrac_fsr3 openrac_game_moby_proc openrac_pack_pictures)
      # What the window reads of the game's memory: the game's profile (game/common/profile.h), the
      # version's own (port/game/<id>/profile.cpp), else the game's, openrac_game_<game>_profile
      # from port/game/<game>/profile.cpp, else the one that reports no game state.
      string(JSON shared_profile ERROR_VARIABLE no_shared_profile GET "${json}" profile_shared)
      if(EXISTS "${config_dir}/profile.cpp")
        target_sources(${target} PRIVATE "${config_dir}/profile.cpp")
        # draw_distance_lists.h (cmake/Window.cmake)
        target_include_directories(${target} PRIVATE "${CMAKE_BINARY_DIR}/generated" "${config_dir}/host")
      elseif(NOT no_shared_profile)
        # Another version's profile in this one's addresses ("profile_shared", from the game's folder).
        set(release_names "${config_dir}/host/${game_name}_names.tsv")
        set(renamed_dir "${gen}/profile_shared")
        add_custom_command(
          OUTPUT "${renamed_dir}/profile.cpp"
          COMMAND "${Python3_EXECUTABLE}" "${hostgen_dir}/translator/match/release_host.py"
                  --names "${release_names}" --out "${renamed_dir}" "${config_dir}/${shared_profile}"
          DEPENDS "${config_dir}/${shared_profile}" "${release_names}" "${hostgen_dir}/translator/match/release_host.py"
          COMMENT "release_host: ${id}'s profile"
          VERBATIM)
        target_sources(${target} PRIVATE "${renamed_dir}/profile.cpp")
        # Its includes are from beside the first one; a header of this version's own comes before that.
        get_filename_component(profile_dir "${config_dir}/${shared_profile}" DIRECTORY)
        target_include_directories(${target} PRIVATE "${CMAKE_BINARY_DIR}/generated" "${config_dir}/host"
                                                     "${profile_dir}")
      elseif(TARGET openrac_game_${game_name}_profile)
        target_link_libraries(${target} PRIVATE openrac_game_${game_name}_profile)
      else()
        target_sources(${target} PRIVATE "${OPENRAC_GAME_DIR}/common/profile_none.cpp")
      endif()
      target_link_libraries(${target} PRIVATE Threads::Threads)
      openrac_built_in_mods(${target} ${game_name})
      # The debug overlay's moby class names: the editor's table, as text.
      openrac_moby_class_names(names_cpp)
      target_sources(${target} PRIVATE "${names_cpp}")
      target_compile_definitions(${target} PRIVATE OPENRAC_FRONTEND=1)
      if(host MATCHES "(^|/|;)mp_net[.]c(;|$)")
        if(NOT TARGET openrac_voice)
          include(Voice)
        endif()
        target_link_libraries(${target} PRIVATE openrac_voice)
        target_compile_definitions(${target} PRIVATE OPENRAC_VOICE=1)
      endif()
      # The debug tools ask the Vulkan backend itself (vk.h) for its tile-based guess and split
      # pass timing; openrac_fsr3 links it wherever Vulkan is built.
      # The window's icon: the game's own or the launcher's, embedded as PNG bytes.
      openrac_window_icon("${config_dir}" "${target_id}" icon_c)
      target_sources(${target} PRIVATE "${icon_c}")
      # The launcher play's logo intro (game/common/intro.h, frontend/logo_intro.cpp).
      openrac_intro_logo(intro_c)
      target_sources(${target} PRIVATE "${intro_c}" "${OPENRAC_GAME_DIR}/common/intro.cpp")
      # The in-game menu's typefaces (debug/menu_ui.cpp).
      openrac_menu_fonts(fonts_c)
      target_sources(${target} PRIVATE "${fonts_c}")
      # The on-screen pad's action sets and icons (frontend/touch_controls.cpp).
      openrac_touch_files(touch_c)
      target_sources(${target} PRIVATE "${touch_c}")
      # The game's name as players see it, in the window's title and on macOS its bundle's name
      # (cmake/MacApp.cmake): the title in its catalogue entry (games/<game>/game.json) and the
      # version's video standard, "Ratchet & Clank (PAL)", "Ratchet & Clank (NTSC)".
      cmake_path(SET catalogue NORMALIZE "${OPENRAC_REPO_DIR}/games/${game}/game.json")
      file(READ "${catalogue}" catalogue_json)
      string(JSON title GET "${catalogue_json}" title)
      # The disc's own title where its release has one ("titles": Going Commando's PAL is Locked and Loaded).
      string(JSON own_title ERROR_VARIABLE no_own_title GET "${catalogue_json}" titles "${version}")
      if(NOT no_own_title)
        set(title "${own_title}")
      endif()
      string(JSON video ERROR_VARIABLE no_video GET "${catalogue_json}" versions "${version}" disc video)
      if(NOT no_video)
        set(title "${title} (${video})")
      endif()
      set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${catalogue}")
      target_compile_definitions(${target} PRIVATE "OPENRAC_GAME_TITLE=\"${title}\"")
      if(OPENRAC_IOS)
        openrac_ios_app(${target})
      elseif(APPLE)
        set(icon "${config_dir}/icon-macos.png")
        if(NOT EXISTS "${icon}")
          set(icon "${PROJECT_SOURCE_DIR}/../launcher/src-tauri/icons/icon.icns")
        endif()
        openrac_macos_app(${target} NAME "${title}" ID "dev.openrac.${id}" ICON "${icon}" GAME)
      endif()
      if(TARGET openrac_media)
        target_link_libraries(${target} PRIVATE openrac_media)
        target_compile_definitions(${target} PRIVATE OPENRAC_MOVIES=1)
      endif()
    endif()
    openrac_warnings(${target})
  endforeach()
  # Android runs programs only from the app's library folder, so the windowless program is named
  # like a library too (docs/port/ANDROID.md). It holds no game code: it calls the game library's
  # main, so the APK carries each game once. It finds that library, libSDL3.so and
  # libc++_shared.so beside it, in the same folder.
  if(ANDROID)
    add_executable(openrac-${id}-cli "${PROJECT_SOURCE_DIR}/android/game_cli.c")
    target_link_libraries(openrac-${id}-cli PRIVATE openrac-${id})
    openrac_warnings(openrac-${id}-cli)
    set_target_properties(openrac-${id}-cli PROPERTIES OUTPUT_NAME "libopenrac-${id}-cli.so"
                                                     BUILD_RPATH "\$ORIGIN")
    list(APPEND targets openrac-${id}-cli)
  endif()
  # OPENRAC_PORT_GAMES_IN_ALL off: the game is built only when named (CI builds the rest of the
  # port in one job and each program in its own).
  if(NOT OPENRAC_PORT_GAMES_IN_ALL)
    set_target_properties(openrac_${target_id}_game ${targets} PROPERTIES EXCLUDE_FROM_ALL ON)
  endif()
endfunction()

# The window's icon as a C array (openrac_icon_png, openrac_icon_png_size): the game's icon if
# present in port/game/<id>/icon.png, or OpenRAC's launcher icon as a fallback. On macOS the
# window's icon is the Dock's, which macOS draws as given, so there it is icon-macos.png: the same
# picture in Apple's shape (launcher/src-tauri/icons/make_macos_icon.py --picture).
function(openrac_window_icon game_dir target_id out)
  set(png "${game_dir}/icon.png")
  if(OPENRAC_IOS)
    # The distributed app carries OpenRAC branding, never a retail game's artwork.
    set(png "${PROJECT_SOURCE_DIR}/../launcher/src-tauri/icons/128x128.png")
  elseif(APPLE AND EXISTS "${game_dir}/icon-macos.png")
    set(png "${game_dir}/icon-macos.png")
  endif()
  if(NOT EXISTS "${png}")
    set(png "${PROJECT_SOURCE_DIR}/../launcher/src-tauri/icons/128x128.png")
  endif()
  set(c "${CMAKE_BINARY_DIR}/generated/openrac_icon_${target_id}.c")
  set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${png}")
  file(READ "${png}" hex HEX)
  string(LENGTH "${hex}" n)
  math(EXPR size "${n} / 2")
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
  file(CONFIGURE OUTPUT "${c}" CONTENT "/* Generated from ${png} by cmake/Games.cmake. */
const unsigned char openrac_icon_png[] = {${bytes}};
const unsigned int openrac_icon_png_size = ${size}u;
")
  set(${out} "${c}" PARENT_SCOPE)
endfunction()

# The logo the launcher play's intro draws, as bytes (openrac_intro_logo_svg,
# openrac_intro_logo_svg_size): OpenRAC's logo for dark backgrounds, docs/assets/openrac-logo-dark.svg.
function(openrac_intro_logo out)
  set(svg "${OPENRAC_REPO_DIR}/docs/assets/openrac-logo-dark.svg")
  set(c "${CMAKE_BINARY_DIR}/generated/openrac_intro_logo.cpp")
  set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${svg}")
  file(READ "${svg}" hex HEX)
  string(LENGTH "${hex}" n)
  math(EXPR size "${n} / 2")
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
  file(CONFIGURE OUTPUT "${c}" CONTENT "/* Generated from ${svg} by cmake/Games.cmake. */
extern const unsigned char openrac_intro_logo_svg[] = {${bytes}};
extern const unsigned int openrac_intro_logo_svg_size = ${size}u;
")
  set(${out} "${c}" PARENT_SCOPE)
endfunction()

# The mods built into a game's program (game/common/built_in_mods.h), with a window only: the
# game's built_in_mods.cpp and its keyboard and mouse (game/<game>/keyboard_mouse), or
# built_in_mods_none.cpp for a game with none. Ratchet & Clank and Going Commando share one
# manifest (game/common/keyboard_mouse/openrac-mod.json), embedded as a C++ string
# (openrac_keyboard_mouse_manifest). A game with game/<game>/editor_runtime also carries the player
# of what OpenRAC Editor packs with a map (its cutscenes and behaviours), with its manifest
# (openrac_editor_runtime_manifest).
function(openrac_built_in_mods target game_name)
  set(dir "${OPENRAC_GAME_DIR}/${game_name}")
  if(NOT EXISTS "${dir}/built_in_mods.cpp")
    target_sources(${target} PRIVATE "${OPENRAC_GAME_DIR}/common/built_in_mods_none.cpp")
    return()
  endif()
  set(manifests "keyboard_mouse=${OPENRAC_GAME_DIR}/common/keyboard_mouse/openrac-mod.json")
  set(sources "${dir}/built_in_mods.cpp" "${dir}/keyboard_mouse/keyboard_mouse.cpp"
              "${OPENRAC_GAME_DIR}/common/key_prompts.cpp")
  if(EXISTS "${dir}/editor_runtime")
    list(APPEND manifests "editor_runtime=${dir}/editor_runtime/openrac-mod.json")
    list(APPEND sources "${dir}/editor_runtime/editor_runtime.cpp" "${dir}/editor_runtime/cutscenes.cpp"
                        "${dir}/editor_runtime/behaviours.cpp")
  endif()
  set(cpp "${CMAKE_BINARY_DIR}/generated/openrac_${game_name}_built_in_manifests.cpp")
  set(content "/* Generated by cmake/Games.cmake from the built-in mods' openrac-mod.json. */\n")
  foreach(pair IN LISTS manifests)
    string(FIND "${pair}" "=" at)
    string(SUBSTRING "${pair}" 0 ${at} name)
    math(EXPR at "${at} + 1")
    string(SUBSTRING "${pair}" ${at} -1 json)
    set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${json}")
    file(READ "${json}" hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
    string(APPEND content "extern const unsigned char openrac_${name}_manifest[] = {${bytes}0};\n")
  endforeach()
  file(CONFIGURE OUTPUT "${cpp}" CONTENT "${content}")
  target_sources(${target} PRIVATE ${sources} "${cpp}")
  target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/../sdk/include")
endfunction()

# The in-game menu's typefaces as C++ arrays (openrac_font_<name>, openrac_font_<name>_size), from
# game/common/fonts/ (its README.md says where they come from).
function(openrac_menu_fonts out)
  set(c "${CMAKE_BINARY_DIR}/generated/openrac_menu_fonts.cpp")
  set(dir "${OPENRAC_GAME_DIR}/common/fonts")
  set(content "/* Generated from ${dir} by cmake/Games.cmake. */\n")
  foreach(pair IN ITEMS "inter:Inter-Regular.ttf" "inter_semibold:Inter-SemiBold.ttf"
                        "inter_medium:Inter-Medium.ttf"
                        "orbitron:Orbitron.ttf")
    string(REPLACE ":" ";" pair "${pair}")
    list(GET pair 0 name)
    list(GET pair 1 file)
    set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${dir}/${file}")
    file(READ "${dir}/${file}" hex HEX)
    string(LENGTH "${hex}" n)
    math(EXPR size "${n} / 2")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
    string(APPEND content "extern const unsigned char openrac_font_${name}[] = {${bytes}};\n"
                          "extern const unsigned int openrac_font_${name}_size = ${size}u;\n")
  endforeach()
  file(CONFIGURE OUTPUT "${c}" CONTENT "${content}")
  set(${out} "${c}" PARENT_SCOPE)
endfunction()

# The on-screen pad's action sets and icons (game/common/touch/: sets/*.json, icons/*.svg), each
# file's bytes under its path in that folder, for game/common/frontend/touch_controls.cpp.
function(openrac_touch_files out)
  set(c "${CMAKE_BINARY_DIR}/generated/openrac_touch_files.cpp")
  set(dir "${OPENRAC_GAME_DIR}/common/touch")
  file(GLOB_RECURSE files RELATIVE "${dir}" CONFIGURE_DEPENDS "${dir}/sets/*.json" "${dir}/icons/*.svg")
  list(SORT files)
  set(content "// Generated from ${dir} by cmake/Games.cmake.\n"
              "struct OpenracTouchFile { const char* path; const unsigned char* data; unsigned int size; };\n")
  set(table "")
  set(i 0)
  foreach(file IN LISTS files)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${dir}/${file}")
    file(READ "${dir}/${file}" hex HEX)
    string(LENGTH "${hex}" n)
    math(EXPR size "${n} / 2")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
    string(APPEND content "static const unsigned char touch_${i}[] = {${bytes}0};\n")
    string(APPEND table "    {\"${file}\", touch_${i}, ${size}u},\n")
    math(EXPR i "${i} + 1")
  endforeach()
  string(APPEND content "extern const OpenracTouchFile openrac_touch_files[] = {\n${table}    {nullptr, nullptr, 0u}};\n"
                        "extern const unsigned int openrac_touch_file_count = ${i}u;\n")
  file(CONFIGURE OUTPUT "${c}" CONTENT "${content}")
  set(${out} "${c}" PARENT_SCOPE)
endfunction()

# Every game in port/game/ (the directories with a hostgen.json) that OPENRAC_GAMES does not leave out, and the
# ones OPENRAC_TRIAL_GAMES names.
function(openrac_add_games)
  file(GLOB configs CONFIGURE_DEPENDS "${OPENRAC_GAME_DIR}/*/hostgen.json")
  if(OPENRAC_GAMES)
    set(every ${configs})
    set(configs "")
    foreach(config IN LISTS every)
      get_filename_component(game "${config}" DIRECTORY)
      get_filename_component(game "${game}" NAME)
      if(game IN_LIST OPENRAC_GAMES)
        list(APPEND configs "${config}")
      endif()
    endforeach()
  endif()
  foreach(game IN LISTS OPENRAC_TRIAL_GAMES)
    list(APPEND configs "${OPENRAC_GAME_DIR}/${game}/hostgen.trial.json")
  endforeach()
  foreach(config IN LISTS configs)
    if(OPENRAC_IOS AND NOT config MATCHES "/${OPENRAC_IOS_GAME}/hostgen.json$")
      continue()
    endif()
    openrac_add_game("${config}")
  endforeach()
endfunction()

# The editor's moby class names (extractor/moby_classes.tsv: class number, name, with its notice in
# its first lines) as one string, openrac_moby_class_names, for the debug overlay's moby list.
function(openrac_moby_class_names out)
  set(tsv "${PROJECT_SOURCE_DIR}/../extractor/moby_classes.tsv")
  set(cpp "${CMAKE_BINARY_DIR}/generated/openrac_moby_class_names.cpp")
  if(EXISTS "${tsv}")
    file(READ "${tsv}" text)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${tsv}")
  else()
    set(text "")
  endif()
  file(CONFIGURE OUTPUT "${cpp}" CONTENT "// Generated from extractor/moby_classes.tsv by cmake/Games.cmake.
extern const char *const openrac_moby_class_names;
const char *const openrac_moby_class_names = R\"tsv(${text})tsv\";
" @ONLY)
  set(${out} "${cpp}" PARENT_SCOPE)
endfunction()

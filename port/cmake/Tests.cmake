# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
#
# The port's test programs, registered one way (docs/CODING_CONVENTIONS.md, section 19). A test of
# subject <subject> is the program <subject>_test and the ctest test <subject>; it is built with
# openrac_warnings like every target of the port and passes when it returns 0 (tests/check.h).
#
#   openrac_add_test(<subject> [SOURCES <file>...] [INCLUDES <dir>...] [DEFINITIONS <def>...]
#                    [LIBS <target>...] [NO_TEST])
#     A test written in C++. It may compile C beside it (tests/guest_c.c).
#
#   openrac_add_c_test(<subject> [SOURCES <file>...] [INCLUDES <dir>...] [DEFINITIONS <def>...]
#                      [LIBS <target>...] [NO_STRICT_ALIASING] [WRAPV] [NO_FP_CONTRACT] [MATH]
#                      [DISCARD_UNUSED] [NO_TEST])
#     A test written in C, most often of the game-side C (the hand-written C, the shared host C),
#     which it compiles with the options that C is built with:
#       NO_STRICT_ALIASING  -fno-strict-aliasing: the game's C reads one memory as several types.
#       WRAPV               -fwrapv: signed arithmetic wraps, as the console's does.
#       NO_FP_CONTRACT      -ffp-contract=off: no fused multiply-add, which rounds otherwise than
#                           the console's multiply then add. openrac_warnings sets it too, but not
#                           under clang-cl.
#       MATH                links the C math library (libm), where there is one (UNIX).
#       DISCARD_UNUSED      links only the parts the test uses, so other entry points in the
#                           same source can call the rest of the game.
#
#   openrac_add_test_run(<test> <subject> [<arg>...])
#     One more ctest test <test> that runs the program <subject>_test with the arguments given:
#     the same program on another renderer, or in another mode.
#
# NO_TEST builds the program without the ctest test <subject>, for a program whose every test is
# named otherwise (hero_shadow_cpu, hero_shadow_vulkan) and comes from openrac_add_test_run.
#
# SOURCES defaults to tests/<subject>_test.cpp (openrac_add_test) or tests/<subject>_test.c
# (openrac_add_c_test); relative paths are from the directory that calls. INCLUDES, DEFINITIONS and
# LIBS are the target's PRIVATE include directories, compile definitions and link libraries. The
# target stays open to more: a test that needs a property or a dependency of its own sets it on
# <subject>_test or <subject> after the call (SKIP_RETURN_CODE 77 for a test that can be skipped).
#
# Tests whose shape is their own (a MODULE library loaded at run time, a Python test, a CMake
# script, a program that is not a test's) stay written out with add_test where they are. The
# tests of a module directory, one program per tests/<dir>/*.cpp, are cmake/Assets.cmake's
# openrac_add_module_tests.
#
# Included from port/CMakeLists.txt, after cmake/Warnings.cmake.

include_guard(GLOBAL)

function(openrac_link_graph_fixtures)
  add_library(openrac_graph_fixture STATIC tests/graph_fixture.cpp)
  target_link_libraries(openrac_graph_fixture PRIVATE openrac_renderer)
  target_link_libraries(openrac_graph_fixture PRIVATE openrac_renderer_vulkan)
  openrac_warnings(openrac_graph_fixture)
  foreach(subject IN LISTS ARGN)
    if(TARGET ${subject}_test)
      target_link_libraries(${subject}_test PRIVATE openrac_graph_fixture)
    endif()
  endforeach()
endfunction()

# The work both helpers share: `lang_options` are openrac_add_c_test's game C options, `math` its
# MATH, `no_test` their NO_TEST.
function(_openrac_add_test_program subject default_source sources includes definitions libs
         lang_options math no_test)
  set(target "${subject}_test")
  if(NOT sources)
    set(sources "${default_source}")
  endif()
  add_executable(${target} ${sources})
  if(includes)
    target_include_directories(${target} PRIVATE ${includes})
  endif()
  if(definitions)
    target_compile_definitions(${target} PRIVATE ${definitions})
  endif()
  if(lang_options)
    target_compile_options(${target} PRIVATE ${lang_options})
  endif()
  if(libs)
    target_link_libraries(${target} PRIVATE ${libs})
  endif()
  # A test of the renderer may put the Vulkan backend into a state with OpenGL's calls.
  if("openrac_platform" IN_LIST libs OR "openrac_renderer_vulkan" IN_LIST libs)
    target_link_libraries(${target} PRIVATE openrac_gl_calls)
  endif()
  if(math AND UNIX)
    target_link_libraries(${target} PRIVATE m)
  endif()
  openrac_warnings(${target})
  if(NOT no_test)
    add_test(NAME ${subject} COMMAND ${target})
  endif()
endfunction()

# A test written in C++: the program <subject>_test, the ctest test <subject>.
function(openrac_add_test subject)
  cmake_parse_arguments(PARSE_ARGV 1 arg "NO_TEST" "" "SOURCES;INCLUDES;DEFINITIONS;LIBS")
  if(arg_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "openrac_add_test(${subject}): unknown arguments ${arg_UNPARSED_ARGUMENTS}")
  endif()
  _openrac_add_test_program(${subject} "tests/${subject}_test.cpp" "${arg_SOURCES}"
                            "${arg_INCLUDES}" "${arg_DEFINITIONS}" "${arg_LIBS}" "" OFF
                            ${arg_NO_TEST})
endfunction()

# A test written in C, with the game C's options it names: the program <subject>_test, the ctest
# test <subject>.
function(openrac_add_c_test subject)
  cmake_parse_arguments(PARSE_ARGV 1 arg
    "NO_STRICT_ALIASING;WRAPV;NO_FP_CONTRACT;MATH;DISCARD_UNUSED;NO_TEST" ""
    "SOURCES;INCLUDES;DEFINITIONS;LIBS")
  if(arg_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR
            "openrac_add_c_test(${subject}): unknown arguments ${arg_UNPARSED_ARGUMENTS}")
  endif()
  # In this fixed order, whatever order the call names them in, so equal tests compile alike.
  set(options "")
  if(arg_NO_STRICT_ALIASING)
    list(APPEND options -fno-strict-aliasing)
  endif()
  if(arg_WRAPV)
    list(APPEND options -fwrapv)
  endif()
  if(arg_NO_FP_CONTRACT)
    list(APPEND options -ffp-contract=off)
  endif()
  _openrac_add_test_program(${subject} "tests/${subject}_test.c" "${arg_SOURCES}"
                            "${arg_INCLUDES}" "${arg_DEFINITIONS}" "${arg_LIBS}" "${options}"
                            ${arg_MATH} ${arg_NO_TEST})
  if(arg_DISCARD_UNUSED)
    if(MSVC)
      target_compile_options(${subject}_test PRIVATE /Gy /Gw)
      target_link_options(${subject}_test PRIVATE /OPT:REF)
    elseif(WIN32 AND CMAKE_C_COMPILER_ID STREQUAL "Clang" AND CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
      # COFF resolves references even in unused functions before /OPT:REF.
      # Let Clang import only the code reached by this test. References from
      # live code still have to resolve at the normal link step.
      set(parts ${subject}_test_parts)
      list(POP_FRONT arg_SOURCES driver)
      set_property(TARGET ${subject}_test PROPERTY SOURCES "${driver}")
      add_library(${parts} OBJECT ${arg_SOURCES})
      target_include_directories(${parts} PRIVATE ${arg_INCLUDES})
      target_compile_definitions(${parts} PRIVATE ${arg_DEFINITIONS})
      target_compile_options(${parts} PRIVATE ${options} -emit-llvm)
      target_link_libraries(${parts} PRIVATE ${arg_LIBS})
      openrac_warnings(${parts})

      set(empty "${CMAKE_CURRENT_BINARY_DIR}/${parts}.c")
      set(module "${CMAKE_CURRENT_BINARY_DIR}/${parts}.bc")
      file(CONFIGURE OUTPUT "${empty}" CONTENT "/* Link the test's C modules. */\n")
      set(link_arg "-Xclang;-mlink-bitcode-file;-Xclang")
      add_custom_command(OUTPUT "${module}"
        COMMAND "${CMAKE_C_COMPILER}" -emit-llvm -c "${empty}" -o "${module}"
                "${link_arg};$<JOIN:$<TARGET_OBJECTS:${parts}>,;${link_arg};>"
        DEPENDS ${parts} $<TARGET_OBJECTS:${parts}> "${empty}"
        COMMAND_EXPAND_LISTS VERBATIM)
      set_source_files_properties("${driver}" PROPERTIES OBJECT_DEPENDS "${module}")
      target_sources(${subject}_test PRIVATE "${module}")
      target_compile_options(${subject}_test PRIVATE "SHELL:-Xclang -mlink-builtin-bitcode -Xclang \"${module}\"")
    elseif(APPLE)
      target_link_options(${subject}_test PRIVATE -Wl,-dead_strip)
    else()
      target_compile_options(${subject}_test PRIVATE -ffunction-sections -fdata-sections)
      target_link_options(${subject}_test PRIVATE -Wl,--gc-sections)
    endif()
  endif()
endfunction()

# One more run of the program <subject>_test, as the ctest test <test>, with the arguments given.
function(openrac_add_test_run test subject)
  add_test(NAME ${test} COMMAND ${subject}_test ${ARGN})
endfunction()

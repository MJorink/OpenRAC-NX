# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
#
# Builds the port for arm64 Linux on x86_64 Ubuntu, as CI's launcher does
# (.crow/dev-build-linux-arm64.yaml; tools/build_port.py --arm64). The C library and the window,
# input and sound headers are Ubuntu's arm64 packages (dpkg --add-architecture arm64) and its
# gcc-aarch64-linux-gnu; .crow/scripts/lib.sh, arm64_system, installs them.
#
# OPENRAC_ARM64_LIBCXX (environment) names the folder of a static libc++ for arm64, built into the
# programs; without it they use GCC's C++ library.

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

set(triple aarch64-linux-gnu)
file(GLOB arm64_gcc "/usr/lib/gcc-cross/${triple}/*/crtbegin.o")
if(NOT arm64_gcc)
  message(FATAL_ERROR "no arm64 compiler files in /usr/lib/gcc-cross/${triple}: install gcc-aarch64-linux-gnu")
endif()
list(GET arm64_gcc -1 arm64_gcc)
get_filename_component(arm64_gcc "${arm64_gcc}" DIRECTORY)

set(CMAKE_C_COMPILER clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_C_COMPILER_TARGET ${triple})
set(CMAKE_CXX_COMPILER_TARGET ${triple})

# The host's flags (pixi's x86_64 headers and libraries) are not this target's. For this configure
# only: the shader compiler, a program of the host, is built later with them.
foreach(flags CFLAGS CXXFLAGS LDFLAGS)
  set(ENV{${flags}} "")
endforeach()

# pixi's Clang has a configuration file that names its own x86_64 system folder.
set(arm64_flags "--no-default-config --sysroot=/ --gcc-install-dir=${arm64_gcc}")
set(CMAKE_C_FLAGS_INIT "${arm64_flags}")
set(CMAKE_CXX_FLAGS_INIT "${arm64_flags}")
set(arm64_link "-fuse-ld=lld")
if(DEFINED ENV{OPENRAC_ARM64_LIBCXX})
  set(OPENRAC_ARM64_LIBCXX "$ENV{OPENRAC_ARM64_LIBCXX}" CACHE PATH "a static libc++ for arm64")
endif()
if(OPENRAC_ARM64_LIBCXX)
  string(APPEND CMAKE_CXX_FLAGS_INIT " -nostdinc++ -isystem ${OPENRAC_ARM64_LIBCXX}/include/c++/v1")
  string(APPEND arm64_link " -L${OPENRAC_ARM64_LIBCXX}/lib -stdlib=libc++ -static-libstdc++ -static-libgcc -l:libc++abi.a")
endif()
set(CMAKE_EXE_LINKER_FLAGS_INIT "${arm64_link}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${arm64_link}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${arm64_link}")

# Headers, libraries and pkg-config files of the system, not of pixi's environment.
set(CMAKE_LIBRARY_ARCHITECTURE ${triple})
set(CMAKE_IGNORE_PREFIX_PATH "$ENV{CONDA_PREFIX}")
# pixi's pkg-config also reads pixi's own files, and moves Ubuntu's prefix to /usr/lib.
set(PKG_CONFIG_EXECUTABLE /usr/bin/pkg-config CACHE FILEPATH "Ubuntu's pkg-config")
set(ENV{PKG_CONFIG_LIBDIR} "/usr/lib/${triple}/pkgconfig:/usr/share/pkgconfig")
set(ENV{PKG_CONFIG_PATH} "")

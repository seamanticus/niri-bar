cmake_minimum_required(VERSION 3.30)
project(niri-bar VERSION 0.0.0 LANGUAGES CXX)

if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_VERSION VERSION_LESS 16)
  message(FATAL_ERROR "niri-bar needs GCC 16 or newer (C++26 reflection and contracts)")
endif()

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Off: only the bar is built and installed. On: also the compile-time test suite and the tools.
option(NIRI_BAR_DEVELOPER "Build the test suite and the developer tools" OFF)

# Every target links only libc and libstdc++; nothing here may add a find_package.
add_compile_options(
  -freflection
  -fcontracts
  -fno-exceptions
  -Wall -Wextra -Wpedantic -Wconversion -Wshadow
  -ffunction-sections -fdata-sections
)
add_link_options(-Wl,--gc-sections -Wl,--as-needed)

# The bar itself.
add_executable(niri-bar src/main.cpp)
target_include_directories(niri-bar PRIVATE src)
# Size by default; -DNIRI_BAR_OPT=-O2 to compare runtime cost.
set(NIRI_BAR_OPT -Os CACHE STRING "Optimisation flag for the niri-bar target")
target_compile_options(niri-bar PRIVATE ${NIRI_BAR_OPT})
set_property(TARGET niri-bar PROPERTY INTERPROCEDURAL_OPTIMIZATION ON)
install(TARGETS niri-bar)

if(NIRI_BAR_DEVELOPER)
  # Compiling each object is its test: every check is a static_assert.
  foreach(t text pulse wl paint config style modules niri power system network calendar markup examples)
    add_library(${t}_test OBJECT tests/${t}_test.cpp)
    target_include_directories(${t}_test PRIVATE src tests)
  endforeach()

  # niri-bar-check CONFIG STYLE: reports what niri-bar would, without starting a bar.
  add_executable(niri-bar-check tools/check.cpp)
  # niri-bar-render FONT PX TEXT > out.pgm: rasterises one line of text.
  add_executable(niri-bar-render tools/render.cpp)
  # niri-bar-pulse: prints the default devices on every change.
  add_executable(niri-bar-pulse tools/pulse_probe.cpp)
  # niri-bar-wl FONT TEXT: a test bar on every output.
  add_executable(niri-bar-wl tools/wl_demo.cpp)
  foreach(tool niri-bar-check niri-bar-render niri-bar-pulse niri-bar-wl)
    target_include_directories(${tool} PRIVATE src)
  endforeach()
  install(TARGETS niri-bar-check OPTIONAL)
endif()

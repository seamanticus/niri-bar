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

# Every target links only libc and libstdc++; nothing here may add a find_package.
add_compile_options(
  -freflection
  -fcontracts
  -fno-exceptions
  -Wall -Wextra -Wpedantic -Wconversion -Wshadow
  -ffunction-sections -fdata-sections
)
add_link_options(-Wl,--gc-sections -Wl,--as-needed)

# Compiling this object is the test: every check is a static_assert.
add_library(text_test OBJECT tests/text_test.cpp)
target_include_directories(text_test PRIVATE src tests)

add_executable(niri-bar-render tools/render.cpp)
target_include_directories(niri-bar-render PRIVATE src)

add_library(pulse_test OBJECT tests/pulse_test.cpp)
target_include_directories(pulse_test PRIVATE src tests)

add_executable(niri-bar-pulse tools/pulse_probe.cpp)
target_include_directories(niri-bar-pulse PRIVATE src)

add_library(wl_test OBJECT tests/wl_test.cpp)
target_include_directories(wl_test PRIVATE src tests)

add_library(paint_test OBJECT tests/paint_test.cpp)
target_include_directories(paint_test PRIVATE src tests)

add_library(config_test OBJECT tests/config_test.cpp)
target_include_directories(config_test PRIVATE src tests)

add_library(style_test OBJECT tests/style_test.cpp)
target_include_directories(style_test PRIVATE src tests)

add_library(modules_test OBJECT tests/modules_test.cpp)
target_include_directories(modules_test PRIVATE src tests)

add_library(niri_test OBJECT tests/niri_test.cpp)
target_include_directories(niri_test PRIVATE src tests)

add_library(power_test OBJECT tests/power_test.cpp)
target_include_directories(power_test PRIVATE src tests)

add_library(system_test OBJECT tests/system_test.cpp)
target_include_directories(system_test PRIVATE src tests)

add_library(network_test OBJECT tests/network_test.cpp)
target_include_directories(network_test PRIVATE src tests)

add_library(calendar_test OBJECT tests/calendar_test.cpp)
target_include_directories(calendar_test PRIVATE src tests)

add_library(markup_test OBJECT tests/markup_test.cpp)
target_include_directories(markup_test PRIVATE src tests)

# Every config and stylesheet in examples/ loads without errors or warnings.
add_library(examples_test OBJECT tests/examples_test.cpp)
target_include_directories(examples_test PRIVATE src tests)

# niri-bar-check CONFIG STYLE: reports what niri-bar would, without starting a bar.
add_executable(niri-bar-check tools/check.cpp)
target_include_directories(niri-bar-check PRIVATE src)

add_executable(niri-bar-wl tools/wl_demo.cpp)
target_include_directories(niri-bar-wl PRIVATE src)

# The bar itself.
add_executable(niri-bar src/main.cpp)
target_include_directories(niri-bar PRIVATE src)
# Size by default; -DNIRI_BAR_OPT=-O2 to compare runtime cost.
set(NIRI_BAR_OPT -Os CACHE STRING "Optimisation flag for the niri-bar target")
target_compile_options(niri-bar PRIVATE ${NIRI_BAR_OPT})
set_property(TARGET niri-bar PROPERTY INTERPROCEDURAL_OPTIMIZATION ON)
install(TARGETS niri-bar)

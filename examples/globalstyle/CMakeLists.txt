# =====================================================================
#  Zekit global widget style - example program
# =====================================================================
#  Demonstrates Kit::style<Kit::Button>.Set(...) (global, per widget TYPE) and
#  Widget::SetUseGlobalStyle(false) (per instance opt-out).
#
#  Build (no need to build the library first, this file pulls ../.. in):
#      cmake -S examples/globalstyle -B build/globalstyle
#      cmake --build build/globalstyle -j
#      Windows: build/globalstyle/bin/ZekitGlobalStyle.exe
#      Linux  : build/globalstyle/bin/ZekitGlobalStyle
# =====================================================================
cmake_minimum_required(VERSION 3.22)
project(ZekitGlobalStyle LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Configured from the repository root: the zekit target already exists.
# Configured on its own: pull the library sources in.
if(NOT TARGET zekit)
    set(ZEKIT_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../.."
                     "${CMAKE_BINARY_DIR}/zekit")
endif()

if(MSVC AND ZEKIT_STATIC_CRT)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_executable(ZekitGlobalStyle main.cpp)
target_link_libraries(ZekitGlobalStyle PRIVATE zekit)

set_target_properties(ZekitGlobalStyle PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
foreach(_cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set_target_properties(ZekitGlobalStyle PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${_cfg} "${CMAKE_BINARY_DIR}/bin")
endforeach()

if(MSVC)
    target_compile_options(ZekitGlobalStyle PRIVATE /utf-8)
else()
    target_compile_options(ZekitGlobalStyle PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

message(STATUS "ZekitGlobalStyle -> ${CMAKE_BINARY_DIR}/bin/ZekitGlobalStyle${CMAKE_EXECUTABLE_SUFFIX}")

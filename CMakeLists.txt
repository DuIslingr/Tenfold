# SPDX-License-Identifier: GPL-3.0-or-later
# Xenoblade Chronicles 3 on Meridian. scripts/link.sh runs this after the game's own code was translated and compiled (build/lib).
cmake_minimum_required(VERSION 3.25)
project(xc3_port C CXX)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
set(MERIDIAN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/meridian" CACHE PATH "The Meridian repository")
set(GAME_LIBRARIES "${CMAKE_CURRENT_SOURCE_DIR}/build/lib" CACHE PATH "The folder of nxmod_*.a that scripts/compile.sh made")
set(GAME_EXEFS "${CMAKE_CURRENT_SOURCE_DIR}/dump/exefs" CACHE PATH "Where the program looks for the game's modules without --exefs")
add_subdirectory("${MERIDIAN_DIR}" meridian)
nxrt_add_game(xc3_boot NO_MAIN LIBRARIES "${GAME_LIBRARIES}"
  SOURCES src/xc3_boot.cpp src/xc3ns2/xc3ns2_game.cpp src/x2_opus301.cpp src/x2_audio301.cpp src/xc3_fixes.cpp)
target_include_directories(xc3_boot PRIVATE src)
target_compile_definitions(xc3_boot PRIVATE XC3_DEFAULT_EXEFS="${GAME_EXEFS}" UNICODE _UNICODE)
target_compile_options(xc3_boot PRIVATE -w)
target_link_libraries(xc3_boot PRIVATE nxrt_monolith)

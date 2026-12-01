# SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
# SPDX-License-Identifier: GPL-3.0-only

# A TA: Kingdoms screen, drawn from its layout and its pictures.
add_library(oa-present-kingdoms-screen src/kingdoms_screen.cpp)
add_library(oa::present::kingdoms_screen ALIAS oa-present-kingdoms-screen)
target_include_directories(oa-present-kingdoms-screen PUBLIC include)
target_link_libraries(oa-present-kingdoms-screen PUBLIC oa-base-bytes oa-formats-kingdoms-gui
  PRIVATE oa-options)
target_compile_features(oa-present-kingdoms-screen PUBLIC cxx_std_20)

if(BUILD_TESTING)
  add_executable(oa-kingdoms-screen-test tests/kingdoms_screen_test.cpp)
  target_link_libraries(oa-kingdoms-screen-test PRIVATE oa-present-kingdoms-screen oa-options)
  add_test(NAME kingdoms-screen COMMAND oa-kingdoms-screen-test)
endif()

# Draws a layout out of the game's archives to a PNG.
add_executable(oa-render-kingdoms-screen EXCLUDE_FROM_ALL tools/render.cpp)
target_link_libraries(oa-render-kingdoms-screen PRIVATE oa-present-kingdoms-screen oa-formats-hpi
  oa-formats-gaf oa-formats-png oa-formats-tdf oa-present oa-options)

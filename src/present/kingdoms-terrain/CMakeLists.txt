# SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
# SPDX-License-Identifier: GPL-3.0-only

# The terrain of a TA: Kingdoms map, put together from its pictures.
add_library(oa-present-kingdoms-terrain src/kingdoms_terrain.cpp)
add_library(oa::present::kingdoms_terrain ALIAS oa-present-kingdoms-terrain)
target_include_directories(oa-present-kingdoms-terrain PUBLIC include)
target_link_libraries(oa-present-kingdoms-terrain PUBLIC oa-base-bytes oa-formats-tnt oa-formats-jpeg
  PRIVATE oa-options)
target_compile_features(oa-present-kingdoms-terrain PUBLIC cxx_std_20)

if(BUILD_TESTING)
  add_executable(oa-kingdoms-terrain-test tests/kingdoms_terrain_test.cpp)
  target_link_libraries(oa-kingdoms-terrain-test PRIVATE oa-present-kingdoms-terrain oa-options)
  add_test(NAME kingdoms-terrain COMMAND oa-kingdoms-terrain-test)
endif()

# Draws a map out of the game's archives to a PNG.
add_executable(oa-render-kingdoms-terrain EXCLUDE_FROM_ALL tools/render.cpp)
target_link_libraries(oa-render-kingdoms-terrain PRIVATE oa-present-kingdoms-terrain oa-formats-hpi
  oa-formats-png oa-formats-tdf oa-present oa-options)

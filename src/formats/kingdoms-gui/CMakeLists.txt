# SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
# SPDX-License-Identifier: GPL-3.0-only

# The screen layout files of TA: Kingdoms: a tree of widgets written as
# whitespace-separated numbers and counted strings.
add_library(oa-formats-kingdoms-gui src/kingdoms_gui.cpp)
add_library(oa::formats::kingdoms_gui ALIAS oa-formats-kingdoms-gui)
target_include_directories(oa-formats-kingdoms-gui PUBLIC include)
target_link_libraries(oa-formats-kingdoms-gui PUBLIC oa-base-bytes PRIVATE oa-options)
target_compile_features(oa-formats-kingdoms-gui PUBLIC cxx_std_20)

if(BUILD_TESTING)
  add_executable(oa-kingdoms-gui-format-test tests/kingdoms_gui_test.cpp)
  target_link_libraries(oa-kingdoms-gui-format-test PRIVATE oa-formats-kingdoms-gui oa-options)
  add_test(NAME kingdoms-gui-format COMMAND oa-kingdoms-gui-format-test)

  # Prints each file's widgets by type, or one file as an indented tree.
  add_executable(oa-kingdoms-gui-inspect EXCLUDE_FROM_ALL tools/inspect.cpp)
  target_link_libraries(oa-kingdoms-gui-inspect PRIVATE oa-formats-kingdoms-gui oa-options)
endif()

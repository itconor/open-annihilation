# SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
# SPDX-License-Identifier: GPL-3.0-only

# Baseline JPEG pictures, read to RGB: the terrain of TA: Kingdoms.
add_library(oa-formats-jpeg src/jpeg.cpp)
add_library(oa::formats::jpeg ALIAS oa-formats-jpeg)
target_include_directories(oa-formats-jpeg PUBLIC include)
target_link_libraries(oa-formats-jpeg PUBLIC oa-base-bytes PRIVATE oa-options)
target_compile_features(oa-formats-jpeg PUBLIC cxx_std_20)

if(BUILD_TESTING)
  add_executable(oa-jpeg-format-test tests/jpeg_test.cpp)
  target_link_libraries(oa-jpeg-format-test PRIVATE oa-formats-jpeg oa-options)
  add_test(NAME jpeg-format COMMAND oa-jpeg-format-test)

  # Prints each picture's size and a hash of its pixels, or writes one as PNG.
  add_executable(oa-jpeg-inspect EXCLUDE_FROM_ALL tools/inspect.cpp)
  target_link_libraries(oa-jpeg-inspect PRIVATE oa-formats-jpeg oa-formats-png oa-options)
endif()

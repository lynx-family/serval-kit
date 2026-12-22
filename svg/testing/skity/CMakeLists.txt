# Copyright 2026 The Lynx Authors. All rights reserved.
# Licensed under the Apache License Version 2.0 that can be found in the
# LICENSE file in the root directory of this source tree.

cmake_minimum_required(VERSION 3.15)
project(ServalSkityTests LANGUAGES C CXX OBJCXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_OBJCXX_STANDARD 17)
get_filename_component(SERVAL_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(SKITY_SOURCE_DIR "" CACHE PATH "Skity source checkout containing include/skity")
set(SKITY_BUILD_DIR "" CACHE PATH "Configured Skity build containing libskity")
if(NOT EXISTS "${SKITY_SOURCE_DIR}/include/skity/skity.hpp")
  message(FATAL_ERROR "Set SKITY_SOURCE_DIR to the Skity source directory")
endif()
find_library(SKITY_LIBRARY NAMES skity PATHS "${SKITY_BUILD_DIR}" "${SKITY_BUILD_DIR}/lib" NO_DEFAULT_PATH)
if(NOT SKITY_LIBRARY)
  message(FATAL_ERROR "Build Skity first and set SKITY_BUILD_DIR")
endif()

file(GLOB SERVAL_SOURCES CONFIGURE_DEPENDS
  "${SERVAL_ROOT}/svg/src/parser/*.cc"
  "${SERVAL_ROOT}/svg/src/parser/*.c"
  "${SERVAL_ROOT}/svg/src/element/*.cc"
  "${SERVAL_ROOT}/svg/src/element/*.c"
  "${SERVAL_ROOT}/svg/src/utils/*.cc"
  "${SERVAL_ROOT}/svg/src/utils/*.c")
add_library(serval_skity_test_backend STATIC ${SERVAL_SOURCES}
  "${SERVAL_ROOT}/svg/platform/skity/SrSkityCanvas.cc"
  "${SERVAL_ROOT}/svg/platform/skity/SrSkityParagraph.cc")
target_include_directories(serval_skity_test_backend PUBLIC
  "${SERVAL_ROOT}/svg/include" "${SKITY_SOURCE_DIR}/include" "${SKITY_BUILD_DIR}/include")
target_compile_definitions(serval_skity_test_backend PUBLIC SR_SVG_MIN_LOG_LEVEL=3)
target_link_libraries(serval_skity_test_backend PUBLIC "${SKITY_LIBRARY}"
  "-framework CoreGraphics" "-framework CoreText")

add_executable(pattern_percent_runner pattern_percent_runner.mm)
target_compile_options(pattern_percent_runner PRIVATE "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
target_link_libraries(pattern_percent_runner PRIVATE serval_skity_test_backend
  "-framework Foundation" "-framework ImageIO")

add_executable(text_runner text_runner.mm)
target_compile_options(text_runner PRIVATE -fobjc-arc)
target_link_libraries(text_runner PRIVATE serval_skity_test_backend "-framework Foundation")
enable_testing()
add_test(NAME SkityPathGeometry COMMAND pattern_percent_runner
  "${CMAKE_CURRENT_SOURCE_DIR}/path_geometry.json"
  "${SERVAL_ROOT}/svg/test_cases" "${CMAKE_CURRENT_BINARY_DIR}/path_geometry")
add_test(NAME SkityTextSoftware COMMAND text_runner)

add_executable(gradient_update_runner gradient_update_runner.mm)
target_link_libraries(gradient_update_runner PRIVATE serval_skity_test_backend "-framework Foundation")
add_test(NAME SkityGradientUpdates COMMAND gradient_update_runner)

add_executable(viewport_update_runner viewport_update_runner.mm)
target_link_libraries(viewport_update_runner PRIVATE serval_skity_test_backend "-framework Foundation")
add_test(NAME SkityViewportUpdates COMMAND viewport_update_runner)

if(EXISTS "${SKITY_BUILD_DIR}/CMakeCache.txt")
  load_cache("${SKITY_BUILD_DIR}" READ_WITH_PREFIX DEPENDENCY_ SKITY_MTL_BACKEND)
endif()
if(DEPENDENCY_SKITY_MTL_BACKEND)
  target_compile_definitions(text_runner PRIVATE SR_SKITY_TEST_METAL)
  target_link_libraries(text_runner PRIVATE "-framework Metal" "-framework QuartzCore")
  add_test(NAME SkityTextMetal COMMAND text_runner --metal)
  set_tests_properties(SkityTextMetal PROPERTIES SKIP_RETURN_CODE 77)
endif()

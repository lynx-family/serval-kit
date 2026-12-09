# third_party/discount/CMakeLists.txt

cmake_minimum_required(VERSION 3.10)
project(discount_project)

set(DISCOUNT_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/discount_lite/discount_cstring.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/discount_lite/discount_cstring_private.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/discount_lite/discount_markdown.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/discount_lite/discount_markdown.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/discount_lite/discount_resource.cc"
)

add_library(discount STATIC ${DISCOUNT_SOURCES})

target_compile_features(discount PUBLIC cxx_std_17)
target_compile_options(discount PRIVATE -Wall -Werror -fvisibility=hidden)

target_include_directories(discount PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)

project(markdown_source)


set(MARKDOWN_DIR ${CMAKE_CURRENT_SOURCE_DIR}/markdown)
set(INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../include)

# Android uses CMake 3.10. Its source glob is refreshed at configure time.
if(NOT CMAKE_VERSION VERSION_LESS 3.12)
    set(markdown_glob_options CONFIGURE_DEPENDS)
endif()

file(GLOB MARKDOWN_SOURCES ${markdown_glob_options}
        ${MARKDOWN_DIR}/*.cc
        ${MARKDOWN_DIR}/draw/*.cc
        ${MARKDOWN_DIR}/element/*.cc
        ${MARKDOWN_DIR}/layout/*.cc
        ${MARKDOWN_DIR}/parser/*.cc
        ${MARKDOWN_DIR}/parser/embed/*.cc
        ${MARKDOWN_DIR}/style/*.cc
        ${MARKDOWN_DIR}/utils/*.cc
        ${MARKDOWN_DIR}/view/*.cc
)

add_library(markdown STATIC ${MARKDOWN_SOURCES})

target_include_directories(markdown PUBLIC
        ${MARKDOWN_DIR}
        ${INCLUDE_DIR}
)

target_compile_options(markdown PRIVATE
        $<$<COMPILE_LANGUAGE:CXX>:-Wall -Werror -fno-exceptions -fno-rtti -fvisibility=hidden -ffunction-sections -fdata-sections>
)

target_link_libraries(markdown PUBLIC discount)

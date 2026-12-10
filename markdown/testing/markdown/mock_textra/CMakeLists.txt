# The test font and canvas cross the same public C API as production hosts.
# Build the engine with callback fonts and HarfBuzz; no platform SDK is needed.
project(markdown_test_textra)

set(TEXTRA_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/lynx-textra)
find_package(PkgConfig REQUIRED)
pkg_check_modules(HARFBUZZ REQUIRED IMPORTED_TARGET harfbuzz)

file(GLOB TEXTRA_SOURCE CONFIGURE_DEPENDS
        ${TEXTRA_ROOT}/src/textlayout/*.cc
        ${TEXTRA_ROOT}/src/textlayout/style/*.cc
        ${TEXTRA_ROOT}/src/textlayout/run/*.cc
        ${TEXTRA_ROOT}/src/textlayout/internal/*.cc
        ${TEXTRA_ROOT}/src/textlayout/utils/*.cc
        ${TEXTRA_ROOT}/src/textlayout/icu_substitute/bidi/*.cc
        ${TEXTRA_ROOT}/src/textlayout/icu_substitute/bidi/algorithm/*.cc
        ${TEXTRA_ROOT}/src/textlayout/icu_substitute/bidi/algorithm/*.cpp
        ${TEXTRA_ROOT}/src/capi/*.cc
        ${TEXTRA_ROOT}/src/capi/*.c
        ${TEXTRA_ROOT}/src/ports/shaper/skshaper/*.cc
)
list(FILTER TEXTRA_SOURCE EXCLUDE REGEX "/utils/icu_wrapper.*")
list(FILTER TEXTRA_SOURCE EXCLUDE REGEX "/(harfbuzz_lib_runtime|sk_shaper_platform)\\.cc$")
list(APPEND TEXTRA_SOURCE ${TEXTRA_ROOT}/src/ports/platform_helper.c)

add_library(markdown_test_textra STATIC ${TEXTRA_SOURCE})
target_include_directories(markdown_test_textra PRIVATE
        ${TEXTRA_ROOT}
        ${TEXTRA_ROOT}/src/textlayout
        ${TEXTRA_ROOT}/src/ports
)
target_include_directories(markdown_test_textra PUBLIC ${TEXTRA_ROOT}/public)
target_compile_definitions(markdown_test_textra PRIVATE
        ENABLE_SKSHAPER SK_SHAPER_HARFBUZZ_AVAILABLE HAVE_PTHREADS)
target_link_libraries(markdown_test_textra PRIVATE PkgConfig::HARFBUZZ)

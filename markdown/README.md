# ServalKit

To run Markdown C++ tests, install CMake, pkg-config, and HarfBuzz development
files (`brew install cmake pkgconf harfbuzz` on macOS, or
`apt install cmake pkg-config libharfbuzz-dev` on Debian/Ubuntu). Then run
`markdown/tools/run_unittests.sh` from the repository root after syncing the
`testing` dependencies. Tests use callback fonts with an owned, generated font
fixture and exercise the public TTText C API.

## Global coding conventions

Validate all external inputs at the component boundary. Treat data created or already validated within the component as trusted. Avoid defensive checks on internal calls unless they are necessary to enforce an invariant that the boundary cannot guarantee.

For the Markdown component, only the `view` and `utils` layers expose external interfaces. All other layers, including `layout`, are internal even when their C++ methods are declared `public` or their classes use `L_EXPORT`.

## Markdown

### env prepare

run `source tools/envsetup.sh` script to initialize env.
run `./hab sync .` to download deps. for c++ unittests, add extra `--target testing` param.
these two step must be ran before build or unittests.

### build platform demo

run `markdown/tools/${PLATFORM}_build.sh` script to build android/ios/harmony platform examples.

### format and checks

run `markdown/tools/check.sh` to check whether the latest commit changes follow the required rules.
run `markdown/tools/format.sh` to format code for markdown changes.

### harmony markdown

Harmony markdown depends on `@lynx/lynxtextra` from OHPM. Keep the dependency as `"@lynx/lynxtextra": "x.x.x"` in `markdown/platform/harmony/serval_markdown/oh-package.json5`.
Do not add `third_party/lynx-textra/platform/harmony/lynxtextra` as a source module in the Harmony example `build-profile.json5`.
In CMake, use `find_package(lynxtextra CONFIG)` and link `lynxtextra::lynxtextra`; do not hardcode paths under `oh_modules/@lynx/lynxtextra/build/.../liblynxtextra.so`.
To package the Harmony markdown HAR, use the Harmony example app project: run `cd markdown/example/harmony && ohpm install && python3 scripts/build.py --modules serval_markdown`. For publish builds, pass `--publish_har --version <version>`.

### c++ unittests

c++ unittests are all in `markdown/testing/markdown/` folder.
run `markdown/tools/run_unittests.sh` script to execute unittests for markdown.

Custom truncation views are stored separately from ordinary inline views. When changing child-view alignment, cover `GetTruncationDelegate()` and `GetTruncationOrigin()` as well as `GetInlineViews()`. The `MarkdownViewMeasurerTest.AlignCustomTruncationViewAtLastLineEnd` regression checks the truncated last-line position.

### props

props defined in `markdown/tools/markdown_props.json`.
new prop should *append* to the props array, do not insert it in the middle of the array.
after modify the props array, run `markdown/tools/props_generator.py` script to update the props enums.

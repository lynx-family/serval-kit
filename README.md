# Serval Kit

Serval Kit aims to build a cross‑platform, general‑purpose UI component library for multi‑device scenarios. By providing unified rendering and interaction capabilities, it enables consistent experiences and efficient delivery across platforms. At this stage, the project includes SVG, Markdown, and native Sheet presentation, delivering reliable solutions for vector graphics and rich‑text rendering in mobile and cross‑platform applications, laying a foundation for future component expansion and ecosystem growth.

## Project Structure
- sheet: Shared native Sheet presentation, interaction, and Lynx content hosting
  - API, integration, and tests: [Native Sheet](sheet/README.md)
- markdown: Core Markdown renderer and platform adaptation
  - Headers and core implementation: [include](https://github.com/lynx-family/serval-kit/tree/main/markdown/include) and [src](https://github.com/lynx-family/serval-kit/tree/main/markdown/src)
  - Platform bindings: Android, iOS, HarmonyOS: [platform](https://github.com/lynx-family/serval-kit/tree/main/markdown/platform)
  - Example projects and templates: [example](https://github.com/lynx-family/serval-kit/tree/main/markdown/example)
  - Unit and integration tests: [testing](https://github.com/lynx-family/serval-kit/tree/main/markdown/testing)
- svg: Core SVG renderer and platform adaptation
  - Samples and demo projects: [examples](https://github.com/lynx-family/serval-kit/tree/main/svg/examples)
  - Platform projects and packaging: [platform](https://github.com/lynx-family/serval-kit/tree/main/svg/platform)
  - Headers and core implementation: [include](https://github.com/lynx-family/serval-kit/tree/main/svg/include)

## Quick Start
- Android sample (Markdown):

```bash
cd markdown/example/android
./gradlew assembleDebug
```

- Android sample (SVG):

```bash
cd svg/examples/android
./gradlew assembleDebug
```

- iOS samples (Markdown / Swift / Objective‑C):
  - Run `pod install` in the corresponding sample directory, then open the `.xcworkspace` in Xcode to build and run
  - Core podspecs: [ServalMarkdown.podspec](https://github.com/lynx-family/serval-kit/tree/main/ServalMarkdown.podspec) and [ServalSVG.podspec](https://github.com/lynx-family/serval-kit/tree/main/svg/ServalSVG.podspec)

- HarmonyOS samples:
  - Navigate to `markdown/example/harmony` or `svg/examples/harmony`, open and build with DevEco Studio

New iOS releases of `ServalMarkdown` and `ServalSVG` are published to
[Lynx Specs](https://github.com/lynx-family/Specs). Add both sources to your Podfile:

```ruby
source 'https://github.com/lynx-family/Specs.git'
source 'https://cdn.cocoapods.org/'
```

## Build & Integration
- Build the core library with CMake (Markdown as an example):

```bash
cd markdown
cmake -S . -B build
cmake --build build -j
```

## Testing
- Markdown core tests:
  - Test directory: [testing](https://github.com/lynx-family/serval-kit/tree/main/markdown/testing)
  - Build and run tests via CMake

## Markdown Android Release Configuration

Run [markdown android release](.github/workflows/markdown-android-release.yml)
manually with a base version such as `1.2.3` to publish
`org.lynxsdk.lynx:serval_markdown:1.2.3-SNAPSHOT` to the
[Maven Central snapshots repository](https://central.sonatype.com/repository/maven-snapshots/).
Set the GitHub Actions secrets `MAVEN_CENTRAL_TOKEN_USERNAME` and
`MAVEN_CENTRAL_TOKEN_PASSWORD` to the two parts of a Central user token.

Publishing a GitHub Release keeps the tag version, signs the artifacts,
publishes them to Maven Central, and attaches the AAR and ZIP to the release.

## iOS Release Configuration

The iOS release workflows require repository variable `SPECS_REPO_APP_ID` and
repository secret `SPECS_REPO_APP_PRIVATE_KEY`. Install the GitHub App in
`lynx-family` with `contents: write` access to `Specs`. Both workflows use the
shared `publish-pod` action to validate specs, reject conflicting versions, and
push to the Specs repository's `master` branch with up to three attempts.

## Code Style
- Unified Clang‑Format and Clang‑Tidy: [.clang-format](https://github.com/lynx-family/serval-kit/tree/main/.clang-format), [.clang-tidy](https://github.com/lynx-family/serval-kit/tree/main/.clang-tidy)
- GN and CMake build scripts: [CMakeLists.txt](https://github.com/lynx-family/serval-kit/tree/main/CMakeLists.txt), [BUILD.gn](https://github.com/lynx-family/serval-kit/tree/main/svg/BUILD.gn)

## License
- For commercial use, please review the licenses of the dependencies and follow the corresponding requirements

## Contributing
- Contributions and feedback via Pull Requests and Issues are welcome
- Before submitting, please ensure tests pass and follow the project’s code style

# Serval Kit

Serval Kit aims to build a cross‑platform, general‑purpose UI component library for multi‑device scenarios. By providing unified rendering and interaction capabilities, it enables consistent experiences and efficient delivery across platforms. At this stage, the project focuses on SVG and Markdown, delivering reliable solutions for vector graphics and rich‑text rendering in mobile and cross‑platform applications, laying a foundation for future component expansion and ecosystem growth.

## Project Structure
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

## SDK releases

For automatic publishing, create the tag on a commit that contains the current
release workflows, then publish its GitHub Release. A tag push alone with the
current workflows does not publish packages. Older commits still run the
workflows they contain when tagged or released. Each platform uploads its GitHub
Release assets before publishing the same artifacts to its package registry.
A failed upload stops registry publication for that platform.

| GitHub Release channel | Package version | Registries |
| --- | --- | --- |
| Prerelease | Tag + `-SNAPSHOT` | Sonatype Snapshots, Lynx Specs, OHPM |
| Regular release | `a.b.c` | Maven Central, Lynx Specs, OHPM |

For example, publish tag `0.4.0-rc.5` as a GitHub Prerelease to produce
`0.4.0-rc.5-SNAPSHOT` packages. Publish a new `a.b.c` tag for a regular
release. Use `0` or an integer without leading zeros in each numeric segment.

To retry one component and platform, or publish from an older source tag, use
**Run workflow** on `main` after it contains the current workflow. Enter the
existing published GitHub Release tag and select its channel. The workflow
checks out the tag's source commit. Dispatch defaults to `prerelease` and fails
if the selected channel differs from GitHub.

Regular Android retries restore the existing GitHub AAR and signed Maven ZIP.
When only the signed ZIP exists, the workflow recovers the AAR from that ZIP.
An AAR without the original signed ZIP stops the workflow. Restore that ZIP
before retrying. The workflow verifies SHA-256 before publishing to Maven Central.

Android Snapshot publication uses the Central Portal user token stored as
`MAVEN_CENTRAL_TOKEN_USERNAME` and `MAVEN_CENTRAL_TOKEN_PASSWORD`. Enable
Snapshots for the publishing namespace and configure
`https://central.sonatype.com/repository/maven-snapshots/` in consumers that
use a Snapshot dependency.

## iOS Release Configuration

The iOS release workflows require repository variable `SPECS_REPO_APP_ID` and
repository secret `SPECS_REPO_APP_PRIVATE_KEY`. Install the GitHub App in
`lynx-family` with `contents: write` access to `Specs`. Both workflows use
`prepare-pod` to validate the Podspec before upload and `publish-pod` to reject
conflicting versions and push to the Specs repository's `master` branch.

## Code Style
- Unified Clang‑Format and Clang‑Tidy: [.clang-format](https://github.com/lynx-family/serval-kit/tree/main/.clang-format), [.clang-tidy](https://github.com/lynx-family/serval-kit/tree/main/.clang-tidy)
- GN and CMake build scripts: [CMakeLists.txt](https://github.com/lynx-family/serval-kit/tree/main/CMakeLists.txt), [BUILD.gn](https://github.com/lynx-family/serval-kit/tree/main/svg/BUILD.gn)

## License
- For commercial use, please review the licenses of the dependencies and follow the corresponding requirements

## Contributing
- Contributions and feedback via Pull Requests and Issues are welcome
- Before submitting, please ensure tests pass and follow the project’s code style

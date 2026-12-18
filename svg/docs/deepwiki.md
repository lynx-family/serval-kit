# serval-svg Deep Wiki

## Purpose

`serval-svg` is a cross-platform SVG renderer inside the `svg/` subproject of
`serval-kit`. The engine is split into:

- a platform-independent XML + SVG DOM layer
- a platform-independent node/render-state layer
- platform canvas backends for Android, iOS, Harmony, and Skity

This document is the human-readable companion to
`svg/docs/audit-matrix.json`. The audit matrix is optimized for internal
tooling and engineering analysis; this wiki explains the code structure,
platform split, and how the public `svg/docs/support-matrix.json` is derived.

## Repository Map

- `svg/src/parser/`
  XML parsing, DOM building, and SVG node construction.
- `svg/src/element/`
  Node classes, attribute parsing, inheritance, render-state assembly, masks,
  clip paths, gradients, filters, and text nodes.
- `svg/include/`
  Public headers and backend abstraction.
- `svg/platform/android/`
  JNI bridge and Java rendering implementation.
- `svg/platform/iOS/`
  Quartz 2D / TextKit backend.
- `svg/platform/harmony/servalsvg/`
  Harmony drawing backend.
- `svg/platform/skity/`
  Skity backend, including the only current filter-capable canvas.
- `svg/test_cases/`
  Small reference SVG samples.
- `svg/examples/`
  Larger example assets and app integrations.
- `svg/tools/svg_support_audit.py`
  Knowledge-system script for support matrix generation and SVG analysis.

## How Rendering Works

### 1. XML to DOM

`SrDOMParser` and `SrDOM` build a lightweight XML tree from SVG text.

Parsing has explicit resource limits: 16 MiB input, 32 MiB copied DOM storage,
1 MiB per copied string, 65,536 nodes (including text), and 128 tree levels.
An element may have at most 256 attributes. Exceeding a limit or failing an
allocation aborts the build and cleans up the partial tree. XML cleanup does not
allocate. Attribute ownership moves only after container capacity is available.

The shared decimal-number parser rejects malformed, non-finite, and
unrepresentable geometry values. Path commands and transform argument lists
must be complete before their output is committed; invalid path/polygon data
is discarded. Build diagnostic sinks are detached after attribute parsing so
later animation evaluation cannot retain stack pointers from construction.
Portable sanitizer regressions are documented in `svg/testing/README.md`.

Key files:

- `svg/src/parser/SrDOMParser.cc`
- `svg/src/parser/SrDOM.cc`
- `svg/src/parser/SrXMLParser.cc`

The shared parser is implemented in `SrSVGParse.c`: a bounded cursor, typed
outputs, and a nonallocating `{code, offset}` error distinguish invalid data,
range overflow, resource limits, and OOM. The legacy C wrappers retain their
signatures. `SrSVGMemory.c` owns checked growth and allocation, and
`SrSVGArray.h` provides fallible scratch arrays for the XML parser. A path command
is published only after complete validation and both buffer reservations;
whole paths/polygons transfer ownership only after parsing succeeds.

`SrSVGArc.c` is the allocation-free iOS/Harmony arc conversion. It uses fixed
storage, bounded radius correction/subdivision, finite output checks, absolute
radii, and a line fallback for zero radii or unrepresentable geometry. Platform
backends only emit the resulting curves. Arc commands remain in SrPathData until
after SMIL interpolation, preserving command topology and flag compatibility.

No-exception OOM recovery currently applies to this shared parsing layer and
XML DOM with nonallocating callbacks. SVG node construction, diagnostic vectors,
SMIL strings/vectors/streams, and platform caches still use the standard library;
these can terminate on OOM when exceptions are disabled. Build success and
normal rendering equivalence do not prove whole-renderer OOM recovery. See
`svg/testing/README.md` for the allocation-failure tests and fuzz entry point.

### 2. DOM to SVG Nodes

`SrSVGDOM::ElementTag` looks up a tag without allocating a node.
`MakeSvgElement` creates the concrete node. XML construction and direct
updates share the factory, inheritance, attachment and SMIL target binding.

Key file:

- `svg/src/parser/SrSVGDOM.cc`

This file answers the first support question:

- Is a tag recognized at all?

Current recognized tags include:

- `svg`, `g`, `defs`
- `rect`, `circle`, `ellipse`, `line`, `polygon`, `polyline`, `path`
- `use`, `image`
- `text`, `tspan`
- `linearGradient`, `radialGradient`, `stop`, `pattern`
- `clipPath`, `mask`
- `marker`
- `filter`, `feGaussianBlur`, `feOffset`, `feColorMatrix`, `feComposite`,
  `feBlend`, `feFlood`
- `animate`, `animateColor`, `animateTransform`, `animateMotion`, `mpath`, `set`

Tag recognition establishes which nodes can be built. See the support
matrix for the rendering capabilities of individual platforms.

#### Direct element updates

Use `SrSVGDOM::make` to edit a parsed XML document or `SrSVGDOM::MakeEmpty`
to mirror an existing element tree into a new viewport. Apply edits between
frames on the rendering thread. Both paths support the same element types.

1. Use `GetElementById` for named nodes. `FirstChild` and `NextSibling`
   follow document order, including anonymous definitions, text and
   animation tracks that have no entry in the paint list.
2. Create nodes with `CreateElement` or `CreateTextNode`. A successful
   `InsertBefore` transfers ownership. Omit the sibling to append.
   `MoveBefore` reorders or reparents a connected subtree in place.
3. Keep the node pointer as its identity. The optional SVG ID is a
   document-local reference. `SetAttribute(node, "id", "newId")` updates
   the lookup table and resolves animation targets again when needed.
   An edit that introduces a duplicate ID fails and preserves the mapping.
   If the original XML already contains duplicates, lookup uses the last
   declaration in parse order. Renaming or removing it restores the previous
   connected declaration.
   Update any `href` or `url(#oldId)` strings that should follow the rename.
   Use `RemoveAttribute(node, "id")` to clear the ID.
4. Apply individual attributes through `SetAttribute` and `RemoveAttribute`.
   Both reject `style`. When loading XML, the parser applies inline style
   after presentation attributes and stores the resulting animation bases.
   Empty declarations and invalid inline colors leave earlier values intact.
   An explicit `color:inherit` follows the current rendering parent.
   A later edit replaces or removes that property's base value directly.
   Removing the property resumes inheritance or its default value.
   Pass the host's computed CSS color through `SetComputedColor` for
   `currentColor`. A supplied color is final for that node. Passing
   `std::nullopt` clears the host color and restores SVG inheritance.
   Replace an animation node to remove timing attributes.
5. Call `RemoveChild` once per removed node. It returns ownership and
   disconnects the subtree from document references. Descendants remain
   alive until their own removal callbacks, even if the parent is released.

The first edit or child traversal builds an `EditIndex` over the document's
existing node list. Each entry records an inclusive subtree range, depth and
animation track count. An empty viewport starts with only the root. Ordinary
geometry edits update one node. Structural edits update track counts along
the ancestor chain. Each entry has an increasing document order label.
Binary search locates a track range without walking static siblings. Edits
usually relabel only the inserted or moved nodes. When a gap fills up,
nearby nodes share a wider interval. The index counts references to each
explicit animation target ID, including unresolved references. Removing a
single track unbinds it from its target before detaching it from its parent.
Removing the last track on a target also retires the cached target. An ID
change rebinds tracks only when the old or new ID is referenced. Editing an
animation's `href` or `xlink:href` updates the reference counts and moves
just that track between target lists. Its order label determines the insertion
point. An explicit empty reference has no target. Omitting both attributes
selects the parent.

`AnimationCache` keeps non-owning targets and the derived timeline end.
Only bound tracks with valid keys contribute to frame scheduling. Other
tracks remain available as timing references for `begin` and `end`.
An unresolved `mpath` suspends its motion track's frame requests until the
referenced geometry becomes available again. An open-ended `set` changes
once at its begin time. A finite `end` or `max` also limits it when `dur`
is omitted or indefinite. When both repeat limits are specified, the earlier
one wins. A lone `repeatDur` can extend playback beyond one iteration.
The embedding renderer schedules frames and supplies elapsed seconds to
`RenderAtTime`. Path data tracks run before motion tracks that read geometry
through `mpath`. A `to`-only morph can interpolate from the preceding track's
sampled geometry and keeps one cached pair as the base changes.

Targets are sampled parent first and that order is cached across frames.
Tracks for the same property retain document order. Color precedes paints
that use `currentColor`, gradient units precede coordinates, and radial
centers precede omitted focus coordinates. Once animated references are
known, a bounded walk visits pattern templates before their consumers.
Only a standalone `by` implies addition. An active `to` or `values` takes
precedence over `by`. Mixed geometry lengths use the sampled viewBox of the
target's nearest enclosing SVG or the rendering viewport, along the
property's axis. Moving a target changes this basis on the next sample.
Malformed live edits to clocks, key lists and animation keywords leave
the previous track intact.
Sampling checks the lists used by the current interpolation mode, so a
change to `calcMode` or `values` also updates which keys are valid.
Paced interpolation measures lengths in a shared coordinate system.
At a repeated key time the last value at that time wins. Empty interior
entries invalidate a `values` list. Motion paths with `keyPoints` use the
corresponding `keyTimes`. Without points, discrete motion steps through the
authored vertices and spline motion eases the path fraction.

`SrSVGNode::AnimationBaseValue` reads local declarations first, including
computed colors provided by the host. Only missing or explicitly inherited
SVG values require an ancestor lookup. Each `use` instance resamples inherited
paint, color, stroke properties and paint opacity in its own scope.
Local stroke declarations, including an explicit `stroke-dasharray="none"`,
take precedence over values inherited from groups or `use` instances.
An instance with no inherited paint uses the SVG initial value.
The original parent of the referenced element is outside the instance.
Leaving the scope restores the previous sample. Text resolves both local
font sizes and animated endpoints against the parent font size. Missing
rectangle radii and filter subregions can depend on resolved lengths.
Their consumers sample those lengths using the current viewport, parent
font size or filter input region.

`AttributeRuleFor` supplies initial values for sampling and removal. A reset
hook clears optional state or paint ownership where writing the initial value
would mask future inheritance. Drawing restores authored values after the
frame, including XML inline styles. Backends that cache linear and radial
gradients separately evict the other type when an ID is reused. A pattern
takes precedence over any earlier gradient with the same ID even if its tile
is empty. Skity treats a single stop as solid paint and no stops as transparent.

Partial rendering selects only the requested children for the source.
Ancestor clip paths, filters and masks use the regular rendering pipeline.
Mask content renders in full independently of the selected child path.
Referenced masks and markers ignore `display="none"` on the definition
itself. Their children still honor their own `display` values.

The embedding renderer uses sampled geometry for hit testing and maps the
current drawing node to its host element. The host element tree owns event
listeners, capture and bubbling. SVG nodes do not store click handlers.

See `svg/include/parser/SrSVGDOM.h` and the `SVGDOMUpdates` and
`SvgNodeLifecycle` tests in `svg/testing/marker_tests.cc`.

### 3. Attribute Parsing

Support is distributed across the node hierarchy:

- `SrSVGNode.cc`
  common attributes such as `fill`, `stroke`, `opacity`, `clip-path`, `mask`,
  `filter`, `transform`, `style`, `color`
- `SrSVGShape.cc`
  shape-level `fill-rule` and render-state assembly
- per-tag files in `svg/src/element/*.cc`
  geometry and specialized attributes such as `path@d`,
  `linearGradient@gradientTransform`, `mask@maskContentUnits`, and
  `feGaussianBlur@stdDeviation`

Important consequence:

- A tag may be parser-recognized and attribute-parsed, but still not be fully
  rendered.

### 4. Inheritance and Referencing

Important inheritance / reference systems:

- groups and root containers propagate fill, stroke, color, mask, clip-path,
  stroke width, and opacity-related state to children
- reusable IDs are collected while parsing in `SrSVGDOM.cc`
- `url(#id)` references are resolved through an `IDMapper`
- gradients, masks, clip paths, filters, and `<use>` all depend on this map
- containers and `<use>` share `SrSVGNode::ScopedInheritance` to apply and
  restore inherited state, including nested rendering and early returns
- `marker-start`, `marker-mid`, and `marker-end` inherit through containers and
  `<use>`; referenced marker definitions retain their own style ancestry

Notable implementation detail:

- `<use>` is rendered in node code (`SrSVGUse.cc`) by resolving and rendering
  the referenced node directly, not through the platform `DrawUse()` method

## Support Model

The repository must be understood with four layers:

1. `recognized`
   The parser can instantiate a node.
2. `parsed`
   The node stores the relevant attributes.
3. `rendered`
   The render path actually consumes that node meaningfully.
4. `platform-ready`
   A concrete backend renders it on Android, iOS, Harmony, and/or Skity.

This layered model is necessary because the repository contains several
important mismatches:

- tags parsed but not rendered by any backend
- attributes parsed but ignored at render time
- features rendered only on one backend
- container semantics that are approximated rather than spec-complete

## Current Support Snapshot

### Strongest Current Surface

The most reliable cross-platform area is:

- root/container flow: `svg`, `g`
- basic shapes: `rect`, `circle`, `ellipse`, `line`, `polygon`, `polyline`,
  `path`
- reusable definitions: `defs`, `use`
- gradients: `linearGradient`, `radialGradient`, `stop`
- clipping and masking: `clipPath`, `mask`

These are also the areas best represented by sample assets in
`svg/test_cases/` and `svg/examples/`.

### Partial Surface

The main partial-support areas are:

- `image`
  Android / iOS / Skity can draw images, but Harmony currently cannot.
  Geometry currently uses raw stored length values in `SrSVGImage::onDraw()`,
  so non-px / percentage behavior is not fully audited.
- `text`, `tspan`
  Android, iOS, Harmony, and Skity have text bridges for single-line text
  with solid fill, basic positioning, and nested styles.
- `filter`, `feGaussianBlur`, `feOffset`, `feColorMatrix`
  The parser and node model recognize them, but actual filter execution is
  gated behind `SrCanvas::SupportsFilters()`, and only Skity enables that.
  Even on Skity, the implementation is closer to targeted heuristics than a
  full SVG filter graph.

### Parsed-Only Surface

These tags are currently parser-visible but not actually rendered:

- `feComposite`
- `feBlend`
- `feFlood`

Their attributes are parsed into node state, but the backends do not consume
them.

## Platform Snapshot

### Android

Strengths:

- shapes, gradients, masks, clip paths, text

Caveats:

- filters are disabled because the Android backend does not override
  `SupportsFilters()`
- images depend on an app-provided resource manager

Key files:

- `svg/platform/android/src/main/cpp/SrAndroidCanvas.cc`
- `svg/platform/android/src/main/java/SVGRender.java`
- `svg/platform/android/src/main/cpp/SrAndroidParagraphFactory.cc`

### iOS

Strengths:

- shapes, gradients, masks, clip paths, text

Caveats:

- filters are disabled because the iOS backend does not override
  `SupportsFilters()`
- images depend on an image callback

Key files:

- `svg/platform/iOS/SrIOSCanvas.mm`
- `svg/platform/iOS/SrIOSParagraph.mm`

### Harmony

Strengths:

- shapes, gradients, masks, clip paths, and images through a host fetcher

Current gaps:

- basic text and nested tspan use NativeDrawing typography with system fonts
- textPath, per-character positions, text stroke, and per-span transforms are not implemented
- filters are disabled because the Harmony backend does not override
  `SupportsFilters()`

Key files:

- `svg/platform/harmony/servalsvg/src/main/cpp/platform/harmony/sr_harmony_canvas.cc`
- `svg/include/platform/harmony/sr_harmony_paragraph.h`
- `svg/platform/harmony/servalsvg/src/main/cpp/platform/harmony/sr_harmony_paragraph.cc`

### Skity

Strengths:

- shapes, gradients, masks, clip paths, images
- the only backend with `SupportsFilters() == true`

## Host Color Contract

The renderer supports a host-provided default color for `currentColor`
resolution. This is an integration-level input, not an SVG document attribute.

Rules:

- If the SVG content defines `color` on the current node, use that value.
- Otherwise, if an ancestor provides inherited `color`, use the inherited
  value.
- Otherwise, if the host sets a default color, use the host value.
- Otherwise, fall back to black.

Compatibility notes:

- If the host does not provide a color, existing rendering behavior remains
  unchanged.
- Host default color only affects `currentColor` resolution. It does not
  override explicit `fill`, `stroke`, gradients, patterns, or `none`.
- Host background color must not be treated as the SVG default color unless
  product logic explicitly wants `currentColor` to follow that foreground
  value.

Public integration surface:

- Android: `SVGRender#setColor(@Nullable Long color)`
- iOS: `SrSVGView.color`
- Harmony: `SvgView.color?: number`

Harmony API note:

- `SvgData` does not expose `color`. `color` is intentionally exposed only on
  `SvgView` to avoid duplicated public entry points and precedence ambiguity.

Filter support is partial and heuristic-based.

Key files:

- `svg/include/platform/skity/SrSkityCanvas.h`
- `svg/platform/skity/SrSkityCanvas.cc`
- `svg/include/platform/skity/SrSkityParagraph.h`
- `svg/platform/skity/SrSkityParagraph.cc`

## Important Behavior Notes

### Root `<svg>` Width / Height

Root `width` and `height` are common in input files, but the current engine
renders against the externally supplied viewport context. In practice:

- `viewBox` and `preserveAspectRatio` are the real root geometry controls
- root `width` / `height` are not the primary driver of output sizing

### `<use>`

`<use>` is one of the more interesting implementations in this repo:

- parser support exists
- node support exists
- rendering works through node resolution and inheritance forwarding
- platform `DrawUse()` stubs are not the decisive implementation path

Known caveat:

- `use@width` and `use@height` are parsed but not applied in
  `SrSVGUse::renderRealNode()`

### Pattern Support

`<pattern>` is a paint-server definition. It is resolved lazily when a shape
uses `fill="url(#...)"` or `stroke="url(#...)"`.

Current backend status:

- Android, iOS, Harmony, and Skity use resolver-driven tile rendering for
  vector pattern fill and stroke.
- Image content in pattern fills and strokes reaches each backend's existing
  `DrawImage()` implementation, with the pattern tile transforms and clipping.
  The host must supply the image callback, resource manager, or image fetcher.
  Remote requests, caching, and domain policies follow that loader.
- A pattern does not establish an SVG viewport. Its child content keeps the
  referencing context's viewport and viewBox for percentage lengths. The pattern's
  `viewBox` or `patternContentUnits="objectBoundingBox"` changes the canvas
  transform independently; it must not replace that percentage reference with
  the tile dimensions or a normalized 1x1 box. A child's `50%` is therefore not
  generally equivalent to the numeric bbox fraction `0.5`.
  See SVG 2 [viewport establishment](https://www.w3.org/TR/SVG2/coords.html#EstablishingANewSVGViewport)
  and [object bounding box units](https://www.w3.org/TR/SVG2/coords.html#ObjectBoundingBoxUnits).
- Direct Android `SVGRender`, iOS `SrSVG` and Skity image callbacks supply
  available images synchronously while drawing the tile. Harmony's
  `SvgDrawable` supports asynchronous fetching through its image cache and
  invalidate callback.
- Create an `SVGDrawable` or `SrSVGView` once. Call
  `drawable.updateData(content, width, height, color, loader, executor)`
  or `[SrSVGView updateWithData:size:color:imageLoader:renderQueue:]` on the
  main thread. Supply a background executor or dispatch queue to schedule the
  initial parse and every static redraw. Passing `null` or `nil` uses the SDK
  serial worker. Android falls back to that worker when a task is rejected or
  dispatched on the main thread. iOS also uses its worker for the main queue.
- The worker hands an animated session or DOM directly to the UI player.
  A static document produces a Picture or UIImage. Loaders are called on the
  main thread outside drawing and complete once on any thread. The SDK tracks
  missing hrefs internally, records a new static image or refreshes the current
  animation frame, and ignores stale results after close or a new document update.
- The following cache and explicit retry rules apply to the older synchronous
  provider APIs. The display entry points above handle refresh automatically.
- Android `SVGDrawable` and iOS `SrSVGView` query decoded images by exact href.
  A loader can pass the same `SVGDrawable.ImageCache` to successive drawables
  or assign its `SrSVGImageCache` to `SrSVGView.imageCache`. Configure the
  resource manager or image callback to load misses. Preloaded images also
  work without a callback. Each view keeps its own missing hrefs. A cache hit
  is visible on the first draw without copying a map or invoking the loader
  under the render lock. Scope the cache to one loader and compatible decode
  size. Without a shared cache each document has a private one.
  Missing hrefs are collected during rendering and queried once per distinct
  href on the main queue after drawing. A batch of lookups triggers one redraw
  if any image is ready. Other downloads can finish independently.
- The host returns a cached image synchronously or reports a miss (Android
  `onFailed()`, iOS `nil`) and can start an asynchronous load. When an image
  becomes available, call `invalidateResources` on the main thread. This retries
  unresolved hrefs without polling on each frame or restarting playback.
  A plain redraw does not retry missing images. Android refreshes the static
  picture when a new bitmap arrives. Closing a drawable or replacing an iOS
  document discards pending lookups and leaves the shared cache intact.
- On Android 9 (API 28) and later, a static `SVGDrawable` can record hardware
  bitmaps directly for hardware playback. A later software draw re-records the
  picture only if it requires hardware acceleration. Software filter layers,
  standalone picture APIs and older Android versions still use software copies
  when needed. Copies are cached by source bitmap until the provider changes
  or the session closes.
- Each demo loader shares decoded images and in-flight downloads across its
  previews. The iOS loader uses
  weak view listeners. The Android loader downloads and decodes off the main
  thread. Both loaders also handle embedded base64 images.
- Harmony's example image fetcher decodes embedded base64 images as well as
  remote images. Its optional `patternRegression` launch parameter opens a
  regression page that snapshots the existing render node and compares the
  shared Chrome probes; ordinary launches open the example browser.
- Skity stroke patterns depend on `SrPathFactorySkity::CreateStrokePath()`,
  which converts the stroked outline to a fill path via `skity::Stroke`.
- The macOS Skity preview caches decoded base64 PNGs and downloaded raster
  images per document. HTTP(S) downloads trigger a redraw on completion.
  Hardware and software rendering use the same cached pixmap.
- Skity maps intrinsic image coordinates to the destination once and clips to
  the image viewport. Oversized pattern fills are intersected with the device
  clip before drawing to avoid software rasterizer fixed-point overflow; paint
  resolution continues to use the original geometry bounds.
- `pattern stroke` under `vector-effect="non-scaling-stroke"` uses
  device-space stroke clipping before rendering pattern tiles under the original
  CTM.

### Text Support Is Smaller Than The Parser Surface

Because text goes through paragraph bridges instead of shape stroking/filling:

- solid fill, currentColor, font size, x/y, and text-anchor are supported by the text bridges
- nested tspan inherits fill, color, font size, and fill-opacity without resetting unspecified properties
- whole-text opacity uses an opacity layer; fill-opacity is applied once to each run's color alpha
- hidden runs retain their advances with transparent paint. `display="none"` removes the subtree from layout
- generic shape-style attributes on text are not a good proxy for text support
- Harmony uses NativeDrawing's alphabetic baseline and measured line width for SVG positioning
- the paragraph retains its font collection until typography destruction, independently of the factory
- Skity builds text blobs using the default typeface and system glyph fallback.
  It sums glyph advances across spans, including whitespace and transparent
  spans, and draws all spans on the SVG alphabetic baseline.
- Skity forwards run alpha to the canvas. Software rendering of color glyph
  fill-opacity depends on the linked Skity version.
- Skity's code-point-to-glyph mapping has limitations for complex-script
  shaping, bidirectional text, and multi-code-point emoji sequences.
- `textPath`, text stroke, and per-span opacity and transforms remain unsupported
- `svg/testing/skity/text_runner.mm` checks text pixels on the software and
  Metal canvases for baselines, anchors, nested styles, CJK and emoji
  fallback, and opacity.
- `svg/testing/harmony/` compares SVG pixels with independently built native typography on a device

### Filter Support Is Backend-Gated

The most important filter fact in the repository is this:

- filters only run when `canvas->SupportsFilters()` is true

Right now that means:

- Android: no runtime filters
- iOS: no runtime filters
- Harmony: no runtime filters
- Skity: partial runtime filters

Inside Skity, the implementation focuses on:

- pure blur
- blur + offset + color-matrix style shadow patterns

It is not a general-purpose SVG filter graph evaluator.

## Vertex Markers

`SrSVGMarker` implements the vertex marker model in
[SVG 2 painting](https://www.w3.org/TR/SVG2/painting.html#Markers).
Definitions are registered in the ID map and skipped during ordinary child
rendering. Shapes render markers after fill and stroke. Shape opacity isolates
the shape and all marker instances in one layer.

Each shape resolves its effective start/mid/end references once per render.
The resulting marker nodes are reused for all vertices; declared references
still trigger whole-shape opacity composition when a definition is unresolved.

Paths read the current `SrSVGPath::path_data()` directly, including animated
geometry. Other shapes use the shared recorder with their untransformed
equivalent path. `PathFactory` provides default circle, ellipse, rect, line,
polygon, and polyline builders in `src/utils/SrPathFactory.cc`, emitting SVG
commands through `CreatePath`. `MarkerPathFactory` only records those commands;
platform factories retain their native primitive overrides and can migrate
individually. The geometry algorithm keeps command vertices, resolves
cubic/quadratic/elliptical-arc endpoint tangents, bisects incoming/outgoing
directions, and borrows directions for zero-length
segments in linear time. Start/end apply to the entire path; intermediate
subpath endpoints are mid vertices. A closed path keeps distinct start/end
instances at its coincident endpoints.

Each marker batch snapshots the context element's render state and paint values
before rendering any instance. Shape rendering restores its enclosing member
state on scope exit, so a marker's `<use>` can reenter the context element
without leaving pointers to expired instance-local paints.

Marker instances apply placement, orientation, markerUnits scaling, reference
point translation, default viewport clipping, and viewBox/preserveAspectRatio
mapping. `auto-start-reverse` reverses only start instances. `refX`/`refY`
keywords include the viewBox origin. Non-scaling stroke uses the canvas CTM to
keep strokeWidth markers in the stroke's device coordinate system. An active
marker set in traversal state prevents recursive reference loops.

Ordinary fill/stroke/color do not inherit from the referencing shape.
Explicit context-fill/context-stroke resolve solid colors, currentColor, and
none. Context gradients/patterns need a separate coordinate/bounding-box bridge
and currently render as none. Regular gradients/patterns defined on marker
children continue through the existing paint pipeline.

External marker URLs and stylesheet rules remain unsupported. Inline CSS
`marker` shorthand and marker-start/mid/end are supported; the parser also
accepts a `marker` XML attribute as an extension (Chrome does not use that
attribute as a standard presentation attribute). Marker child elements retain
their existing platform limitations. Filters and masks continue using the
referencing shape's existing geometry bounds. Android device coverage includes
software rendering and PixelCopy of hardware Canvas output on a physical MIX 2S
(Android 10/API 29). All 37 original reference probes pass in both modes.
The expanded eight-fixture, 99-probe manifest also passes on Skity software,
a physical iPhone 11 (iOS 18.3.1), using the
current SrSVG/Core Graphics implementation, and an ALN-AL80 Harmony device
(OpenHarmony-6.1.0.115), using SvgRenderNodeController and completed ArkUI
component snapshots. Device runs export PNGs and per-probe JSON reports.
This verifies the fixture coverage, not every possible SVG 2 marker combination.

For iOS, `svg/tools/build_marker_ios_device.py` builds the standalone
`svg/testing/ios/MarkerDeviceApp.mm` against current sources with a supplied
signing identity and provisioning profile. Install and launch its bundle
`com.lynx.servalkit.svg.marker` with `xcrun devicectl`, then copy `Documents`
from its app data container. For Harmony, launch `EntryAbility` with
`--pb markerRegression true`; it reuses the pixel regression runner with
`marker_cases.json` and saves `marker-regression.json` plus per-case PNGs.
Use `hdc file recv -b net.lynx.servalsvg` with source paths beneath
`/data/storage/el2/base/haps/entry/files/` to export ability files.

The manifest includes MDN's arrowheads, polymarkers, and context fill/stroke
examples. The first two retain the original geometry and styling with explicit
output dimensions. The context paint example expands MDN's stylesheet selector
into equivalent inline `marker` styles; the original `<style>` form is retained
under `svg/testing/fixtures/marker_mdn_context_paint_stylesheet.svg` as an
unsupported-feature fixture. These examples caught Skity's missing initial black
fill: its common path drawing entry now resolves an absent fill to black while
preserving explicit `fill="none"`. The existing 14 pattern fixtures also pass
after that fix.

Key files: `svg/src/element/SrSVGMarker.cc`, `SrSVGShape.cc`,
`svg/testing/marker_tests.cc`, `svg/testing/marker_cases.json`, and
`svg/test_cases/marker_*.svg`.

## Testing Reality

The SVG project is currently much stronger in sample assets than in engine
unit tests.

Observed coverage:

- `svg/test_cases/`
  small reference assets for basic shapes, paths, gradients, text, image,
  transforms, clip paths, and defs/use
- `svg/examples/*.svg`
  larger manual samples, especially for masking
- Android example-side tests:
  `svg/examples/android/app/src/test/java/.../ExampleUnitTest.java`

What is missing:

- broader C++ engine-level SVG unit tests beyond marker coverage
- iOS and Harmony device parity coverage for marker fixtures

Marker coverage includes shared geometry/rendering tests with ASan/UBSan and
Chrome-generated RGBA probes run through the actual Skity software backend.
The pixel fixtures cover arrows, multi-subpath vertices, Bezier/arc tangents,
viewport clipping, zero-sized markers, context color, shape opacity,
non-scaling stroke, and cyclic references. See `svg/testing/README.md`.
`MarkerInstrumentedTest` uses the same manifest in Android's packaged assets,
checks software bitmaps and actual hardware Canvas output with PixelCopy, and
exports PNGs plus per-probe reports. The Android example has a `Marker` category
and supports selecting it with the `category` launch extra.

## Knowledge-System Workflow

The repository knowledge loop should be:

1. Run `svg/tools/svg_support_audit.py audit-matrix`
   to regenerate `svg/docs/audit-matrix.json`
2. Run `svg/tools/svg_support_audit.py matrix`
   to regenerate `svg/docs/support-matrix.json`
3. Review platform differences and update this file if behavior changed
4. Use `svg/tools/svg_support_audit.py analyze --profile audit`
   for engineering analysis of concrete SVG snippets or files
5. Update `svg/skills/serval-svg-expert/`
   and `svg/skills/serval-svg/` when the support surface changes

Useful commands from repo root:

```bash
python3 svg/tools/svg_support_audit.py audit-matrix --output svg/docs/audit-matrix.json
python3 svg/tools/svg_support_audit.py matrix --output svg/docs/support-matrix.json
python3 svg/tools/svg_support_audit.py analyze --svg-file svg/test_cases/basic_shapes.svg --platform all
python3 svg/tools/svg_support_audit.py analyze --profile audit --svg-file path/to/input.svg --platform harmony
```

## How To Extend SVG Features

When adding a new capability, treat the work as a multi-layer change:

1. parser registration
   add or update the tag construction path in `svg/src/parser/SrSVGDOM.cc`
2. node model
   add the node class, fields, and attribute parsing
3. render integration
   connect the node into `OnRender`, `AsPath`, render-state flow, or reference
   resolution
4. backend work
   implement the feature on the target canvases instead of stopping at parser
   support
5. samples / tests
   add or update SVG fixtures that exercise the behavior
6. knowledge update
   rerun the support matrix, update this deep wiki, and update both skills

### Example: `feGaussianBlur`

This repository already shows why step-by-step support accounting matters:

- parser registration exists
- primitive attribute parsing exists
- the generic filter tag exists
- only the Skity backend actually executes blur-like behavior
- filter graph semantics such as `in` / `result` chaining are still not
  general-purpose

So the question is not “does the tag exist?” but rather:

- which backends execute it?
- which attributes are truly consumed?
- does it work as a standalone blur, as a shadow heuristic, or as a full SVG
  primitive?

That is the exact style of reasoning `serval-svg-expert` should apply to every
future SVG feature.

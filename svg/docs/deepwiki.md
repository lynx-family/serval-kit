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

The matrix generator joins `ElementTag` to both `Make()` and the named
SMIL factories. All six SMIL elements share `SrSVGAnimation`, but do not
share a public attribute list: for example, `mpath` supplies a path to
`animateMotion`, not a timeline of its own. Check target applicability in
`SrSVGNode::AttributeRuleFor` and frame sampling in `SrSVGDOM::RenderAtTime`.
Android's `SVGDrawable`, iOS's `SrSVGView`, Harmony's `SvgView.ets` and the
macOS Skity example's `SVGMetalView` drive the clock; single-frame render
calls do not. The matrix describes the checked-out version, not older releases.

#### Direct element updates

Use `SrSVGDOM::make` for XML or `MakeEmpty` for a new viewport. Both use
the same tag factory, attachment rules and animation targets. The host
keeps the node pointer as its identity. An SVG ID can change or disappear.
`FirstChild` and `NextSibling` include text, definitions and animation nodes.

- Create nodes with `CreateElement` or `CreateTextNode`. `InsertBefore`
  takes ownership on success. `MoveBefore` preserves subtree identity.
  `RemoveChild` returns ownership and disconnects references immediately.
  When the parent is removed first, remove its descendants individually.
- Apply individual declarations using `SetAttribute` and `RemoveAttribute`.
  The XML loader decodes built-in and numeric character references once before
  passing attribute values to typed setters or the inline declaration parser.
  Inline style follows presentation attributes irrespective of XML order.
  Ordinary declarations are applied in source order. `!important` is not
  supported: the whole declaration is ignored and reported by the analyzer.
  Neither an unsupported priority nor an invalid value replaces a valid base.
  Quotes and balanced functions protect embedded semicolons and `!`; comments
  outside strings separate tokens. The analyzer reports individual declarations,
  including overridden ones, not just the effective style. XML-only attributes
  such as `id`, `href` and `viewBox` are not CSS properties. The legacy
  `patternUnits` inline spelling on `pattern` remains a loader compatibility
  exception, not part of the published CSS surface.
  A parsed inline value can become an animation
  base. Whole `style` edits are unsupported. Use `SetComputedColor` for a
  computed ARGB value and `std::nullopt` to clear it. Event delivery belongs
  to the host. Canvas callbacks can read the borrowed `current_node`.
- Wrap one host flush in `BeginUpdate()` on the rendering thread, including
  flushes with only removals. Finish before drawing or querying the timeline.
  Individual calls outside a scope commit immediately.

```cpp
auto update = dom->BeginUpdate();
dom->SetAttribute(circle, "id", "renamed");
dom->SetAttribute(track, "href", "#renamed");
dom->SetAttribute(track, "from", "80");
dom->SetAttribute(track, "to", "100");
dom->RemoveAttribute(track, "values");
bool accepted = update.Commit();
```

The outermost scope commits on exit. Call `Commit()` explicitly to check
the queued animation declarations. Check individual return values for
structural edits and ordinary attribute errors. Structure, IDs and ordinary
attributes change immediately. For each connected animation, the last
operation on each key wins. The final declarations are validated together
against the final target. A failed track keeps its previous declarations.
Other tracks and structural edits remain committed. Removing a required
declaration can leave a dormant track that later edits complete.
`SetAnimationAttributes` is a convenience for a list of unique assignments
on one track. It joins the enclosing update when present.

All three entry points use the same per-track validation. A standalone
write commits immediately, so change `values` and `keyTimes` together when
both lists change size. A host can still supply timing before the first
value source. A newly written endpoint must match the final property type
even if `values` currently hides it. XML keeps the SMIL source precedence.
For example, `values="0;100"` plays even if the XML also has `to="bad"`.
An invalid active key list prevents the XML effect from playing.

For URL references, an authored `href` takes precedence over `xlink:href`
in either source order. Removing it reveals the legacy value. Animation
targets named `xlink:href` and `href` share one animated property, so both
can temporarily override that base. RGB `by` animations add an interpolated
delta to the current paint. With an explicit `from`, channel saturation
happens after sampling the delta.

The first edit builds `EditIndex` in document order. Subtree ranges, order
labels and track counts let moves update the affected track slice. A pending
rebind clears borrowed target pointers before nodes can be released and
rebuilds from the track index at commit. Only timing changes notify the
attached session clock. `SrSVGPlaybackState` owns the play request,
presentation time and wall-clock anchor. Attach it once per document and
keep it alive for the document lifetime. A temporary missing target inside
one flush preserves continuity. A committed gap suspends the clock until
the next frame after rebinding. Reaching the current end also releases the
wall-clock anchor. Extending that timeline resumes requested playback at
the saved playhead. An explicit stop survives edits and late callbacks.

Binding preserves document order across subtree moves. For each frame,
graphics nodes and gradient stops sample active and frozen intervals in
order of their begin times. A restart changes priority, a repeat retains
it. For simultaneous starts, a track synchronized to another track's
begin follows it. Document order breaks the remaining ties. Property
dependencies such as color before currentColor consumers still apply.

On first sampling, a graphics node allocates an `AnimationFrameState` for
its animated attributes and a separate motion matrix. `AnimatedAttributeState`
keeps the sampled text and the original field for restoration. Motion tracks
replace or add to earlier motion tracks. The renderer resolves the
element transform and its origin first, then applies the motion matrix in
parent coordinates. Both layers are cleared when the frame ends.

Sync offsets, repeat boundaries and key times use the same frame clock.
At a repeated key time the last simultaneous key wins. A partial freeze
samples just inside the play interval. A complete repeat freezes at its
final value. An omitted or explicit indefinite duration holds progress at
zero while the interval is active. The clock can stop after the last
scheduled change. A malformed duration keeps the XML effect inactive.

Without `keyPoints`, discrete motion uses the initial position and the
endpoint of each drawing command. Consecutive initial moves establish one
starting position. Later moves take no time key and add no distance to
paced motion. A subpath break keeps both endpoints at the same distance.
For splines, `keyTimes` selects the curve applied to overall progress.
Explicit `keyPoints` specify distances at the corresponding times.

At commit, geometry tracks and ID bindings settle before motion keys are
checked. `ResolveSource` records the vertex counts of effective `d` endpoints
while validating them. `MotionPathEnd` evaluates them between accepted starts
and stops in the same layer order as rendering. A fully replaced `d` cannot
authorize a key edit. A lower layer that becomes visible when the replacement
ends can, but only while the motion itself contributes (including a frozen
sample). Matching geometry entirely between restarts or after removal does
not authorize an edit. Frozen layers contribute their sampled topology, not
every declared endpoint. Missing geometry can still bind later. A rejected
edit preserves both the previous motion and its clock. When different-period `to` morphs
depend on each other, validation bounds its search rather than rejecting a
potentially valid edit; each rendered frame still checks the actual vertices.

Parent-first sampling uses `DefinitionContext` to read the nearest SVG
viewport for each target, including a viewBox sampled in the same frame.
User-space lengths on clip paths, gradients, masks, filters and pattern
tiles use the resource's defining viewport. The consumer supplies the
drawing transform and object bounds. Gradient percentages use normalized
fractions for `objectBoundingBox`. `ScopedInstanceResampling` handles
`<use>` and marker instances. `ScopedRenderInheritance` supplies the
rendering parent, so local stroke fields take precedence over inherited
ones, including an explicit `stroke-dasharray="none"`. A group's clip and
mask apply once to its contents. The child consults the parent's effect
reference only for an explicit `inherit`. Referenced definitions outside
that traversal still resolve their authored ancestors.

A font-size animation uses the parent's computed size for this frame.
Text coordinates resolve `em` and `ex` after sampling the text's own size.
A rectangle's missing radius starts at zero for animation.
Geometry resolution copies the other radius only while one axis is unspecified.
Frame exit restores the latest edited base. Reused canvases must resolve
the current paint server type even when a different resource reused its ID.
The host redraws the SVG root after committing changes.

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

- groups and root containers propagate fill, stroke, color, stroke width,
  fill opacity and stroke opacity to children
- reusable IDs are collected while parsing in `SrSVGDOM.cc`
- `url(#id)` references are resolved through an `IDMapper`
- gradients, masks, clip paths, filters, and `<use>` all depend on this map
- containers and `<use>` share `SrSVGNode::ScopedRenderInheritance` to apply and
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
- textPath, per-character positions, and per-span transforms are not implemented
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

Both gradient types resolve `stop-color="currentColor"` from the stop's
own color, its definition ancestors, or the host default. A missing
`stop-color` starts at black. Explicit `inherit` reads the gradient's
`stop-color`, including any current sample. If that declaration is
`currentColor`, the stop's own color still applies.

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

### Root and nested SVG viewports

The host supplies the output viewport. Without an explicit host size, the
root uses its `viewBox` or resolves both intrinsic dimensions. Only the root
initializes the canvas with `SetViewBox`, which clears earlier pixels on
iOS and Skity.

A nested `svg` resolves each dimension against its parent user space. A
missing dimension defaults to 100%. A zero width or height suppresses that
subtree. `SrSVGSVG::ResolveMapping` supplies the same viewport and matrices
for drawing and parent geometry queries. The element transform moves the
entire viewport, then the canvas clips and applies the nested `viewBox`.
Without a `viewBox`, the resolved size determines
the child percentage basis. The host viewport remains available for surface
budgets. The enclosing scope restores the parent coordinates for siblings.
Referenced resources use the same sizing rule along their authored SVG
ancestry. See [the nested viewport fixture](../test_cases/nested-viewport.svg).

`OnPrepareToRender` establishes local coordinates before clipping. For
`use`, these include the instance translation. In that coordinate system,
clip, mask and filter bounds use `AsPath(..., false)` to avoid applying the
element transform twice. A parent's geometry query uses the default
`AsPath` mapping. [SkityViewportUpdates](../testing/skity/viewport_update_runner.mm)
checks the resulting pixels after size changes, animation and attribute removal.

`RenderChildPathAt` selects source children inside the same render pipeline as a
full traversal. The ancestors still establish their own mask, clip, filter and
opacity; rendering a mask definition is never restricted to the selected path.

For clip geometry, `clip-rule` defaults to `nonzero` and is inherited through
containers and use instances. A child's local declaration overrides it; its
`fill-rule` does not. Union the resolved silhouettes, not the raw contours.
On older iOS the mask fallback unions binary subpixel samples in bounded
strips, then averages coverage once. This retains each silhouette's fill
rule and antialiases the outside edge without a seam where siblings touch.
Skity keeps the child paths until the final canvas transform is known. It
performs boolean operations in device pixels rather than flattening curves in
0–1 bounding-box units. A child contained by a convex silhouette can keep the
original curve without a boolean operation.

`transform-origin` is an SVG presentation attribute. For `transform-box`,
use an inline CSS declaration or a property supplied by the host. XML loading
ignores a bare `transform-box` attribute, including one that follows `style`.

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
- Font weight, slant and local family lists follow the rendering parent across
  `use` and the enclosing run inside `tspan`. Relative weights use the
  parent's computed value. Inline declarations override presentation attributes
  independent of XML order. The public and audit analyzers inspect properties
  inside `style` individually; neither is a full CSS validator.
- Fill and solid stroke are paints on each text run, not two paragraph-wide
  passes: a later tspan can cover the outline of an earlier one. The line
  retains one anchor and baseline, inside one element opacity layer. Stroke width is in SVG
  user units (UIKit takes a percentage of font size). A text or tspan resolves
  its own stroke-width after its font-size, even if the stroke paint is `none`;
  descendants inherit the computed width until they specify a new one.
  Android matches family names before applying weight/slant. Unknown names
  are compared with the fallback of Android's named-family lookup, not with
  the `Typeface.DEFAULT` constant, which can differ on OEM devices.
  Before API 23, draw the layout on the real Canvas. A stroke-only run uses a pen;
  a two-color run keeps its fill instead of forwarding private `drawTextRun` calls.
  On Harmony API 12, ordered layers keep every span in the line for shaping and
  bidi, making the other spans transparent rather than drawing substrings at
  selection-box coordinates. Simple lines use one native paragraph. Complex
  lines that exceed the 32-layer budget use native pen-before-brush order to
  bound repeated work without dropping text, outlines or shaping context.
  The C++ paragraph style
  owns its family list; the shared C parser types are unchanged.
- whole-text opacity uses an opacity layer; fill-opacity is applied once to each run's color alpha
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
- `textPath`, paint-server strokes, custom text stroke caps/joins/dashes,
  and per-span opacity and transforms remain unsupported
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

For `feFlood`, the shared filter model resolves `flood-color="currentColor"`
from the primitive and its live definition ancestors, including animated
colors and the host default. Gradient stops use the same lookup. No platform
backend currently executes `feFlood`.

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
python3 svg/tools/test_svg_smil_support_audit.py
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

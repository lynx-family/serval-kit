---
name: serval-svg
description: "Use this skill when the user wants a direct, product-facing answer about what serval-svg supports: supported SVG tags, supported attributes, platform coverage, or whether a concrete SVG fits the published support surface, without exposing repository internals."
---

# Serval SVG

## Overview

This is the public support-answer skill for `serval-svg`.

Its job is to answer support questions directly, accurately, and without
depending on internal implementation detail.

## Canonical Inputs

Load these first:

- `../../docs/support-matrix.json`
- [references/response-guidelines.md](references/response-guidelines.md)

For a concrete SVG file, use the public analysis mode:

```bash
python3 svg/tools/svg_support_audit.py analyze --svg-file path/to/input.svg --platform all
```

## Scope

This skill should answer:

- whether a tag is `supported`, `partial`, or `unsupported`
- which attributes are supported for that tag
- which attributes are only partially supported
- which attributes are unsupported
- whether support changes by backend
- whether a concrete SVG stays inside the published support surface

## Response Rules

- Start from the `support-matrix.json` for the SDK version in use.
- Do not load or cite `deepwiki.md` for normal support answers.
- Do not explain parser internals, render internals, or backend source files.
- Treat unlisted tags and unlisted attributes as unsupported unless the public
  contract says otherwise.
- If support is partial, say so plainly.
- Inside `clipPath`, each shape can override the inherited `clip-rule`. Use
  `evenodd` for a same-winding hole; overlapping sibling silhouettes are unioned.
- For SMIL, check the target attribute and timing as well as the tag. Distinguish
  an animated view from a static export; a snapshot does not demonstrate playback.
- If platform support differs, say so plainly.
- The host controls root output size. A nested SVG defaults to 100% on each
  missing axis. Without a viewBox its resolved size determines percentages.
- For patterns containing images, explain the host app's image loading
  requirement and its control over remote requests and domain policies.
- Percentages inside pattern content use the referencing SVG viewport; do not
  describe them as interchangeable with numeric object-bounding-box fractions.
- Keep the answer direct and product-facing.
- Gradient stops default to black. Use `stop-color="currentColor"` for
  the stop's effective color or `stop-color="inherit"` for the gradient's
  stop color.
- Basic `text` / `tspan` is available with limited attributes on Android, iOS,
  Harmony, and Skity. Explain system-font differences and Skity's limitations
  for complex-script shaping, bidirectional text, and emoji sequences.
- Distinguish inherited weight/style/local family selection from downloadable
  fonts or identical font matching across devices. Text strokes cover solid
  outlines (`none` or `currentColor` included), not paint servers or dashes.
  Report individual inline property findings, not just the outer `style`.
  Do not treat an XML attribute as a CSS property just because it appears
  in the tag matrix: path data uses XML `d`, not `style="d: path(…)"`.
  For two-color text outlines, check the Android API level and the Harmony
  paint-order caveat in the matrix. `!important` is not supported: skip that declaration,
  not the rest of the inline style.
- Vertex markers support local references, start/mid/end, inline CSS shorthand,
  auto/auto-start-reverse, markerUnits, viewBox, reference points and clipping.
  Explain that context-fill/context-stroke currently support solid colors and
  none; context gradients/patterns and external marker URLs are unsupported.
  Marker children retain their normal platform limitations.

## Escalation

Escalate to `serval-svg-expert` when the user wants:

- to know why support behaves a certain way
- source-file evidence
- a repository audit
- refreshed support artifacts
- feature-development guidance
- implementation planning or code changes

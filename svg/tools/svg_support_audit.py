#!/usr/bin/env python3
"""Generate serval-svg support artifacts and analyze SVG compatibility.

This tool intentionally emits two different knowledge layers:

- a public support contract for `serval-svg`
- an internal audit matrix for `serval-svg-expert`

The current repository contains several cases where a tag is recognized by the
parser but not fully rendered, or is only rendered on a subset of backends.
The audit layer keeps those details explicit, while the public layer exposes
only the product-facing support conclusion.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
import xml.etree.ElementTree as ET
from collections import OrderedDict
from dataclasses import dataclass
from pathlib import Path
from typing import Iterable


ROOT = Path(__file__).resolve().parents[1]
PARSER_FILE = ROOT / "src" / "parser" / "SrSVGDOM.cc"
ELEMENT_DIR = ROOT / "src" / "element"
EXAMPLE_DIRS = [ROOT / "examples", ROOT / "test_cases"]

PLATFORMS = ("android", "ios", "harmony", "skity")
PUBLIC_PLATFORM_STATUS = {"full": "supported", "partial": "partial", "none": "unsupported"}
ANALYSIS_IGNORED_ATTRS = {"version"}
INLINE_PRIORITY_CAVEAT = "Inline CSS does not support !important. Declarations marked !important are ignored; other declarations still apply."
PUBLIC_TEXT_REPLACEMENTS = OrderedDict(
    [
        (
            "Width is parsed but not used by SrSVGUse::renderRealNode().",
            "Width is currently not applied when rendering a referenced node.",
        ),
        (
            "Height is parsed but not used by SrSVGUse::renderRealNode().",
            "Height is currently not applied when rendering a referenced node.",
        ),
        (
            "Image geometry uses shared length conversion; numeric and percentage cases have Chrome coverage, while other length units need broader coverage.",
            "Numeric and percentage image geometry has regression coverage; other length units need broader coverage.",
        ),
        (
            "Image drawing bypasses shape fill and stroke state and calls DrawImage() directly.",
            "Image rendering does not use shape fill or stroke painting.",
        ),
        (
            "Image opacity reaches DrawImage(), but compositing combinations need broader runtime coverage.",
            "Image opacity is implemented; combinations with other compositing effects need broader coverage.",
        ),
        (
            "Image supplies rectangular bounds through AsPath(); transformed clipping combinations need broader coverage.",
            "Images supply rectangular clipping bounds; transformed clipping combinations need broader coverage.",
        ),
        (
            "Text color is not multiplied through the generic SrSVGShape opacity pipeline.",
            "Text opacity is limited in the current renderer.",
        ),
        (
            "Text does not provide a real AsPath() implementation for clip-path geometry.",
            "clip-path behavior on text is unreliable in the current renderer.",
        ),
        (
            "Linear gradients are materialized through the canvas UpdateLinearGradient() bridge and then referenced via url(#id).",
            "Linear gradients are supported through the renderer's gradient pipeline.",
        ),
        (
            "ClipPath inherits container parsing, but its AsPath() path union does not apply the container transform.",
            "clipPath container transforms are not fully applied.",
        ),
        (
            "Filters only execute when the canvas backend reports SupportsFilters().",
            "Filters only run on backends with runtime filter support.",
        ),
        (
            "Android, iOS, Harmony, and Skity can draw images when the embedding app provides an image callback, fetcher, or resource manager.",
            "Android, iOS, Harmony, and Skity can render images when the host app provides image loading support.",
        ),
        (
            "Android, iOS, Harmony, and Skity have paragraph bridges.",
            "Android, iOS, Harmony, and Skity provide basic text rendering.",
        ),
        (
            "Skity measures glyph advances and draws Skity text blobs with system font fallback. The builder maps code points to glyphs in input order.",
            "Skity uses system fonts for single-line text. Complex-script shaping, bidirectional text, and multi-code-point emoji sequences have limited support.",
        ),
        (
            "Skity supports pure blur and blur-based drop-shadow heuristics.",
            "Skity provides limited model-based filter execution.",
        ),
        (
            "Skity uses feOffset as part of its drop-shadow style filter composition.",
            "Skity can execute feOffset only inside supported linear filter chains.",
        ),
        (
            "Skity reads color-matrix values only for its shadow-color heuristic.",
            "Skity can execute color matrices only inside supported linear filter chains.",
        ),
        (
            "SrSVGUse::InstanceTransform includes the instance translation before clipping and expansion of the referenced node.",
            "",
        ),
        (
            "SrSVGNode::OnPrepareToRender applies the clip in local coordinates. Group clips apply once unless a child explicitly requests inheritance.",
            "clipPath is supported through the renderer's clip pipeline.",
        ),
        (
            "Inline style is only meaningful for the limited text properties that the paragraph bridge consumes.",
            "Inline style only affects the limited text properties currently supported.",
        ),
        (
            "CSS transform inside style is handled specially on the root svg node.",
            "CSS transform inside style has special handling on the root svg element.",
        ),
        (
            "The host sizes the root. SrSVGSVG::ResolveMapping shares nested viewport transforms between rendering and parent geometry queries.",
            "The root svg element applies viewBox and then renders its children.",
        ),
        (
            "TSpan support is limited to paragraph text style accumulation.",
            "tspan support is limited to incremental text styling.",
        ),
        (
            "Mask rendering uses SaveLayer plus destination-in compositing on all current backends.",
            "Masking is supported across current backends.",
        ),
    ]
)


def ordered_unique(values: Iterable[str]) -> list[str]:
    seen: set[str] = set()
    result: list[str] = []
    for value in values:
        if value not in seen:
            seen.add(value)
            result.append(value)
    return result


def ordered_merge(*groups: Iterable[str]) -> list[str]:
    merged: list[str] = []
    for group in groups:
        merged.extend(group)
    return ordered_unique(merged)


GRAPHIC_ATTRS = [
    "id",
    "fill",
    "stroke",
    "opacity",
    "stroke-width",
    "stroke-dasharray",
    "stroke-dashoffset",
    "stroke-linecap",
    "stroke-linejoin",
    "stroke-miterlimit",
    "fill-opacity",
    "stroke-opacity",
    "clip-path",
    "mask",
    "filter",
    "transform",
    "color",
    "style",
]

MARKER_ATTRS = ["marker", "marker-start", "marker-mid", "marker-end"]
SHAPE_ATTRS = ordered_merge(GRAPHIC_ATTRS, ["fill-rule", "clip-rule", "vector-effect"], MARKER_ATTRS)
GROUP_ATTRS = ordered_merge(GRAPHIC_ATTRS, ["clip-rule"], MARKER_ATTRS)
# Keep the CSS surface distinct from XML attributes such as id, href and
# viewBox. The parity test compares this inventory with the native dispatcher.
INLINE_PROPERTIES = (set(GRAPHIC_ATTRS) - {"id", "style"}) | set(MARKER_ATTRS) | set("""
    clip-rule cx cy fill-rule flood-color flood-opacity font-family font-size
    font-style font-weight height mask-type overflow r rx ry stop-color
    stop-opacity text-anchor transform-box transform-origin vector-effect width x y
""".split())
FONT_LIMITS = OrderedDict([
    ("font-weight", "Weights 1–1000 and relative keywords are resolved before platform font matching. Available faces vary; older Android uses regular/bold."),
    ("font-style", "Supports normal, italic and oblique (as italic), not oblique angles."),
    ("font-family", "Ordered local family names; installed fonts, generic names and glyph fallback vary by platform. No web-font loading."),
])
TEXT_PAINT_LIMITS = OrderedDict([
    *FONT_LIMITS.items(),
    ("stroke", "Solid color, currentColor or none on outline glyphs; gradient/pattern strokes and color emoji outlines are not supported. Before Android API 23, a run with different visible fill and outline colors draws the fill only. Harmony uses native paint order for lines that exceed its ordered-paint budget."),
])
LINE_GEOMETRY_ATTRS = ["x1", "y1", "x2", "y2"]
RECT_GEOMETRY_ATTRS = ["x", "y", "rx", "ry", "width", "height"]
CIRCLE_GEOMETRY_ATTRS = ["cx", "cy", "r"]
ELLIPSE_GEOMETRY_ATTRS = ["cx", "cy", "rx", "ry"]
POINTS_ATTRS = ["points"]
PATH_ATTRS = ["d"]


def tag_platform(android: str, ios: str, harmony: str, skity: str) -> dict[str, str]:
    return OrderedDict(
        [
            ("android", android),
            ("ios", ios),
            ("harmony", harmony),
            ("skity", skity),
        ]
    )


@dataclass(frozen=True)
class TagSpec:
    node_class: str
    category: str
    recognized: str
    parsed: str
    rendered: str
    render_mode: str
    platform_ready: dict[str, str]
    supported_attributes: list[str]
    partial_attributes: OrderedDict[str, str]
    parsed_but_not_rendered_attributes: OrderedDict[str, str]
    notes: list[str]
    source_files: list[str]


def smil_spec(tag: str) -> TagSpec:
    # The factories share a parser, not an attribute contract: e.g. <mpath>
    # supplies a path reference, and <set> does not interpolate keyframes.
    attrs = ["id"]
    reference = (
        "Reference a path by #id in the same document."
        if tag == "mpath" else
        "Reference a target by #id in the same document; omitting the reference targets the parent."
    )
    partial = OrderedDict([("href", reference), ("xlink:href", reference)])
    notes = []
    if tag == "mpath":
        notes.append("References a path for its parent animateMotion; it does not animate by itself.")
    else:
        attrs += ["dur", "repeatCount", "repeatDur", "min", "max", "restart", "fill"]
        timing = "Clock offsets, indefinite, and another animation's begin/end are supported; event triggers are not."
        partial.update(begin=timing, end=timing)
        notes.append("Playback requires a host that advances the timeline; a static image shows only one frame.")

    if tag in ("animate", "set", "animateColor", "animateTransform"):
        partial["attributeName"] = {
            "animate": "Only animatable attributes of the target are supported, such as cy on a circle or opacity on a shape.",
            "set": "Sets an animatable attribute of the target to a single value for the active interval.",
            "animateColor": "Use a color-valued attribute of the target, such as fill or stroke.",
            "animateTransform": "Use transform, gradientTransform or patternTransform on an applicable target.",
        }[tag]
    if tag == "set":
        attrs.append("to")
    elif tag != "mpath":
        attrs += ["from", "to", "values", "keyTimes", "keySplines"]
        partial.update(
            by="Requires a value type that supports addition.",
            calcMode="Interpolation depends on the value type; discrete attributes change in steps.",
            additive="Summation requires a value type that supports addition.",
            accumulate="Repeat accumulation requires an additive value type.",
        )
    if tag == "animateTransform":
        partial["type"] = "Use translate, scale, rotate, skewX or skewY with matching numeric parameters."
    if tag == "animateMotion":
        attrs += ["path", "keyPoints", "rotate"]

    return TagSpec(
        node_class="SrSVGAnimation",
        category="animation",
        recognized="yes",
        parsed="yes",
        rendered="partial",
        render_mode="definition",
        platform_ready=tag_platform("partial", "partial", "partial", "partial"),
        supported_attributes=attrs,
        partial_attributes=partial,
        parsed_but_not_rendered_attributes=OrderedDict(),
        notes=notes,
        source_files=[
            "svg/src/parser/SrSVGDOM.cc",
            "svg/src/element/SrSVGAnimation.cc",
            "svg/testing/marker_tests.cc",
        ],
    )


TAG_SPECS: "OrderedDict[str, TagSpec]" = OrderedDict(
    [
        (
            "svg",
            TagSpec(
                node_class="SrSVGSVG",
                category="root-container",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="direct",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=ordered_merge(
                    GROUP_ATTRS,
                    ["viewBox", "preserveAspectRatio"],
                ),
                partial_attributes=OrderedDict(
                    [
                        *FONT_LIMITS.items(),
                        (
                            "width",
                            "The host controls root output size. Nested svg width resolves against the parent user space and defaults to 100%.",
                        ),
                        (
                            "height",
                            "The host controls root output size. Nested svg height resolves against the parent user space and defaults to 100%.",
                        ),
                        (
                            "opacity",
                            "Container opacity is inherited into children instead of using isolated group compositing.",
                        )
                    ]
                ),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[
                    "The host sizes the root. SrSVGSVG::ResolveMapping shares nested viewport transforms between rendering and parent geometry queries.",
                    "CSS transform inside style is handled specially on the root svg node.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGSVG.cc",
                    "svg/src/element/SrSVGContainer.cc",
                    "svg/src/element/SrSVGNode.cc",
                ],
            ),
        ),
        (
            "g",
            TagSpec(
                node_class="SrSVGG",
                category="container",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="direct",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=list(GROUP_ATTRS),
                partial_attributes=OrderedDict(
                    [
                        *FONT_LIMITS.items(),
                        (
                            "opacity",
                            "Group opacity is inherited into children instead of using isolated group compositing.",
                        )
                    ]
                ),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[
                    "Group attributes such as fill, stroke, mask, and color are propagated to child nodes during render.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGContainer.cc",
                    "svg/src/element/SrSVGNode.cc",
                    "svg/include/element/SrSVGG.h",
                ],
            ),
        ),
        (
            "defs",
            TagSpec(
                node_class="SrSVGDefs",
                category="definition-container",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="definition",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=["id"],
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(
                    [
                        (
                            "transform",
                            "Defs is a non-rendering container; its own transform is parsed but not applied as a render step.",
                        )
                    ]
                ),
                notes=[
                    "Defs is used as a non-rendering container for reusable nodes.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGContainer.cc",
                    "svg/src/element/SrSVGNode.cc",
                    "svg/include/element/SrSVGDefs.h",
                ],
            ),
        ),
        (
            "marker",
            TagSpec(
                node_class="SrSVGMarker",
                category="marker-definition",
                recognized="yes",
                parsed="yes",
                rendered="partial",
                render_mode="definition",
                platform_ready=tag_platform("partial", "partial", "partial", "partial"),
                supported_attributes=ordered_merge(
                    GROUP_ATTRS,
                    ["markerWidth", "markerHeight", "markerUnits", "refX", "refY",
                     "orient", "viewBox", "preserveAspectRatio", "overflow"],
                ),
                partial_attributes=OrderedDict([
                    ("fill", "context-fill/context-stroke support solid colors and none; context gradients and patterns are not rendered."),
                    ("stroke", "context-fill/context-stroke support solid colors and none; context gradients and patterns are not rendered."),
                ]),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[
                    "Local url(#id) vertex markers support start, mid, end, inheritance, inline style, auto and auto-start-reverse orientation.",
                    "Markers use their definition's style ancestry; referencing shapes supply colors only through explicit context-fill/context-stroke.",
                    "External marker references and stylesheet rules are unsupported.",
                    "Marker content retains the platform limitations of its child elements, including text, images and filters.",
                    "Eight marker fixtures and 99 reference probes, including three MDN examples, pass on Skity software, iPhone 11/iOS 18.3.1 Core Graphics, and ALN-AL80/OpenHarmony 6.1.0.115 ArkUI snapshots. The original five fixtures and 37 probes also pass on physical Android 10 software and hardware Canvas.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGMarker.cc",
                    "svg/src/element/SrSVGShape.cc",
                    "svg/src/element/SrSVGNode.cc",
                    "svg/include/canvas/SrCanvas.h",
                ],
            ),
        ),
        (
            "rect",
            TagSpec(
                node_class="SrSVGRect",
                category="shape",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="direct",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=ordered_merge(SHAPE_ATTRS, RECT_GEOMETRY_ATTRS),
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGRect.cc",
                    "svg/src/element/SrSVGShape.cc",
                    "svg/src/element/SrSVGNode.cc",
                ],
            ),
        ),
        (
            "circle",
            TagSpec(
                node_class="SrSVGCircle",
                category="shape",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="direct",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=ordered_merge(SHAPE_ATTRS, CIRCLE_GEOMETRY_ATTRS),
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGCircle.cc",
                    "svg/src/element/SrSVGShape.cc",
                    "svg/src/element/SrSVGNode.cc",
                ],
            ),
        ),
        (
            "ellipse",
            TagSpec(
                node_class="SrSVGEllipse",
                category="shape",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="direct",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=ordered_merge(SHAPE_ATTRS, ELLIPSE_GEOMETRY_ATTRS),
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGEllipse.cc",
                    "svg/src/element/SrSVGShape.cc",
                    "svg/src/element/SrSVGNode.cc",
                ],
            ),
        ),
        (
            "line",
            TagSpec(
                node_class="SrSVGLine",
                category="shape",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="direct",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=ordered_merge(
                    SHAPE_ATTRS,
                    LINE_GEOMETRY_ATTRS,
                ),
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(
                    [
                        (
                            "fill",
                            "Line rendering only issues a draw call when stroke is present.",
                        ),
                        (
                            "fill-rule",
                            "Line rendering is stroke-driven; fill-rule does not affect the output.",
                        ),
                    ]
                ),
                notes=[
                    "A line is effectively stroke-only in the current renderer.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGLine.cc",
                    "svg/src/element/SrSVGShape.cc",
                    "svg/src/element/SrSVGNode.cc",
                ],
            ),
        ),
        (
            "polygon",
            TagSpec(
                node_class="SrSVGPolygon",
                category="shape",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="direct",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=ordered_merge(SHAPE_ATTRS, POINTS_ATTRS),
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGPolygon.cc",
                    "svg/src/element/SrSVGShape.cc",
                    "svg/src/element/SrSVGNode.cc",
                ],
            ),
        ),
        (
            "polyline",
            TagSpec(
                node_class="SrSVGPolyLine",
                category="shape",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="direct",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=ordered_merge(SHAPE_ATTRS, POINTS_ATTRS),
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGPolyLine.cc",
                    "svg/src/element/SrSVGShape.cc",
                    "svg/src/element/SrSVGNode.cc",
                ],
            ),
        ),
        (
            "path",
            TagSpec(
                node_class="SrSVGPath",
                category="shape",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="direct",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=ordered_merge(SHAPE_ATTRS, PATH_ATTRS),
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=["Supply path data via the XML d attribute, not the CSS d property."],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGPath.cc",
                    "svg/src/element/SrSVGShape.cc",
                    "svg/src/element/SrSVGNode.cc",
                ],
            ),
        ),
        (
            "use",
            TagSpec(
                node_class="SrSVGUse",
                category="reference",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="direct",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=ordered_merge(
                    [
                        "id",
                        "href",
                        "xlink:href",
                        "x",
                        "y",
                        "fill",
                        "clip-rule",
                        "stroke",
                        "stroke-width",
                        "stroke-dasharray",
                        "stroke-dashoffset",
                        "stroke-linecap",
                        "stroke-linejoin",
                        "stroke-miterlimit",
                        "fill-opacity",
                        "stroke-opacity",
                        "clip-path",
                        "mask",
                        "filter",
                        "transform",
                        "color",
                        "style",
                    ],
                    MARKER_ATTRS,
                ),
                partial_attributes=FONT_LIMITS.copy(),
                parsed_but_not_rendered_attributes=OrderedDict(
                    [
                        (
                            "width",
                            "Width is parsed but not used by SrSVGUse::renderRealNode().",
                        ),
                        (
                            "height",
                            "Height is parsed but not used by SrSVGUse::renderRealNode().",
                        ),
                        (
                            "opacity",
                            "Opacity is parsed on use but is not forwarded to the referenced node.",
                        ),
                    ]
                ),
                notes=[
                    "SrSVGUse::InstanceTransform includes the instance translation before clipping and expansion of the referenced node.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGUse.cc",
                    "svg/src/element/SrSVGNode.cc",
                ],
            ),
        ),
        (
            "image",
            TagSpec(
                node_class="SrSVGImage",
                category="image",
                recognized="yes",
                parsed="yes",
                rendered="partial",
                render_mode="direct",
                platform_ready=tag_platform("partial", "partial", "partial", "partial"),
                supported_attributes=[
                    "id",
                    "href",
                    "xlink:href",
                    "preserveAspectRatio",
                    "transform",
                    "style",
                ],
                partial_attributes=OrderedDict(
                    [
                        (
                            "x",
                            "Image geometry uses shared length conversion; numeric and percentage cases have Chrome coverage, while other length units need broader coverage.",
                        ),
                        (
                            "y",
                            "Image geometry uses shared length conversion; numeric and percentage cases have Chrome coverage, while other length units need broader coverage.",
                        ),
                        (
                            "width",
                            "Image geometry uses shared length conversion; numeric and percentage cases have Chrome coverage, while other length units need broader coverage.",
                        ),
                        (
                            "height",
                            "Image geometry uses shared length conversion; numeric and percentage cases have Chrome coverage, while other length units need broader coverage.",
                        ),
                        (
                            "opacity",
                            "Image opacity reaches DrawImage(), but compositing combinations need broader runtime coverage.",
                        ),
                        (
                            "clip-path",
                            "Image supplies rectangular bounds through AsPath(); transformed clipping combinations need broader coverage.",
                        ),
                    ]
                ),
                parsed_but_not_rendered_attributes=OrderedDict(
                    [
                        (
                            "fill",
                            "Image drawing bypasses shape fill and stroke state and calls DrawImage() directly.",
                        ),
                        (
                            "stroke",
                            "Image drawing bypasses shape fill and stroke state and calls DrawImage() directly.",
                        ),
                        (
                            "fill-opacity",
                            "Image drawing does not consume fill or stroke opacity.",
                        ),
                        (
                            "stroke-opacity",
                            "Image drawing does not consume fill or stroke opacity.",
                        ),
                    ]
                ),
                notes=[
                    "Android, iOS, Harmony, and Skity can draw images when the embedding app provides an image callback, fetcher, or resource manager.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGImage.cc",
                    "svg/platform/android/src/main/cpp/SrAndroidCanvas.cc",
                    "svg/platform/iOS/SrIOSCanvas.mm",
                    "svg/platform/skity/SrSkityCanvas.cc",
                    "svg/platform/harmony/servalsvg/src/main/cpp/platform/harmony/sr_harmony_canvas.cc",
                ],
            ),
        ),
        (
            "text",
            TagSpec(
                node_class="SrSVGText",
                category="text",
                recognized="yes",
                parsed="yes",
                rendered="partial",
                render_mode="direct",
                platform_ready=tag_platform("partial", "partial", "partial", "partial"),
                supported_attributes=[
                    "id",
                    "fill",
                    "color",
                    "font-size",
                    "x",
                    "y",
                    "text-anchor",
                    "transform",
                    "style",
                    "opacity",
                    "fill-opacity",
                    "stroke-width",
                    "stroke-opacity",
                ],
                partial_attributes=TEXT_PAINT_LIMITS.copy(),
                parsed_but_not_rendered_attributes=OrderedDict(
                    [
                        *((key, "Custom stroke caps, joins and dashes are not applied to text.")
                          for key in ("stroke-linecap", "stroke-linejoin", "stroke-dasharray", "stroke-dashoffset")),
                        (
                            "clip-path",
                            "Text does not provide a real AsPath() implementation for clip-path geometry.",
                        ),
                    ]
                ),
                notes=[
                    "Android, iOS, Harmony, and Skity have paragraph bridges.",
                    "Skity measures glyph advances and draws Skity text blobs with system font fallback. The builder maps code points to glyphs in input order.",
                    "Software rendering of color glyph fill-opacity depends on the linked Skity version.",
                    "Text uses a single paragraph with alphabetic baseline positioning and start/middle/end anchoring.",
                    "Nested tspan inherits fill, color, font size, and fill opacity; text opacity is composed as a whole layer.",
                    "Text fill supports solid colors and currentColor; gradient and pattern text fills are not supported.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGText.cc",
                    "svg/platform/android/src/main/cpp/SrAndroidParagraphFactory.cc",
                    "svg/platform/iOS/SrIOSParagraph.mm",
                    "svg/include/platform/skity/SrSkityParagraph.h",
                    "svg/platform/skity/SrSkityParagraph.cc",
                    "svg/testing/skity/text_runner.mm",
                    "svg/include/platform/harmony/sr_harmony_paragraph.h",
                    "svg/platform/harmony/servalsvg/src/main/cpp/platform/harmony/sr_harmony_paragraph.cc",
                ],
            ),
        ),
        (
            "tspan",
            TagSpec(
                node_class="SrSVGTextSpan",
                category="text-span",
                recognized="yes",
                parsed="yes",
                rendered="partial",
                render_mode="direct",
                platform_ready=tag_platform("partial", "partial", "partial", "partial"),
                supported_attributes=[
                    "id",
                    "fill",
                    "color",
                    "font-size",
                    "style",
                    "fill-opacity",
                    "stroke-width",
                    "stroke-opacity",
                ],
                partial_attributes=TEXT_PAINT_LIMITS.copy(),
                parsed_but_not_rendered_attributes=OrderedDict(
                    [
                        (
                            "transform",
                            "TSpan inherits generic node parsing but the paragraph builder does not apply per-span transforms.",
                        ),
                        *((key, "Custom stroke caps, joins and dashes are not applied to text.")
                          for key in ("stroke-linecap", "stroke-linejoin", "stroke-dasharray", "stroke-dashoffset")),
                        (
                            "opacity",
                            "Current text rendering does not apply the generic opacity pipeline per span.",
                        ),
                    ]
                ),
                notes=[
                    "TSpan support is limited to paragraph text style accumulation.",
                    "Unspecified fill, color, font size, and fill opacity inherit from the enclosing text span.",
                    "Software rendering of color glyph fill-opacity depends on the linked Skity version.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGText.cc",
                    "svg/include/element/SrSVGText.h",
                ],
            ),
        ),
        (
            "linearGradient",
            TagSpec(
                node_class="SrSVGLinearGradient",
                category="gradient-definition",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="definition",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=[
                    "id",
                    "color",
                    "stop-color",
                    "gradientTransform",
                    "spreadMethod",
                    "x1",
                    "x2",
                    "y1",
                    "y2",
                    "gradientUnits",
                ],
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[
                    "Linear gradients are materialized through the canvas UpdateLinearGradient() bridge and then referenced via url(#id).",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGLinearGradient.cc",
                    "svg/platform/android/src/main/java/SVGRender.java",
                    "svg/platform/iOS/SrIOSCanvas.mm",
                    "svg/platform/harmony/servalsvg/sr_harmony_canvas.cc",
                    "svg/platform/skity/SrSkityCanvas.cc",
                ],
            ),
        ),
        (
            "radialGradient",
            TagSpec(
                node_class="SrSVGRadialGradient",
                category="gradient-definition",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="definition",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=[
                    "id",
                    "color",
                    "stop-color",
                    "gradientTransform",
                    "gradientUnits",
                    "spreadMethod",
                    "cx",
                    "cy",
                    "r",
                    "fx",
                    "fy",
                ],
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[
                    "Android ignores a distinct radial-gradient focus point in the final shader and uses cx/cy for the center.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGRadialGradient.cc",
                    "svg/platform/android/src/main/java/SVGRender.java",
                    "svg/platform/iOS/SrIOSCanvas.mm",
                    "svg/platform/harmony/servalsvg/sr_harmony_canvas.cc",
                    "svg/platform/skity/SrSkityCanvas.cc",
                ],
            ),
        ),
        (
            "pattern",
            TagSpec(
                node_class="SrSVGPattern",
                category="pattern-definition",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="definition",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=[
                    "id",
                    "x",
                    "y",
                    "width",
                    "height",
                    "patternUnits",
                    "patternContentUnits",
                    "patternTransform",
                    "viewBox",
                    "preserveAspectRatio",
                    "href",
                    "xlink:href",
                ],
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[
                    "Pattern definitions are resolved lazily when shapes reference url(#pattern-id).",
                    "All current backends support vector pattern fill and stroke through resolver-driven tile rendering.",
                    "Percentages in pattern content use the referencing SVG viewport, independently of patternContentUnits and the pattern's viewBox transform.",
                    "Images in pattern fills and strokes use the host app's image loading support, including its remote resource and domain policies.",
                    "Pattern stroke participates in vector-effect=\"non-scaling-stroke\" through device-space stroke clipping.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGPattern.cc",
                    "svg/src/element/SrSVGPatternResolver.cc",
                    "svg/src/element/SrSVGNode.cc",
                    "svg/platform/android/src/main/cpp/SrAndroidCanvas.cc",
                    "svg/platform/iOS/SrIOSCanvas.mm",
                    "svg/platform/harmony/servalsvg/src/main/cpp/platform/harmony/sr_harmony_canvas.cc",
                    "svg/include/platform/skity/SrSkityCanvas.h",
                    "svg/platform/skity/SrSkityCanvas.cc",
                ],
            ),
        ),
        (
            "stop",
            TagSpec(
                node_class="SrSVGStop",
                category="gradient-stop",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="definition",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=["offset", "color", "stop-color", "stop-opacity", "style"],
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[
                    "Stops default to black. currentColor uses the stop's effective color. Explicit inherit reads the gradient's stop-color.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGStop.cc",
                    "svg/src/element/SrSVGLinearGradient.cc",
                    "svg/src/element/SrSVGRadialGradient.cc",
                ],
            ),
        ),
        (
            "clipPath",
            TagSpec(
                node_class="SrSVGClipPath",
                category="clip-definition",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="definition",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=["id", "clipPathUnits", "clip-rule"],
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(
                    [
                        (
                            "transform",
                            "ClipPath inherits container parsing, but its AsPath() path union does not apply the container transform.",
                        )
                    ]
                ),
                notes=[
                    "SrSVGNode::OnPrepareToRender applies the clip in local coordinates. Group clips apply once unless a child explicitly requests inheritance.",
                    "Children inherit clip-rule unless they override it. Each silhouette is filled before the siblings are unioned; fill-rule controls ordinary painting, not clipping.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGClipPath.cc",
                    "svg/src/element/SrSVGNode.cc",
                ],
            ),
        ),
        (
            "mask",
            TagSpec(
                node_class="SrSVGMask",
                category="mask-definition",
                recognized="yes",
                parsed="yes",
                rendered="yes",
                render_mode="definition",
                platform_ready=tag_platform("full", "full", "full", "full"),
                supported_attributes=[
                    "id",
                    "mask-type",
                    "maskUnits",
                    "maskContentUnits",
                    "x",
                    "y",
                    "width",
                    "height",
                    "transform",
                ],
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[
                    "Mask rendering uses SaveLayer plus destination-in compositing on all current backends.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGMask.cc",
                    "svg/src/element/SrSVGNode.cc",
                    "svg/platform/android/src/main/java/SVGRender.java",
                    "svg/platform/iOS/SrIOSCanvas.mm",
                    "svg/platform/harmony/servalsvg/sr_harmony_canvas.cc",
                    "svg/platform/skity/SrSkityCanvas.cc",
                ],
            ),
        ),
        (
            "filter",
            TagSpec(
                node_class="SrSVGFilter",
                category="filter-definition",
                recognized="yes",
                parsed="yes",
                rendered="partial",
                render_mode="definition",
                platform_ready=tag_platform("none", "none", "none", "partial"),
                supported_attributes=[
                    "id",
                    "x",
                    "y",
                    "width",
                    "height",
                    "filterUnits",
                    "primitiveUnits",
                ],
                partial_attributes=OrderedDict(
                    [
                        (
                            "primitiveUnits",
                            "Primitive units are resolved into the shared FilterModel, but execution still depends on backend-supported filter primitives.",
                        ),
                    ]
                ),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[
                    "The shared SVG layer resolves the W3C filter region and builds a FilterModel for filter primitives.",
                    "Filter execution only happens when the canvas backend supports the generated FilterModel.",
                    "At present only Skity exposes a runtime filter executor, and it is limited to single-input linear chains.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGFilter.cc",
                    "svg/src/element/SrSVGNode.cc",
                    "svg/include/canvas/SrCanvas.h",
                    "svg/include/platform/skity/SrSkityCanvas.h",
                    "svg/platform/skity/SrSkityCanvas.cc",
                ],
            ),
        ),
        (
            "feGaussianBlur",
            TagSpec(
                node_class="SrSVGFeGaussianBlur",
                category="filter-primitive",
                recognized="yes",
                parsed="yes",
                rendered="partial",
                render_mode="definition",
                platform_ready=tag_platform("none", "none", "none", "partial"),
                supported_attributes=[
                    "stdDeviation",
                    "in",
                    "result",
                    "x",
                    "y",
                    "width",
                    "height",
                ],
                partial_attributes=OrderedDict(
                    [
                        (
                            "in",
                            "Filter graph input is resolved in the shared FilterModel, but Skity currently executes only SourceGraphic-rooted single-input linear chains.",
                        ),
                        (
                            "result",
                            "Filter result chaining is resolved in the shared FilterModel, but backend execution is still limited to supported linear chains.",
                        ),
                        (
                            "x",
                            "Primitive subregions are resolved in the shared FilterModel, but Skity currently executes only primitives whose subregion equals the filter region.",
                        ),
                        (
                            "y",
                            "Primitive subregions are resolved in the shared FilterModel, but Skity currently executes only primitives whose subregion equals the filter region.",
                        ),
                        (
                            "width",
                            "Primitive subregions are resolved in the shared FilterModel, but Skity currently executes only primitives whose subregion equals the filter region.",
                        ),
                        (
                            "height",
                            "Primitive subregions are resolved in the shared FilterModel, but Skity currently executes only primitives whose subregion equals the filter region.",
                        ),
                    ]
                ),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[
                    "Skity can execute feGaussianBlur in supported single-input linear chains.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGFilterPrimitives.cc",
                    "svg/platform/skity/SrSkityCanvas.cc",
                ],
            ),
        ),
        (
            "feOffset",
            TagSpec(
                node_class="SrSVGFeOffset",
                category="filter-primitive",
                recognized="yes",
                parsed="yes",
                rendered="partial",
                render_mode="definition",
                platform_ready=tag_platform("none", "none", "none", "partial"),
                supported_attributes=[
                    "dx",
                    "dy",
                    "in",
                    "result",
                    "x",
                    "y",
                    "width",
                    "height",
                ],
                partial_attributes=OrderedDict(
                    [
                        (
                            "in",
                            "Filter graph input is resolved in the shared FilterModel, but Skity currently executes only SourceGraphic-rooted single-input linear chains.",
                        ),
                        (
                            "result",
                            "Filter result chaining is resolved in the shared FilterModel, but backend execution is still limited to supported linear chains.",
                        ),
                        (
                            "x",
                            "Primitive subregions are resolved in the shared FilterModel, but Skity currently executes only primitives whose subregion equals the filter region.",
                        ),
                        (
                            "y",
                            "Primitive subregions are resolved in the shared FilterModel, but Skity currently executes only primitives whose subregion equals the filter region.",
                        ),
                        (
                            "width",
                            "Primitive subregions are resolved in the shared FilterModel, but Skity currently executes only primitives whose subregion equals the filter region.",
                        ),
                        (
                            "height",
                            "Primitive subregions are resolved in the shared FilterModel, but Skity currently executes only primitives whose subregion equals the filter region.",
                        ),
                    ]
                ),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[
                    "Skity can execute feOffset in supported single-input linear chains.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGFilterPrimitives.cc",
                    "svg/platform/skity/SrSkityCanvas.cc",
                ],
            ),
        ),
        (
            "feColorMatrix",
            TagSpec(
                node_class="SrSVGFeColorMatrix",
                category="filter-primitive",
                recognized="yes",
                parsed="yes",
                rendered="partial",
                render_mode="definition",
                platform_ready=tag_platform("none", "none", "none", "partial"),
                supported_attributes=[
                    "type",
                    "values",
                    "in",
                    "result",
                    "x",
                    "y",
                    "width",
                    "height",
                ],
                partial_attributes=OrderedDict(
                    [
                        (
                            "type",
                            "Skity executes matrix and luminanceToAlpha color matrices in supported linear chains; other color matrix types are parsed but not executed.",
                        ),
                        (
                            "in",
                            "Filter graph input is resolved in the shared FilterModel, but Skity currently executes only SourceGraphic-rooted single-input linear chains.",
                        ),
                        (
                            "result",
                            "Filter result chaining is resolved in the shared FilterModel, but backend execution is still limited to supported linear chains.",
                        ),
                        (
                            "x",
                            "Primitive subregions are resolved in the shared FilterModel, but Skity currently executes only primitives whose subregion equals the filter region.",
                        ),
                        (
                            "y",
                            "Primitive subregions are resolved in the shared FilterModel, but Skity currently executes only primitives whose subregion equals the filter region.",
                        ),
                        (
                            "width",
                            "Primitive subregions are resolved in the shared FilterModel, but Skity currently executes only primitives whose subregion equals the filter region.",
                        ),
                        (
                            "height",
                            "Primitive subregions are resolved in the shared FilterModel, but Skity currently executes only primitives whose subregion equals the filter region.",
                        ),
                    ]
                ),
                parsed_but_not_rendered_attributes=OrderedDict(),
                notes=[
                    "Skity can execute feColorMatrix in supported single-input linear chains.",
                ],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGFilterPrimitives.cc",
                    "svg/platform/skity/SrSkityCanvas.cc",
                ],
            ),
        ),
        (
            "feComposite",
            TagSpec(
                node_class="SrSVGFeComposite",
                category="filter-primitive",
                recognized="yes",
                parsed="yes",
                rendered="no",
                render_mode="definition",
                platform_ready=tag_platform("none", "none", "none", "none"),
                supported_attributes=[],
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(
                    [
                        ("in", "Filter input graph selection is captured in the shared FilterModel but no backend executes feComposite yet."),
                        ("in2", "Composite inputs are captured in the shared FilterModel but no backend executes feComposite yet."),
                        ("operator", "Composite operator is captured in the shared FilterModel but no backend executes feComposite yet."),
                        ("k1", "Arithmetic coefficients are captured in the shared FilterModel but no backend executes feComposite yet."),
                        ("k2", "Arithmetic coefficients are captured in the shared FilterModel but no backend executes feComposite yet."),
                        ("k3", "Arithmetic coefficients are captured in the shared FilterModel but no backend executes feComposite yet."),
                        ("k4", "Arithmetic coefficients are captured in the shared FilterModel but no backend executes feComposite yet."),
                        ("result", "Filter result chaining is captured in the shared FilterModel but no backend executes feComposite yet."),
                        ("x", "Primitive subregions are captured in the shared FilterModel but no backend executes feComposite yet."),
                        ("y", "Primitive subregions are captured in the shared FilterModel but no backend executes feComposite yet."),
                        ("width", "Primitive subregions are captured in the shared FilterModel but no backend executes feComposite yet."),
                        ("height", "Primitive subregions are captured in the shared FilterModel but no backend executes feComposite yet."),
                    ]
                ),
                notes=[],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGFilterPrimitives.cc",
                ],
            ),
        ),
        (
            "feBlend",
            TagSpec(
                node_class="SrSVGFeBlend",
                category="filter-primitive",
                recognized="yes",
                parsed="yes",
                rendered="no",
                render_mode="definition",
                platform_ready=tag_platform("none", "none", "none", "none"),
                supported_attributes=[],
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(
                    [
                        ("in", "Filter input graph selection is captured in the shared FilterModel but no backend executes feBlend yet."),
                        ("in2", "Blend inputs are captured in the shared FilterModel but no backend executes feBlend yet."),
                        ("mode", "Blend mode is captured in the shared FilterModel but no backend executes feBlend yet."),
                        ("result", "Filter result chaining is captured in the shared FilterModel but no backend executes feBlend yet."),
                        ("x", "Primitive subregions are captured in the shared FilterModel but no backend executes feBlend yet."),
                        ("y", "Primitive subregions are captured in the shared FilterModel but no backend executes feBlend yet."),
                        ("width", "Primitive subregions are captured in the shared FilterModel but no backend executes feBlend yet."),
                        ("height", "Primitive subregions are captured in the shared FilterModel but no backend executes feBlend yet."),
                    ]
                ),
                notes=[],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGFilterPrimitives.cc",
                ],
            ),
        ),
        (
            "feFlood",
            TagSpec(
                node_class="SrSVGFeFlood",
                category="filter-primitive",
                recognized="yes",
                parsed="yes",
                rendered="no",
                render_mode="definition",
                platform_ready=tag_platform("none", "none", "none", "none"),
                supported_attributes=[],
                partial_attributes=OrderedDict(),
                parsed_but_not_rendered_attributes=OrderedDict(
                    [
                        ("flood-color", "The shared filter model resolves flood-color including currentColor. No backend executes feFlood."),
                        ("flood-opacity", "Flood opacity is captured in the shared FilterModel but no backend executes feFlood yet."),
                        ("in", "Filter input graph selection is captured in the shared FilterModel but no backend executes feFlood yet."),
                        ("result", "Filter result chaining is captured in the shared FilterModel but no backend executes feFlood yet."),
                        ("x", "Primitive subregions are captured in the shared FilterModel but no backend executes feFlood yet."),
                        ("y", "Primitive subregions are captured in the shared FilterModel but no backend executes feFlood yet."),
                        ("width", "Primitive subregions are captured in the shared FilterModel but no backend executes feFlood yet."),
                        ("height", "Primitive subregions are captured in the shared FilterModel but no backend executes feFlood yet."),
                    ]
                ),
                notes=[],
                source_files=[
                    "svg/src/parser/SrSVGDOM.cc",
                    "svg/src/element/SrSVGFilterPrimitives.cc",
                ],
            ),
        ),
    ]
)
for tag in ("animate", "animateTransform", "animateColor", "animateMotion", "mpath", "set"):
    TAG_SPECS[tag] = smil_spec(tag)


def parse_parser_entries() -> OrderedDict[str, str]:
    content = PARSER_FILE.read_text(encoding="utf-8")
    tags = dict(re.findall(
        r'if \(!strcmp\(name, "([^"]+)"\)\)\s+return Tag::(\w+);', content
    ))
    # Join the name registry to concrete factories, including named factories
    # such as MakeAnimateTransform. Never silently discard a registered tag.
    classes = dict(re.findall(
        r'case Tag::(\w+):\s+node = element::(\w+)::Make\w*\(\);', content
    ))
    missing = sorted(name for name, tag in tags.items() if tag not in classes)
    if missing:
        raise RuntimeError("Missing parser factories: " + ", ".join(missing))
    return OrderedDict((name, classes[tag]) for name, tag in tags.items())


def parse_local_attributes(file_path: Path) -> list[str]:
    content = file_path.read_text(encoding="utf-8")
    # The marker shorthand and longhands share one dispatch branch.
    attrs = []
    for match in re.finditer(r'strcmp\(name, "([^"]+)"\)|IsMarkerProperty\(name\)', content):
        if match.group(1):
            attrs.append(match.group(1))
        else:
            attrs.extend(MARKER_ATTRS)
    attrs.extend(re.findall(r'strcmp\("([^"]+)", name\)', content))
    return ordered_unique(attrs)


def collect_example_hits(tag: str) -> list[str]:
    pattern = re.compile(rf"<\s*{re.escape(tag)}(?:[\s>/])")
    hits: list[str] = []
    ignored_parts = {"build", "intermediates"}
    for base_dir in EXAMPLE_DIRS:
        if not base_dir.exists():
            continue
        for file_path in sorted(base_dir.rglob("*.svg")):
            relative_path = file_path.relative_to(ROOT)
            if ignored_parts.intersection(relative_path.parts):
                continue
            try:
                text = file_path.read_text(encoding="utf-8")
            except UnicodeDecodeError:
                continue
            if pattern.search(text):
                hits.append(relative_path.as_posix())
    return hits


def validate_specs() -> tuple[OrderedDict[str, str], dict[str, list[str]]]:
    parser_entries = parse_parser_entries()
    parser_tags = set(parser_entries)
    spec_tags = set(TAG_SPECS)

    missing_from_specs = sorted(parser_tags - spec_tags)
    missing_from_parser = sorted(spec_tags - parser_tags)

    if missing_from_specs or missing_from_parser:
        messages = []
        if missing_from_specs:
            messages.append(f"missing spec entries: {', '.join(missing_from_specs)}")
        if missing_from_parser:
            messages.append(f"missing parser entries: {', '.join(missing_from_parser)}")
        raise RuntimeError("Tag spec drift detected: " + "; ".join(messages))

    for tag, node_class in parser_entries.items():
        expected = TAG_SPECS[tag].node_class
        if node_class != expected:
            raise RuntimeError(
                f"Parser node class drift for <{tag}>: expected {expected}, got {node_class}"
            )

    local_attr_map: dict[str, list[str]] = {}
    for file_path in sorted(ELEMENT_DIR.glob("*.cc")):
        local_attr_map[file_path.name] = parse_local_attributes(file_path)

    return parser_entries, local_attr_map


def build_audit_matrix() -> OrderedDict[str, object]:
    parser_entries, local_attr_map = validate_specs()

    tags = OrderedDict()
    for tag, spec in TAG_SPECS.items():
        evidence = OrderedDict(
            [
                ("parser_entry", "svg/src/parser/SrSVGDOM.cc"),
                ("source_files", spec.source_files),
                (
                    "local_attribute_extracts",
                    OrderedDict(
                        [
                            (name, local_attr_map.get(Path(name).name, []))
                            for name in spec.source_files
                            if name.startswith("svg/src/element/")
                        ]
                    ),
                ),
            ]
        )

        tag_data = OrderedDict(
            [
                ("node_class", parser_entries[tag]),
                ("category", spec.category),
                (
                    "status",
                    OrderedDict(
                        [
                            ("recognized", spec.recognized),
                            ("parsed", spec.parsed),
                            ("rendered", spec.rendered),
                            ("render_mode", spec.render_mode),
                        ]
                    ),
                ),
                ("platform_ready", spec.platform_ready),
                (
                    "attributes",
                    OrderedDict(
                        [
                            ("supported", spec.supported_attributes),
                            ("partial", spec.partial_attributes),
                            ("parsed_but_not_rendered", spec.parsed_but_not_rendered_attributes),
                        ]
                    ),
                ),
                ("notes", spec.notes),
                ("examples", collect_example_hits(tag)),
                ("evidence", evidence),
            ]
        )
        tags[tag] = tag_data

    return OrderedDict(
        [
            ("schema_version", 2),
            ("generator", "svg/tools/svg_support_audit.py"),
            ("role", "internal_audit_matrix"),
            (
                "support_levels",
                OrderedDict(
                    [
                        ("recognized", "parser can instantiate the node"),
                        ("parsed", "attributes are captured into node state"),
                        ("rendered", "current render path uses the node meaningfully"),
                        ("platform_ready", "backend-specific readiness: full, partial, or none"),
                    ]
                ),
            ),
            (
                "platform_capabilities",
                OrderedDict(
                    [
                        (
                            "android",
                            [
                                "Core shapes, gradients, masks, clip paths, and text have dedicated bridges.",
                                "Filters are not executed because the Android canvas backend does not override SupportsFilters().",
                                "Image rendering depends on a ResourceManager callback.",
                            ],
                        ),
                        (
                            "ios",
                            [
                                "Core shapes, gradients, masks, clip paths, and text have Quartz/TextKit implementations.",
                                "Filters are not executed because the iOS canvas backend does not override SupportsFilters().",
                                "Image rendering depends on an image callback.",
                            ],
                        ),
                        (
                            "harmony",
                            [
                                "Core shapes, gradients, masks, and clip paths are implemented.",
                                "Image rendering depends on the host image fetcher and PixelMap cache.",
                                "Basic text and nested tspan use NativeDrawing typography, alphabetic baselines, and text-anchor offsets.",
                                "Filters are not executed because the Harmony canvas backend does not override SupportsFilters().",
                            ],
                        ),
                        (
                            "skity",
                            [
                                "Core shapes, gradients, masks, clip paths, and image rendering are implemented.",
                                "Single-line paragraphs draw Skity text blobs with system font fallback and solid glyph outlines; complex shaping and bidirectional layout are limited.",
                                "Filter execution consumes the shared FilterModel but is limited to supported single-input linear chains.",
                            ],
                        ),
                    ]
                ),
            ),
            (
                "global_notes",
                [
                    "Inline style support is property-by-property. A style declaration only works when its property is parsed by the receiving node.",
                    INLINE_PRIORITY_CAVEAT,
                    "A tag being recognized by the parser does not imply full spec support.",
                    "The repository currently relies more on sample SVG assets than on engine-level unit tests for SVG behavior.",
                ],
            ),
            ("tags", tags),
        ]
    )


def public_platform_status(audit_status: str) -> str:
    return PUBLIC_PLATFORM_STATUS[audit_status]


def public_tag_support(tag_info: OrderedDict[str, object]) -> str:
    rendered = tag_info["status"]["rendered"]
    platform_states = set(tag_info["platform_ready"].values())
    if rendered == "no":
        return "unsupported"
    if rendered == "partial":
        return "partial"
    if platform_states == {"full"}:
        return "supported"
    return "partial"


def public_global_caveats() -> list[str]:
    return [
        "Only the tags and attributes listed here are part of the public support contract.",
        INLINE_PRIORITY_CAVEAT,
        "Unlisted attributes should be treated as unsupported until the expert workflow audits and publishes them.",
        "Platform differences are part of the support answer. Do not collapse them into a single optimistic claim.",
    ]


def sanitize_public_text(text: str) -> str:
    sanitized = text
    for original, replacement in PUBLIC_TEXT_REPLACEMENTS.items():
        sanitized = sanitized.replace(original, replacement)
    sanitized = sanitized.replace("SupportsFilters()", "runtime filter support")
    sanitized = sanitized.replace("AsPath()", "path conversion")
    sanitized = sanitized.replace("onDraw()", "the current rendering path")
    sanitized = re.sub(r"Sr[A-Za-z0-9_:]+(?:\(\))?", "the current renderer", sanitized)
    sanitized = re.sub(r"Draw[A-Za-z0-9_]+\(\)", "the current drawing path", sanitized)
    sanitized = re.sub(r"Update[A-Za-z0-9_]+\(\)", "the current renderer bridge", sanitized)
    return sanitized


def sanitize_public_attr_map(attr_map: OrderedDict[str, str]) -> OrderedDict[str, str]:
    return OrderedDict((attr, sanitize_public_text(reason)) for attr, reason in attr_map.items())


def build_support_matrix() -> OrderedDict[str, object]:
    audit_matrix = build_audit_matrix()
    tags = OrderedDict()

    for tag, tag_info in audit_matrix["tags"].items():
        tags[tag] = OrderedDict(
            [
                ("support", public_tag_support(tag_info)),
                (
                    "platforms",
                    OrderedDict(
                        (platform, public_platform_status(status))
                        for platform, status in tag_info["platform_ready"].items()
                    ),
                ),
                ("supported_attributes", tag_info["attributes"]["supported"]),
                (
                    "partially_supported_attributes",
                    sanitize_public_attr_map(tag_info["attributes"]["partial"]),
                ),
                (
                    "unsupported_attributes",
                    sanitize_public_attr_map(tag_info["attributes"]["parsed_but_not_rendered"]),
                ),
                (
                    "caveats",
                    [
                        note
                        for note in ordered_unique(
                            sanitize_public_text(note) for note in tag_info["notes"]
                        )
                        if note
                    ],
                ),
            ]
        )

    return OrderedDict(
        [
            ("schema_version", 2),
            ("generator", "svg/tools/svg_support_audit.py"),
            ("role", "public_support_contract"),
            (
                "support_classes",
                OrderedDict(
                    [
                        (
                            "supported",
                            "Supported for the listed platforms when used with the documented attribute set.",
                        ),
                        (
                            "partial",
                            "Available with backend limits, semantic caveats, or reduced attribute coverage.",
                        ),
                        ("unsupported", "Not part of the supported surface."),
                    ]
                ),
            ),
            (
                "platform_classes",
                OrderedDict(
                    [
                        ("supported", "Available on this backend"),
                        ("partial", "Available with backend-specific caveats"),
                        ("unsupported", "Not available on this backend"),
                    ]
                ),
            ),
            (
                "policy",
                OrderedDict(
                    [
                        (
                            "tag_rule",
                            "Only tags listed in this file are claimed by the public serval-svg skill.",
                        ),
                        (
                            "attribute_rule",
                            "Only attributes listed under supported_attributes or partially_supported_attributes are claimed. Unlisted attributes are not part of the public contract.",
                        ),
                    ]
                ),
            ),
            ("global_caveats", public_global_caveats()),
            ("tags", tags),
        ]
    )


def canonicalize_attr_name(attr_name: str) -> str:
    if attr_name.startswith("{"):
        uri, local = attr_name[1:].split("}", 1)
        if "xlink" in uri and local == "href":
            return "xlink:href"
        return local
    return attr_name


def canonicalize_tag(tag_name: str) -> str:
    if tag_name.startswith("{"):
        return tag_name.split("}", 1)[1]
    return tag_name


def inline_properties(style: str):
    """Keep a top-level priority flag for diagnostics; quoted/function content is data."""
    chars, closers = [], []
    quote, colon, bang, invalid = "", -1, -1, False
    i = 0
    while i <= len(style):
        char = style[i] if i < len(style) else ";"
        i += 1
        if char == "\\" and i < len(style):
            chars.extend((char, style[i]))
            i += 1
            continue
        elif quote:
            if char == quote:
                quote = ""
            elif char in "\r\n\f":
                quote, invalid = "", True
        elif char == "/" and style[i:i+1] == "*":
            end = style.find("*/", i + 1)
            chars.append(" ")
            i = len(style) if end == -1 else end + 2
            continue
        elif char in "\"'":
            quote = char
        elif char in "([{":
            closers.append({"(": ")", "[": "]", "{": "}"}[char])
        elif char in ")]}":
            if closers and char == closers[-1]:
                closers.pop()
            else:
                invalid = True
        elif not closers:
            if char == ";":
                item = "".join(chars)
                if not invalid and colon >= 0 and (bang < 0 or
                        (bang > colon and item[bang+1:].strip().lower() == "important")):
                    name = item[:colon].strip()
                    value = item[colon+1:bang if bang >= 0 else None].strip()
                    if name and value:
                        yield name, value, bang >= 0
                chars.clear()
                colon, bang, invalid = -1, -1, False
                continue
            if char == ":" and colon == -1:
                colon = len(chars)
            elif char == "!":
                if bang != -1:
                    invalid = True
                bang = len(chars)
        chars.append(char)


def attribute_sources(element):
    for raw, value in element.attrib.items():
        name = canonicalize_attr_name(raw)
        yield name, value, False, False
        if raw == "style":
            for prop, css_value, important in inline_properties(value):
                yield prop, css_value, True, important


_FAMILY_IDENT = re.compile(r"(?:--|-?(?:[a-zA-Z_]|[^\x00-\x7f]))(?:[a-zA-Z0-9_-]|[^\x00-\x7f])*")
_FAMILY_STRING = re.compile(r"'(?:\\.|[^'\\\r\n\f])+'|" r'"(?:\\.|[^"\\\r\n\f])+"')
_WIDE_VALUES = {"inherit", "initial", "unset", "revert", "revert-layer", "default"}


def valid_font_families(value: str) -> bool:
    pos = 0
    while pos < len(value):
        string = _FAMILY_STRING.match(value, pos)
        if string:
            pos = string.end()
        else:
            while True:
                word = _FAMILY_IDENT.match(value, pos)
                if not word or word.group().lower() in _WIDE_VALUES:
                    return False
                pos = word.end()
                while pos < len(value) and value[pos] in " \t\r\n\f":
                    pos += 1
                if pos == len(value) or value[pos] == ",":
                    break
        while pos < len(value) and value[pos] in " \t\r\n\f":
            pos += 1
        if pos == len(value):
            return True
        if value[pos] != ",":
            return False
        pos += 1
        while pos < len(value) and value[pos] in " \t\r\n\f":
            pos += 1
    return False


def check_text_value(tag, name, value):
    if tag not in ("text", "tspan", "g", "svg", "use"):
        return None
    token = value.strip().lower()
    if name == "font-family" and token not in {"inherit", "initial", "unset"} and not valid_font_families(value.strip()):
        return "Expected quoted family names or CSS identifiers in a comma-separated list."
    if name == "font-style" and token not in {"normal", "italic", "oblique", "inherit", "initial", "unset"}:
        return "Expected normal, italic or oblique (without an angle)."
    if name == "font-weight":
        if token in ("bold", "normal", "lighter", "bolder", "inherit", "initial", "unset"):
            return None
        if not re.fullmatch(r"[+-]?(?:[0-9]+(?:\.[0-9]+)?|\.[0-9]+)(?:e[+-]?[0-9]+)?", token) or not 1 <= float(token) <= 1000:
            return "Expected a font weight from 1 to 1000 or a supported keyword."
    if tag in ("text", "tspan") and name == "stroke" and value.strip().startswith("url("):
        return "Text outlines do not support paint servers."
    return None


def check_inline_surface(tag, name, important):
    if important:
        return dict(severity="warning", kind="unsupported-style-priority", tag=tag,
                    attribute=name, source="style",
                    message="!important is not supported; this declaration is ignored.")
    if name in INLINE_PROPERTIES:
        return None
    reason = ("Accepted only as a legacy pattern attribute, not a CSS property."
              if tag == "pattern" and name == "patternUnits" else
              f"{name} is not a supported inline CSS property on <{tag}>.")
    return dict(severity="warning", kind="unsupported-style-property", tag=tag,
                attribute=name, source="style", message=reason)


def read_svg_text(args: argparse.Namespace) -> str:
    if args.svg_file:
        if args.svg_file == "-":
            return sys.stdin.read()
        return Path(args.svg_file).read_text(encoding="utf-8")
    if args.svg_text is not None:
        return args.svg_text
    return sys.stdin.read()


def finalize_analysis(
    profile: str,
    platform: str,
    elements: list[OrderedDict[str, object]],
    issues: list[OrderedDict[str, object]],
) -> OrderedDict[str, object]:
    errors = sum(1 for issue in issues if issue["severity"] == "error")
    warnings = sum(1 for issue in issues if issue["severity"] == "warning")
    verdict = "supported"
    if errors:
        verdict = "unsupported"
    elif warnings:
        verdict = "partial"

    return OrderedDict(
        [
            ("profile", profile),
            ("platform", platform),
            ("verdict", verdict),
            ("error_count", errors),
            ("warning_count", warnings),
            ("elements", elements),
            ("issues", issues),
        ]
    )


def analyze_audit_svg(matrix: OrderedDict[str, object], svg_text: str, platform: str) -> OrderedDict[str, object]:
    root = ET.fromstring(svg_text)
    tags = matrix["tags"]

    issues: list[OrderedDict[str, object]] = []
    elements: list[OrderedDict[str, object]] = []

    for element in root.iter():
        tag_name = canonicalize_tag(element.tag)
        tag_info = tags.get(tag_name)
        attr_names = [canonicalize_attr_name(name) for name in element.attrib]

        element_summary = OrderedDict(
            [
                ("tag", tag_name),
                ("attributes", attr_names),
            ]
        )

        if tag_info is None:
            issues.append(
                OrderedDict(
                    [
                        ("severity", "error"),
                        ("kind", "unsupported-tag"),
                        ("tag", tag_name),
                        ("message", f"<{tag_name}> is not recognized by the current parser."),
                    ]
                )
            )
            elements.append(element_summary)
            continue

        platform_status = tag_info["platform_ready"][platform] if platform != "all" else None
        if tag_info["status"]["rendered"] == "no":
            issues.append(
                OrderedDict(
                    [
                        ("severity", "error"),
                        ("kind", "unrendered-tag"),
                        ("tag", tag_name),
                        ("message", f"<{tag_name}> is parsed but not rendered by the current engine."),
                    ]
                )
            )
        elif platform_status == "none":
            issues.append(
                OrderedDict(
                    [
                        ("severity", "error"),
                        ("kind", "platform-unsupported-tag"),
                        ("tag", tag_name),
                        ("message", f"<{tag_name}> is not available on the {platform} backend."),
                    ]
                )
            )
        elif platform_status == "partial" or tag_info["status"]["rendered"] == "partial":
            issues.append(
                OrderedDict(
                    [
                        ("severity", "warning"),
                        ("kind", "partial-tag"),
                        ("tag", tag_name),
                        ("message", f"<{tag_name}> is only partially supported{'' if platform == 'all' else f' on {platform}'}."),
                    ]
                )
            )

        supported = set(tag_info["attributes"]["supported"])
        partial = tag_info["attributes"]["partial"]
        parsed_not_rendered = tag_info["attributes"]["parsed_but_not_rendered"]

        for attr_name, value, inline, important in attribute_sources(element):
            if inline:
                attr_name = attr_name if attr_name == "patternUnits" else attr_name.lower()
                finding = check_inline_surface(tag_name, attr_name, important)
                if finding:
                    issues.append(finding)
                    continue
            issue_count = len(issues)
            problem = check_text_value(tag_name, attr_name, value)
            if problem:
                issues.append(dict(severity="warning", kind="unsupported-value", tag=tag_name,
                                   attribute=attr_name, message=problem))
            elif attr_name in partial:
                issues.append(
                    OrderedDict(
                        [
                            ("severity", "warning"),
                            ("kind", "partial-attribute"),
                            ("tag", tag_name),
                            ("attribute", attr_name),
                            ("message", partial[attr_name]),
                        ]
                    )
                )
            elif attr_name in parsed_not_rendered:
                issues.append(
                    OrderedDict(
                        [
                            ("severity", "error"),
                            ("kind", "parsed-not-rendered-attribute"),
                            ("tag", tag_name),
                            ("attribute", attr_name),
                            ("message", parsed_not_rendered[attr_name]),
                        ]
                    )
                )
            elif attr_name not in supported:
                issues.append(
                    OrderedDict(
                        [
                            ("severity", "warning"),
                            ("kind", "unknown-attribute"),
                            ("tag", tag_name),
                            ("attribute", attr_name),
                            (
                                "message",
                                f"{attr_name} is not listed in the curated support matrix for <{tag_name}>.",
                            ),
                        ]
                    )
                )

            if inline and len(issues) > issue_count:
                issues[-1]["source"] = "style"

        elements.append(element_summary)

    return finalize_analysis("audit", platform, elements, issues)


def analyze_support_svg(matrix: OrderedDict[str, object], svg_text: str, platform: str) -> OrderedDict[str, object]:
    root = ET.fromstring(svg_text)
    tags = matrix["tags"]

    issues: list[OrderedDict[str, object]] = []
    elements: list[OrderedDict[str, object]] = []

    for element in root.iter():
        tag_name = canonicalize_tag(element.tag)
        tag_info = tags.get(tag_name)
        attr_names = [canonicalize_attr_name(name) for name in element.attrib]

        element_summary = OrderedDict(
            [
                ("tag", tag_name),
                ("attributes", attr_names),
            ]
        )

        if tag_info is None:
            issues.append(
                OrderedDict(
                    [
                        ("severity", "error"),
                        ("kind", "unsupported-tag"),
                        ("tag", tag_name),
                        ("message", f"<{tag_name}> is not part of the published serval-svg support surface."),
                    ]
                )
            )
            elements.append(element_summary)
            continue

        if tag_info["support"] == "unsupported":
            issues.append(
                OrderedDict(
                    [
                        ("severity", "error"),
                        ("kind", "unsupported-tag"),
                        ("tag", tag_name),
                        ("message", f"<{tag_name}> is not part of the supported serval-svg surface."),
                    ]
                )
            )
        elif tag_info["support"] == "partial":
            issues.append(
                OrderedDict(
                    [
                        ("severity", "warning"),
                        ("kind", "partial-tag"),
                        ("tag", tag_name),
                        ("message", f"<{tag_name}> is only partially supported by serval-svg."),
                    ]
                )
            )

        if platform != "all":
            platform_status = tag_info["platforms"][platform]
            if platform_status == "unsupported":
                issues.append(
                    OrderedDict(
                        [
                            ("severity", "error"),
                            ("kind", "platform-unsupported-tag"),
                            ("tag", tag_name),
                            ("message", f"<{tag_name}> is not supported on the {platform} backend."),
                        ]
                    )
                )
            elif platform_status == "partial":
                issues.append(
                    OrderedDict(
                        [
                            ("severity", "warning"),
                            ("kind", "platform-partial-tag"),
                            ("tag", tag_name),
                            ("message", f"<{tag_name}> is only partially supported on the {platform} backend."),
                        ]
                    )
                )

        supported = set(tag_info["supported_attributes"])
        partial = tag_info["partially_supported_attributes"]
        unsupported = tag_info["unsupported_attributes"]

        for attr_name, value, inline, important in attribute_sources(element):
            if inline:
                attr_name = attr_name if attr_name == "patternUnits" else attr_name.lower()
                finding = check_inline_surface(tag_name, attr_name, important)
                if finding:
                    issues.append(finding)
                    continue
            if attr_name in ANALYSIS_IGNORED_ATTRS:
                continue
            issue_count = len(issues)
            problem = check_text_value(tag_name, attr_name, value)
            if problem:
                issues.append(dict(severity="warning", kind="unsupported-value", tag=tag_name,
                                   attribute=attr_name, message=problem))
            elif attr_name in partial:
                issues.append(
                    OrderedDict(
                        [
                            ("severity", "warning"),
                            ("kind", "partial-attribute"),
                            ("tag", tag_name),
                            ("attribute", attr_name),
                            ("message", partial[attr_name]),
                        ]
                    )
                )
            elif attr_name in unsupported:
                issues.append(
                    OrderedDict(
                        [
                            ("severity", "error"),
                            ("kind", "unsupported-attribute"),
                            ("tag", tag_name),
                            ("attribute", attr_name),
                            ("message", unsupported[attr_name]),
                        ]
                    )
                )
            elif attr_name not in supported:
                issues.append(
                    OrderedDict(
                        [
                            ("severity", "warning"),
                            ("kind", "unlisted-attribute"),
                            ("tag", tag_name),
                            ("attribute", attr_name),
                            (
                                "message",
                                f"{attr_name} is not part of the published support contract for <{tag_name}>.",
                            ),
                        ]
                    )
                )

            if inline and len(issues) > issue_count:
                issues[-1]["source"] = "style"

        elements.append(element_summary)

    return finalize_analysis("public", platform, elements, issues)


def print_human_analysis(result: OrderedDict[str, object]) -> None:
    print(f"Profile: {result['profile']}")
    print(f"Platform: {result['platform']}")
    print(f"Verdict: {result['verdict']}")
    print(f"Errors: {result['error_count']}")
    print(f"Warnings: {result['warning_count']}")
    print()

    if not result["issues"]:
        print("No compatibility issues found in the selected support profile.")
        return

    print("Issues:")
    for issue in result["issues"]:
        attr = issue.get("attribute")
        location = f"<{issue['tag']}>"
        if attr:
            location += f" @style → {attr}" if issue.get("source") == "style" else f" @{attr}"
        print(f"- [{issue['severity']}] {location}: {issue['message']}")


def cmd_matrix(args: argparse.Namespace) -> int:
    matrix = build_support_matrix()
    output = json.dumps(matrix, ensure_ascii=False, indent=2) + "\n"
    if args.output:
        Path(args.output).write_text(output, encoding="utf-8")
    else:
        sys.stdout.write(output)
    return 0


def cmd_audit_matrix(args: argparse.Namespace) -> int:
    matrix = build_audit_matrix()
    output = json.dumps(matrix, ensure_ascii=False, indent=2) + "\n"
    if args.output:
        Path(args.output).write_text(output, encoding="utf-8")
    else:
        sys.stdout.write(output)
    return 0


def cmd_analyze(args: argparse.Namespace) -> int:
    matrix = build_support_matrix() if args.profile == "public" else build_audit_matrix()
    svg_text = read_svg_text(args)
    if args.profile == "public":
        result = analyze_support_svg(matrix, svg_text, args.platform)
    else:
        result = analyze_audit_svg(matrix, svg_text, args.platform)
    if args.format == "json":
        sys.stdout.write(json.dumps(result, ensure_ascii=False, indent=2) + "\n")
    else:
        print_human_analysis(result)
    return 1 if result["verdict"] == "unsupported" else 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="command", required=True)

    matrix_parser = subparsers.add_parser(
        "matrix", help="Generate the public support contract JSON"
    )
    matrix_parser.add_argument("--output", help="Write JSON to a file")
    matrix_parser.set_defaults(func=cmd_matrix)

    audit_matrix_parser = subparsers.add_parser(
        "audit-matrix", help="Generate the internal audit matrix JSON"
    )
    audit_matrix_parser.add_argument("--output", help="Write JSON to a file")
    audit_matrix_parser.set_defaults(func=cmd_audit_matrix)

    analyze_parser = subparsers.add_parser(
        "analyze", help="Analyze an SVG snippet or file against a support profile"
    )
    analyze_parser.add_argument("--svg-file", help="Read SVG from a file path, or '-' for stdin")
    analyze_parser.add_argument("--svg-text", help="Analyze the provided SVG text directly")
    analyze_parser.add_argument(
        "--profile",
        choices=("public", "audit"),
        default="public",
        help="Use the public support contract or the internal audit matrix",
    )
    analyze_parser.add_argument(
        "--platform",
        choices=("all", *PLATFORMS),
        default="all",
        help="Target a specific backend instead of the aggregate view",
    )
    analyze_parser.add_argument(
        "--format",
        choices=("human", "json"),
        default="human",
        help="Output format",
    )
    analyze_parser.set_defaults(func=cmd_analyze)

    return parser


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())

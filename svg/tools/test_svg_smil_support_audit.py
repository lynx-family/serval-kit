#!/usr/bin/env python3
# Copyright 2026 The Lynx Authors. All rights reserved.
# Licensed under the Apache License Version 2.0 that can be found in the
# LICENSE file in the root directory of this source tree.

import json
import unittest

import svg_support_audit as audit


class SmilSupportTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        docs = audit.ROOT / "docs"
        cls.public = json.loads((docs / "support-matrix.json").read_text())
        cls.internal = json.loads((docs / "audit-matrix.json").read_text())

    def test_named_factories_are_audited_and_published(self):
        entries, _ = audit.validate_specs()
        for tag in ("animate", "animateTransform", "animateColor", "animateMotion", "mpath", "set"):
            with self.subTest(tag=tag):
                self.assertEqual(entries[tag], "SrSVGAnimation")
                self.assertIn("test_cases/smil_animation.svg", self.internal["tags"][tag]["examples"])
                public_tag = self.public["tags"][tag]
                self.assertEqual(public_tag["support"], "partial")
                self.assertEqual(public_tag["platforms"], dict.fromkeys(audit.PLATFORMS, "partial"))

    def test_weather_animation_and_basic_text(self):
        svg = """<svg xmlns="http://www.w3.org/2000/svg">
          <g><animateTransform attributeName="transform" type="rotate" from="0 8 8"
               to="360 8 8" dur="4s" repeatCount="indefinite"/><rect width="4" height="4"/></g>
          <circle r="2"><animateTransform attributeName="transform" type="translate"
               from="0 0" to="0 10" begin="0s" dur="1s" repeatCount="indefinite"/></circle>
          <path d="M0 0L4 2L1 8Z"><animate attributeName="opacity" values="0;1;0"
               keyTimes="0;.5;1" dur="2s" repeatCount="indefinite"/></path>
          <text x="2" y="16">上海 <tspan>22°C</tspan></text>
        </svg>"""
        for analyze, matrix in ((audit.analyze_support_svg, self.public),
                                (audit.analyze_audit_svg, self.internal)):
            for platform in audit.PLATFORMS:
                with self.subTest(profile=matrix["role"], platform=platform):
                    result = analyze(matrix, svg, platform)
                    self.assertEqual(result["verdict"], "partial")
                    self.assertTrue(all(issue["kind"] in {
                        "partial-tag", "platform-partial-tag", "partial-attribute"
                    } for issue in result["issues"]), result["issues"])
                    self.assertEqual(
                        {i["tag"] for i in result["issues"] if i["kind"] == "partial-tag"},
                        {"animate", "animateTransform", "text", "tspan"},
                    )

    def test_shared_parser_does_not_imply_shared_attributes(self):
        for tag, attr in (("mpath", "dur"), ("set", "keyTimes"), ("animate", "type")):
            with self.subTest(tag=tag, attr=attr):
                spec = self.public["tags"][tag]
                self.assertNotIn(attr, spec["supported_attributes"])
                self.assertNotIn(attr, spec["partially_supported_attributes"])
        self.assertEqual(audit.analyze_support_svg(
            self.public, "<svg><textPath/></svg>", "all")["verdict"], "unsupported")


if __name__ == "__main__":
    unittest.main()

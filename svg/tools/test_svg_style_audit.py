# Copyright 2026 The Lynx Authors. All rights reserved.
# Licensed under the Apache License Version 2.0 that can be found in the
# LICENSE file in the root directory of this source tree.

import unittest
import re

import svg_support_audit as audit


class InlineStyleTest(unittest.TestCase):
    def test_property_inventory_matches_native(self):
        source = (audit.ELEMENT_DIR / "SrSVGNode.cc").read_text()
        rules = source.split("} properties[] = {", 1)[1].split("return {};", 1)[0]
        # CSS-enabled table entries, plus the rules with computed defaults.
        native = set(re.findall(r'\{"([\w:-]+)",(?:(?!\},).)*?Css::k(?:Raw|Paint|Keyword)',
                                rules.split("if (target != Tag::kStop)", 1)[0], re.S))
        native.update(re.findall(r'if \(name == "([^"]+)"[^\n]*\)\s*return\s*\{[^;]*?Css::k\w+',
                                 rules, re.S))
        if re.search(r'if \(IsMarkerProperty\(name\)\)\s*return\s*\{[^;]+Css::kRaw', rules):
            native.update(audit.MARKER_ATTRS)
        self.assertEqual(audit.INLINE_PROPERTIES, native)

    def test_declaration_boundaries_and_priority(self):
        style = """/* ignored:; */FONT-style:italic; font-family:'A; /* x */ !important';
                   fill:url("data:a;b!important") ! /**/ IMPORTANT; color:red/* tail"""
        self.assertEqual(list(audit.inline_properties(style)), [
            ("FONT-style", "italic", False), ("font-family", "'A; /* x */ !important'", False),
            ("fill", 'url("data:a;b!important")', True), ("color", "red", False)])

    def test_families(self):
        for family in ["'123'", "Courier New, MONOSPACE", '"A, B; C"', "-my-face", "汉字"]:
            self.assertTrue(audit.valid_font_families(family), family)
        for family in ["123", "-1px", "Times + New", "normal,", "'unclosed", "serif, inherit"]:
            self.assertFalse(audit.valid_font_families(family), family)

    def test_inline_findings(self):
        svg = """<svg><rect width="1" style="id:box;viewBox:0 0 10 10"/><text style="font-family:&quot;Comma, Semi; Font&quot;, serif;
                 /* Don't eat the next property */ font-weight:700 !important;
                 stroke:url(#paint); stroke-width:2;unknown-prop:1;font-weight:bad;
                 stroke-dasharray:2">X</text></svg>"""
        for analyze, matrix in (
            (audit.analyze_support_svg, audit.build_support_matrix()),
            (audit.analyze_audit_svg, audit.build_audit_matrix()),
        ):
            issues = analyze(matrix, svg, "all")["issues"]
            props = {i["attribute"]: i for i in issues if i.get("source") == "style"}
            self.assertEqual(set(props), {"id", "viewbox", "font-family", "stroke", "unknown-prop",
                                          "font-weight", "stroke-dasharray"})
            self.assertEqual(props["id"]["kind"], "unsupported-style-property")
            self.assertEqual(props["viewbox"]["kind"], "unsupported-style-property")
            self.assertEqual([(i.get("attribute"), i.get("source")) for i in issues
                              if i["kind"] == "unsupported-style-priority"], [("font-weight", "style")])
            self.assertEqual(sum(i["kind"] == "unsupported-value" and i.get("attribute") == "font-weight"
                                 for i in issues), 1)
            self.assertEqual(props["font-weight"]["kind"], "unsupported-value")
            self.assertEqual(props["stroke"]["kind"], "unsupported-value")
            self.assertEqual(props["stroke-dasharray"]["severity"], "error")
            for path_value in ("path('M0 0L20 20')", "M0 0L20 20"):
                result = analyze(matrix, f'<svg><path d="M0 0L1 1" style="d:{path_value};fill:red"/></svg>', "all")
                self.assertEqual([(i["kind"], i.get("attribute"), i.get("source")) for i in result["issues"]],
                                 [("unsupported-style-property", "d", "style")])


if __name__ == "__main__":
    unittest.main()

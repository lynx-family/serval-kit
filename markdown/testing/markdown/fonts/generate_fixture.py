# Copyright 2026 The Lynx Authors. All rights reserved.
# Licensed under the Apache License Version 2.0 that can be found in the
# LICENSE file in the root directory of this source tree.
"""Generate the deterministic font used by the Markdown C API tests.

Requires fonttools. Empty outlines, one-em advances, one-em ascent and 0.1-em
descent reproduce the old mock shaper without depending on engine internals.
Glyph IDs match BMP codepoints; supplementary codepoints use their low word.
"""
from pathlib import Path

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

order = ['.notdef'] + [f'u{code:04x}' for code in range(1, 65535)]
font = FontBuilder(1000, isTTF=True)
font.setupGlyphOrder(order)
font.setupCharacterMap({
    code: order[(code & 0xffff) if (code & 0xffff) < 65535 else 0]
    for code in range(0x110000)
    if not 0xd800 <= code <= 0xdfff
})
empty = TTGlyphPen(None).glyph()
font.setupGlyf({name: empty for name in order})
font.setupHorizontalMetrics({name: (1000, 0) for name in order})
font.setupHorizontalHeader(ascent=1000, descent=-100, lineGap=0)
font.setupOS2(sTypoAscender=1000, sTypoDescender=-100, sTypoLineGap=0,
              usWinAscent=1000, usWinDescent=100)
font.setupNameTable({
    'familyName': 'LynxMarkdownFixture', 'styleName': 'Regular',
    'uniqueFontIdentifier': 'LynxMarkdownFixture-Regular',
    'fullName': 'LynxMarkdownFixture Regular',
    'psName': 'LynxMarkdownFixture-Regular', 'version': 'Version 1.0',
    'copyright': 'Copyright 2026 The Lynx Authors. Apache-2.0.',
})
font.setupPost(keepGlyphNames=False)
font.setupMaxp()
font.setupHead(created=2082844800, modified=2082844800)
font.font.recalcTimestamp = False
font.save(Path(__file__).with_name('markdown_fixture.ttf'))

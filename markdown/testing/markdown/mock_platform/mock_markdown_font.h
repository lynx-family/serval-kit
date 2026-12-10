// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
#ifndef MARKDOWN_TESTING_MARKDOWN_MOCK_PLATFORM_MOCK_MARKDOWN_FONT_H_
#define MARKDOWN_TESTING_MARKDOWN_MOCK_PLATFORM_MOCK_MARKDOWN_FONT_H_

#include "markdown/utils/markdown_text.h"

namespace serval::markdown::testing {
textra_rendering_backend_t MockMarkdownBackend();
MarkdownTextEngine CreateMockMarkdownEngine();
serval::text::FontDescriptor MockMarkdownFont();
}  // namespace serval::markdown::testing
#endif  // MARKDOWN_TESTING_MARKDOWN_MOCK_PLATFORM_MOCK_MARKDOWN_FONT_H_

// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_TESTING_MARKDOWN_MOCK_PLATFORM_MOCK_MARKDOWN_RESOURCE_LOADER_H_
#define MARKDOWN_TESTING_MARKDOWN_MOCK_PLATFORM_MOCK_MARKDOWN_RESOURCE_LOADER_H_
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "markdown/parser/markdown_resource_loader.h"
#include "markdown/style/markdown_gradient.h"
#include "testing/markdown/mock_platform/mock_markdown_font.h"
#include "testing/markdown/mock_platform/mock_markdown_platform_view.h"
#include "testing/markdown/mock_platform/mock_run_delegate.h"
namespace serval::markdown {
namespace testing {

class MockMarkdownResourceLoader : public MarkdownResourceLoader {
 public:
  void SetMainView(MockMarkdownMainView* main_view) { main_view_ = main_view; }

  std::shared_ptr<MarkdownDrawable> LoadImage(const char* src,
                                              float desire_width,
                                              float desire_height,
                                              float max_width, float max_height,
                                              float radius) override {
    if (std::string_view(src) == "invalid") {
      return nullptr;
    }
    return std::make_shared<MockImage>(src, desire_width, desire_height,
                                       max_width, max_height, radius);
  }
  std::shared_ptr<MarkdownDrawable> LoadInlineView(const char* id_selector,
                                                   float max_width,
                                                   float max_height) override {
    if (main_view_ != nullptr) {
      const auto view =
          main_view_->CreateInlineSubView(id_selector, max_width, max_height);
      return std::static_pointer_cast<MarkdownDrawable>(view);
    }
    return nullptr;
  }
  MarkdownReplacementView LoadReplacementView(void* ud, int32_t id,
                                              float max_width,
                                              float max_height) override {
    return {};
  }
  serval::text::FontDescriptor LoadFont(const char* family,
                                        MarkdownFontWeight weight) override {
    std::string font = family;
    if (weight > MarkdownFontWeight::kBold) {
      font += "_" + std::to_string(static_cast<int32_t>(weight)) + "_";
    }
    const auto find = font_cache_.find(font);
    if (find == font_cache_.end()) {
      const auto index = font_cache_.size();
      font_cache_[font] = index;
      family_cache_[index] = font;
      return MockMarkdownFont();
    } else {
      return MockMarkdownFont();
    }
  }
  std::unordered_map<std::string, size_t> font_cache_;
  std::unordered_map<size_t, std::string> family_cache_;
  MockMarkdownMainView* main_view_{nullptr};
};
}  // namespace testing
}  // namespace serval::markdown
#endif  // MARKDOWN_TESTING_MARKDOWN_MOCK_PLATFORM_MOCK_MARKDOWN_RESOURCE_LOADER_H_

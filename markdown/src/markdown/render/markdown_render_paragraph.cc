// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_paragraph.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/utils/markdown_string_utils.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace serval::markdown {
MarkdownRenderParagraph::MarkdownRenderParagraph(
    std::shared_ptr<tttext::Paragraph> paragraph,
    std::shared_ptr<const tttext::LayoutRegion> region, PointF region_offset)
    : paragraph_(std::move(paragraph)),
      region_(std::move(region)),
      region_offset_(region_offset) {}
MarkdownRenderParagraph::~MarkdownRenderParagraph() = default;
void MarkdownRenderParagraph::OnRender(RenderParams params) {
  DrawBackground(params);
  DrawBorder(params);
  if (region_ == nullptr) {
    return;
  }
  params.canvas->Save();
  params.canvas->Translate(region_offset_.x_, region_offset_.y_);
  tttext::LayoutDrawer drawer(params.canvas);
  const auto cursor_pos = params.max_char_count - params.cursor_after_char;
  for (uint32_t index = 0; index < region_->GetLineCount(); index++) {
    auto* line = region_->GetLine(index);
    const auto char_count = std::min(
        params.max_char_count - static_cast<int32_t>(line->GetStartCharPos()),
        static_cast<int32_t>(line->GetCharCount()));
    if (char_count > 0) {
      drawer.DrawTextLine(line, 0, char_count);
    }
    if (params.cursor != nullptr &&
        cursor_pos >= static_cast<int32_t>(line->GetStartCharPos()) &&
        cursor_pos < static_cast<int32_t>(line->GetEndCharPos())) {
      DrawTypewriterCursor(line, cursor_pos, params);
      break;
    }
    if (params.cursor == nullptr &&
        params.max_char_count <= static_cast<int32_t>(line->GetEndCharPos())) {
      break;
    }
  }
  params.canvas->Restore();
}
void MarkdownRenderParagraph::DrawTypewriterCursor(tttext::TextLine* line,
                                                   uint32_t char_pos,
                                                   const RenderParams& params) {
  auto* cursor = params.cursor;
  cursor->Layout();
  float rect[4];
  line->GetCharBoundingRect(rect, char_pos);
  PointF position{rect[0], line->GetLineBaseLine() + cursor->GetAscent()};
  if (params.cursor_after_char) {
    position.x_ += rect[2];
  }
  const float cursor_height = cursor->GetDescent() - cursor->GetAscent();
  switch (cursor->GetVerticalAlign()) {
    case MarkdownVerticalAlign::kTop:
      position.y_ = line->GetLineTop();
      break;
    case MarkdownVerticalAlign::kCenter:
      position.y_ =
          (line->GetLineTop() + line->GetLineBottom() - cursor_height) / 2;
      break;
    case MarkdownVerticalAlign::kBottom:
      position.y_ = line->GetLineBottom() - cursor_height;
      break;
    case MarkdownVerticalAlign::kTextTop:
      position.y_ = line->GetLineBaseLine() - line->GetMaxAscent();
      break;
    case MarkdownVerticalAlign::kTextBottom:
      position.y_ =
          line->GetLineBaseLine() + line->GetMaxDescent() - cursor_height;
      break;
    case MarkdownVerticalAlign::kLength:
      position.y_ -= cursor->GetVerticalAlignLength();
      break;
    case MarkdownVerticalAlign::kBaseline:
      break;
  }
  cursor->Draw(params.canvas, position.x_, position.y_);
}
int32_t MarkdownRenderParagraph::FindLineByY(float y) const {
  for (int index = 0; index < region_->GetLineCount(); index++) {
    auto* line = region_->GetLine(index);
    if (line->GetLineBottom() < y) {
      continue;
    }
    if (line->GetLineTop() <= y && line->GetLineBottom() >= y) {
      return index;
    }
    if (line->GetLineTop() > y) {
      if (index == 0) {
        return 0;
      }
      auto previous_line = region_->GetLine(index - 1);
      float diff_previous = y - previous_line->GetLineBottom();
      float diff = line->GetLineTop() - y;
      if (diff > diff_previous) {
        return index - 1;
      } else {
        return index;
      }
    }
  }
  return static_cast<int32_t>(region_->GetLineCount() - 1);
}
Range MarkdownRenderParagraph::GetCharRangeByPoint(PointF point,
                                                   CharRangeType type) {
  if (region_ == nullptr || region_->IsEmpty() || paragraph_ == nullptr ||
      geometry_.char_count == 0) {
    return {absolute_char_pos_, absolute_char_pos_};
  }
  if (type == CharRangeType::kParagraph) {
    return {absolute_char_pos_, absolute_char_pos_ + geometry_.char_count};
  }
  point = ToContentPoint(point) - region_offset_;
  const int32_t line_index = FindLineByY(point.y_);
  const auto* line = region_->GetLine(static_cast<uint32_t>(line_index));
  const auto char_pos_in_line = std::min(
      line->GetCharPosByCoordinateX(point.x_), line->GetCharCount() - 1);
  const auto char_pos =
      static_cast<int32_t>(line->GetStartCharPos() + char_pos_in_line);
  if (type == CharRangeType::kSentence) {
    auto content_string =
        paragraph_->GetContentString(0, paragraph_->GetCharCount());
    auto [sentence_start, sentence_end] =
        ExpandToSentence(content_string, char_pos);
    return {
        .start_ =
            absolute_char_pos_ + static_cast<int32_t>(CIndexToUTF8Index(
                                     content_string.data(),
                                     content_string.length(), sentence_start)),
        .end_ =
            absolute_char_pos_ +
            static_cast<int32_t>(CIndexToUTF8Index(
                content_string.data(), content_string.length(), sentence_end)),
    };
  }
  if (type == CharRangeType::kWord) {
    const auto word =
        paragraph_->GetWordBoundary(static_cast<uint32_t>(char_pos));
    return {absolute_char_pos_ + static_cast<int32_t>(word.first),
            absolute_char_pos_ + static_cast<int32_t>(word.second)};
  }
  return {absolute_char_pos_ + char_pos, absolute_char_pos_ + char_pos + 1};
}
std::pair<int32_t, int32_t> MarkdownRenderParagraph::ExpandToSentence(
    std::string_view content_string, int32_t index) {
  static constexpr std::string_view patterns[] = {
      "。", "？", "\n", "\r", "！", "……", ". ", "? ", "! ", "; ", "；",
  };
  const auto byte_pos_start =
      UTF8IndexToCIndex(content_string.data(), content_string.length(),
                        static_cast<size_t>(index));
  size_t sentence_start = std::string::npos;
  size_t sentence_end = std::string::npos;
  size_t sentence_end_length = 0;
  for (const auto& pattern : patterns) {
    const auto sentence_before_end =
        content_string.rfind(pattern, byte_pos_start);
    if (sentence_before_end != std::string::npos) {
      if (sentence_before_end + pattern.length() >= byte_pos_start) {
        sentence_end = sentence_before_end;
        sentence_end_length = pattern.length();
      } else {
        sentence_start = sentence_before_end + pattern.length();
      }
      break;
    }
  }
  if (sentence_start == std::string::npos &&
      sentence_end == std::string::npos) {
    sentence_start = 0;
  }
  if (sentence_start == std::string::npos) {
    if (sentence_end == 0) {
      sentence_start = 0;
    } else {
      for (const auto& pattern : patterns) {
        const auto sentence_before_end =
            content_string.rfind(pattern, sentence_end - 1);
        if (sentence_before_end != std::string::npos) {
          sentence_start = sentence_before_end + pattern.length();
          break;
        }
      }
    }
    if (sentence_start == std::string::npos) {
      sentence_start = 0;
    }
  } else {
    for (const auto& pattern : patterns) {
      const auto current_sentence_end =
          content_string.find(pattern, byte_pos_start);
      if (current_sentence_end != std::string::npos) {
        sentence_end = current_sentence_end;
        sentence_end_length = pattern.length();
        break;
      }
    }
    if (sentence_end == std::string::npos) {
      sentence_end = content_string.length();
      sentence_end_length = 0;
    }
  }
  return {sentence_start, sentence_end + sentence_end_length};
}
void MarkdownRenderParagraph::GetSelectionRectByCharPos(
    std::vector<RectF>* result, int32_t char_pos_start, int32_t char_pos_end,
    RectType type, RectCoordinate coordinate) {
  if (region_ == nullptr || region_->IsEmpty() || result == nullptr) {
    return;
  }
  char_pos_start -= absolute_char_pos_;
  char_pos_end -= absolute_char_pos_;
  const PointF offset =
      absolute_position_ + PointF{GetScrollXOffset(), 0} + region_offset_;
  for (uint32_t index = 0; index < region_->GetLineCount(); index++) {
    auto* line = region_->GetLine(index);
    if (static_cast<int32_t>(line->GetEndCharPos()) <= char_pos_start) {
      continue;
    }
    if (static_cast<int32_t>(line->GetStartCharPos()) >= char_pos_end) {
      break;
    }
    float rect[4]{0, 0, 0, 0};
    const int32_t char_start =
        std::max(char_pos_start, static_cast<int32_t>(line->GetStartCharPos()));
    const int32_t char_end =
        std::min(char_pos_end, static_cast<int32_t>(line->GetEndCharPos()));
    line->GetBoundingRectByCharRange(rect, char_start, char_end);
    auto& [left, top, width, height] = rect;
    if (width <= 0 || height <= 0) {
      continue;
    }
    RectF selection_rect;
    if (type == RectType::kSelection || type == RectType::kLineBounding) {
      selection_rect = RectF::MakeLTRB(
          left + offset.x_, line->GetLineTop() + offset.y_,
          left + width + offset.x_, line->GetLineBottom() + offset.y_);
    } else {
      selection_rect =
          RectF::MakeLTWH(left + offset.x_, top + offset.y_, width, height);
    }
    if (type == RectType::kSelection) {
      selection_rect = ClipRectToViewports(selection_rect);
    }
    if (selection_rect.IsEmpty()) {
      continue;
    }
    if (coordinate == RectCoordinate::kRelative) {
      selection_rect.Offset(-offset.x_, -offset.y_);
    }
    result->emplace_back(selection_rect);
  }
}
void MarkdownRenderParagraph::GetContentByCharPos(std::string* result,
                                                  int32_t char_pos_start,
                                                  int32_t char_pos_end) {
  if (region_ == nullptr || region_->IsEmpty() || result == nullptr) {
    return;
  }
  auto* paragraph = region_->GetLine(0)->GetParagraph();
  char_pos_start = std::max(0, char_pos_start - absolute_char_pos_);
  char_pos_end =
      std::min(char_pos_end - absolute_char_pos_, geometry_.char_count);
  const int32_t char_count = char_pos_end - char_pos_start;
  if (char_count <= 0) {
    return;
  }
  result->append(paragraph->GetContentString(char_pos_start, char_count));
  if (char_pos_end >= static_cast<int32_t>(paragraph->GetCharCount())) {
    result->append("\n");
  }
}
void MarkdownRenderParagraph::GetLineEndCharIndices(
    std::vector<int32_t>* result) {
  if (region_ == nullptr || region_->IsEmpty() || result == nullptr) {
    return;
  }
  for (uint32_t index = 0; index < region_->GetLineCount(); index++) {
    auto* line = region_->GetLine(index);
    result->emplace_back(absolute_char_pos_ +
                         static_cast<int32_t>(line->GetEndCharPos()));
  }
}

}  // namespace serval::markdown

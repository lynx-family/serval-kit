// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_SELECTION_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_SELECTION_H_
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "markdown/element/markdown_page.h"
#include "markdown/element/markdown_table.h"
#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_marco.h"

namespace serval::markdown {

struct MarkdownSelectionRegion {
  tttext::LayoutRegion* region_;
  int32_t char_pos_offset_;
  int32_t char_count_;
  PointF offset_;
  float row_bottom_{-1.f};
};
class L_EXPORT MarkdownSelection {
 public:
  enum class RectType { kSelection, kLineBounding, kCharBounding };
  enum class RectCoordinate { kAbsolute, kRelative };
  enum class CharRangeType { kChar, kWord, kSentence, kParagraph };

 public:
  static Range GetCharRangeByPoint(const MarkdownPage* page, PointF point,
                                   CharRangeType type);
  /**
   * @param type selection: selection rect, rect top/bottom = line top/bottom
   *             char bounding: bounding rect, rect top/bottom = char
   * min-top/max-bottom
   * @param coordinate absolute: from page origin
   *                   relative: from text region origin
   */
  static std::vector<RectF> GetSelectionRectByCharPos(
      const MarkdownPage* page, int32_t char_pos_start, int32_t char_pos_end,
      RectType type = RectType::kSelection,
      RectCoordinate coordinate = RectCoordinate::kAbsolute);
  static RectF GetSelectionClosedRectByCharPos(
      const MarkdownPage* page, int32_t char_pos_start, int32_t char_pos_end,
      RectType type = RectType::kSelection,
      RectCoordinate coordinate = RectCoordinate::kAbsolute);
  static std::string GetContentByCharPos(const MarkdownPage* page,
                                         int32_t char_pos_start,
                                         int32_t char_pos_end);
  static int GetPageCharCount(const MarkdownPage* page);
  static int GetLineCount(const MarkdownPage* page);
  static std::vector<int32_t> GetLineEndCharIndices(const MarkdownPage* page);
  static int GetCharIndexByLineIndex(const MarkdownPage* page,
                                     int32_t line_index);
  static int GetLineIndexByCharIndex(const MarkdownPage* page,
                                     int32_t char_index);
  static int FindClosestRegionIndex(const MarkdownPage* page, float y);
  static std::vector<MarkdownSelectionRegion> GetSelectionRegionsByCharRange(
      const MarkdownPage* page, int32_t char_pos_start, int32_t char_pos_end);

 private:
  static inline std::vector<std::string_view> SentenceEndPattens() {
    return {
        "。", "？", "\n", "\r", "！", "……", ". ", "? ", "! ", "; ", "；",
    };
  }
  static int GetCharPosInLineByX(const tttext::TextLine* line, float x) {
    if (line == nullptr || line->GetCharCount() == 0) {
      return 0;
    }
    return std::clamp(static_cast<int>(line->GetCharPosByCoordinateX(x)), 0,
                      static_cast<int>(line->GetCharCount() - 1));
  }
  static int FindRegionLineIndex(const tttext::LayoutRegion* region, float y);
  static int FindTableRowIndex(MarkdownTableRegion* table, float y);
  static int FindTableColumnIndex(MarkdownTableRegion* table, float x);

  static void GetPageRegionSelectionRectByCharPos(MarkdownPageRegion* region,
                                                  int32_t char_pos_start,
                                                  int32_t char_pos_end,
                                                  std::vector<RectF>* rect_ptr,
                                                  PointF offset, RectType type,
                                                  RectCoordinate coordinate);
  static void GetLayoutRegionSelectionRectByCharPos(
      tttext::LayoutRegion* region, int32_t char_pos_start,
      int32_t char_pos_end, std::vector<RectF>* rect_ptr, PointF offset,
      RectType type, RectCoordinate coordinate, RectF clip_rect);
  static void GetTableSelectionRectByCharPos(
      MarkdownTable* table, MarkdownTableRegion* region, int32_t char_pos_start,
      int32_t char_pos_end, std::vector<RectF>* rect_ptr, PointF offset,
      RectType type, RectCoordinate coordinate, RectF clip_rect);

  static void GetPageRegionContentByCharPos(MarkdownPageRegion* region,
                                            int32_t char_pos_start,
                                            int32_t char_pos_end,
                                            std::string* content);
  static void GetLayoutRegionContentByCharPos(tttext::LayoutRegion* region,
                                              int32_t char_pos_start,
                                              int32_t char_pos_end,
                                              std::string* content,
                                              const MarkdownElement& element,
                                              int32_t offset_in_element,
                                              bool need_add_space);
  static void GetTableContentByCharPos(const MarkdownTableElement& element,
                                       MarkdownTableRegion* region,
                                       int32_t char_pos_start,
                                       int32_t char_pos_end,
                                       std::string* content);

  static Range GetSentenceOfChar(tttext::Paragraph* paragraph,
                                 int32_t char_pos);
  static RectF ClipRect(RectF origin, RectF clip) {
    float left = std::max(origin.GetLeft(), clip.GetLeft());
    float top = std::max(origin.GetTop(), clip.GetTop());
    float right = std::min(origin.GetRight(), clip.GetRight());
    float bottom = std::min(origin.GetBottom(), clip.GetBottom());
    if (left > right) {
      if (left == clip.GetLeft()) {
        right = left;
      } else {
        left = right;
      }
    }
    if (top > bottom) {
      if (bottom == clip.GetBottom()) {
        top = bottom;
      } else {
        bottom = top;
      }
    }
    return RectF::MakeLTRB(left, top, right, bottom);
  }
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_SELECTION_H_

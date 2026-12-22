// Copyright 2023 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/parser/embed/markdown_parser_embed.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "discount/discount_lite/discount_markdown.h"
#include "markdown/element/markdown_document.h"
#include "markdown/element/markdown_paragraph.h"
#include "markdown/element/markdown_pending_drawable.h"
#include "markdown/element/markdown_run_delegates.h"
#include "markdown/element/markdown_table.h"
#include "markdown/layout/markdown_layout.h"
#include "markdown/parser/embed/markdown_inline_node.h"
#include "markdown/parser/embed/markdown_inline_parser.h"
#include "markdown/parser/markdown_resource_loader.h"
#include "markdown/style/markdown_gradient.h"
#include "markdown/style/markdown_style.h"
#include "markdown/style/markdown_style_initializer.h"
#include "markdown/style/markdown_style_value.h"
#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_screen_metrics.h"
#include "markdown/utils/markdown_string_utils.h"
#include "markdown/utils/markdown_textlayout_headers.h"

namespace serval::markdown {
MarkdownSyntaxType ParagraphTypeToSyntaxType(discount::ParagraphType type) {
  switch (type) {
    case discount::CODE:
      return MarkdownSyntaxType::kCodeBlock;
    case discount::QUOTE:
      return MarkdownSyntaxType::kQuote;
    case discount::MARKUP:
      return MarkdownSyntaxType::kParagraph;
    case discount::UL:
      return MarkdownSyntaxType::kUnorderedList;
    case discount::OL:
      return MarkdownSyntaxType::kOrderedList;
    case discount::TABLE:
      return MarkdownSyntaxType::kTable;
    case discount::SOURCE:
      return MarkdownSyntaxType::kSource;
    default:
      return MarkdownSyntaxType::kUndefined;
  }
}
constexpr static const char* kInlineViewSchema = "inlineview://";
constexpr static const char* kBlockViewSchema = "blockview://";

void MarkdownParserEmbed::Parse(const char* src, int size,
                                int32_t markdown_start, int32_t markdown_end,
                                float /*width*/) {
  if (document_ == nullptr)
    return;
  markdown_start =
      static_cast<int32_t>(UTF8IndexToCIndex(src, size, markdown_start));
  markdown_end =
      static_cast<int32_t>(UTF8IndexToCIndex(src, size, markdown_end));
  auto* doc = discount::mkd_string(src, size, 0);
  doc->cb.ud = this;
  doc->cb.paragraph_start = &MarkdownParserEmbed::OnParagraphStart;
  doc->cb.paragraph_end = &MarkdownParserEmbed::OnParagraphEnd;
  doc->cb.paragraph_text = &MarkdownParserEmbed::OnParagraphText;
  doc->cb.align = &MarkdownParserEmbed::OnParagraphAlign;
  doc->cb.header_number = &MarkdownParserEmbed::OnHeaderNumber;
  doc->cb.list_check = &MarkdownParserEmbed::OnListCheck;
  doc->cb.list_index = &MarkdownParserEmbed::OnListIndex;
  doc->cb.list_extra_level = &MarkdownParserEmbed::OnListExtraLevel;
  discount::mkd_initialize();
  context_.char_offset_ = 0;
  context_.markdown_source_ = std::string_view(src, size);
  context_.byte_index_to_char_index_ =
      CalculateByteIndexToCharIndexMap(context_.markdown_source_);
  context_.markdown_start_ = markdown_start;
  context_.markdown_end_ = markdown_end;
  context_.indent_ = 0;
  document_->ClearForParse();
  style_ = document_->GetStyle();
  discount::mkd_compile(doc, 0);
  discount::mkd_cleanup(doc);
}

void MarkdownParserEmbed::OnParagraphStart(int type) {
  if (context_.GetParagraph() &&
      context_.para_stack_.back() == discount::LISTITEM &&
      type != discount::MARKUP && type != discount::HDR) {
    // A block child needs its own paragraph, after the list marker.
    GenerateParagraph(discount::MARKUP);
  }
  context_.para_stack_.push_back(type);
  if (type != discount::OL && type != discount::UL &&
      type != discount::SOURCE && type != discount::QUOTE &&
      type != discount::HR) {
    if (!context_.GetCurrentElement()) {
      if (type == discount::TABLE) {
        auto table = std::make_shared<MarkdownTableElement>();
        table->SetTable(std::make_unique<MarkdownTable>());
        context_.PushElement(std::move(table), context_.char_offset_);
      } else {
        context_.PushParagraph(context_.char_offset_);
      }
      context_.text_size_ = style_.normal_text_.base_.font_size_;
      context_.have_normal_text_ = false;
      context_.line_height_rule_ = TEXTRA_LINE_HEIGHT_RULE_EXACT;
      MarkdownStyleInitializer::ResetBlockStyle(&context_.block_style_);
      MarkdownStyleInitializer::ResetBorderStyle(&context_.border_style_);
      context_.border_type_ = MarkdownBorder::kNone;
      context_.markdown_source_range_ = {0, 0};
      context_.extra_class_ = {};
    }
    float quote_indent = 0;
    if (context_.quote_level_ > 0) {
      context_.border_type_ = MarkdownBorder::kLeft;
      context_.block_style_ = style_.quote_.block_;
      context_.border_style_ = style_.quote_.border_;
      context_.border_style_.border_color_ =
          style_.quote_border_line_.line_.color_;
      context_.border_style_.border_width_ =
          style_.quote_border_line_.line_.width_;
      // TODO(zhouchaoying): temporarily fix quote border, will be removed next
      // commit
      if (context_.quote_level_ == 1) {
        context_.border_style_.border_color_ = 0;
      }

      context_.block_style_.margin_left_ +=
          (context_.quote_level_ - 1) * style_.quote_.indent_.indent_;
      quote_indent = context_.block_style_.margin_left_ +
                     context_.border_style_.border_width_ +
                     context_.block_style_.padding_left_;
    }
    if (context_.list_level_ > 0 && type == discount::LISTITEM &&
        !context_.list_index_stack_.empty()) {
      context_.list_index_stack_.back()++;
      int list_type = context_.para_stack_[context_.para_stack_.size() - 2];
      context_.block_style_ = style_.list_item_.block_;
      if (list_type == discount::UL) {
        float indent =
            style_.unordered_list_.indent_.indent_ >= 0
                ? style_.unordered_list_.indent_.indent_
                : style_.unordered_list_.unordered_list_.mark_size_ +
                      style_.unordered_list_.unordered_list_.mark_margin_right_;
        context_.block_style_.margin_left_ +=
            (context_.list_level_ - 1) * indent;
        context_.indent_ = (context_.list_level_ - 1) * indent;
        context_.have_normal_text_ = true;
        if (context_.list_index_stack_.back() == context_.list_start_index_ &&
            context_.list_level_ == 1) {
          // if is the first paragraph in list, add list margin top to
          // paragraph.
          context_.block_style_.margin_top_ +=
              style_.unordered_list_.block_.margin_top_;
          context_.block_style_.padding_top_ +=
              style_.unordered_list_.block_.padding_top_;
        }
      } else if (list_type == discount::OL) {
        float indent =
            style_.ordered_list_.indent_.indent_ >= 0
                ? style_.ordered_list_.indent_.indent_
                : style_.ordered_list_number_.block_.margin_left_ +
                      style_.ordered_list_number_.block_.margin_left_ +
                      style_.ordered_list_.ordered_list_.number_font_size_;
        context_.block_style_.margin_left_ +=
            (context_.list_level_ - 1) * indent;
        context_.indent_ = (context_.list_level_ - 1) * indent;
        context_.have_normal_text_ = true;
        if (context_.list_index_stack_.back() == context_.list_start_index_ &&
            context_.list_level_ == 1) {
          context_.block_style_.margin_top_ +=
              style_.ordered_list_.block_.margin_top_;
          context_.block_style_.padding_top_ +=
              style_.ordered_list_.block_.padding_top_;
        }
      }
    } else if (type == discount::CODE) {
      context_.border_type_ = MarkdownBorder::kRect;
      context_.block_style_ = style_.code_block_.block_;
      context_.border_style_ = style_.code_block_.border_;
      context_.block_style_.margin_left_ += quote_indent;
    } else if (type == discount::TABLE) {
      context_.block_style_ = style_.table_.block_;
      context_.border_style_ = style_.table_.border_;
      context_.border_type_ = MarkdownBorder::kNone;
      context_.block_style_.margin_left_ += quote_indent;
    } else if (type == discount::HDR) {
      context_.block_style_ = GetHNBlockStyle(style_, context_.hn_);
      context_.block_style_.margin_left_ += quote_indent;
    } else {
      auto parent_type = context_.para_stack_[context_.para_stack_.size() - 2];
      if (parent_type == discount::SOURCE) {
        // not in other block node
        context_.block_style_ = style_.normal_text_.block_;
      } else if (context_.list_level_ > 0 &&
                 (context_.GetParagraph() == nullptr ||
                  context_.GetParagraph()->RunCount() == 0)) {
        context_.block_style_.margin_left_ += context_.indent_;
      }
    }
  }
  if (type == discount::OL || type == discount::UL) {
    context_.list_level_++;
    context_.list_level_ += context_.list_extra_level_;
    context_.list_level_stack_.emplace_back(context_.list_level_);
    context_.list_index_stack_.emplace_back(context_.list_start_index_ - 1);
  }
  if (type == discount::QUOTE) {
    context_.quote_level_++;
    // TODO(zhouchaoying): temporarily fix quote border, will be removed next
    // commit
    if (context_.quote_level_ == 1) {
      context_.quote_start_para_ =
          static_cast<int>(document_->GetParagraphs().size());
    }
  }
}

std::string MarkdownParserEmbed::MarkdownNumberTypeToString(
    serval::markdown::MarkdownNumberType type, int index) {
  if (type == MarkdownNumberType::kNumber) {
    return std::to_string(index);
  } else if (type == MarkdownNumberType::kAlphabet) {
    std::string str;
    index -= 1;
    if (index < 26) {
      str += static_cast<char>(static_cast<int>('a') + index);
    } else {
      int high = index / 26;
      int low = index % 26;
      str += static_cast<char>(static_cast<int>('a') + high);
      str += static_cast<char>(static_cast<int>('a') + low);
    }
    return str;
  } else if (type == MarkdownNumberType::kRomanNumerals) {
    static const char* level_1[] = {"",  "I",  "II",  "III",  "IV",
                                    "V", "VI", "VII", "VIII", "IX"};
    static const char* level_2[] = {"",  "X",  "XX",  "XXX",  "XL",
                                    "L", "LX", "LXX", "LXXX", "XC"};
    static const char* level_3[] = {"",  "C",  "CC",  "CCC",  "CD",
                                    "D", "DC", "DCC", "DCCC", "CM"};
    std::string str;
    str += level_3[(index / 100) % 10];
    str += level_2[(index / 10) % 10];
    str += level_1[(index) % 10];
    return str;
  } else {
    return std::to_string(index);
  }
}

void MarkdownParserEmbed::OnParagraphEnd() {
  int type = context_.para_stack_.back();
  if (type == discount::LISTITEM && context_.GetParagraph()) {
    // A list item without child blocks still has a marker.
    GenerateParagraph(discount::MARKUP);
  }
  context_.para_stack_.pop_back();
  if (type == discount::QUOTE) {
    // TODO(zhouchaoying): temporarily fix quote border, will be removed next
    // commit
    if (context_.quote_level_ == 1) {
      if (context_.quote_start_para_ >= 0 &&
          context_.quote_start_para_ <
              static_cast<int>(document_->GetParagraphs().size())) {
        document_->AddQuoteRange(
            Range{context_.quote_start_para_,
                  static_cast<int>(document_->GetParagraphs().size())});
        document_->GetParagraphs().back()->SetSpaceAfter(0);
      }
    }
    context_.quote_level_--;
  } else if ((type == discount::OL || type == discount::UL) &&
             !context_.list_index_stack_.empty()) {
    if (context_.list_index_stack_.back() != context_.list_start_index_ - 1 &&
        context_.list_level_ == 1) {
      // if list has at least one paragraph, add list margin bottom to the last
      // paragraph.
      MarkdownBlockStylePart* list_block_style = nullptr;
      if (type == discount::OL) {
        list_block_style = &style_.ordered_list_.block_;
      } else if (type == discount::UL) {
        list_block_style = &style_.unordered_list_.block_;
      }
      if (list_block_style != nullptr && !document_->GetParagraphs().empty()) {
        auto& last_para = document_->GetParagraphs().back();
        auto block = last_para->GetBlockStyle();
        block.margin_bottom_ += list_block_style->margin_bottom_;
        block.padding_bottom_ += list_block_style->padding_bottom_;
        last_para->SetBlockStyle(block);
      }
    }
    context_.list_level_--;
    context_.list_level_stack_.pop_back();
    context_.list_index_stack_.pop_back();
    context_.list_level_ = context_.list_level_stack_.empty()
                               ? 0
                               : context_.list_level_stack_.back();
    context_.list_start_index_ = 1;
    context_.indent_ = 0;
  }
  if (type == discount::HR) {
    if (context_.processed_markdown_length_ >= context_.markdown_start_ &&
        context_.processed_markdown_length_ < context_.markdown_end_) {
      MarkdownStyleInitializer::ResetBlockStyle(&context_.block_style_);
      MarkdownStyleInitializer::ResetBorderStyle(&context_.border_style_);
      context_.border_style_ = style_.split_.border_;
      context_.block_style_ = style_.split_.block_;
      context_.border_type_ = MarkdownBorder::kTop;
      auto para = std::make_shared<MarkdownElement>(MarkdownElementType::kNone);
      para->SetCharStart(context_.char_offset_);
      para->SetSpaceAfter(style_.normal_text_.base_.paragraph_space_);
      GenerateElement(para.get());
      document_->AddParagraph(std::move(para));
    }
  } else if (type == discount::TABLE) {
    auto table =
        std::static_pointer_cast<MarkdownTableElement>(context_.PopElement());
    if (!table->GetTable()->Empty()) {
      GenerateTable(table.get());
      document_->AddParagraph(std::move(table));
    }
  } else if (auto* paragraph = context_.GetParagraph()) {
    if (paragraph->CharCount() > 0) {
      GenerateParagraph(type);
    } else {
      context_.PopElement();
    }
  }
  if (type == discount::HDR) {
    context_.hn_ = -1;
  }
}

void MarkdownParserEmbed::SetParagraphStyle(
    const serval::markdown::MarkdownBaseStylePart& base_style_part,
    textra_paragraph_style_t* style, MarkdownElement* element) {
  SetParagraphStyle(document_, base_style_part, style, element,
                    context_.line_height_rule_);
}

void MarkdownParserEmbed::SetParagraphStyle(
    MarkdownDocument* document, const MarkdownBaseStylePart& base_style_part,
    textra_paragraph_style_t* style, MarkdownElement* element,
    textra_line_height_rule_t line_height_rule) {
  if (base_style_part.line_height_ > 0) {
    textra_paragraph_style_set_line_height(style, base_style_part.line_height_,
                                           line_height_rule);
  }
  if (base_style_part.line_space_ >= 0) {
    textra_paragraph_style_set_line_space_after(style,
                                                base_style_part.line_space_);
  }
  textra_paragraph_style_set_break_around_punctuation_allowed(
      style, document->GetAllowBreakAroundPunctuation());
  if (base_style_part.text_overflow_ == MarkdownTextOverflow::kEllipsis) {
    if (!document->GetTruncationText().empty()) {
      const auto text = U16StringToU8(document->GetTruncationText());
      textra_paragraph_style_set_ellipsis(style, text.data(),
                                          static_cast<uint32_t>(text.size()));
    } else if (auto* delegate = document->GetTruncationHandle()) {
      textra_paragraph_style_set_ellipsis_delegate(style, delegate);
    } else if (document->truncation_placeholder_) {
      textra_paragraph_style_set_ellipsis_delegate(
          style, document->truncation_placeholder_.get());
    }
  }
  if (base_style_part.text_maxline_ > 0) {
    textra_paragraph_style_set_max_lines(style, base_style_part.text_maxline_);
  }
  if (element != nullptr) {
    element->SetTextOverflow(base_style_part.text_overflow_);
    if (base_style_part.paragraph_space_ >= 0) {
      element->SetSpaceAfter(base_style_part.paragraph_space_);
    }
    if (base_style_part.last_line_alignment_ != MarkdownTextAlign::kUndefined) {
      element->SetLastLineAlign(base_style_part.last_line_alignment_);
    }
  }
  if (base_style_part.direction_ != MarkdownDirection::kNormal) {
    textra_paragraph_style_set_write_direction(
        style, ConvertWriteDirection(base_style_part.direction_));
  }
  if (base_style_part.text_align_ != MarkdownTextAlign::kUndefined) {
    textra_paragraph_style_set_horizontal_alignment(
        style, ConvertTextAlign(base_style_part.text_align_));
  }
  if (base_style_part.text_indent_ > 0) {
    textra_paragraph_style_set_first_line_indent(style,
                                                 base_style_part.text_indent_);
  }
  serval::text::Style default_style;
  serval::text::CreateHandle(default_style,
                             textra_paragraph_style_get_default_style, style);
  SetTTStyleByMarkdownBaseStyle(document, base_style_part, default_style.get());
  textra_paragraph_style_set_default_style(style, default_style.get());
}

void MarkdownParserEmbed::SetTTStyleByMarkdownBaseStyle(
    MarkdownDocument* document, const MarkdownBaseStylePart& base_style_part,
    textra_style_t* style) {
  auto loader = document->GetResourceLoader();
  if (loader != nullptr &&
      (!base_style_part.font_.empty() ||
       (base_style_part.font_weight_ != MarkdownFontWeight::kNormal &&
        base_style_part.font_weight_ != MarkdownFontWeight::kBold))) {
    auto font = loader->LoadFont(base_style_part.font_.c_str(),
                                 base_style_part.font_weight_);
    if (!font) {
      serval::text::CreateHandle(font, textra_font_descriptor_create);
      if (base_style_part.font_weight_ >= MarkdownFontWeight::k100) {
        const int weight = (static_cast<int>(base_style_part.font_weight_) -
                            static_cast<int>(MarkdownFontWeight::k100) + 1) *
                           100;
        const textra_font_style_t font_style{weight, TEXTRA_FONT_WIDTH_NORMAL,
                                             TEXTRA_FONT_SLANT_UPRIGHT};
        textra_font_descriptor_set_font_style(font.get(), &font_style);
      }
    }
    textra_style_set_font_descriptor(style, font.get());
  }
  if (base_style_part.font_size_ >= 0) {
    textra_style_set_text_size(style, base_style_part.font_size_);
  }
  SetTTRangeStyleByMarkdownBaseStyle(base_style_part, style);
}

void MarkdownParserEmbed::SetTTRangeStyleByMarkdownBaseStyle(
    const MarkdownBaseStylePart& base_style_part, textra_style_t* style) {
  if (base_style_part.font_style_ != MarkdownFontStyle::kUndefined) {
    textra_style_set_italic(
        style, base_style_part.font_style_ == MarkdownFontStyle::kItalic);
  }
  if (base_style_part.color_ != MarkdownStyleInitializer::COLOR_UNDEFINED) {
    textra_style_set_foreground_color(style, base_style_part.color_);
  }
  if (base_style_part.background_color_ !=
      MarkdownStyleInitializer::COLOR_UNDEFINED) {
    textra_style_set_background_color(style, base_style_part.background_color_);
  }
  if (base_style_part.word_break_ == MarkdownWordBreak::kBreakAll) {
    textra_style_set_word_break(style, TEXTRA_WORD_BREAK_BREAK_ALL);
  }
  if (base_style_part.font_weight_ == MarkdownFontWeight::kBold) {
    textra_style_set_bold(style, true);
  }
}

void MarkdownParserEmbed::SetTTStyleByMarkdownBaseStyle(
    const serval::markdown::MarkdownBaseStylePart& base_style_part,
    textra_style_t* style) {
  SetTTStyleByMarkdownBaseStyle(document_, base_style_part, style);
}

void MarkdownParserEmbed::SetDecorationStyle(
    const serval::markdown::MarkdownDecorationStylePart& decoration_style_part,
    textra_style_t* style) {
  if (decoration_style_part.text_decoration_line_ ==
          MarkdownTextDecorationLine::kNone ||
      decoration_style_part.text_decoration_style_ ==
          MarkdownTextDecorationStyle::kNone) {
    return;
  }
  textra_style_set_decoration_color(
      style, decoration_style_part.text_decoration_color_);
  textra_style_set_decoration_thickness_multiplier(
      style, decoration_style_part.text_decoration_thickness_);
  textra_style_set_decoration_style(
      style,
      ConvertDecorationStyle(decoration_style_part.text_decoration_style_));
  textra_style_set_decoration_type(
      style,
      ConvertDecorationLine(decoration_style_part.text_decoration_line_));
  if (decoration_style_part.text_decoration_style_ ==
      MarkdownTextDecorationStyle::kDashed) {
    textra_style_set_decoration_element_length(
        style, MarkdownScreenMetrics::DPToPx(2.5f));
    textra_style_set_decoration_gap_length(style,
                                           MarkdownScreenMetrics::DPToPx(1.5f));
    textra_style_set_decoration_side_margin(
        style, MarkdownScreenMetrics::DPToPx(2.5f));
  }
}

textra_decoration_t MarkdownParserEmbed::ConvertDecorationLine(
    serval::markdown::MarkdownTextDecorationLine line) {
  switch (line) {
    case MarkdownTextDecorationLine::kUnderline:
      return TEXTRA_DECORATION_UNDERLINE;
    case MarkdownTextDecorationLine::kOverline:
      return TEXTRA_DECORATION_OVERLINE;
    case MarkdownTextDecorationLine::kLineThrough:
      return TEXTRA_DECORATION_LINE_THROUGH;
    default:
      return TEXTRA_DECORATION_NONE;
  }
}

textra_line_style_t MarkdownParserEmbed::ConvertDecorationStyle(
    serval::markdown::MarkdownTextDecorationStyle type) {
  switch (type) {
    case MarkdownTextDecorationStyle::kSolid:
      return TEXTRA_LINE_STYLE_SOLID;
    case MarkdownTextDecorationStyle::kDouble:
      return TEXTRA_LINE_STYLE_DOUBLE;
    case MarkdownTextDecorationStyle::kDotted:
      return TEXTRA_LINE_STYLE_DOTTED;
    case MarkdownTextDecorationStyle::kDashed:
      return TEXTRA_LINE_STYLE_DASHED;
    case MarkdownTextDecorationStyle::kWavy:
      return TEXTRA_LINE_STYLE_WAVY;
    default:
      return TEXTRA_LINE_STYLE_NONE;
  }
}

textra_character_alignment_t MarkdownParserEmbed::ConvertVerticalAlign(
    MarkdownVerticalAlign align) {
  switch (align) {
    case MarkdownVerticalAlign::kBaseline:
      return TEXTRA_CHARACTER_ALIGNMENT_BASELINE;
    case MarkdownVerticalAlign::kTop:
      return TEXTRA_CHARACTER_ALIGNMENT_TOP;
    case MarkdownVerticalAlign::kBottom:
      return TEXTRA_CHARACTER_ALIGNMENT_BOTTOM;
    case MarkdownVerticalAlign::kCenter:
      return TEXTRA_CHARACTER_ALIGNMENT_MIDDLE;
    case MarkdownVerticalAlign::kTextTop:
      return TEXTRA_CHARACTER_ALIGNMENT_TEXT_TOP;
    case MarkdownVerticalAlign::kTextBottom:
      return TEXTRA_CHARACTER_ALIGNMENT_TEXT_BOTTOM;
    case MarkdownVerticalAlign::kLength:
    default:
      return TEXTRA_CHARACTER_ALIGNMENT_BASELINE;
  }
}

textra_write_direction_t MarkdownParserEmbed::ConvertWriteDirection(
    MarkdownDirection direction) {
  switch (direction) {
    case MarkdownDirection::kLtr:
      return TEXTRA_WRITE_DIRECTION_LTR;
    case MarkdownDirection::kRtl:
      return TEXTRA_WRITE_DIRECTION_RTL;
    default:
      return TEXTRA_WRITE_DIRECTION_AUTO;
  }
}

textra_horizontal_alignment_t MarkdownParserEmbed::ConvertTextAlign(
    MarkdownTextAlign align) {
  switch (align) {
    case MarkdownTextAlign::kLeft:
      return TEXTRA_HORIZONTAL_ALIGNMENT_LEFT;
    case MarkdownTextAlign::kCenter:
      return TEXTRA_HORIZONTAL_ALIGNMENT_CENTER;
    case MarkdownTextAlign::kRight:
      return TEXTRA_HORIZONTAL_ALIGNMENT_RIGHT;
    case MarkdownTextAlign::kJustify:
      return TEXTRA_HORIZONTAL_ALIGNMENT_JUSTIFY;
    case MarkdownTextAlign::kStart:
      return TEXTRA_HORIZONTAL_ALIGNMENT_START;
    case MarkdownTextAlign::kEnd:
      return TEXTRA_HORIZONTAL_ALIGNMENT_END;
    default:
      return TEXTRA_HORIZONTAL_ALIGNMENT_START;
  }
}

std::pair<uint32_t, uint32_t>
MarkdownParserEmbed::GetTextLineByteRangeByMarkdownRange(uint32_t line_offset,
                                                         uint32_t line_length) {
  uint32_t line_start = line_offset;
  uint32_t line_end = line_offset + line_length;
  if (line_end == line_start)
    return {-1, -1};
  if (line_start >= context_.markdown_end_) {
    return {0, 0};
  }
  if (line_end < context_.markdown_start_) {
    return {0, 0};
  }
  return {std::max(line_start, context_.markdown_start_) - line_start,
          std::min(line_end, context_.markdown_end_) - line_start};
}

void MarkdownParserEmbed::OnParagraphText(discount::Line* text_line) {
  if (text_line == nullptr) {
    return;
  }
  auto* first_line = text_line;
  auto* last_line = text_line;
  while (last_line->next != nullptr)
    last_line = last_line->next;
  context_.processed_markdown_length_ =
      static_cast<uint32_t>(last_line->markdown_offset + last_line->text.size);
  context_.markdown_source_range_ =
      Range{.start_ = first_line->markdown_offset,
            .end_ = last_line->markdown_offset + last_line->text.size};
  discount::Line* text_end = nullptr;
  if (context_.para_stack_.back() == discount::CODE) {
    if (strncmp(text_line->text.text + text_line->dle, "```", 3) == 0) {
      auto end = text_line;
      while (end->next != nullptr) {
        end = end->next;
      }
      if (end != text_line &&
          strncmp(end->text.text + end->dle, "```", 3) == 0) {
        text_end = end;
      }
      text_line = text_line->next;
    }
  }
  if (context_.para_stack_.back() == discount::CODE) {
    context_.have_normal_text_ = true;
    auto run_style = NewMarkdownTextStyle();
    SetTTStyleByMarkdownBaseStyle(style_.code_block_.base_, run_style.get());
    while (text_line != text_end) {
      auto [line_start, line_end] = GetTextLineByteRangeByMarkdownRange(
          static_cast<uint32_t>(text_line->markdown_offset),
          static_cast<uint32_t>(text_line->text.size));
      if (line_end <= line_start) {
        if (text_line->text.size == 0 &&
            static_cast<uint32_t>(text_line->markdown_offset) >=
                context_.markdown_start_ &&
            static_cast<uint32_t>(text_line->markdown_offset) <
                context_.markdown_end_ &&
            text_line->next != text_end) {
          context_.GetParagraph()->AppendText(run_style.get(), "\n");
        }
        text_line = text_line->next;
        continue;
      }
      char* content = text_line->text.text + line_start;
      int len = line_end - line_start;
      int32_t char_start =
          context_.GetParagraph()->CharCount() + context_.char_offset_;
      context_.GetParagraph()->AppendText(run_style.get(),
                                          std::string_view(content, len));
      int32_t char_end =
          context_.GetParagraph()->CharCount() + context_.char_offset_;
      auto markdown_start = text_line->markdown_offset + line_start;
      auto markdown_end = text_line->markdown_offset + line_end;
      document_->markdown_index_to_char_index_.emplace_back(
          Range{MarkdownSourceByteIndexToCharIndex(markdown_start),
                MarkdownSourceByteIndexToCharIndex(markdown_end)},
          Range{char_start, char_end});
      text_line = text_line->next;
      if (text_line != text_end) {
        context_.GetParagraph()->AppendText(run_style.get(), "\n");
      }
    }
  } else if (context_.para_stack_.back() == discount::TABLE) {
    if (static_cast<uint32_t>(text_line->markdown_offset) >=
            context_.markdown_start_ &&
        context_.markdown_end_ >
            static_cast<uint32_t>(text_line->markdown_offset)) {
      context_.enable_split_render_ = false;
      HandleTableLines(text_line);
      context_.enable_split_render_ = true;
    }
  } else {
    auto run_style = NewMarkdownTextStyle();
    if (context_.hn_ <= 0 || context_.hn_ > 6) {
      if (context_.quote_level_ > 0) {
        SetTTStyleByMarkdownBaseStyle(style_.quote_.base_, run_style.get());
      } else if (context_.list_level_ > 0) {
        int list_type =
            context_.para_stack_.size() < 3
                ? -1
                : context_.para_stack_[context_.para_stack_.size() - 3];
        if (list_type == discount::OL || list_type == discount::UL) {
          if ((context_.markdown_start_ >
                   static_cast<uint32_t>(text_line->markdown_offset) ||
               context_.markdown_end_ <=
                   static_cast<uint32_t>(text_line->markdown_offset)) &&
              context_.GetParagraph() != nullptr) {
            // remove list mark/number but apply list indent
            auto para_style =
                CopyMarkdownParagraphStyle(context_.GetParagraph()->style());
            float indent = 0;
            textra_paragraph_style_get_hanging_indent(para_style.get(),
                                                      &indent);
            context_.PopElement();
            context_.PushParagraph(context_.char_offset_);
            textra_paragraph_style_set_first_line_indent(para_style.get(),
                                                         indent);
            context_.GetParagraph()->SetStyle(para_style.get());
          }
        }
        if (list_type == discount::OL) {
          SetTTStyleByMarkdownBaseStyle(style_.ordered_list_.base_,
                                        run_style.get());
        } else if (list_type == discount::UL) {
          SetTTStyleByMarkdownBaseStyle(style_.unordered_list_.base_,
                                        run_style.get());
        }
      } else {
        SetTTStyleByMarkdownBaseStyle(style_.normal_text_.base_,
                                      run_style.get());
      }
    } else {
      SetTTStyleByMarkdownBaseStyle(GetHNStyle(style_, context_.hn_),
                                    run_style.get());
    }
    std::string content = "";
    int32_t markdown_offset = text_line->markdown_offset;
    context_.lines_offset_.emplace_back(0);
    int32_t offset{0};
    while (text_line != text_end) {
      auto [line_start, line_end] = GetTextLineByteRangeByMarkdownRange(
          static_cast<uint32_t>(text_line->markdown_offset),
          static_cast<uint32_t>(text_line->text.size));
      if (line_start >= line_end) {
        text_line = text_line->next;
        continue;
      }
      content += TrimTrailingSpace(
          std::string_view(text_line->text.text, text_line->text.size));
      int32_t text_line_end_offset =
          text_line->markdown_offset + text_line->text.size;
      text_line = text_line->next;
      if (text_line != text_end) {
        if (!content.empty()) {
          content += "\n";
        }
        offset += text_line->markdown_offset - text_line_end_offset - 1;
        context_.lines_offset_.emplace_back(offset);
      }
    }
    ParseInlineSyntax(content, context_.GetParagraph(), run_style.get(),
                      &context_.have_normal_text_, context_.char_offset_,
                      markdown_offset, true);
    context_.lines_offset_.clear();
    context_.line_index_ = 0;
  }
}

void MarkdownParserEmbed::GenerateElement(
    serval::markdown::MarkdownElement* element) {
  element->SetBlockStyle(context_.block_style_);
  element->SetBorderStyle(context_.border_style_);
  element->SetBorderType(context_.border_type_);
}

void MarkdownParserEmbed::GenerateParagraph(int type) {
  auto para = context_.PopParagraph();
  auto* paragraph_style = para->GetParagraph()->style();
  if (context_.quote_level_ > 0) {
    SetParagraphStyle(style_.quote_.base_, paragraph_style, para.get());
  } else if (context_.list_level_ > 0) {
    int list_type = context_.para_stack_[context_.para_stack_.size() - 2];
    if (list_type == discount::UL) {
      SetParagraphStyle(style_.unordered_list_.base_, paragraph_style,
                        para.get());
    } else if (list_type == discount::OL) {
      SetParagraphStyle(style_.ordered_list_.base_, paragraph_style,
                        para.get());
    }
  } else if (type == discount::CODE) {
    SetParagraphStyle(style_.code_block_.base_, paragraph_style, para.get());
  } else if (context_.hn_ > 0) {
    SetParagraphStyle(GetHNStyle(style_, context_.hn_), paragraph_style,
                      para.get());
  } else {
    SetParagraphStyle(style_.normal_text_.base_, paragraph_style, para.get());
  }
  if (!context_.extra_class_.empty()) {
    const auto style = style_.span_styles_.find(context_.extra_class_);
    if (style != style_.span_styles_.end()) {
      SetParagraphStyle(style->second.base_, paragraph_style, para.get());
      const auto& block = style->second.block_;
      context_.block_style_.margin_top_ = block.margin_top_;
      context_.block_style_.padding_top_ = block.padding_top_;
      context_.block_style_.margin_bottom_ = block.margin_bottom_;
      context_.block_style_.padding_bottom_ = block.padding_bottom_;
    }
    context_.extra_class_ = {};
  }
  if (!context_.have_normal_text_) {
    textra_paragraph_style_set_horizontal_alignment(
        paragraph_style, TEXTRA_HORIZONTAL_ALIGNMENT_CENTER);
    textra_paragraph_style_set_vertical_alignment(
        paragraph_style, TEXTRA_VERTICAL_ALIGNMENT_CENTER);
  }
  GenerateElement(para.get());
  auto char_count = para->GetParagraph()->CharCount();
  para->SetCharCount(char_count);
  context_.char_offset_ += char_count;
  if (type == discount::CODE) {
    para->SetScrollX(style_.code_block_.scroll_.scroll_x_);
  }
  para->SetMarkdownSourceType(
      ParagraphTypeToSyntaxType(static_cast<discount::ParagraphType>(type)));
  para->SetMarkdownSourceRange(
      Range{.start_ = MarkdownSourceByteIndexToCharIndex(
                context_.markdown_source_range_.start_),
            .end_ = MarkdownSourceByteIndexToCharIndex(
                context_.markdown_source_range_.end_)});
  document_->AddParagraph(std::move(para));
}

void MarkdownParserEmbed::GenerateTable(
    serval::markdown::MarkdownTableElement* table) {
  GenerateElement(table);
  auto* content = table->GetTable();
  content->SetCellStyle(style_.table_cell_.block_);
  content->SetCellBackground(style_.table_cell_.base_.background_color_);
  content->SetHeaderStyle(style_.table_header_.block_);
  content->SetHeaderBackground(style_.table_header_.base_.background_color_);
  content->SetTableStyle(style_.table_.table_);
  table->SetCharCount(content->GetCharCount());
  context_.char_offset_ += content->GetCharCount();
  table->SetSpaceAfter(0);
  table->SetTextOverflow(style_.table_cell_.base_.text_overflow_);
  table->SetScrollX(style_.table_.scroll_.scroll_x_);
}

float MarkdownParserEmbed::AppendListMark(int list_type, int checked) {
  std::shared_ptr<MarkdownDrawable> mark;
  auto align = style_.unordered_list_marker_.align_.vertical_align_;
  const char* alt_text = "- ";
  if (checked >= 0) {
    const auto& list_text = list_type == discount::OL
                                ? style_.ordered_list_.base_
                                : style_.unordered_list_.base_;
    const float font_size = context_.quote_level_ > 0
                                ? style_.quote_.base_.font_size_
                                : list_text.font_size_;
    mark = std::make_shared<MarkdownTaskListMarkerDelegate>(
        checked == 1, style_.task_list_marker_, font_size);
    align = MarkdownVerticalAlign::kBaseline;
    alt_text = checked ? "[x] " : "[ ] ";
    context_.line_height_rule_ = TEXTRA_LINE_HEIGHT_RULE_AT_LEAST;
  } else {
    auto mark_type = style_.unordered_list_marker_.marker_.mark_type_;
    if (mark_type == MarkdownMarkType::kMixed) {
      mark_type = static_cast<MarkdownMarkType>(
          (context_.list_level_ - 1) %
          static_cast<int>(MarkdownMarkType::kMixed));
    }
    mark = std::make_shared<MarkdownUnorderedListMarkDelegate>(
        mark_type, style_.unordered_list_marker_);
  }
  const float width =
      checked >= 0 ? style_.task_list_marker_.GetAdvance() : mark->GetAdvance();
  auto style = NewMarkdownTextStyle();
  textra_style_set_vertical_alignment(style.get(), ConvertVerticalAlign(align));
  context_.GetCurrentElement()->AddShapeRunAltText(
      context_.GetParagraph()->CharCount(), alt_text);
  context_.GetParagraphElement()->AddShapeRun(style.get(), std::move(mark));
  return width;
}

float MarkdownParserEmbed::AppendOrderedListNumber() {
  MarkdownNumberType number_type =
      style_.ordered_list_.ordered_list_.number_type_;
  if (number_type == MarkdownNumberType::kMixed) {
    number_type = static_cast<MarkdownNumberType>(
        (context_.list_level_ - 1) %
        (static_cast<int>(MarkdownNumberType::kMixed)));
  }
  auto number_style = NewMarkdownTextStyle();
  SetTTStyleByMarkdownBaseStyle(style_.ordered_list_number_.base_,
                                number_style.get());
  auto number_str = MarkdownNumberTypeToString(
                        number_type, context_.list_index_stack_.back()) +
                    ".";
  auto tmp_para = std::make_unique<MarkdownTextParagraph>();
  if (style_.ordered_list_number_.block_.margin_left_ > 0) {
    context_.GetParagraphElement()->AddGhostShapeRun(
        nullptr, std::make_unique<MarkdownEmptySpaceDelegate>(
                     style_.ordered_list_number_.block_.margin_left_));
  }
  context_.GetParagraph()->AppendText(number_style.get(), number_str);
  if (style_.ordered_list_number_.block_.margin_right_ > 0) {
    context_.GetParagraphElement()->AddGhostShapeRun(
        nullptr, std::make_unique<MarkdownEmptySpaceDelegate>(
                     style_.ordered_list_number_.block_.margin_right_));
  }
  tmp_para->AppendText(
      number_style.get(),
      std::string_view(number_str.c_str(),
                       static_cast<uint32_t>(number_str.length())));
  auto [width, _] = MarkdownLayout::MeasureParagraph(
      document_->GetContextPtr(), tmp_para.get(),
      std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), -1);
  return width + style_.ordered_list_number_.block_.margin_left_ +
         style_.ordered_list_number_.block_.margin_right_;
}

void MarkdownParserEmbed::HandleTableLines(discount::Line* text_line) {
  auto* table = static_cast<MarkdownTableElement*>(context_.GetCurrentElement())
                    ->GetTable();
  int line_count = 0;
  for (discount::Line* tmp = text_line; tmp != nullptr; tmp = tmp->next) {
    line_count++;
  }
  // remove align line
  line_count -= 1;

  auto cell_base = style_.table_cell_.base_;
  serval::text::ParagraphStyle paragraph_style;
  serval::text::CreateHandle(paragraph_style, textra_paragraph_style_create);
  SetParagraphStyle(cell_base, paragraph_style.get(), nullptr);
  serval::text::ParagraphStyle header_paragraph_style;
  serval::text::CreateHandle(header_paragraph_style,
                             textra_paragraph_style_clone,
                             paragraph_style.get());
  SetParagraphStyle(style_.table_header_.base_, header_paragraph_style.get(),
                    nullptr);
  auto run_style = NewMarkdownTextStyle();
  SetTTStyleByMarkdownBaseStyle(cell_base, run_style.get());
  // header
  auto* header_line = text_line;
  auto header_string =
      TrimSpace({text_line->text.text, (size_t)(text_line->text.size)});
  auto split = Split(header_string, '|');
  int col_count = static_cast<int>(split.size());
  if (line_count > 0 && !split.empty()) {
    table->Resize(line_count, col_count);
  }
  text_line = text_line->next;
  // align
  auto align =
      HandleTableAlign({text_line->text.text, (size_t)(text_line->text.size)});
  if (align.size() < split.size()) {
    align.resize(split.size(), TEXTRA_HORIZONTAL_ALIGNMENT_LEFT);
  }
  text_line = text_line->next;
  // content
  uint32_t char_offset = 0;
  for (int col = 0; col < col_count; col++) {
    auto str = TrimSpace(split[col]);
    MarkdownTableCell cell{
        .element_ = nullptr,
        .alignment_ = align[col],
        .vertical_alignment_ = style_.table_header_.align_.vertical_align_,
        .char_start_ = char_offset,
        .char_count_ = 0,
    };
    if (!str.empty()) {
      context_.PushParagraph(context_.char_offset_ + char_offset);
      auto* para = context_.GetParagraph();
      auto header_style = CopyMarkdownTextStyle(run_style.get());
      auto header_base = style_.table_header_.base_;
      header_base.background_color_ = 0;
      SetTTStyleByMarkdownBaseStyle(header_base, header_style.get());
      para->SetStyle(header_paragraph_style.get());
      textra_paragraph_style_set_horizontal_alignment(para->style(),
                                                      align[col]);
      ParseInlineSyntax(
          str, para, header_style.get(), nullptr,
          char_offset + context_.char_offset_,
          static_cast<uint32_t>(str.data() - header_line->text.text) +
              header_line->markdown_offset,
          false);
      cell.element_ = context_.PopParagraph();
      cell.char_count_ = para->CharCount();
      cell.element_->SetCharCount(cell.char_count_);
    }
    table->SetCell(0, col, std::move(cell));
    char_offset += table->GetCell(0, col).char_count_;
  }
  int row_index = 1;
  while (text_line != nullptr) {
    auto line_string =
        TrimSpace({text_line->text.text, (size_t)(text_line->text.size)});
    split = Split(line_string, '|');
    for (int col = 0; col < col_count; col++) {
      auto str = col < static_cast<int>(split.size()) ? TrimSpace(split[col])
                                                      : std::string_view{};
      MarkdownTableCell cell{
          .element_ = nullptr,
          .alignment_ = align[col],
          .vertical_alignment_ = style_.table_cell_.align_.vertical_align_,
          .char_start_ = char_offset,
          .char_count_ = 0,
      };
      if (!str.empty()) {
        context_.PushParagraph(context_.char_offset_ + char_offset);
        auto* para = context_.GetParagraph();
        para->SetStyle(paragraph_style.get());
        textra_paragraph_style_set_horizontal_alignment(para->style(),
                                                        align[col]);
        ParseInlineSyntax(
            str, para, run_style.get(), nullptr,
            char_offset + context_.char_offset_,
            static_cast<uint32_t>(str.data() - text_line->text.text) +
                text_line->markdown_offset,
            false);
        cell.element_ = context_.PopParagraph();
        cell.char_count_ = para->CharCount();
        cell.element_->SetCharCount(cell.char_count_);
      }
      table->SetCell(row_index, col, std::move(cell));
      char_offset += table->GetCell(row_index, col).char_count_;
    }
    row_index++;
    text_line = text_line->next;
  }
  table->char_count_ = char_offset;
}

const MarkdownBaseStylePart& MarkdownParserEmbed::GetHNStyle(
    const MarkdownStyle& style, int hn) {
  switch (hn) {
    case 1:
      return style.h1_.base_;
    case 2:
      return style.h2_.base_;
    case 3:
      return style.h3_.base_;
    case 4:
      return style.h4_.base_;
    case 5:
      return style.h5_.base_;
    case 6:
      return style.h6_.base_;
    default:
      return style.normal_text_.base_;
  }
}

const MarkdownBlockStylePart& MarkdownParserEmbed::GetHNBlockStyle(
    const MarkdownStyle& style, int hn) {
  switch (hn) {
    case 1:
      return style.h1_.block_;
    case 2:
      return style.h2_.block_;
    case 3:
      return style.h3_.block_;
    case 4:
      return style.h4_.block_;
    case 5:
      return style.h5_.block_;
    case 6:
      return style.h6_.block_;
    default:
      return style.normal_text_.block_;
  }
}

std::vector<std::string_view> MarkdownParserEmbed::Split(
    const std::string_view& content, char split) {
  if (content.empty()) {
    return {};
  }
  size_t start = content[0] == split ? 1 : 0;
  std::vector<std::string_view> strs;
  for (size_t end = start; end < content.size(); end++) {
    if (content[end] == '\\') {
      end++;
    } else if (content[end] == split) {
      strs.emplace_back(content.substr(start, end - start));
      start = end + 1;
    }
  }
  if (start < content.size()) {
    strs.emplace_back(content.substr(start, content.size() - start));
  }
  return strs;
}

std::string_view MarkdownParserEmbed::TrimSpace(std::string_view origin) {
  return TrimLeadingSpace(TrimTrailingSpace(origin));
}

std::string_view MarkdownParserEmbed::TrimLeadingSpace(
    std::string_view origin) {
  size_t start = 0;
  for (; start < origin.size(); start++) {
    if (origin[start] != ' ' && origin[start] != '\t') {
      break;
    }
  }
  return origin.substr(start, origin.length() - start);
}

std::string_view MarkdownParserEmbed::TrimTrailingSpace(
    std::string_view origin) {
  int end = static_cast<int>(origin.size()) - 1;
  for (; end >= 0; end--) {
    if (origin[end] != ' ' && origin[end] != '\t') {
      break;
    }
  }
  return origin.substr(0, end + 1);
}

std::vector<textra_horizontal_alignment_t>
MarkdownParserEmbed::HandleTableAlign(const std::string_view& content) {
  auto split = Split(content, '|');
  std::vector<textra_horizontal_alignment_t> aligns(split.size());
  for (size_t i = 0; i < split.size(); i++) {
    auto str = TrimSpace(split[i]);
    if (str.size() < 2) {
      aligns[i] = TEXTRA_HORIZONTAL_ALIGNMENT_LEFT;
    } else {
      bool align_left = str.front() == ':';
      bool align_right = str.back() == ':';
      if (align_left && align_right) {
        aligns[i] = TEXTRA_HORIZONTAL_ALIGNMENT_CENTER;
      } else if (align_right) {
        aligns[i] = TEXTRA_HORIZONTAL_ALIGNMENT_RIGHT;
      } else {
        aligns[i] = TEXTRA_HORIZONTAL_ALIGNMENT_LEFT;
      }
    }
  }
  return aligns;
}

void MarkdownParserEmbed::OnListCheck(int checked) {
  const int list_type = context_.para_stack_[context_.para_stack_.size() - 2];
  const float width = list_type == discount::OL && checked < 0
                          ? AppendOrderedListNumber()
                          : AppendListMark(list_type, checked);
  textra_paragraph_style_set_hanging_indent(context_.GetParagraph()->style(),
                                            width);
  context_.indent_ += width;
}

void MarkdownParserEmbed::OnParagraphAlign(int align_type) {}

void MarkdownParserEmbed::OnHeaderNumber(int hn) {
  context_.hn_ = hn;
}

void MarkdownParserEmbed::OnListIndex(int index) {
  context_.list_start_index_ = index;
}

void MarkdownParserEmbed::OnListExtraLevel(int list_extra_level) {
  context_.list_extra_level_ = list_extra_level;
}

void MarkdownParserEmbed::ParseInlineSyntax(
    std::string_view content, MarkdownTextParagraph* para,
    const textra_style_t* base_style, bool* have_normal_text,
    uint32_t char_offset, uint32_t markdown_offset, bool check_paragraph_tag) {
  auto result = MarkdownInlineSyntaxParser::Parse(
      content, document_->GetEnableSyntaxCompletion());
  if (have_normal_text != nullptr) {
    for (auto& child : result->Children()) {
      if (child->GetSyntax() != MarkdownInlineSyntax::kImg) {
        *have_normal_text = true;
        break;
      }
    }
  }
  if (check_paragraph_tag && result->Children().size() == 1 &&
      result->Children().front()->GetSyntax() ==
          MarkdownInlineSyntax::kInlineHtml) {
    if (const auto* node = static_cast<MarkdownInlineHtmlTag*>(
            result->Children().front().get());
        node->GetTag() == "p" && !node->GetClass().empty()) {
      context_.extra_class_ = node->GetClass();
    }
  }
  AppendNodeToParagraph(result.get(), para, base_style, char_offset,
                        markdown_offset);
}

void MarkdownParserEmbed::AppendLinkToParagraph(
    MarkdownLinkNode* node, MarkdownTextParagraph* para,
    const textra_style_t* base_style, uint32_t char_offset,
    uint32_t markdown_offset) {
  auto new_style = CopyMarkdownTextStyle(base_style);
  SetTTStyleByMarkdownBaseStyle(style_.link_.base_, new_style.get());
  uint32_t count_before = para->CharCount();
  AppendChildrenToParagraph(node, para, new_style.get(), char_offset,
                            markdown_offset);
  uint32_t count_after = para->CharCount();
  auto decoration_style = NewMarkdownTextStyle();
  SetDecorationStyle(style_.link_.decoration_, decoration_style.get());
  para->ApplyPaint(decoration_style.get(), count_before,
                   count_after - count_before);
  if (char_offset != MarkdownElement::kNoDocumentOffset) {
    document_->AddLink(MarkdownLink{.url_ = std::string(node->GetLink()),
                                    .element_ = context_.element_stack_.back(),
                                    .char_start_ = char_offset + count_before,
                                    .char_count_ = count_after - count_before,
                                    .attached_paragraph_ = para,
                                    .char_start_in_paragraph_ = count_before});
  }
}

std::shared_ptr<MarkdownParagraphElement>
MarkdownParserEmbed::ParseImageAltText(std::string_view alt,
                                       const textra_style_t* base_style) {
  if (alt.empty() || !style_.image_.image_.enable_alt_text_)
    return nullptr;
  auto parent_context = std::exchange(context_, {});
  context_.enable_split_render_ = false;
  context_.PushParagraph(MarkdownElement::kNoDocumentOffset);
  auto* paragraph = context_.GetParagraph();
  textra_paragraph_style_set_horizontal_alignment(
      paragraph->style(), TEXTRA_HORIZONTAL_ALIGNMENT_CENTER);
  paragraph->AppendText(base_style, "\ufffd");
  ParseInlineSyntax(alt, paragraph, base_style, nullptr,
                    MarkdownElement::kNoDocumentOffset, 0, false);
  auto element = context_.PopParagraph();
  element->SetCharCount(paragraph->CharCount());
  context_ = std::move(parent_context);
  return element;
}

void MarkdownParserEmbed::AppendImgToParagraph(MarkdownImageNode* node,
                                               MarkdownTextParagraph* para,
                                               const textra_style_t* base_style,
                                               uint32_t char_offset,
                                               uint32_t markdown_offset) {
  std::string url(node->GetUrl());
  const bool is_inline = BeginsWith(url, kInlineViewSchema);
  const bool is_block = BeginsWith(url, kBlockViewSchema);
  const auto char_start = para->CharCount();
  auto* element = context_.GetParagraphElement();
  const auto line_height_rule = context_.line_height_rule_;
  context_.line_height_rule_ = TEXTRA_LINE_HEIGHT_RULE_AT_LEAST;

  std::shared_ptr<MarkdownDrawable> placeholder;
  if (is_inline || is_block) {
    context_.have_normal_text_ = true;
    auto id =
        url.substr(strlen(is_block ? kBlockViewSchema : kInlineViewSchema));
    if (id.empty()) {
      return;
    }
    const auto alt_index =
        element->AddShapeRunAltText(char_start, node->GetAltText());
    placeholder = std::make_shared<MarkdownRunPlaceholder>(
        *document_, *element,
        MarkdownViewRequest{std::move(id), alt_index, is_block,
                            MarkdownTextSize(base_style)},
        is_block ? 0 : context_.GetListMarkerWidth());
  } else {
    const float width = node->GetWidth() > 0
                            ? MarkdownScreenMetrics::DPToPx(node->GetWidth())
                            : style_.image_.size_.width_;
    const float height = node->GetHeight() > 0
                             ? MarkdownScreenMetrics::DPToPx(node->GetHeight())
                             : style_.image_.size_.height_;
    const auto alt_index =
        element->AddShapeRunAltText(char_start, node->GetAltText());
    float hanging_indent = 0;
    textra_paragraph_style_get_hanging_indent(para->style(), &hanging_indent);
    placeholder = std::make_shared<MarkdownRunPlaceholder>(
        *document_, *element,
        MarkdownImageRequest{
            std::move(url), alt_index, width, height,
            CopyMarkdownTextStyle(base_style),
            MarkdownEmbedImageOptions{
                std::string(node->GetCaption()), line_height_rule,
                ParseImageAltText(node->GetAltText(), base_style)}},
        hanging_indent);
  }
  element->AddShapeRun(base_style, std::move(placeholder));
  para->AllowInlineHeight();
  AddMarkdownIndexToCharIndexMap(
      char_offset, char_start, para->CharCount(), markdown_offset,
      static_cast<int32_t>(markdown_offset + node->GetText().length()));
}

void MarkdownParserEmbed::AppendInlineBorderLeft(
    const MarkdownBlockStylePart& block, const MarkdownBorderStylePart& border,
    MarkdownBackgroundStylePart* background, MarkdownParagraphElement* element,
    textra_style_t* style) {
  const float left_empty =
      block.margin_left_ + block.padding_left_ + border.border_width_;
  if (left_empty > 0) {
    auto left_delegate =
        std::make_unique<MarkdownEmptySpaceDelegate>(left_empty);
    element->AddGhostShapeRun(nullptr, std::move(left_delegate));
  }
  if (block.padding_left_ > 0 || block.padding_right_ > 0 ||
      (background != nullptr && !background->background_image_.empty())) {
    textra_style_set_background_color(style, 0);
  }
}

void MarkdownParserEmbed::AppendInlineBorderRight(
    MarkdownDocument* document, const MarkdownBaseStylePart& base,
    const MarkdownBlockStylePart& block, const MarkdownBorderStylePart& border,
    MarkdownBackgroundStylePart* background, MarkdownParagraphElement* element,
    uint32_t char_offset, uint32_t char_offset_end) {
  const float right_empty =
      block.margin_right_ + block.padding_right_ + border.border_width_;
  if (right_empty > 0) {
    auto right_delegate =
        std::make_unique<MarkdownEmptySpaceDelegate>(right_empty);
    element->AddGhostShapeRun(nullptr, std::move(right_delegate));
  }
  if (!element->HasDocumentOffset() || char_offset_end <= char_offset) {
    return;
  }
  if (block.padding_left_ > 0 || block.padding_right_ > 0 ||
      (background != nullptr && !background->background_image_.empty())) {
    auto attachment = std::make_unique<MarkdownTextAttachment>();
    attachment->start_index_ = char_offset;
    attachment->end_index_ = char_offset_end;
    attachment->rect_.left_ = std::make_unique<MarkdownLengthValue>(
        -block.padding_left_, StyleValuePattern::kRawPx);
    attachment->rect_.right_ = std::make_unique<MarkdownCalculateValue>(
        std::make_unique<MarkdownLengthValue>(100, StyleValuePattern::kPercent),
        OperatorType::kAdd,
        std::make_unique<MarkdownLengthValue>(block.padding_right_,
                                              StyleValuePattern::kRawPx));
    if (background != nullptr && !background->background_image_.empty()) {
      attachment->rect_.gradient_ = ParseBackgroundDrawableValue(
          background->background_image_, document->GetResourceLoader(),
          {.font_size_ = base.font_size_,
           .root_font_size_ =
               document->GetStyle().normal_text_.base_.font_size_},
          document->GetContextPtr());
    }
    if (attachment->rect_.gradient_ == nullptr) {
      attachment->rect_.color_ = base.background_color_;
    }
    attachment->rect_.radius_ = std::make_unique<MarkdownLengthValue>(
        border.border_radius_, StyleValuePattern::kRawPx);
    if (border.border_width_ > 0) {
      attachment->rect_.stroke_color_ = border.border_color_;
      attachment->rect_.stroke_width_ = std::make_unique<MarkdownLengthValue>(
          border.border_width_, StyleValuePattern::kRawPx);
    }
    document->border_attachments_.emplace_back(std::move(attachment));
  }
}

void MarkdownParserEmbed::AppendInlineCode(MarkdownInlineNode* node,
                                           MarkdownTextParagraph* para,
                                           const textra_style_t* base_style,
                                           uint32_t char_offset,
                                           uint32_t markdown_offset) {
  if (node->Children().empty())
    return;
  auto new_style = CopyMarkdownTextStyle(base_style);
  SetTTStyleByMarkdownBaseStyle(style_.inline_code_.base_, new_style.get());
  AppendInlineBorderLeft(style_.inline_code_.block_,
                         style_.inline_code_.border_, nullptr,
                         context_.GetParagraphElement(), new_style.get());
  auto char_start = char_offset + para->CharCount();
  AppendChildrenToParagraph(node, para, new_style.get(), char_offset,
                            markdown_offset);
  auto char_end = char_offset + para->CharCount();
  AppendInlineBorderRight(document_, style_.inline_code_.base_,
                          style_.inline_code_.block_,
                          style_.inline_code_.border_, nullptr,
                          context_.GetParagraphElement(), char_start, char_end);
}

void MarkdownParserEmbed::AppendFormula(MarkdownFormulaNode* node,
                                        MarkdownTextParagraph* para,
                                        const textra_style_t* base_style,
                                        uint32_t char_offset,
                                        uint32_t markdown_offset) {
  const auto text = node->GetText();
  auto* element = context_.GetParagraphElement();
  const auto char_start = para->CharCount();
  const auto alt_index = element->AddShapeRunAltText(char_start, text);
  auto placeholder = std::make_shared<MarkdownRunPlaceholder>(
      *document_, *element,
      MarkdownFormulaRequest{alt_index, node->GetDelimiterSize(),
                             node->IsDisplayMode(),
                             CopyMarkdownTextStyle(base_style)},
      context_.GetListMarkerWidth());
  element->AddShapeRun(base_style, std::move(placeholder));
  context_.line_height_rule_ = TEXTRA_LINE_HEIGHT_RULE_AT_LEAST;
  if (!element->HasDocumentOffset())
    return;
  // Quoted or indented lines have different offsets in the original source.
  const auto source_offset = [this]() {
    return context_.line_index_ < context_.lines_offset_.size()
               ? context_.lines_offset_[context_.line_index_]
               : 0;
  };
  const auto markdown_start = markdown_offset + source_offset();
  context_.line_index_ += std::count(text.begin(), text.end(), '\n');
  const auto markdown_end =
      static_cast<int32_t>(markdown_offset + text.size() + source_offset());
  document_->markdown_index_to_char_index_.emplace_back(
      Range{MarkdownSourceByteIndexToCharIndex(markdown_start),
            MarkdownSourceByteIndexToCharIndex(markdown_end)},
      Range{static_cast<int32_t>(char_offset + char_start),
            static_cast<int32_t>(char_offset + para->CharCount())});
}

void MarkdownParserEmbed::AppendRawText(MarkdownInlineNode* node,
                                        MarkdownTextParagraph* para,
                                        const textra_style_t* base_style,
                                        uint32_t char_offset,
                                        uint32_t markdown_offset) {
  if (node->GetSyntax() == MarkdownInlineSyntax::kBreakLine) {
    para->AppendText(base_style, "\n");
    context_.line_index_++;
    return;
  }
  int32_t piece_start = 0;
  int32_t piece_end = static_cast<int32_t>(node->GetText().length());
  if (context_.enable_split_render_) {
    auto range = GetTextLineByteRangeByMarkdownRange(
        markdown_offset + piece_start, piece_end - piece_start);
    if (range.first < range.second) {
      piece_end = range.second + piece_start;
      piece_start = range.first + piece_start;
    } else {
      piece_start = 0;
      piece_end = 0;
    }
  }
  if (piece_start == piece_end)
    return;
  std::string piece_str;
  if (node->GetSyntax() == MarkdownInlineSyntax::kHtmlEntity) {
    piece_str = static_cast<MarkdownHtmlEntityNode*>(node)->GetEntity();
    piece_end = piece_start + 1;
  } else {
    piece_str = std::string(
        node->GetText().substr(piece_start, piece_end - piece_start));
  }
  uint32_t char_start = para->CharCount();
  para->AppendText(base_style, piece_str.c_str());
  uint32_t char_end = para->CharCount();
  int32_t markdown_start = markdown_offset + piece_start;
  int32_t markdown_end = markdown_offset + piece_end;
  AddMarkdownIndexToCharIndexMap(char_offset, char_start, char_end,
                                 markdown_start, markdown_end);
}

void MarkdownParserEmbed::AddMarkdownIndexToCharIndexMap(uint32_t char_offset,
                                                         uint32_t char_start,
                                                         uint32_t char_end,
                                                         int32_t markdown_start,
                                                         int32_t markdown_end) {
  if (char_offset == MarkdownElement::kNoDocumentOffset)
    return;
  if (context_.line_index_ > 0 &&
      context_.line_index_ < context_.lines_offset_.size()) {
    const auto offset = context_.lines_offset_[context_.line_index_];
    markdown_start += offset;
    markdown_end += offset;
  }
  document_->markdown_index_to_char_index_.emplace_back(
      Range{MarkdownSourceByteIndexToCharIndex(markdown_start),
            MarkdownSourceByteIndexToCharIndex(markdown_end)},
      Range{static_cast<int32_t>(char_start + char_offset),
            static_cast<int32_t>(char_end + char_offset)});
}

void MarkdownParserEmbed::AppendInlineHtml(MarkdownInlineHtmlTag* node,
                                           MarkdownTextParagraph* para,
                                           const textra_style_t* base_style,
                                           uint32_t char_offset,
                                           uint32_t markdown_offset) {
  auto new_style = CopyMarkdownTextStyle(base_style);
  if (node->GetTag() == "br") {
    para->AppendText(base_style, "\n");
  } else if (node->GetTag() == "mark") {
    SetTTStyleByMarkdownBaseStyle(style_.mark_.base_, new_style.get());
    AppendInlineBorderLeft(style_.mark_.block_, style_.mark_.border_,
                           &style_.mark_.background_,
                           context_.GetParagraphElement(), new_style.get());
    auto start = char_offset + para->CharCount();
    AppendChildrenToParagraph(node, para, new_style.get(), char_offset,
                              markdown_offset);
    auto end = char_offset + para->CharCount();
    AppendInlineBorderRight(document_, style_.mark_.base_, style_.mark_.block_,
                            style_.mark_.border_, &style_.mark_.background_,
                            context_.GetParagraphElement(), start, end);
  } else if (node->GetTag() == "span") {
    const auto cls = std::string(node->GetClass());
    const auto iter = style_.span_styles_.find(cls);
    if (iter == style_.span_styles_.end()) {
      AppendChildrenToParagraph(node, para, new_style.get(), char_offset,
                                markdown_offset);
    } else {
      auto& span_style = iter->second;
      SetTTStyleByMarkdownBaseStyle(span_style.base_, new_style.get());
      uint32_t count_before = para->CharCount();
      AppendInlineBorderLeft(span_style.block_, span_style.border_,
                             &span_style.background_,
                             context_.GetParagraphElement(), new_style.get());
      auto start = char_offset + para->CharCount();
      AppendChildrenToParagraph(node, para, new_style.get(), char_offset,
                                markdown_offset);
      auto end = char_offset + para->CharCount();
      AppendInlineBorderRight(document_, span_style.base_, span_style.block_,
                              span_style.border_, &span_style.background_,
                              context_.GetParagraphElement(), start, end);
      uint32_t count_after = para->CharCount();
      auto decoration_style = NewMarkdownTextStyle();
      SetDecorationStyle(span_style.decoration_, decoration_style.get());
      para->ApplyPaint(decoration_style.get(), count_before,
                       count_after - count_before);
    }
  } else {
    AppendChildrenToParagraph(node, para, new_style.get(), char_offset,
                              markdown_offset);
  }
}

void MarkdownParserEmbed::AppendDoubleBraces(MarkdownInlineNode* node,
                                             MarkdownTextParagraph* para,
                                             const textra_style_t* base_style,
                                             uint32_t char_offset,
                                             uint32_t markdown_offset) {
  auto new_style = CopyMarkdownTextStyle(base_style);
  context_.block_style_.margin_top_ += style_.double_braces_.block_.margin_top_;
  context_.block_style_.margin_bottom_ +=
      style_.double_braces_.block_.margin_bottom_;
  SetTTStyleByMarkdownBaseStyle(style_.double_braces_.base_, new_style.get());
  AppendInlineBorderLeft(style_.double_braces_.block_,
                         style_.double_braces_.border_,
                         &style_.double_braces_.background_,
                         context_.GetParagraphElement(), new_style.get());
  auto start = para->CharCount() + char_offset;
  AppendChildrenToParagraph(node, para, new_style.get(), char_offset,
                            markdown_offset);
  auto end = char_offset + para->CharCount();
  AppendInlineBorderRight(
      document_, style_.double_braces_.base_, style_.double_braces_.block_,
      style_.double_braces_.border_, &style_.double_braces_.background_,
      context_.GetParagraphElement(), start, end);
}

void MarkdownParserEmbed::AppendDoubleSquareBracket(
    MarkdownInlineNode* node, const textra_style_t* base_style,
    uint32_t char_offset, uint32_t markdown_offset) {
  auto new_style = CopyMarkdownTextStyle(base_style);
  const auto& ref_style = style_.ref_;
  SetTTStyleByMarkdownBaseStyle(ref_style.base_, new_style.get());
  textra_style_set_background_color(new_style.get(), 0);
  context_.PushParagraph(char_offset);
  AppendChildrenToParagraph(node, context_.GetParagraph(), new_style.get(),
                            char_offset, markdown_offset);
  auto ref_element = context_.PopParagraph();
  ref_element->SetCharCount(ref_element->GetParagraph()->CharCount());
  auto ref = std::make_shared<MarkdownRefDelegate>(
      document_->GetContext(), std::move(ref_element), ref_style,
      MarkdownTextSize(base_style));
  context_.GetParagraphElement()->AddGhostShapeRun(new_style.get(),
                                                   std::move(ref));
}

void MarkdownParserEmbed::AppendNodeToParagraph(
    MarkdownInlineNode* node, MarkdownTextParagraph* para,
    const textra_style_t* base_style, uint32_t char_offset,
    uint32_t markdown_offset) {
  if (context_.enable_split_render_) {
    if (markdown_offset >= context_.markdown_end_ ||
        markdown_offset + node->GetText().length() < context_.markdown_start_) {
      return;
    }
  }
  if (node->GetSyntax() == MarkdownInlineSyntax::kRawText ||
      node->GetSyntax() == MarkdownInlineSyntax::kHtmlEntity ||
      node->GetSyntax() == MarkdownInlineSyntax::kBreakLine) {
    AppendRawText(node, para, base_style, char_offset, markdown_offset);
  } else if (node->GetSyntax() == MarkdownInlineSyntax::kImg) {
    AppendImgToParagraph(reinterpret_cast<MarkdownImageNode*>(node), para,
                         base_style, char_offset, markdown_offset);
  } else if (node->GetSyntax() == MarkdownInlineSyntax::kLink) {
    AppendLinkToParagraph(reinterpret_cast<MarkdownLinkNode*>(node), para,
                          base_style, char_offset, markdown_offset);
  } else if (node->GetSyntax() == MarkdownInlineSyntax::kInlineHtml) {
    AppendInlineHtml(reinterpret_cast<MarkdownInlineHtmlTag*>(node), para,
                     base_style, char_offset, markdown_offset);
  } else if (node->GetSyntax() == MarkdownInlineSyntax::kInlineCode) {
    AppendInlineCode(node, para, base_style, char_offset, markdown_offset);
  } else if (node->GetSyntax() == MarkdownInlineSyntax::kFormula) {
    AppendFormula(static_cast<MarkdownFormulaNode*>(node), para, base_style,
                  char_offset, markdown_offset);
  } else if (node->GetSyntax() == MarkdownInlineSyntax::kDoubleBraces) {
    AppendDoubleBraces(node, para, base_style, char_offset, markdown_offset);
  } else if (node->GetSyntax() == MarkdownInlineSyntax::kDoubleSquareBrackets) {
    AppendDoubleSquareBracket(node, base_style, char_offset, markdown_offset);
  } else {
    auto new_style = CopyMarkdownTextStyle(base_style);
    if (node->GetSyntax() == MarkdownInlineSyntax::kBold) {
      SetTTStyleByMarkdownBaseStyle(style_.bold_.base_, new_style.get());
    } else if (node->GetSyntax() == MarkdownInlineSyntax::kBoldItalic) {
      SetTTStyleByMarkdownBaseStyle(style_.bold_.base_, new_style.get());
      SetTTStyleByMarkdownBaseStyle(style_.italic_.base_, new_style.get());
    } else if (node->GetSyntax() == MarkdownInlineSyntax::kItalic) {
      SetTTStyleByMarkdownBaseStyle(style_.italic_.base_, new_style.get());
    } else if (node->GetSyntax() == MarkdownInlineSyntax::kDelete) {
      textra_style_set_decoration_type(new_style.get(),
                                       TEXTRA_DECORATION_LINE_THROUGH);
      textra_style_set_decoration_style(new_style.get(),
                                        TEXTRA_LINE_STYLE_SOLID);
      textra_style_set_decoration_color(new_style.get(),
                                        MarkdownTextColor(new_style.get()));
      textra_style_set_decoration_thickness_multiplier(new_style.get(), 1);
    }
    AppendChildrenToParagraph(node, para, new_style.get(), char_offset,
                              markdown_offset);
  }
}

void MarkdownParserEmbed::AppendChildrenToParagraph(
    serval::markdown::MarkdownInlineNode* node, MarkdownTextParagraph* para,
    const textra_style_t* base_style, uint32_t char_offset,
    uint32_t markdown_offset) {
  for (auto& child : node->Children()) {
    AppendNodeToParagraph(
        child.get(), para, base_style, char_offset,
        markdown_offset + static_cast<uint32_t>(child->GetText().data() -
                                                node->GetText().data()));
  }
}

int32_t MarkdownParserEmbed::MarkdownSourceByteIndexToCharIndex(
    int32_t byte_index) const {
  if (byte_index <= 0)
    return 0;
  const auto& map = context_.byte_index_to_char_index_;
  if (static_cast<size_t>(byte_index) >= map.size())
    return map.back();
  return map[byte_index];
}

std::vector<int32_t> MarkdownParserEmbed::CalculateByteIndexToCharIndexMap(
    const std::string_view string) {
  int32_t char_index = 0;
  std::vector<int32_t> result;
  result.reserve(string.size() + 1);
  for (const auto c : string) {
    result.emplace_back(char_index);
    if (IsUtf8StartByte(c)) {
      char_index++;
    }
  }
  result.emplace_back(char_index);
  return result;
}
std::vector<std::string_view> SplitLines(std::string_view content) {
  std::vector<std::string_view> result;
  size_t last_index = 0;
  auto find = content.find('\n', last_index);
  while (find != std::string_view::npos) {
    result.emplace_back(content.substr(last_index, find - last_index + 1));
    last_index = find + 1;
    find = content.find('\n', last_index);
  }
  if (last_index < content.size()) {
    result.emplace_back(content.substr(last_index));
  }
  return result;
}

void MarkdownParserEmbed::ParsePlainText(const char* src, int size) {
  auto content = std::string_view(src, size);
  document_->ClearForParse();
  auto lines = SplitLines(content);
  uint32_t char_count = 0;
  for (auto line : lines) {
    auto para = std::make_unique<MarkdownTextParagraph>();
    auto& style = document_->GetStyle().normal_text_;
    serval::text::ParagraphStyle paragraph_style;
    serval::text::CreateHandle(paragraph_style, textra_paragraph_style_create);
    auto run_style = NewMarkdownTextStyle();
    SetParagraphStyle(style.base_, paragraph_style.get(), nullptr);
    SetTTStyleByMarkdownBaseStyle(style.base_, run_style.get());
    textra_paragraph_style_set_default_style(paragraph_style.get(),
                                             run_style.get());
    para->SetStyle(paragraph_style.get());
    para->AppendText(
        run_style.get(),
        std::string_view(line.data(), static_cast<uint32_t>(line.length())));
    auto para_element = std::make_unique<MarkdownParagraphElement>();
    para_element->SetBlockStyle(style.block_);
    para_element->SetCharStart(char_count);
    const auto line_length = para->CharCount();
    para_element->SetCharCount(line_length);
    const auto char_count_after = char_count + line_length;
    para_element->SetMarkdownSourceRange(
        {static_cast<int32_t>(char_count),
         static_cast<int32_t>(char_count_after)});
    char_count = char_count_after;
    para_element->SetParagraph(std::move(para));
    document_->AddParagraph(std::move(para_element));
  }
}

}  // namespace serval::markdown

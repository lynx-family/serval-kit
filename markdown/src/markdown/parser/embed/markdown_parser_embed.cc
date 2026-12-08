// Copyright 2023 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/parser/embed/markdown_parser_embed.h"

#include <algorithm>
#include <limits>

#include "markdown/element/markdown_document.h"
#include "markdown/element/markdown_paragraph.h"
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
extern "C" {
#include "discount/discount_lite/markdown.h"
}

namespace serval::markdown {
MarkdownSyntaxType ParagraphTypeToSyntaxType(ParagraphType type) {
  switch (type) {
    case CODE:
      return MarkdownSyntaxType::kCodeBlock;
    case QUOTE:
      return MarkdownSyntaxType::kQuote;
    case MARKUP:
      return MarkdownSyntaxType::kParagraph;
    case UL:
      return MarkdownSyntaxType::kUnorderedList;
    case OL:
      return MarkdownSyntaxType::kOrderedList;
    case TABLE:
      return MarkdownSyntaxType::kTable;
    case SOURCE:
      return MarkdownSyntaxType::kSource;
    default:
      return MarkdownSyntaxType::kUndefined;
  }
}
constexpr static const char* kInlineViewSchema = "inlineview://";
constexpr static const char* kBlockViewSchema = "blockview://";

void MarkdownParserEmbed::Parse(const char* src, int size,
                                int32_t markdown_start, int32_t markdown_end,
                                float width) {
  if (document_ == nullptr)
    return;
  markdown_start =
      static_cast<int32_t>(UTF8IndexToCIndex(src, size, markdown_start));
  markdown_end =
      static_cast<int32_t>(UTF8IndexToCIndex(src, size, markdown_end));
  auto* doc = mkd_string(src, size, 0);
  doc->cb.ud = this;
  doc->cb.paragraph_start = &MarkdownParserEmbed::OnParagraphStart;
  doc->cb.paragraph_end = &MarkdownParserEmbed::OnParagraphEnd;
  doc->cb.paragraph_text = &MarkdownParserEmbed::OnParagraphText;
  doc->cb.align = &MarkdownParserEmbed::OnParagraphAlign;
  doc->cb.header_number = &MarkdownParserEmbed::OnHeaderNumber;
  doc->cb.list_check = &MarkdownParserEmbed::OnListCheck;
  doc->cb.list_index = &MarkdownParserEmbed::OnListIndex;
  doc->cb.list_extra_level = &MarkdownParserEmbed::OnListExtraLevel;
  mkd_initialize();
  context_.char_offset_ = 0;
  context_.markdown_source_ = std::string_view(src, size);
  context_.byte_index_to_char_index_ =
      CalculateByteIndexToCharIndexMap(context_.markdown_source_);
  context_.markdown_start_ = markdown_start;
  context_.markdown_end_ = markdown_end;
  context_.max_width_ = width;
  context_.indent_ = 0;
  document_->ClearForParse();
  style_ = document_->GetStyle();
  loader_ = document_->GetResourceLoader();
  document_->UpdateTruncation(width);
  mkd_compile(doc, 0);
  mkd_cleanup(doc);
}

void MarkdownParserEmbed::OnParagraphStart(int type) {
  if (context_.current_paragraph_ && context_.para_stack_.back() == LISTITEM &&
      type != MARKUP && type != HDR) {
    // A block child needs its own paragraph, after the list marker.
    GenerateParagraph(MARKUP);
  }
  context_.para_stack_.push_back(type);
  if (type != OL && type != UL && type != SOURCE && type != QUOTE &&
      type != HR) {
    if ((type != TABLE && context_.current_paragraph_ == nullptr) ||
        (type == TABLE && context_.current_table_ == nullptr)) {
      if (type == TABLE) {
        context_.current_table_ = std::make_unique<MarkdownTable>();
        context_.current_paragraph_ = nullptr;
      } else {
        context_.current_paragraph_ =
            CreateMarkdownParagraph(document_->GetContextPtr());
        context_.current_table_ = nullptr;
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
    if (context_.list_level_ > 0 && type == LISTITEM &&
        !context_.list_index_stack_.empty()) {
      context_.list_index_stack_.back()++;
      int list_type = context_.para_stack_[context_.para_stack_.size() - 2];
      context_.block_style_ = style_.list_item_.block_;
      if (list_type == UL) {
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
      } else if (list_type == OL) {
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
    } else if (type == CODE) {
      context_.border_type_ = MarkdownBorder::kRect;
      context_.block_style_ = style_.code_block_.block_;
      context_.border_style_ = style_.code_block_.border_;
      context_.block_style_.margin_left_ += quote_indent;
    } else if (type == TABLE) {
      context_.block_style_ = style_.table_.block_;
      context_.border_style_ = style_.table_.border_;
      context_.border_type_ = MarkdownBorder::kNone;
      context_.block_style_.margin_left_ += quote_indent;
    } else if (type == HDR) {
      context_.block_style_ = GetHNBlockStyle(style_, context_.hn_);
      context_.block_style_.margin_left_ += quote_indent;
    } else {
      auto parent_type = context_.para_stack_[context_.para_stack_.size() - 2];
      if (parent_type == SOURCE) {
        // not in other block node
        context_.block_style_ = style_.normal_text_.block_;
      } else if (context_.list_level_ > 0 &&
                 (context_.current_paragraph_ == nullptr ||
                  context_.current_paragraph_->RunCount() == 0)) {
        context_.block_style_.margin_left_ += context_.indent_;
      }
    }
  }
  if (type == OL || type == UL) {
    context_.list_level_++;
    context_.list_level_ += context_.list_extra_level_;
    context_.list_level_stack_.emplace_back(context_.list_level_);
    context_.list_index_stack_.emplace_back(context_.list_start_index_ - 1);
  }
  if (type == QUOTE) {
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
  if (type == LISTITEM && context_.current_paragraph_) {
    // A list item without child blocks still has a marker.
    GenerateParagraph(MARKUP);
  }
  context_.para_stack_.pop_back();
  if (type == QUOTE) {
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
  } else if ((type == OL || type == UL) &&
             !context_.list_index_stack_.empty()) {
    if (context_.list_index_stack_.back() != context_.list_start_index_ - 1 &&
        context_.list_level_ == 1) {
      // if list has at least one paragraph, add list margin bottom to the last
      // paragraph.
      MarkdownBlockStylePart* list_block_style = nullptr;
      if (type == OL) {
        list_block_style = &style_.ordered_list_.block_;
      } else if (type == UL) {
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
  if (type == HR) {
    if (context_.processed_markdown_length_ >= context_.markdown_start_ &&
        context_.processed_markdown_length_ < context_.markdown_end_) {
      MarkdownStyleInitializer::ResetBlockStyle(&context_.block_style_);
      MarkdownStyleInitializer::ResetBorderStyle(&context_.border_style_);
      context_.border_style_ = style_.split_.border_;
      context_.block_style_ = style_.split_.block_;
      context_.border_type_ = MarkdownBorder::kTop;
      auto para = std::make_shared<MarkdownElement>(MarkdownElementType::kNone);
      para->SetSpaceAfter(style_.normal_text_.base_.paragraph_space_);
      GenerateElement(para.get());
      document_->AddParagraph(std::move(para));
    }
  } else if (context_.current_paragraph_ != nullptr &&
             context_.current_paragraph_->CharCount() > 0) {
    GenerateParagraph(type);
  } else if (context_.current_table_ != nullptr &&
             !context_.current_table_->Empty()) {
    auto table = std::make_shared<MarkdownTableElement>();
    GenerateTable(table.get());
    document_->AddParagraph(std::move(table));
  }
  if (type == HDR) {
    context_.hn_ = -1;
  }
  context_.current_paragraph_ = nullptr;
  context_.current_table_ = nullptr;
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
      textra_paragraph_style_set_ellipsis(style, text.data(), text.size());
    } else if (document->GetTruncationDelegate() != nullptr) {
      textra_paragraph_style_set_ellipsis_delegate(
          style, document->GetTruncationHandle());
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
    if (!font)
      serval::text::CreateHandle(font, textra_font_descriptor_create);
    textra_style_set_font_descriptor(style, font.get());
  }
  if (base_style_part.font_style_ != MarkdownFontStyle::kUndefined) {
    textra_style_set_italic(
        style, base_style_part.font_style_ == MarkdownFontStyle::kItalic);
  }
  if (base_style_part.font_size_ >= 0) {
    textra_style_set_text_size(style, base_style_part.font_size_);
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

void MarkdownParserEmbed::OnParagraphText(line* text_line) {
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
  line* text_end = nullptr;
  if (context_.para_stack_.back() == CODE) {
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
  if (context_.para_stack_.back() == CODE) {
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
          context_.current_paragraph_->AppendText(run_style.get(), "\n");
        }
        text_line = text_line->next;
        continue;
      }
      char* content = text_line->text.text + line_start;
      int len = line_end - line_start;
      int32_t char_start =
          context_.current_paragraph_->CharCount() + context_.char_offset_;
      context_.current_paragraph_->AppendText(run_style.get(),
                                              std::string_view(content, len));
      int32_t char_end =
          context_.current_paragraph_->CharCount() + context_.char_offset_;
      auto markdown_start = text_line->markdown_offset + line_start;
      auto markdown_end = text_line->markdown_offset + line_end;
      document_->markdown_index_to_char_index_.emplace_back(
          Range{MarkdownSourceByteIndexToCharIndex(markdown_start),
                MarkdownSourceByteIndexToCharIndex(markdown_end)},
          Range{char_start, char_end});
      text_line = text_line->next;
      if (text_line != text_end) {
        context_.current_paragraph_->AppendText(run_style.get(), "\n");
      }
    }
  } else if (context_.para_stack_.back() == TABLE) {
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
        if (list_type == OL || list_type == UL) {
          if ((context_.markdown_start_ >
                   static_cast<uint32_t>(text_line->markdown_offset) ||
               context_.markdown_end_ <=
                   static_cast<uint32_t>(text_line->markdown_offset)) &&
              context_.current_paragraph_ != nullptr) {
            // remove list mark/number but apply list indent
            if (context_.current_paragraph_->CharCount() > 0) {
              document_->RemoveLastShapeRunAltString(
                  context_.char_offset_ +
                  context_.current_paragraph_->CharCount() - 1);
            }
            auto para = std::move(context_.current_paragraph_);
            context_.current_paragraph_ =
                CreateMarkdownParagraph(document_->GetContextPtr());
            float indent = 0;
            textra_paragraph_style_get_hanging_indent(para->style(), &indent);
            context_.current_paragraph_->SetStyle(para->style());
            textra_paragraph_style_set_first_line_indent(
                context_.current_paragraph_->style(), indent);
          }
        }
        if (list_type == OL) {
          SetTTStyleByMarkdownBaseStyle(style_.ordered_list_.base_,
                                        run_style.get());
        } else if (list_type == UL) {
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
    ParseInlineSyntax(content, context_.current_paragraph_.get(),
                      run_style.get(), &context_.have_normal_text_,
                      context_.char_offset_, markdown_offset, true);
    context_.lines_offset_.clear();
    context_.line_index_ = 0;
  }
}

void MarkdownParserEmbed::GenerateElement(
    serval::markdown::MarkdownElement* element) {
  element->SetBlockStyle(context_.block_style_);
  element->SetBorderStyle(context_.border_style_);
  element->SetBorderType(context_.border_type_);
  element->SetCharStart(context_.char_offset_);
}

void MarkdownParserEmbed::GenerateParagraph(int type) {
  auto para = std::make_shared<MarkdownParagraphElement>();
  if (context_.quote_level_ > 0) {
    SetParagraphStyle(style_.quote_.base_, context_.current_paragraph_->style(),
                      para.get());
  } else if (context_.list_level_ > 0) {
    int list_type = context_.para_stack_[context_.para_stack_.size() - 2];
    if (list_type == UL) {
      SetParagraphStyle(style_.unordered_list_.base_,
                        context_.current_paragraph_->style(), para.get());
    } else if (list_type == OL) {
      SetParagraphStyle(style_.ordered_list_.base_,
                        context_.current_paragraph_->style(), para.get());
    }
  } else if (type == CODE) {
    SetParagraphStyle(style_.code_block_.base_,
                      context_.current_paragraph_->style(), para.get());
  } else if (context_.hn_ > 0) {
    SetParagraphStyle(GetHNStyle(style_, context_.hn_),
                      context_.current_paragraph_->style(), para.get());
  } else {
    SetParagraphStyle(style_.normal_text_.base_,
                      context_.current_paragraph_->style(), para.get());
  }
  if (!context_.extra_class_.empty()) {
    const auto style = style_.span_styles_.find(context_.extra_class_);
    if (style != style_.span_styles_.end()) {
      SetParagraphStyle(style->second.base_,
                        context_.current_paragraph_->style(), para.get());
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
        context_.current_paragraph_->style(),
        TEXTRA_HORIZONTAL_ALIGNMENT_CENTER);
    textra_paragraph_style_set_vertical_alignment(
        context_.current_paragraph_->style(), TEXTRA_VERTICAL_ALIGNMENT_CENTER);
  }
  GenerateElement(para.get());
  auto char_count = context_.current_paragraph_->CharCount();
  para->SetCharCount(char_count);
  context_.char_offset_ += char_count;
  para->SetParagraph(std::move(context_.current_paragraph_));
  if (type == CODE) {
    para->SetScrollX(style_.code_block_.scroll_.scroll_x_);
  }
  para->SetMarkdownSourceType(
      ParagraphTypeToSyntaxType(static_cast<ParagraphType>(type)));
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
  context_.current_table_->SetCellStyle(style_.table_cell_.block_);
  context_.current_table_->SetCellBackground(
      style_.table_cell_.base_.background_color_);
  context_.current_table_->SetHeaderStyle(style_.table_header_.block_);
  context_.current_table_->SetHeaderBackground(
      style_.table_header_.base_.background_color_);
  context_.current_table_->SetTableStyle(style_.table_.table_);
  table->SetCharCount(context_.current_table_->GetCharCount());
  context_.char_offset_ += context_.current_table_->GetCharCount();
  table->SetTable(std::move(context_.current_table_));
  table->SetSpaceAfter(0);
  table->SetTextOverflow(style_.table_cell_.base_.text_overflow_);
  table->SetScrollX(style_.table_.scroll_.scroll_x_);
}

float MarkdownParserEmbed::AppendListMark(int list_type, int checked) {
  std::shared_ptr<MarkdownDrawable> mark;
  auto align = style_.unordered_list_marker_.align_.vertical_align_;
  const char* alt_text = "- ";
  if (checked >= 0) {
    const auto& list_text = list_type == OL ? style_.ordered_list_.base_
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
  const float width = mark->Measure(MeasureSpec{}).width_;
  auto style = NewMarkdownTextStyle();
  textra_style_set_vertical_alignment(style.get(), ConvertVerticalAlign(align));
  document_->SetShapeRunAltString(
      context_.char_offset_ + context_.current_paragraph_->CharCount(),
      alt_text);
  context_.current_paragraph_->AppendObject(style.get(), std::move(mark));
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
  auto tmp_para = CreateMarkdownParagraph(document_->GetContextPtr());
  if (style_.ordered_list_number_.block_.margin_left_ > 0) {
    context_.current_paragraph_->AppendObject(
        nullptr,
        std::make_unique<MarkdownEmptySpaceDelegate>(
            style_.ordered_list_number_.block_.margin_left_),
        true);
  }
  context_.current_paragraph_->AppendText(
      number_style.get(),
      std::string_view(number_str.c_str(),
                       static_cast<uint32_t>(number_str.length())));
  if (style_.ordered_list_number_.block_.margin_right_ > 0) {
    context_.current_paragraph_->AppendObject(
        nullptr,
        std::make_unique<MarkdownEmptySpaceDelegate>(
            style_.ordered_list_number_.block_.margin_right_),
        true);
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

void MarkdownParserEmbed::HandleTableLines(line* text_line) {
  if (context_.current_table_ == nullptr) {
    return;
  }
  int line_count = 0;
  for (line* tmp = text_line; tmp != nullptr; tmp = tmp->next) {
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
    context_.current_table_->Resize(line_count, col_count);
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
        .paragraph_ = nullptr,
        .alignment_ = align[col],
        .vertical_alignment_ = style_.table_header_.align_.vertical_align_,
        .char_start_ = char_offset,
        .char_count_ = 0,
    };
    if (!str.empty()) {
      auto para = CreateMarkdownParagraph(document_->GetContextPtr());
      auto header_style = CopyMarkdownTextStyle(run_style.get());
      auto header_base = style_.table_header_.base_;
      header_base.background_color_ = 0;
      SetTTStyleByMarkdownBaseStyle(header_base, header_style.get());
      para->SetStyle(header_paragraph_style.get());
      textra_paragraph_style_set_horizontal_alignment(para->style(),
                                                      align[col]);
      ParseInlineSyntax(
          std::string(str), para.get(), header_style.get(), nullptr,
          char_offset + context_.char_offset_,
          static_cast<uint32_t>(str.data() - header_line->text.text) +
              header_line->markdown_offset,
          false);
      cell.paragraph_ = std::move(para);
      cell.char_count_ = cell.paragraph_->CharCount();
    }
    context_.current_table_->SetCell(0, col, std::move(cell));
    char_offset += context_.current_table_->GetCell(0, col).char_count_;
  }
  int row_index = 1;
  while (text_line != nullptr) {
    auto line_string =
        TrimSpace({text_line->text.text, (size_t)(text_line->text.size)});
    split = Split(line_string, '|');
    for (int col = 0; col < col_count; col++) {
      if (col >= static_cast<int>(split.size()))
        continue;
      auto str = TrimSpace(split[col]);
      MarkdownTableCell cell{
          .paragraph_ = nullptr,
          .alignment_ = align[col],
          .vertical_alignment_ = style_.table_cell_.align_.vertical_align_,
          .char_start_ = char_offset,
          .char_count_ = 0,
      };
      if (!str.empty()) {
        auto para = CreateMarkdownParagraph(document_->GetContextPtr());
        para->SetStyle(paragraph_style.get());
        textra_paragraph_style_set_horizontal_alignment(para->style(),
                                                        align[col]);
        ParseInlineSyntax(
            std::string(str), para.get(), run_style.get(), nullptr,
            char_offset + context_.char_offset_,
            static_cast<uint32_t>(str.data() - text_line->text.text) +
                text_line->markdown_offset,
            false);
        cell.paragraph_ = std::move(para);
        cell.char_count_ = cell.paragraph_->CharCount();
      }
      context_.current_table_->SetCell(row_index, col, std::move(cell));
      char_offset +=
          context_.current_table_->GetCell(row_index, col).char_count_;
    }
    row_index++;
    text_line = text_line->next;
  }
  context_.current_table_->char_count_ = char_offset;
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
  const float width = list_type == OL && checked < 0
                          ? AppendOrderedListNumber()
                          : AppendListMark(list_type, checked);
  textra_paragraph_style_set_hanging_indent(
      context_.current_paragraph_->style(), width);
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
    const std::string& content, MarkdownTextParagraph* para,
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
  if (char_offset != static_cast<uint32_t>(-1)) {
    auto link_content = para->Text(count_before, count_after - count_before);
    document_->links_.emplace_back(
        MarkdownLink{.url_ = std::string(node->GetLink()),
                     .content_ = link_content,
                     .char_start_ = char_offset + count_before,
                     .char_count_ = count_after - count_before,
                     .attached_paragraph_ = para,
                     .char_start_in_paragraph_ = count_before});
  }
}

void MarkdownParserEmbed::AppendImgToParagraph(MarkdownImageNode* node,
                                               MarkdownTextParagraph* para,
                                               const textra_style_t* base_style,
                                               uint32_t char_offset,
                                               uint32_t markdown_offset) {
  std::string url(node->GetUrl());
  float max_height = -1;
  bool is_inline_view = BeginsWith(url, kInlineViewSchema);
  bool is_block_view = BeginsWith(url, kBlockViewSchema);
  float indent = context_.indent_ + context_.block_style_.margin_left_ +
                 context_.block_style_.padding_left_ +
                 context_.border_style_.border_width_ * 2 +
                 context_.block_style_.margin_right_ +
                 context_.block_style_.padding_right_;
  float max_width =
      is_block_view ? context_.max_width_ : context_.max_width_ - indent;
  if (is_inline_view || is_block_view) {
    // inline view or block view
    context_.have_normal_text_ = true;
    std::string inline_view_id = is_inline_view
                                     ? url.substr(strlen(kInlineViewSchema))
                                     : url.substr(strlen(kBlockViewSchema));
    if (!inline_view_id.empty() && loader_ != nullptr) {
      auto delegate = loader_->LoadInlineView(inline_view_id.c_str(), max_width,
                                              max_height);
      if (delegate != nullptr) {
        document_->AddInlineView(MarkdownInlineView{
            .id_ = inline_view_id,
            .char_index_ =
                static_cast<int32_t>(char_offset + para->CharCount()),
            .is_block_view_ = is_block_view,
            .view_ = delegate.get(),
        });
        if (is_block_view) {
          delegate = std::make_shared<BlockViewWrapper>(
              context_.max_width_, indent,
              std::static_pointer_cast<MarkdownDrawable>(std::move(delegate)));
        } else {
          delegate = std::make_shared<MarkdownInlineViewWrapper>(
              std::move(delegate), max_width, max_height,
              MarkdownTextSize(base_style), /*use_view_vertical_align=*/true);
        }
        const uint32_t char_start = para->CharCount();
        document_->SetShapeRunAltString(char_offset + char_start,
                                        node->GetAltText());
        para->AppendObject(base_style, std::move(delegate));
        para->AllowInlineHeight();
        AddMarkdownIndexToCharIndexMap(
            char_offset, char_start, para->CharCount(), markdown_offset,
            static_cast<int32_t>(markdown_offset + node->GetText().length()));
      }
    }
  } else {
    // img
    float width = style_.image_.size_.width_;
    float height = style_.image_.size_.height_;
    if (node->GetWidth() > 0) {
      width = MarkdownScreenMetrics::DPToPx(node->GetWidth());
    }
    if (node->GetHeight() > 0) {
      height = MarkdownScreenMetrics::DPToPx(node->GetHeight());
    }
    bool need_alt_text = false;
    if (loader_ != nullptr) {
      auto delegate =
          loader_->LoadImage(url.c_str(), width, height, max_width, max_height,
                             style_.image_.image_.radius_);
      if (delegate == nullptr && !(style_.image_.image_.alt_image_.empty())) {
        delegate = loader_->LoadImage(style_.image_.image_.alt_image_.c_str(),
                                      width, height, max_width, max_height,
                                      style_.image_.image_.radius_);
      }
      if (delegate != nullptr) {
        document_->AddImage(MarkdownImage{
            .url_ = url,
            .char_index_ =
                static_cast<int32_t>(para->CharCount() + char_offset),
            .image_ = delegate.get(),
        });
        if (!node->GetCaption().empty()) {
          auto caption = CreateMarkdownParagraph(document_->GetContextPtr());
          auto style = CopyMarkdownTextStyle(base_style);
          SetTTStyleByMarkdownBaseStyle(style_.image_caption_.base_,
                                        style.get());
          SetParagraphStyle(style_.image_caption_.base_, caption->style(),
                            nullptr);
          caption->AppendText(
              style.get(), std::string_view(node->GetCaption().data(),
                                            static_cast<uint32_t>(
                                                node->GetCaption().length())));
          delegate = std::make_shared<ImageWithCaption>(
              document_->GetContextPtr(),
              std::static_pointer_cast<MarkdownDrawable>(std::move(delegate)),
              std::move(caption), max_width,
              style_.image_caption_.image_caption_.caption_position_,
              style_.image_caption_.base_.text_align_);
        }
        const uint32_t char_start = para->CharCount();
        document_->SetShapeRunAltString(char_offset + char_start,
                                        node->GetAltText());
        para->AppendObject(base_style, std::move(delegate));
        para->AllowInlineHeight();
        AddMarkdownIndexToCharIndexMap(
            char_offset, char_start, para->CharCount(), markdown_offset,
            static_cast<int32_t>(markdown_offset + node->GetText().length()));
      } else {
        need_alt_text = style_.image_.image_.enable_alt_text_;
      }
    } else {
      need_alt_text = style_.image_.image_.enable_alt_text_;
    }

    if (need_alt_text && !node->GetAltText().empty()) {
      if (max_width > 0 && width > max_width) {
        height *= max_width / width;
        width = max_width;
      }
      if (max_height > 0 && height > max_height) {
        width *= max_height / height;
        height = max_height;
      }
      auto alt_text = CreateMarkdownParagraph(document_->GetContextPtr());
      textra_paragraph_style_set_horizontal_alignment(
          alt_text->style(), TEXTRA_HORIZONTAL_ALIGNMENT_CENTER);
      alt_text->AppendText(base_style, "\ufffd");
      context_.enable_split_render_ = false;
      AppendChildrenToParagraph(node, alt_text.get(), base_style, char_offset,
                                markdown_offset);
      context_.enable_split_render_ = true;
      document_->SetShapeRunAltString(char_offset + para->CharCount(),
                                      node->GetAltText());
      para->AppendObject(base_style, std::make_unique<MarkdownTextDelegate>(
                                         document_->GetContextPtr(),
                                         std::move(alt_text), width, height));
      para->AllowInlineHeight();
    }
  }
  context_.line_height_rule_ = TEXTRA_LINE_HEIGHT_RULE_AT_LEAST;
}

void MarkdownParserEmbed::AppendInlineBorderLeft(
    const MarkdownBlockStylePart& block, const MarkdownBorderStylePart& border,
    MarkdownBackgroundStylePart* background, MarkdownTextParagraph* para,
    textra_style_t* style) {
  float left_empty =
      block.margin_left_ + block.padding_left_ + border.border_width_;
  if (left_empty != 0) {
    auto left_delegate =
        std::make_unique<MarkdownEmptySpaceDelegate>(left_empty);
    para->AppendObject(nullptr, std::move(left_delegate), true);
  }
  if (block.padding_left_ > 0 || block.padding_right_ > 0 ||
      (background != nullptr && !background->background_image_.empty())) {
    textra_style_set_background_color(style, 0);
  }
}

void MarkdownParserEmbed::AppendInlineBorderRight(
    MarkdownDocument* document, const MarkdownBaseStylePart& base,
    const MarkdownBlockStylePart& block, const MarkdownBorderStylePart& border,
    MarkdownBackgroundStylePart* background, MarkdownTextParagraph* para,
    uint32_t char_offset, uint32_t char_offset_end) {
  float right_empty =
      block.margin_right_ + block.padding_right_ + border.border_width_;
  if (right_empty != 0) {
    auto right_delegate =
        std::make_unique<MarkdownEmptySpaceDelegate>(right_empty);
    para->AppendObject(nullptr, std::move(right_delegate), true);
  }
  if (char_offset_end <= char_offset) {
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
                         style_.inline_code_.border_, nullptr, para,
                         new_style.get());
  auto char_start = char_offset + para->CharCount();
  AppendChildrenToParagraph(node, para, new_style.get(), char_offset,
                            markdown_offset);
  auto char_end = char_offset + para->CharCount();
  AppendInlineBorderRight(
      document_, style_.inline_code_.base_, style_.inline_code_.block_,
      style_.inline_code_.border_, nullptr, para, char_start, char_end);
}

void MarkdownParserEmbed::AppendFormula(MarkdownFormulaNode* node,
                                        MarkdownTextParagraph* para,
                                        const textra_style_t* base_style,
                                        uint32_t char_offset,
                                        uint32_t markdown_offset) {
  const float indent = context_.indent_ + context_.block_style_.margin_left_ +
                       context_.block_style_.padding_left_ +
                       context_.border_style_.border_width_ * 2 +
                       context_.block_style_.margin_right_ +
                       context_.block_style_.padding_right_;
  auto delegate =
      loader_ == nullptr
          ? nullptr
          : loader_->LoadFormula(
                std::string(node->GetFormula()).c_str(),
                MarkdownTextSize(base_style), MarkdownTextColor(base_style),
                context_.max_width_ - indent, node->IsDisplayMode());
  const auto text = node->GetText();
  if (delegate == nullptr) {
    // Keep LaTeX escapes and Markdown punctuation literal when not replaced.
    size_t start = 0;
    while (start < text.size()) {
      auto end = text.find('\n', start);
      if (end == std::string_view::npos)
        end = text.size();
      MarkdownRawTextNode raw(text.substr(start, end - start));
      AppendRawText(&raw, para, base_style, char_offset,
                    markdown_offset + start);
      if (end < text.size()) {
        MarkdownBreakLineNode newline(text.substr(end, 1));
        AppendRawText(&newline, para, base_style, char_offset,
                      markdown_offset + end);
      }
      start = end + 1;
    }
    return;
  }

  // Quoted or indented lines have different offsets in the original source.
  const auto source_offset = [this]() {
    return context_.line_index_ < context_.lines_offset_.size()
               ? context_.lines_offset_[context_.line_index_]
               : 0;
  };
  const auto markdown_start = markdown_offset + source_offset();
  context_.line_index_ += std::count(text.begin(), text.end(), '\n');
  const auto markdown_end = markdown_offset + text.size() + source_offset();
  const auto char_start = char_offset + para->CharCount();
  document_->SetShapeRunAltString(char_start, text);
  para->AppendObject(base_style, std::move(delegate));
  document_->markdown_index_to_char_index_.emplace_back(
      Range{MarkdownSourceByteIndexToCharIndex(markdown_start),
            MarkdownSourceByteIndexToCharIndex(markdown_end)},
      Range{static_cast<int32_t>(char_start),
            static_cast<int32_t>(char_offset + para->CharCount())});
  context_.line_height_rule_ = TEXTRA_LINE_HEIGHT_RULE_AT_LEAST;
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
                           &style_.mark_.background_, para, new_style.get());
    auto start = char_offset + para->CharCount();
    AppendChildrenToParagraph(node, para, new_style.get(), char_offset,
                              markdown_offset);
    auto end = char_offset + para->CharCount();
    AppendInlineBorderRight(document_, style_.mark_.base_, style_.mark_.block_,
                            style_.mark_.border_, &style_.mark_.background_,
                            para, start, end);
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
                             &span_style.background_, para, new_style.get());
      auto start = char_offset + para->CharCount();
      AppendChildrenToParagraph(node, para, new_style.get(), char_offset,
                                markdown_offset);
      auto end = char_offset + para->CharCount();
      AppendInlineBorderRight(document_, span_style.base_, span_style.block_,
                              span_style.border_, &span_style.background_, para,
                              start, end);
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
  AppendInlineBorderLeft(
      style_.double_braces_.block_, style_.double_braces_.border_,
      &style_.double_braces_.background_, para, new_style.get());
  auto start = para->CharCount() + char_offset;
  AppendChildrenToParagraph(node, para, new_style.get(), char_offset,
                            markdown_offset);
  auto end = char_offset + para->CharCount();
  AppendInlineBorderRight(document_, style_.double_braces_.base_,
                          style_.double_braces_.block_,
                          style_.double_braces_.border_,
                          &style_.double_braces_.background_, para, start, end);
}

void MarkdownParserEmbed::AppendDoubleSquareBracket(
    MarkdownInlineNode* node, MarkdownTextParagraph* para,
    const textra_style_t* base_style, uint32_t char_offset,
    uint32_t markdown_offset) {
  auto new_style = CopyMarkdownTextStyle(base_style);
  const auto& ref_style = style_.ref_;
  SetTTStyleByMarkdownBaseStyle(ref_style.base_, new_style.get());
  textra_style_set_background_color(new_style.get(), 0);
  auto new_para = CreateMarkdownParagraph(document_->GetContextPtr());
  AppendChildrenToParagraph(node, new_para.get(), new_style.get(), char_offset,
                            markdown_offset);
  auto delegate = std::make_unique<MarkdownRefDelegate>(
      document_->GetContextPtr(), std::move(new_para), style_.ref_,
      MarkdownTextSize(base_style));
  para->AppendObject(new_style.get(), std::move(delegate), true);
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
    AppendDoubleSquareBracket(node, para, base_style, char_offset,
                              markdown_offset);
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
  document_->UpdateTruncation(document_->GetMaxWidth());
  auto lines = SplitLines(content);
  uint32_t char_count = 0;
  for (auto line : lines) {
    auto para = CreateMarkdownParagraph(document_->GetContextPtr());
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
    auto char_count_after = char_count + para->CharCount();
    para_element->SetCharCount(char_count_after);
    para_element->SetMarkdownSourceRange(
        {static_cast<int32_t>(char_count),
         static_cast<int32_t>(char_count_after)});
    char_count = char_count_after;
    para_element->SetParagraph(std::move(para));
    document_->AddParagraph(std::move(para_element));
  }
}

}  // namespace serval::markdown

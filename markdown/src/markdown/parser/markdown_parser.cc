// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/parser/markdown_parser.h"

#include <algorithm>
#include <unordered_map>
#include <utility>

#include "markdown/element/markdown_document.h"
#include "markdown/element/markdown_element.h"
#include "markdown/element/markdown_list_item.h"
#include "markdown/element/markdown_paragraph.h"
#include "markdown/element/markdown_pending_drawable.h"
#include "markdown/element/markdown_run_delegates.h"
#include "markdown/element/markdown_table.h"
#include "markdown/layout/markdown_layout.h"
#include "markdown/parser/embed/markdown_parser_embed.h"
#include "markdown/parser/impl/markdown_parser_impl.h"
#include "markdown/parser/markdown_dom_node.h"
namespace serval::markdown {

#if MARKDOWN_ENABLE_PARSER_PROVIDER
class ParserProviderMap {
 public:
  ParserProviderMap() = default;
  MarkdownParserProvider* GetParserProvider(const std::string& name) {
    const auto iter = parser_map_.find(name);
    if (iter == parser_map_.end() || iter->second == nullptr) {
      return nullptr;
    }
    return iter->second;
  }
  void RegisterParser(const std::string& name, MarkdownParserProvider* parser) {
    if (parser == nullptr || name.empty()) {
      return;
    }
    parser_map_[name] = parser;
  }
  std::unordered_map<std::string, MarkdownParserProvider*> parser_map_;
};

ParserProviderMap& GetParserMap() {
  static ParserProviderMap parser_map;
  return parser_map;
}
#endif  // MARKDOWN_ENABLE_PARSER_PROVIDER

void MarkdownParserProvider::RegisterParserProvider(
    const std::string& name, MarkdownParserProvider* parser) {
#if MARKDOWN_ENABLE_PARSER_PROVIDER
  GetParserMap().RegisterParser(name, parser);
#else
  (void)name;
  (void)parser;
#endif
}

void MarkdownParserImpl::ParsePlainText(MarkdownDocument* document) {
  MarkdownParserEmbed discount_parser(document);
  auto& content = document->GetMarkdownContent();
  discount_parser.ParsePlainText(content.c_str(),
                                 static_cast<int32_t>(content.length()));
}

enum class ConvertState : uint8_t { kBlock, kParagraph, kTable };
struct MarkdownConverterState {
  std::shared_ptr<MarkdownElement> element_;
  serval::text::Style run_style_ = NewMarkdownTextStyle();
  serval::text::ParagraphStyle paragraph_style_ = NewMarkdownParagraphStyle();
  MarkdownDomType node_type_;
};
MarkdownConverterState CloneConverterState(
    const MarkdownConverterState& state) {
  return {state.element_, CopyMarkdownTextStyle(state.run_style_.get()),
          CopyMarkdownParagraphStyle(state.paragraph_style_.get()),
          state.node_type_};
}

struct MarkdownConverterContext {
  std::vector<MarkdownConverterState> state_stack_;
  std::vector<MarkdownDomType> list_type_stack_;
  std::vector<int32_t> list_index_stack_;
  int32_t node_id_{0};
  int32_t list_level_{0};
  MarkdownListItem* pending_list_item_{nullptr};
  MarkdownTaskState task_state_{MarkdownTaskState::kNone};

  int32_t hn_{0};

  std::vector<MarkdownTextAlign> table_alignment_{};
  int32_t row_index_{0};
  int32_t col_index_{0};
  bool table_cell_is_header_{false};

  uint32_t char_offset_{0};
  uint32_t table_offset_{0};

  float GetListMarkerWidth() const {
    return pending_list_item_ ? pending_list_item_->GetMarkerWidth() : 0;
  }
  MarkdownConverterState& GetCurrentState() { return state_stack_.back(); }
  MarkdownElement* GetElement() const {
    return state_stack_.back().element_.get();
  }
  MarkdownBlockElement* GetBlock() const {
    return static_cast<MarkdownBlockElement*>(GetElement());
  }
  MarkdownParagraphElement* GetParagraphElement() const {
    return static_cast<MarkdownParagraphElement*>(GetElement());
  }
  MarkdownTextParagraph* GetParagraph() const {
    return GetParagraphElement()->GetParagraph();
  }
  MarkdownTableElement* GetTableElement() const {
    return static_cast<MarkdownTableElement*>(GetElement());
  }
  MarkdownTable* GetTable() const { return GetTableElement()->GetTable(); }
  MarkdownListItem* GetListItem() const {
    return static_cast<MarkdownListItem*>(GetElement());
  }
};

class MarkdownConverter {
 public:
  explicit MarkdownConverter(std::shared_ptr<MarkdownParser> parser)
      : parser_(std::move(parser)) {}
  ~MarkdownConverter() = default;
  void Convert(MarkdownDocument* document, MarkdownDomNode* dom_node);

 protected:
  std::shared_ptr<MarkdownElement> ConvertNode(MarkdownDomNode* node);
  static void MakeElementPlain(std::shared_ptr<MarkdownElement> block_element,
                               MarkdownDocument* target, float left = 0,
                               float top = 0, float right = 0, float bottom = 0,
                               float parent_max_width = 0);
  void ConvertBlockChild(MarkdownDomNode* node);
  void ConvertInlineChild(MarkdownDomNode* node);
  void ConvertInlineNode(MarkdownDomNode* node);

  void ConvertParagraph(MarkdownDomNode* node);
  void ConvertBlock(MarkdownDomNode* node);
  void ConvertTable(MarkdownDomNode* node);
  void ConvertTableRow(MarkdownDomNode* node);
  void ConvertTableCell(MarkdownDomNode* node);
  std::shared_ptr<MarkdownElement> ReplaceBlockNode(MarkdownDomNode* node);
  void ReplaceInlineNode(MarkdownDomNode* node);
  std::shared_ptr<MarkdownDrawable> DeferReplacement(
      MarkdownParagraphElement* element, MarkdownDomNode* node,
      uint32_t offset_in_element, float font_size);

  void ConvertImage(MarkdownDomNode* node);

  void EnterInlineHtml(MarkdownDomNode* node);

  void UpdateBlockNodeStyle();
  void UpdateBaseStyle();
  void UpdateBlockStyle();
  void UpdateDecorationStyle(uint32_t char_start, uint32_t char_end);
  void UpdateInlineBorderLeft(MarkdownDomType type);
  void UpdateInlineBorderRight(MarkdownDomType type, uint32_t char_start,
                               uint32_t char_end);
  void UpdateListItemMarker(MarkdownDomListItem* item);
  void AppendEmptyListParagraph();

  static std::shared_ptr<MarkdownElement> GenerateElement(MarkdownDomType type);
  void PushState(const std::shared_ptr<MarkdownElement>& element,
                 MarkdownDomType type);
  void PushInlineState(MarkdownDomType type);
  void PopState();
  const MarkdownBaseStylePart* GetBaseStyleByType(MarkdownDomType type);
  const MarkdownBlockStylePart* GetBlockStyleByType(MarkdownDomType type);
  const MarkdownBorderStylePart* GetBorderStyleByType(MarkdownDomType type);
  const MarkdownDecorationStylePart* GetDecorationStyle(MarkdownDomType type);
  const MarkdownBackgroundStylePart* GetBackgroundStyleByType(
      MarkdownDomType type);
  const MarkdownScrollStylePart* GetScrollStyleByType(MarkdownDomType type);
  static MarkdownBorder GetBorderTypeByType(MarkdownDomType type);
  MarkdownSyntaxType GetSyntaxType(MarkdownDomType type);
  static textra_horizontal_alignment_t ConvertHorizontalAlignment(
      MarkdownTextAlign align);

  std::shared_ptr<MarkdownParser> parser_;
  MarkdownDocument* document_{nullptr};

  MarkdownDomNode* root_{};

  std::shared_ptr<MarkdownElement> root_element_;
  MarkdownConverterContext context_;
};

void MarkdownConverter::Convert(MarkdownDocument* document,
                                MarkdownDomNode* dom_node) {
  if (document == nullptr || dom_node == nullptr)
    return;
  document_ = document;
  root_ = dom_node;
  document_->ClearForParse();
  root_element_ = ConvertNode(root_);
  MakeElementPlain(std::move(root_element_), document_);
}

std::shared_ptr<MarkdownDrawable> MarkdownConverter::DeferReplacement(
    MarkdownParagraphElement* element, MarkdownDomNode* node,
    uint32_t offset_in_element, float font_size) {
  auto* data = static_cast<MarkdownDomPlaceHolder*>(node)->GetData();
  // The provider may own both the DOM node and its opaque replacement data.
  std::shared_ptr<void> replacement_data(parser_, data ? data : node);
  const auto alt_index = element->AddShapeRunAltText(offset_in_element, {});
  return std::make_shared<MarkdownRunPlaceholder>(
      *document_, *element,
      MarkdownReplacementRequest{std::move(replacement_data), context_.node_id_,
                                 alt_index, font_size},
      context_.GetListMarkerWidth());
}

std::shared_ptr<MarkdownElement> MarkdownConverter::ReplaceBlockNode(
    MarkdownDomNode* node) {
  const float font_size =
      context_.state_stack_.empty()
          ? document_->GetStyle().normal_text_.base_.font_size_
          : MarkdownTextSize(context_.GetCurrentState().run_style_.get());
  auto element = std::make_shared<MarkdownParagraphElement>();
  element->SetParagraph(std::make_unique<MarkdownTextParagraph>());
  auto* para = element->GetParagraph();
  auto style = NewMarkdownTextStyle();
  textra_style_set_vertical_alignment(style.get(),
                                      TEXTRA_CHARACTER_ALIGNMENT_TOP);
  textra_style_set_foreground_color(style.get(), 1);
  // Keep the block view out of text selection.
  para->AppendText(style.get(), "V");
  element->AddGhostShapeRun(
      style.get(), DeferReplacement(element.get(), node, 0, font_size));
  para->AllowInlineHeight();
  element->SetCharStart(context_.char_offset_);
  element->SetCharCount(1);
  context_.char_offset_++;
  return element;
}

void MarkdownConverter::ConvertParagraph(MarkdownDomNode* node) {
  auto* para_element = context_.GetParagraphElement();
  para_element->SetParagraph(std::make_unique<MarkdownTextParagraph>());
  auto* para = para_element->GetParagraph();
  auto& state = context_.GetCurrentState();
  para->SetStyle(state.paragraph_style_.get());
  auto* item = context_.pending_list_item_;
  if (item) {
    auto run_style = CopyMarkdownTextStyle(state.run_style_.get());
    if (context_.task_state_ != MarkdownTaskState::kNone) {
      const bool checked = context_.task_state_ == MarkdownTaskState::kChecked;
      auto marker = std::make_shared<MarkdownTaskListMarkerDelegate>(
          checked, document_->GetStyle().task_list_marker_,
          MarkdownTextSize(run_style.get()));
      const float width = document_->GetStyle().task_list_marker_.GetAdvance();
      item->SetMarker(marker, width);
      textra_paragraph_style_set_hanging_indent(para->style(), width);
      para->AllowInlineHeight();
      para_element->AddShapeRunAltText(0, checked ? "[x] " : "[ ] ");
      textra_style_set_vertical_alignment(run_style.get(),
                                          TEXTRA_CHARACTER_ALIGNMENT_BASELINE);
      para_element->AddShapeRun(run_style.get(), std::move(marker));
    } else {
      textra_style_set_vertical_alignment(run_style.get(),
                                          TEXTRA_CHARACTER_ALIGNMENT_MIDDLE);
      para_element->AddGhostShapeRun(run_style.get(), item->GetMarker());
    }
  }
  para_element->SetCharStart(context_.char_offset_);
  ConvertInlineChild(node);
  context_.pending_list_item_ = nullptr;
  if (item && context_.GetParagraph()->CharCount() == 0) {
    // Ordinary list markers are ghost runs and need a character for layout.
    context_.GetParagraph()->AppendText(
        context_.GetCurrentState().run_style_.get(), " ");
  }
  para_element->SetCharCount(context_.GetParagraph()->CharCount());
  context_.char_offset_ += para_element->GetCharCount();
}

void MarkdownConverter::ConvertBlock(MarkdownDomNode* node) {
  const auto type = node->GetType();
  if (type == MarkdownDomType::kListItem) {
    UpdateListItemMarker(static_cast<MarkdownDomListItem*>(node));
    context_.list_index_stack_.back()++;
  } else if (type == MarkdownDomType::kOrderedList ||
             type == MarkdownDomType::kUnorderedList) {
    auto* list_node = reinterpret_cast<MarkdownDomList*>(node);
    auto start_index = list_node->GetStart();
    context_.list_level_++;
    context_.list_type_stack_.emplace_back(type);
    context_.list_index_stack_.emplace_back(start_index);
  }
  ConvertBlockChild(node);
  if (type == MarkdownDomType::kListItem && context_.pending_list_item_) {
    AppendEmptyListParagraph();
  }
  if (type == MarkdownDomType::kOrderedList ||
      type == MarkdownDomType::kUnorderedList) {
    context_.list_level_--;
    context_.list_type_stack_.pop_back();
    context_.list_index_stack_.pop_back();
  }
}

void MarkdownConverter::ConvertTable(MarkdownDomNode* node) {
  auto* table_element = context_.GetTableElement();
  table_element->SetTable(std::make_unique<MarkdownTable>());
  auto* table = context_.GetTable();
  table->SetTableStyle(document_->GetStyle().table_.table_);
  table->SetHeaderStyle(document_->GetStyle().table_header_.block_);
  table->SetCellStyle(document_->GetStyle().table_cell_.block_);
  table_element->SetCharStart(context_.char_offset_);
  int32_t row_count = 1;
  auto* start = node->GetFirstChild();
  while (start != node->GetLastChild()) {
    start = start->GetNext();
    row_count++;
  }
  auto* table_node = reinterpret_cast<MarkdownDomTable*>(node);
  context_.table_alignment_ = table_node->GetAligns();
  table->Resize(row_count,
                static_cast<int32_t>(context_.table_alignment_.size()));
  context_.row_index_ = 0;
  context_.table_offset_ = context_.char_offset_;
  for (auto* child = node->GetFirstChild(); child != nullptr;
       child = child->GetNext()) {
    ConvertTableRow(reinterpret_cast<MarkdownDomNode*>(child));
    context_.row_index_++;
  }
  context_.table_alignment_.clear();
  context_.row_index_ = 0;
  context_.table_offset_ = 0;
  table_element->SetCharCount(context_.char_offset_ -
                              table_element->GetCharStart());
}

void MarkdownConverter::ConvertTableRow(MarkdownDomNode* node) {
  context_.col_index_ = 0;
  for (auto* child = node->GetFirstChild(); child != nullptr;
       child = child->GetNext()) {
    ConvertTableCell(reinterpret_cast<MarkdownDomNode*>(child));
    context_.col_index_++;
  }
  auto* table = context_.GetTable();
  for (int col = context_.col_index_; col < table->GetColumnCount(); ++col) {
    table->GetCell(context_.row_index_, col).char_start_ =
        context_.char_offset_ - context_.table_offset_;
  }
  context_.col_index_ = 0;
}

void MarkdownConverter::ConvertTableCell(MarkdownDomNode* node) {
  const auto* table_cell =
      node->GetType() == MarkdownDomType::kTableCell
          ? reinterpret_cast<const MarkdownDomTableCell*>(node)
          : nullptr;
  if (table_cell == nullptr) {
    return;
  }
  const bool is_header = table_cell->IsHeader();
  MarkdownTextAlign alignment = MarkdownTextAlign::kLeft;
  if (context_.col_index_ <
      static_cast<int32_t>(context_.table_alignment_.size())) {
    alignment = context_.table_alignment_[context_.col_index_];
  }
  if (table_cell != nullptr &&
      table_cell->GetAlign() != MarkdownTextAlign::kUndefined) {
    alignment = table_cell->GetAlign();
  }
  const auto& style = document_->GetStyle();
  const auto type = node->GetType();
  context_.table_cell_is_header_ = is_header;
  PushInlineState(type);
  auto para = std::make_unique<MarkdownTextParagraph>();
  para->SetStyle(context_.GetCurrentState().paragraph_style_.get());
  textra_paragraph_style_set_horizontal_alignment(
      para->style(), ConvertHorizontalAlignment(alignment));
  auto* table = context_.GetTable();
  auto element = std::make_shared<MarkdownParagraphElement>();
  element->SetCharStart(context_.char_offset_);
  element->SetParagraph(std::move(para));
  context_.GetCurrentState().element_ = element;
  table->SetCell(
      context_.row_index_, context_.col_index_,
      MarkdownTableCell{
          .element_ = element,
          .alignment_ = ConvertHorizontalAlignment(alignment),
          .vertical_alignment_ =
              is_header ? style.table_header_.align_.vertical_align_
                        : style.table_cell_.align_.vertical_align_,
          .char_start_ = context_.char_offset_ - context_.table_offset_,
      });
  ConvertInlineChild(node);
  auto& cell = table->GetCell(context_.row_index_, context_.col_index_);
  cell.char_count_ = cell.GetParagraph()->CharCount();
  element->SetCharCount(cell.char_count_);
  context_.char_offset_ += cell.char_count_;
  PopState();
  context_.table_cell_is_header_ = false;
}

textra_horizontal_alignment_t MarkdownConverter::ConvertHorizontalAlignment(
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

std::shared_ptr<MarkdownElement> MarkdownConverter::ConvertNode(
    MarkdownDomNode* node) {
  context_.node_id_++;
  const auto type = node->GetType();
  if (context_.pending_list_item_ &&
      (type == MarkdownDomType::kPlaceHolder ||
       type == MarkdownDomType::kCodeBlock || type == MarkdownDomType::kTable ||
       type == MarkdownDomType::kSplit ||
       type == MarkdownDomType::kOrderedList ||
       type == MarkdownDomType::kUnorderedList)) {
    AppendEmptyListParagraph();
  }
  if (type == MarkdownDomType::kPlaceHolder) {
    return ReplaceBlockNode(node);
  }
  std::shared_ptr<MarkdownElement> element = GenerateElement(type);
  if (type == MarkdownDomType::kHeader) {
    context_.hn_ = reinterpret_cast<MarkdownDomHeader*>(node)->GetHN();
  }
  PushState(element, type);
  if (type == MarkdownDomType::kParagraph ||
      type == MarkdownDomType::kCodeBlock || type == MarkdownDomType::kHeader) {
    ConvertParagraph(node);
  } else if (type == MarkdownDomType::kTable) {
    ConvertTable(node);
  } else {
    ConvertBlock(node);
  }
  PopState();
  return element;
}

void MarkdownConverter::ConvertBlockChild(MarkdownDomNode* node) {
  auto* child = node->GetFirstChild();
  while (child != nullptr) {
    auto child_element = ConvertNode(reinterpret_cast<MarkdownDomNode*>(child));
    if (child_element != nullptr) {
      context_.GetBlock()->AddChild(std::move(child_element));
    }
    child = child->GetNext();
  }
}

void MarkdownConverter::ConvertInlineChild(MarkdownDomNode* node) {
  auto* child = node->GetFirstChild();
  while (child != nullptr) {
    ConvertInlineNode(reinterpret_cast<MarkdownDomNode*>(child));
    child = child->GetNext();
  }
}

void MarkdownConverter::ConvertImage(MarkdownDomNode* node) {
  auto* image_node = reinterpret_cast<MarkdownDomImage*>(node);
  auto* para = context_.GetParagraph();
  const auto char_offset = context_.char_offset_ + para->CharCount();
  const auto& style = context_.GetCurrentState().run_style_;
  auto* element = context_.GetParagraphElement();
  const auto alt_index = element->AddShapeRunAltText(
      char_offset - element->GetCharStart(), image_node->GetAltText());
  auto placeholder = std::make_shared<MarkdownRunPlaceholder>(
      *document_, *element,
      MarkdownImageRequest{std::string(image_node->GetUrl()), alt_index,
                           image_node->GetWidth(), image_node->GetHeight(),
                           CopyMarkdownTextStyle(style.get()), std::nullopt},
      context_.GetListMarkerWidth());
  element->AddShapeRun(style.get(), std::move(placeholder));
  para->AllowInlineHeight();
}

void MarkdownConverter::ReplaceInlineNode(MarkdownDomNode* node) {
  auto style =
      CopyMarkdownTextStyle(context_.GetCurrentState().run_style_.get());
  textra_style_set_vertical_alignment(style.get(),
                                      TEXTRA_CHARACTER_ALIGNMENT_MIDDLE);
  auto* para = context_.GetParagraph();
  const auto char_offset = context_.char_offset_ + para->CharCount();
  auto* element = context_.GetParagraphElement();
  element->AddShapeRun(
      style.get(),
      DeferReplacement(element, node, char_offset - element->GetCharStart(),
                       MarkdownTextSize(style.get())));
  para->AllowInlineHeight();
}

void MarkdownConverter::ConvertInlineNode(MarkdownDomNode* node) {
  context_.node_id_++;
  const auto type = node->GetType();
  if (type == MarkdownDomType::kPlaceHolder) {
    ReplaceInlineNode(node);
    return;
  }
  PushInlineState(node->GetType());
  if (type == MarkdownDomType::kInlineHtml) {
    EnterInlineHtml(node);
  }
  UpdateInlineBorderLeft(type);
  const auto char_start = context_.GetParagraph()->CharCount();
  const char* link_url = nullptr;
  if (type == MarkdownDomType::kRawText) {
    auto* raw_text = reinterpret_cast<MarkdownDomRawText*>(node);
    if (auto& content = raw_text->GetText(); !content.empty()) {
      context_.GetParagraph()->AppendText(
          context_.GetCurrentState().run_style_.get(), content.c_str());
    }
  } else if (type == MarkdownDomType::kBreakLine) {
    context_.GetParagraph()->AppendText(
        context_.GetCurrentState().run_style_.get(), "\n");
  } else if (type == MarkdownDomType::kImage) {
    ConvertImage(node);
  } else {
    if (type == MarkdownDomType::kBold) {
      textra_style_set_bold(context_.GetCurrentState().run_style_.get(), true);
    } else if (type == MarkdownDomType::kItalic) {
      textra_style_set_italic(context_.GetCurrentState().run_style_.get(),
                              true);
    } else if (type == MarkdownDomType::kBoldItalic) {
      textra_style_set_bold(context_.GetCurrentState().run_style_.get(), true);
      textra_style_set_italic(context_.GetCurrentState().run_style_.get(),
                              true);
    } else if (type == MarkdownDomType::kDelete) {
      auto& style = context_.GetCurrentState().run_style_;
      textra_style_set_decoration_type(style.get(),
                                       TEXTRA_DECORATION_LINE_THROUGH);
      textra_style_set_decoration_style(style.get(), TEXTRA_LINE_STYLE_SOLID);
      textra_style_set_decoration_color(style.get(),
                                        MarkdownTextColor(style.get()));
      textra_style_set_decoration_thickness_multiplier(style.get(), 1);
    } else if (type == MarkdownDomType::kLink) {
      link_url = reinterpret_cast<MarkdownDomLink*>(node)->GetUrl().c_str();
    }
    ConvertInlineChild(node);
  }
  const auto char_end = context_.GetParagraph()->CharCount();
  UpdateDecorationStyle(char_start, char_end);
  UpdateInlineBorderRight(type, context_.char_offset_ + char_start,
                          context_.char_offset_ + char_end);
  if (link_url != nullptr) {
    document_->AddLink(MarkdownLink{
        .url_ = link_url,
        .element_ = context_.GetCurrentState().element_,
        .char_start_ = context_.char_offset_ + char_start,
        .char_count_ = char_end - char_start,
        .attached_paragraph_ = context_.GetParagraph(),
        .char_start_in_paragraph_ = char_start,
    });
  }
  PopState();
}

void MarkdownConverter::UpdateInlineBorderLeft(MarkdownDomType type) {
  auto* block = GetBlockStyleByType(type);
  if (block == nullptr)
    return;
  auto* border = GetBorderStyleByType(type);
  if (border == nullptr)
    return;
  MarkdownParserEmbed::AppendInlineBorderLeft(
      *block, *border, nullptr, context_.GetParagraphElement(),
      context_.GetCurrentState().run_style_.get());
}

void MarkdownConverter::UpdateInlineBorderRight(MarkdownDomType type,
                                                uint32_t char_start,
                                                uint32_t char_end) {
  auto* block = GetBlockStyleByType(type);
  if (block == nullptr)
    return;
  auto* border = GetBorderStyleByType(type);
  if (border == nullptr)
    return;
  auto* base = GetBaseStyleByType(type);
  if (base == nullptr)
    return;
  MarkdownParserEmbed::AppendInlineBorderRight(
      document_, *base, *block, *border, nullptr,
      context_.GetParagraphElement(), char_start, char_end);
}

std::vector<std::string_view> Split(std::string_view content, char split) {
  if (content.empty()) {
    return {};
  }
  size_t start = content[0] == split ? 1 : 0;
  std::vector<std::string_view> strs;
  for (size_t end = start; end < content.size(); end++) {
    if (content[end] == split) {
      strs.emplace_back(content.substr(start, end - start));
      start = end + 1;
    }
  }
  if (start < content.size()) {
    strs.emplace_back(content.substr(start, content.size() - start));
  }
  return strs;
}

void MarkdownConverter::EnterInlineHtml(MarkdownDomNode* node) {
  auto* html_node = reinterpret_cast<MarkdownDomHtmlNode*>(node);
  auto& tag = html_node->GetTag();
  if (tag != "span") {
    return;
  }
  auto& clazz = html_node->GetClass();
  if (clazz.empty()) {
    return;
  }
  const auto classes = Split(clazz, ' ');
  for (auto& value : classes) {
    const auto style_iter =
        document_->GetStyle().span_styles_.find(std::string(value));
    if (style_iter == document_->GetStyle().span_styles_.end()) {
      continue;
    }
    auto& style = style_iter->second;
    auto& [element, run_style, paragraph_style, node_type] =
        context_.GetCurrentState();
    MarkdownParserEmbed::SetTTStyleByMarkdownBaseStyle(document_, style.base_,
                                                       run_style.get());
  }
}

std::shared_ptr<MarkdownElement> MarkdownConverter::GenerateElement(
    MarkdownDomType type) {
  if (type == MarkdownDomType::kParagraph ||
      type == MarkdownDomType::kCodeBlock || type == MarkdownDomType::kHeader) {
    return std::make_shared<MarkdownParagraphElement>();
  }
  if (type == MarkdownDomType::kTable) {
    return std::make_shared<MarkdownTableElement>();
  }
  if (type == MarkdownDomType::kListItem) {
    return std::make_shared<MarkdownListItem>();
  }
  return std::make_shared<MarkdownBlockElement>();
}
void MarkdownConverter::PushInlineState(MarkdownDomType type) {
  auto back = CloneConverterState(context_.state_stack_.back());
  back.node_type_ = type;
  context_.state_stack_.emplace_back(std::move(back));
  UpdateBaseStyle();
}

void MarkdownConverter::PushState(
    const std::shared_ptr<MarkdownElement>& element, MarkdownDomType type) {
  if (context_.state_stack_.empty()) {
    context_.state_stack_.emplace_back(
        MarkdownConverterState{.element_ = element, .node_type_ = type});
  } else {
    auto back = CloneConverterState(context_.state_stack_.back());
    back.element_ = element;
    back.node_type_ = type;
    context_.state_stack_.emplace_back(std::move(back));
  }
  UpdateBlockNodeStyle();
  auto syntax = GetSyntaxType(type);
  element->SetMarkdownSourceType(syntax);
}
void MarkdownConverter::PopState() {
  context_.state_stack_.pop_back();
}
void MarkdownConverter::UpdateBlockNodeStyle() {
  UpdateBaseStyle();
  UpdateBlockStyle();
}

void MarkdownConverter::UpdateBaseStyle() {
  auto& [element, run_style, paragraph_style, node_type] =
      context_.GetCurrentState();
  if (auto base_style = GetBaseStyleByType(node_type); base_style != nullptr) {
    MarkdownParserEmbed::SetTTStyleByMarkdownBaseStyle(document_, *base_style,
                                                       run_style.get());
    textra_paragraph_style_set_default_style(paragraph_style.get(),
                                             run_style.get());
    MarkdownParserEmbed::SetParagraphStyle(document_, *base_style,
                                           paragraph_style.get(), element.get(),
                                           TEXTRA_LINE_HEIGHT_RULE_EXACT);
  }
}

void MarkdownConverter::UpdateBlockStyle() {
  auto& [element, run_style, paragraph_style, node_type] =
      context_.GetCurrentState();
  if (auto* block_style = GetBlockStyleByType(node_type);
      block_style != nullptr) {
    element->SetBlockStyle(*block_style);
  }
  if (auto* border_style = GetBorderStyleByType(node_type);
      border_style != nullptr) {
    element->SetBorderStyle(*border_style);
    auto border_type = GetBorderTypeByType(node_type);
    element->SetBorderType(border_type);
  }
  if (auto* scroll_style = GetScrollStyleByType(node_type);
      scroll_style != nullptr) {
    element->SetScrollX(scroll_style->scroll_x_);
  }
}

void MarkdownConverter::UpdateDecorationStyle(uint32_t char_start,
                                              uint32_t char_end) {
  if (auto* decoration_style =
          GetDecorationStyle(context_.GetCurrentState().node_type_)) {
    auto new_style = NewMarkdownTextStyle();
    MarkdownParserEmbed::SetDecorationStyle(*decoration_style, new_style.get());
    context_.GetParagraph()->ApplyPaint(new_style.get(), char_start,
                                        char_end - char_start);
  }
}

void MarkdownConverter::AppendEmptyListParagraph() {
  MarkdownDomNode empty(MarkdownDomType::kParagraph);
  auto paragraph = std::make_shared<MarkdownParagraphElement>();
  PushState(paragraph, empty.GetType());
  ConvertParagraph(&empty);
  PopState();
  context_.GetBlock()->AddChild(std::move(paragraph));
}

void MarkdownConverter::UpdateListItemMarker(MarkdownDomListItem* item) {
  auto type = context_.list_type_stack_.back();
  auto& style = document_->GetStyle();
  context_.pending_list_item_ = context_.GetListItem();
  context_.task_state_ = item->GetTaskState();
  if (context_.task_state_ != MarkdownTaskState::kNone) {
    return;
  }
  std::shared_ptr<MarkdownDrawable> marker;
  float width;
  if (type == MarkdownDomType::kOrderedList) {
    MarkdownNumberType number_type =
        style.ordered_list_.ordered_list_.number_type_;
    if (number_type == MarkdownNumberType::kMixed) {
      number_type = static_cast<MarkdownNumberType>(
          (context_.list_level_ - 1) %
          (static_cast<int>(MarkdownNumberType::kMixed)));
    }
    auto number_str = MarkdownParserEmbed::MarkdownNumberTypeToString(
                          number_type, context_.list_index_stack_.back()) +
                      ".";
    auto para = std::make_unique<MarkdownTextParagraph>();
    auto new_style =
        CopyMarkdownTextStyle(context_.GetCurrentState().run_style_.get());
    MarkdownParserEmbed::SetTTStyleByMarkdownBaseStyle(
        document_, style.ordered_list_number_.base_, new_style.get());
    para->SetStyle(context_.GetCurrentState().paragraph_style_.get());
    para->AppendText(new_style.get(), number_str);
    const auto& block = style.ordered_list_number_.block_;
    width = MarkdownLayout::MeasureParagraph(
                document_->GetContextPtr(), para.get(),
                MeasureSpec::LAYOUT_MAX_SIZE, MeasureSpec::LAYOUT_MAX_SIZE, -1)
                .first +
            block.margin_left_ + block.margin_right_;
    marker = std::make_shared<MarkdownTextDelegate>(
        document_->GetContextPtr(), std::move(para), block, 0, 0);
  } else {
    MarkdownMarkType mark_type =
        style.unordered_list_marker_.marker_.mark_type_;
    if (mark_type == MarkdownMarkType::kMixed) {
      mark_type = static_cast<MarkdownMarkType>(
          (context_.list_level_ - 1) %
          (static_cast<int>(MarkdownMarkType::kMixed)));
    }
    marker = std::make_shared<MarkdownUnorderedListMarkDelegate>(
        mark_type, style.unordered_list_marker_);
    width = marker->GetAdvance();
  }
  context_.pending_list_item_->SetMarker(std::move(marker), width);
}

const MarkdownDecorationStylePart* MarkdownConverter::GetDecorationStyle(
    MarkdownDomType type) {
  if (type == MarkdownDomType::kLink) {
    return &(document_->GetStyle().link_.decoration_);
  }
  return nullptr;
}

const MarkdownBaseStylePart* MarkdownConverter::GetBaseStyleByType(
    MarkdownDomType type) {
  auto& style = document_->GetStyle();
  if (type == MarkdownDomType::kSource ||
      (type == MarkdownDomType::kUndefined &&
       context_.state_stack_.size() == 1)) {
    return &style.normal_text_.base_;
  }
  if (type == MarkdownDomType::kParagraph) {
    for (const auto& state : context_.state_stack_) {
      if (state.node_type_ == MarkdownDomType::kQuote) {
        return &style.quote_.base_;
      }
    }
    if (!context_.list_type_stack_.empty()) {
      if (context_.list_type_stack_.back() == MarkdownDomType::kOrderedList) {
        return &style.ordered_list_.base_;
      }
      if (context_.list_type_stack_.back() == MarkdownDomType::kUnorderedList) {
        return &style.unordered_list_.base_;
      }
    }
    return &style.normal_text_.base_;
  }
  if (type == MarkdownDomType::kSplit) {
    return &style.normal_text_.base_;
  }
  if (type == MarkdownDomType::kQuote) {
    return &style.quote_.base_;
  }
  if (type == MarkdownDomType::kListItem &&
      !context_.list_type_stack_.empty()) {
    if (context_.list_type_stack_.back() == MarkdownDomType::kOrderedList) {
      return &(style.ordered_list_.base_);
    }
    if (context_.list_type_stack_.back() == MarkdownDomType::kUnorderedList) {
      return &(style.unordered_list_.base_);
    }
  }
  if (type == MarkdownDomType::kCodeBlock) {
    return &(style.code_block_.base_);
  }
  if (type == MarkdownDomType::kHeader) {
    return &(MarkdownParserEmbed::GetHNStyle(style, context_.hn_));
  }
  if (type == MarkdownDomType::kInlineCode) {
    return &(style.inline_code_.base_);
  }
  if (type == MarkdownDomType::kLink) {
    return &(style.link_.base_);
  }
  if (type == MarkdownDomType::kTableCell) {
    if (context_.table_cell_is_header_) {
      return &(style.table_header_.base_);
    } else {
      return &(style.table_cell_.base_);
    }
  }
  return nullptr;
}
const MarkdownBlockStylePart* MarkdownConverter::GetBlockStyleByType(
    MarkdownDomType type) {
  auto& style = document_->GetStyle();
  if (type == MarkdownDomType::kSource) {
    return &style.normal_text_.block_;
  }
  if (type == MarkdownDomType::kQuote) {
    return &style.quote_.block_;
  }
  if (type == MarkdownDomType::kListItem &&
      !context_.list_type_stack_.empty()) {
    if (context_.list_type_stack_.back() == MarkdownDomType::kOrderedList) {
      return &(style.ordered_list_.block_);
    }
    if (context_.list_type_stack_.back() == MarkdownDomType::kUnorderedList) {
      return &(style.unordered_list_.block_);
    }
  }
  if (type == MarkdownDomType::kCodeBlock) {
    return &(style.code_block_.block_);
  }
  if (type == MarkdownDomType::kHeader) {
    return &(MarkdownParserEmbed::GetHNBlockStyle(style, context_.hn_));
  }
  if (type == MarkdownDomType::kInlineCode) {
    return &(style.inline_code_.block_);
  }
  if (type == MarkdownDomType::kTable) {
    return &(style.table_.block_);
  }
  if (type == MarkdownDomType::kTableCell) {
    return &(style.table_cell_.block_);
  }
  if (type == MarkdownDomType::kSplit) {
    return &(style.split_.block_);
  }
  return nullptr;
}
const MarkdownBorderStylePart* MarkdownConverter::GetBorderStyleByType(
    MarkdownDomType type) {
  auto& style = document_->GetStyle();
  if (type == MarkdownDomType::kQuote) {
    return &style.quote_.border_;
  }
  if (type == MarkdownDomType::kCodeBlock) {
    return &(style.code_block_.border_);
  }
  if (type == MarkdownDomType::kInlineCode) {
    return &(style.inline_code_.border_);
  }
  if (type == MarkdownDomType::kTable) {
    return &(style.table_.border_);
  }
  if (type == MarkdownDomType::kSplit) {
    return &(style.split_.border_);
  }
  return nullptr;
}
const MarkdownBackgroundStylePart* MarkdownConverter::GetBackgroundStyleByType(
    MarkdownDomType type) {
  return nullptr;
}
const MarkdownScrollStylePart* MarkdownConverter::GetScrollStyleByType(
    MarkdownDomType type) {
  auto& style = document_->GetStyle();
  if (type == MarkdownDomType::kTable) {
    return &(style.table_.scroll_);
  }
  if (type == MarkdownDomType::kCodeBlock) {
    return &(style.code_block_.scroll_);
  }
  return nullptr;
}

MarkdownBorder MarkdownConverter::GetBorderTypeByType(MarkdownDomType type) {
  if (type == MarkdownDomType::kQuote) {
    return MarkdownBorder::kLeft;
  }
  if (type == MarkdownDomType::kCodeBlock) {
    return MarkdownBorder::kRect;
  }
  if (type == MarkdownDomType::kInlineCode) {
    return MarkdownBorder::kRect;
  }
  if (type == MarkdownDomType::kTable) {
    return MarkdownBorder::kRect;
  }
  if (type == MarkdownDomType::kSplit) {
    return MarkdownBorder::kTop;
  }
  return MarkdownBorder::kNone;
}

MarkdownSyntaxType MarkdownConverter::GetSyntaxType(MarkdownDomType type) {
  if (type == MarkdownDomType::kTable) {
    return MarkdownSyntaxType::kTable;
  }
  switch (type) {
    case MarkdownDomType::kParagraph:
    case MarkdownDomType::kHeader:
      return MarkdownSyntaxType::kParagraph;
    case MarkdownDomType::kListItem:
      if (!context_.list_type_stack_.empty()) {
        if (context_.list_type_stack_.back() == MarkdownDomType::kOrderedList) {
          return MarkdownSyntaxType::kOrderedList;
        }
        if (context_.list_type_stack_.back() ==
            MarkdownDomType::kUnorderedList) {
          return MarkdownSyntaxType::kUnorderedList;
        }
      }
      return MarkdownSyntaxType::kUndefined;
    case MarkdownDomType::kCodeBlock:
      return MarkdownSyntaxType::kCodeBlock;
    case MarkdownDomType::kQuote:
      return MarkdownSyntaxType::kQuote;
    case MarkdownDomType::kSplit:
      return MarkdownSyntaxType::kSplit;
    default:
      return MarkdownSyntaxType::kUndefined;
  }
}

void MarkdownConverter::MakeElementPlain(
    std::shared_ptr<MarkdownElement> element, MarkdownDocument* target,
    float left, float top, float right, float bottom, float parent_max_width) {
  auto block_style = element->GetBlockStyle();
  if (parent_max_width > 0) {
    const auto available = parent_max_width - block_style.margin_left_ -
                           block_style.margin_right_ -
                           block_style.padding_left_ -
                           block_style.padding_right_;
    block_style.max_width_ = block_style.max_width_ > 0
                                 ? std::min(block_style.max_width_, available)
                                 : available;
  }
  block_style.margin_left_ += left;
  block_style.margin_right_ += right;
  block_style.margin_top_ += top;
  block_style.margin_bottom_ += bottom;
  float total_left = block_style.margin_left_ + block_style.padding_left_;
  float total_right = block_style.margin_right_ + block_style.padding_right_;
  float total_top = block_style.margin_top_ + block_style.padding_top_;
  float total_bottom = block_style.margin_bottom_ + block_style.padding_bottom_;
  if (element->GetType() == MarkdownElementType::kParagraph) {
    auto* para =
        static_cast<MarkdownParagraphElement*>(element.get())->GetParagraph();
    if (para->CharCount() > 0) {
      element->SetBlockStyle(block_style);
      target->AddParagraph(std::move(element));
    }
  } else if (element->GetType() == MarkdownElementType::kTable ||
             (element->GetMarkdownSourceType() == MarkdownSyntaxType::kSplit &&
              element->GetBorderType() == MarkdownBorder::kTop)) {
    element->SetBlockStyle(block_style);
    target->AddParagraph(std::move(element));
  } else if (element->GetType() == MarkdownElementType::kBlock ||
             element->GetType() == MarkdownElementType::kListItem) {
    float none_first_space = 0;
    uint32_t para_start = 0;
    if (element->GetType() == MarkdownElementType::kListItem) {
      auto* list_item = static_cast<MarkdownListItem*>(element.get());
      none_first_space = list_item->GetMarkerWidth();
    }
    if (element->GetMarkdownSourceType() == MarkdownSyntaxType::kQuote &&
        element->GetBorderType() == MarkdownBorder::kLeft) {
      para_start = static_cast<uint32_t>(target->GetParagraphs().size());
    }
    auto* block = static_cast<MarkdownBlockElement*>(element.get());
    for (auto& child : block->GetChildren()) {
      const bool is_first = &child == &block->GetChildren().front();
      const bool is_last = &child == &block->GetChildren().back();
      MakeElementPlain(
          std::move(child), target,
          total_left + (is_first ? 0 : none_first_space),
          is_first ? total_top : 0, total_right, is_last ? total_bottom : 0,
          block_style.max_width_ - (is_first ? 0 : none_first_space));
    }
    if (element->GetMarkdownSourceType() == MarkdownSyntaxType::kQuote &&
        element->GetBorderType() == MarkdownBorder::kLeft) {
      uint32_t para_end = static_cast<uint32_t>(target->GetParagraphs().size());
      target->AddQuoteRange(Range{static_cast<int32_t>(para_start),
                                  static_cast<int32_t>(para_end)});
      if (para_start < para_end) {
        target->GetParagraphs().back()->SetSpaceAfter(0);
      }
    }
  }
}

void MarkdownParserImpl::ParseMarkdown(const std::string& parser_name,
                                       MarkdownDocument* document, void* ud) {
#if MARKDOWN_ENABLE_PARSER_PROVIDER
  if (!parser_name.empty()) {
    if (const auto provider = GetParserMap().GetParserProvider(parser_name);
        provider != nullptr) {
      auto parser = provider->CreateParser();
      auto* dom = parser->Parse(document->GetMarkdownContent(), ud);
      MarkdownConverter converter(std::move(parser));
      converter.Convert(document, dom);
      return;
    }
  }
#else
  (void)parser_name;
  (void)ud;
#endif
  MarkdownParserEmbed discount_parser(document);
  auto& content = document->GetMarkdownContent();
  auto range = document->GetMarkdownContentRange();
  auto width = document->GetMaxWidth();
  discount_parser.Parse(content.c_str(), static_cast<int32_t>(content.length()),
                        range.start_, range.end_, width);
}

void MarkdownParserImpl::ConvertDomTree(MarkdownDocument* document,
                                        MarkdownDomNode* root) {
  MarkdownConverter converter(nullptr);
  converter.Convert(document, root);
}

}  // namespace serval::markdown

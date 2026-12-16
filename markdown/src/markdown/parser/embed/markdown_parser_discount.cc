// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/parser/embed/markdown_parser_discount.h"

#include <algorithm>
#include <cassert>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "discount/discount_lite/discount_markdown.h"
#include "markdown/parser/embed/markdown_inline_node.h"
#include "markdown/parser/embed/markdown_inline_parser.h"
#include "markdown/parser/embed/markdown_parser_utils.h"
#include "markdown/utils/markdown_string_utils.h"

namespace serval::markdown {
namespace {

using discount::Line;
using Syntax = MarkdownInlineSyntax;
using Type = MarkdownDomType;

std::string_view Text(const Line& line) {
  return {line.text.text, static_cast<size_t>(line.text.size)};
}

int LineEnd(const Line& line) {
  return line.markdown_offset + line.text.size;
}

// Discount strips quote and list prefixes independently on each line. Keep
// the original byte positions when joining lines for a single inline parse.
struct InlineSource {
  std::string_view text;
  int offset;
  std::vector<int> bytes{};

  int SourceByte(size_t i) const {
    return bytes.empty() ? offset + static_cast<int>(i) : bytes[i];
  }
};

class DomBuilder {
 public:
  DomBuilder(MarkdownDomTree& tree, std::string_view source, bool complete)
      : tree_(tree),
        source_(source),
        chars_(embed::CalculateByteIndexToCharIndexMap(source)),
        complete_(complete) {}

  MarkdownDomNode* Build();

 private:
  struct Block {
    int type;
    MarkdownDomNode* node;
    int start;
    int end;
  };

  Range SourceRange(int start, int end) const {
    return {chars_[start], chars_[end]};
  }

  void Start(int type, const Line& first);
  void End();
  void AddText(const Line& first, int end_offset);
  void AddCode(MarkdownDomCodeBlock* code, const Line& first);
  void AddTable(MarkdownDomTable* table, const Line& first);
  MarkdownDomNode* ParseParagraph(const Line& first, MarkdownDomNode* header);
  void AppendInlines(MarkdownDomNode* parent, MarkdownInlineNode& root,
                     const InlineSource& source);
  MarkdownDomNode* MakeInline(const MarkdownInlineNode& node);

  MarkdownDomTree& tree_;
  std::string_view source_;
  const std::vector<int32_t> chars_;
  bool complete_;
  std::vector<Block> blocks_;
  int heading_{0};
  int list_start_{0};
  int extra_level_{0};
};

MarkdownDomNode* DomBuilder::Build() {
  // Empty input and reference definitions alone produce no SOURCE callback.
  auto* root = tree_.GetRoot();
  root->SetSourceRange({0, chars_.back()});
  auto* doc = discount::mkd_string(source_.data(),
                                   static_cast<int>(source_.size()), nullptr);
  auto& cb = doc->cb;
  cb.ud = this;
  cb.paragraph_start = [](int type, const Line* first, void* ud) {
    static_cast<DomBuilder*>(ud)->Start(type, *first);
  };
  cb.paragraph_end = [](void* ud) {
    static_cast<DomBuilder*>(ud)->End();
  };
  cb.paragraph_text = [](const Line* first, int end_offset, void* ud) {
    static_cast<DomBuilder*>(ud)->AddText(*first, end_offset);
  };
  cb.header_number = [](int hn, void* ud) {
    static_cast<DomBuilder*>(ud)->heading_ = hn;
  };
  cb.list_index = [](int index, void* ud) {
    static_cast<DomBuilder*>(ud)->list_start_ = index;
  };
  cb.list_extra_level = [](int level, void* ud) {
    static_cast<DomBuilder*>(ud)->extra_level_ = level;
  };
  cb.list_tight = [](bool tight, void* ud) {
    auto* list = static_cast<DomBuilder*>(ud)->blocks_.back().node;
    list->SetTight(tight);
  };
  cb.list_check = [](int checked, void* ud) {
    auto* item = static_cast<MarkdownDomListItem*>(
        static_cast<DomBuilder*>(ud)->blocks_.back().node);
    if (checked >= 0) {
      item->SetTaskState(checked ? MarkdownTaskState::kChecked
                                 : MarkdownTaskState::kUnchecked);
    }
  };
  discount::mkd_compile(doc, nullptr);
  discount::mkd_cleanup(doc);
  return root;
}

void DomBuilder::Start(int type, const Line& first) {
  MarkdownDomNode* node = nullptr;
  switch (type) {
    case discount::SOURCE:
      node = tree_.GetRoot();
      break;
    case discount::QUOTE:
      node = tree_.CreateNode(Type::kQuote);
      break;
    case discount::UL:
    case discount::OL: {
      const bool ordered = type == discount::OL;
      auto* list = tree_.CreateNode<MarkdownDomList>(
          ordered ? Type::kOrderedList : Type::kUnorderedList);
      list->SetStart(ordered ? list_start_ : 0);
      list->SetDelimiter(ordered ? '.' : Text(first)[first.dle]);
      list->SetExtraLevel(extra_level_);
      node = list;
      break;
    }
    case discount::LISTITEM:
      node = tree_.CreateNode<MarkdownDomListItem>();
      break;
    case discount::HR:
      node = tree_.CreateNode(Type::kSplit);
      break;
    case discount::HDR: {
      auto* header = tree_.CreateNode<MarkdownDomHeader>();
      header->SetHN(heading_);
      node = header;
      break;
    }
    case discount::TABLE:
      node = tree_.CreateNode<MarkdownDomTable>();
      break;
    case discount::CODE:
      node = tree_.CreateNode<MarkdownDomCodeBlock>();
      break;
    case discount::MARKUP:
      // The inline parse distinguishes a paragraph from a display formula.
      break;
    default:
      assert(false);
  }
  blocks_.push_back({type, node, first.markdown_offset, LineEnd(first)});
}

void DomBuilder::End() {
  const auto block = blocks_.back();
  blocks_.pop_back();
  if (block.type == discount::SOURCE) {
    return;
  }
  block.node->SetSourceRange(SourceRange(block.start, block.end));
  auto& parent = blocks_.back();
  parent.node->AppendChild(block.node);
  parent.end = std::max(parent.end, block.end);
}

void DomBuilder::AddText(const Line& first, int end_offset) {
  auto& block = blocks_.back();
  block.end = std::max(block.end, end_offset);
  if (block.type == discount::CODE) {
    AddCode(static_cast<MarkdownDomCodeBlock*>(block.node), first);
  } else if (block.type == discount::TABLE) {
    AddTable(static_cast<MarkdownDomTable*>(block.node), first);
  } else {
    block.node = ParseParagraph(first, block.node);
  }
}

void DomBuilder::AddCode(MarkdownDomCodeBlock* code, const Line& first) {
  code->SetInfo(Trim(Text(first).substr(3)));
  for (auto* previous = &first; previous->next; previous = previous->next) {
    const auto* line = previous->next;
    if (!line->next && BeginsWith(Text(*line).substr(line->dle), "```")) {
      break;
    }
    if (previous != &first) {
      auto* newline = tree_.AppendChild(code, Type::kBreakLine);
      const int offset = LineEnd(*previous);
      newline->SetSourceRange(SourceRange(offset, offset + 1));
    }
    if (line->text.size) {
      auto* raw = tree_.AppendChild<MarkdownDomRawText>(code, Type::kRawText);
      raw->SetText(Text(*line));
      raw->SetSourceRange(SourceRange(line->markdown_offset, LineEnd(*line)));
    }
  }
}

void DomBuilder::AddTable(MarkdownDomTable* table, const Line& first) {
  auto cells = embed::SplitTableRow(Trim(Text(first)));
  auto aligns = embed::ParseTableAlignments(Trim(Text(*first.next)));
  aligns.resize(cells.size(), MarkdownTextAlign::kLeft);
  table->SetAligns(std::move(aligns));
  for (auto* line = &first; line; line = line->next) {
    if (line == first.next) {
      continue;
    }
    const bool header = line == &first;
    const auto text = Text(*line);
    if (!header) {
      cells = embed::SplitTableRow(Trim(text));
      cells.resize(table->GetAligns().size(), text.substr(text.size()));
    }
    auto* row = tree_.AppendChild(table, Type::kTableRow);
    row->SetSourceRange(SourceRange(line->markdown_offset, LineEnd(*line)));
    for (size_t col = 0; col < cells.size(); ++col) {
      const auto value = cells[col];
      const int start =
          line->markdown_offset + static_cast<int>(value.data() - text.data());
      auto* cell = tree_.AppendChild<MarkdownDomTableCell>(row);
      cell->SetHeader(header);
      cell->SetAlign(table->GetAligns()[col]);
      cell->SetSourceRange(SourceRange(start, start + value.size()));
      auto inlines = MarkdownInlineSyntaxParser::Parse(value, complete_);
      AppendInlines(cell, *inlines, {value, start});
    }
  }
}

MarkdownDomNode* DomBuilder::ParseParagraph(const Line& first,
                                            MarkdownDomNode* header) {
  InlineSource source{embed::TrimTrailingSpace(Text(first)),
                      first.markdown_offset};
  std::string joined;
  if (first.next) {
    for (auto* line = &first; line; line = line->next) {
      const auto text = embed::TrimTrailingSpace(Text(*line));
      joined += text;
      for (size_t i = 0; i < text.size(); ++i) {
        source.bytes.push_back(line->markdown_offset + i);
      }
      if (line->next) {
        joined += '\n';
        source.bytes.push_back(LineEnd(*line));
      }
    }
    source.text = joined;
  }
  auto root = MarkdownInlineSyntaxParser::Parse(source.text, complete_);
  const auto& children = root->Children();
  if (!header && children.size() == 1 &&
      children.front()->GetSyntax() == Syntax::kFormula &&
      static_cast<MarkdownFormulaNode&>(*children.front()).IsDisplayMode()) {
    return MakeInline(*children.front());
  }
  auto* paragraph = header ? header : MakeInline(*root);
  AppendInlines(paragraph, *root, source);
  return paragraph;
}

void DomBuilder::AppendInlines(MarkdownDomNode* parent,
                               MarkdownInlineNode& root,
                               const InlineSource& source) {
  struct Frame {
    MarkdownDomNode* parent;
    MarkdownInlineNode* node;
    size_t next{0};
  };
  std::vector<Frame> stack{{parent, &root}};
  while (!stack.empty()) {
    auto& frame = stack.back();
    const auto& children = frame.node->Children();
    if (frame.next == children.size()) {
      stack.pop_back();
      continue;
    }
    auto& child = *children[frame.next++];
    auto* dom = MakeInline(child);
    const auto text = child.GetText();
    const size_t start = text.data() - source.text.data();
    dom->SetSourceRange(
        SourceRange(source.SourceByte(start),
                    source.SourceByte(start + text.size() - 1) + 1));
    frame.parent->AppendChild(dom);
    if (!child.Children().empty()) {
      stack.push_back({dom, &child});
    }
  }
}

MarkdownDomNode* DomBuilder::MakeInline(const MarkdownInlineNode& node) {
  switch (node.GetSyntax()) {
    case Syntax::kNone:
      return tree_.CreateNode(Type::kParagraph);
    case Syntax::kRawText:
    case Syntax::kHtmlEntity: {
      const bool entity = node.GetSyntax() == Syntax::kHtmlEntity;
      auto* text = tree_.CreateNode<MarkdownDomRawText>(
          entity ? Type::kHtmlEntity : Type::kRawText);
      text->SetText(
          entity ? static_cast<const MarkdownHtmlEntityNode&>(node).GetEntity()
                 : node.GetText());
      return text;
    }
    case Syntax::kBold:
      return tree_.CreateNode(Type::kBold);
    case Syntax::kItalic:
      return tree_.CreateNode(Type::kItalic);
    case Syntax::kBoldItalic:
      return tree_.CreateNode(Type::kBoldItalic);
    case Syntax::kDelete:
      return tree_.CreateNode(Type::kDelete);
    case Syntax::kInlineCode:
      return tree_.CreateNode(Type::kInlineCode);
    case Syntax::kDoubleSquareBrackets:
      return tree_.CreateNode(Type::kDoubleBracket);
    case Syntax::kDoubleBraces:
      return tree_.CreateNode(Type::kDoubleBraces);
    case Syntax::kEscape:
      return tree_.CreateNode(Type::kEscape);
    case Syntax::kBreakLine:
      return tree_.CreateNode(Type::kBreakLine);
    case Syntax::kLink: {
      const auto& link = static_cast<const MarkdownLinkNode&>(node);
      auto* dom = tree_.CreateNode<MarkdownDomLink>();
      dom->SetUrl(link.GetLink());
      dom->SetTitle(link.GetDescription());
      return dom;
    }
    case Syntax::kImg: {
      const auto& image = static_cast<const MarkdownImageNode&>(node);
      auto* dom = tree_.CreateNode<MarkdownDomImage>();
      dom->SetUrl(image.GetUrl());
      dom->SetAltText(image.GetAltText());
      dom->SetCaption(image.GetCaption());
      dom->SetWidth(image.GetWidth());
      dom->SetHeight(image.GetHeight());
      return dom;
    }
    case Syntax::kInlineHtml: {
      const auto& html = static_cast<const MarkdownInlineHtmlTag&>(node);
      auto* dom = tree_.CreateNode<MarkdownDomHtmlNode>();
      dom->SetTag(html.GetTag());
      for (const auto& attr : html.GetAttributes()) {
        dom->AddAttribute(attr.name, attr.value);
      }
      return dom;
    }
    case Syntax::kFormula: {
      auto* formula = tree_.CreateNode<MarkdownDomFormula>();
      const auto& source = static_cast<const MarkdownFormulaNode&>(node);
      formula->SetText(source.GetFormula(), source.GetText());
      return formula;
    }
  }
}

MarkdownDomNode* BuildPlainText(MarkdownDomTree& tree,
                                std::string_view source) {
  auto* root = tree.GetRoot();
  int32_t offset = 0;
  for (auto line : embed::SplitLines(source)) {
    auto* paragraph = tree.AppendChild(root, Type::kParagraph);
    paragraph->SetTight(true);
    const auto start = offset;
    const bool newline = line.back() == '\n';
    if (newline) {
      line.remove_suffix(1);
    }
    if (!line.empty()) {
      auto* raw =
          tree.AppendChild<MarkdownDomRawText>(paragraph, Type::kRawText);
      raw->SetText(line);
      offset += std::count_if(line.begin(), line.end(), IsUtf8StartByte);
      raw->SetSourceRange({start, offset});
    }
    if (newline) {
      auto* br = tree.AppendChild(paragraph, Type::kBreakLine);
      br->SetSourceRange({offset, offset + 1});
      ++offset;
    }
    paragraph->SetSourceRange({start, offset});
  }
  root->SetSourceRange({0, offset});
  return root;
}

}  // namespace

MarkdownDomNode* MarkdownParserDiscount::Parse(std::string_view source, void*) {
  tree_ = std::make_unique<MarkdownDomTree>();
  if (source_type_ == SourceType::kPlainText) {
    return BuildPlainText(*tree_, source);
  }
  return DomBuilder(*tree_, source, enable_syntax_completion_).Build();
}

}  // namespace serval::markdown

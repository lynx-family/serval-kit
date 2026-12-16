// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_PARSER_MARKDOWN_DOM_NODE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_PARSER_MARKDOWN_DOM_NODE_H_

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "markdown/style/markdown_style.h"
#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_node.h"

namespace serval::markdown {
enum class MarkdownDomType : uint8_t {
  kUndefined,
  kParagraph,
  kHeader,
  kSource,
  kCodeBlock,
  kQuote,
  kOrderedList,
  kUnorderedList,
  kListItem,
  kSplit,
  kTable,
  kTableRow,
  kTableCell,
  kPlaceHolder,
  kRawText,
  kBold,
  kItalic,
  kBoldItalic,
  kDelete,
  kInlineCode,
  kImage,
  kLink,
  kDoubleBracket,
  kDoubleBraces,
  kInlineHtml,
  kEscape,
  kHtmlEntity,
  kBreakLine,
  kFormula,
};
class MarkdownDomNode : public MarkdownNode {
 public:
  explicit MarkdownDomNode(const MarkdownDomType type) : type_(type) {}
  ~MarkdownDomNode() override = default;
  Range GetSourceRange() const { return source_range_; }
  void SetSourceRange(Range range) { source_range_ = range; }
  MarkdownDomType GetType() const { return type_; }
  // Suppress paragraph spacing after this paragraph or between list items.
  bool IsTight() const { return tight_; }
  void SetTight(bool tight) { tight_ = tight; }

 protected:
  MarkdownDomType type_;
  bool tight_{false};
  Range source_range_;
};
class MarkdownDomHeader final : public MarkdownDomNode {
 public:
  explicit MarkdownDomHeader() : MarkdownDomNode(MarkdownDomType::kHeader) {}
  ~MarkdownDomHeader() override = default;
  int32_t GetHN() const { return hn_; }
  void SetHN(const int32_t hn) { hn_ = hn; }

 protected:
  int32_t hn_{0};
};
class MarkdownDomCodeBlock final : public MarkdownDomNode {
 public:
  explicit MarkdownDomCodeBlock()
      : MarkdownDomNode(MarkdownDomType::kCodeBlock) {}
  ~MarkdownDomCodeBlock() override = default;
  const std::string& GetInfo() const { return info_; }
  void SetInfo(std::string_view info) { info_ = info; }

 protected:
  std::string info_;
};
class MarkdownDomList final : public MarkdownDomNode {
 public:
  explicit MarkdownDomList(MarkdownDomType type) : MarkdownDomNode(type) {}
  ~MarkdownDomList() override = default;
  int32_t GetStart() const { return start_; }
  void SetStart(const int32_t start) { start_ = start; }
  char GetDelimiter() const { return delimiter_; }
  void SetDelimiter(char delimiter) { delimiter_ = delimiter; }
  void SetExtraLevel(int32_t extra_level) { extra_level_ = extra_level; }
  int32_t GetExtraLevel() const { return extra_level_; }

 protected:
  int32_t start_{0};
  char delimiter_{'-'};
  int32_t extra_level_{0};
};
class MarkdownDomListItem final : public MarkdownDomNode {
 public:
  MarkdownDomListItem() : MarkdownDomNode(MarkdownDomType::kListItem) {}
  ~MarkdownDomListItem() override = default;
  MarkdownTaskState GetTaskState() const { return task_state_; }
  void SetTaskState(MarkdownTaskState task_state) { task_state_ = task_state; }

 protected:
  MarkdownTaskState task_state_{MarkdownTaskState::kNone};
};
class MarkdownDomTable final : public MarkdownDomNode {
 public:
  explicit MarkdownDomTable() : MarkdownDomNode(MarkdownDomType::kTable) {}
  ~MarkdownDomTable() override = default;
  const std::vector<MarkdownTextAlign>& GetAligns() const { return aligns_; }
  void SetAligns(std::vector<MarkdownTextAlign> aligns) {
    aligns_ = std::move(aligns);
  }

 protected:
  std::vector<MarkdownTextAlign> aligns_;
};
class MarkdownDomTableCell final : public MarkdownDomNode {
 public:
  MarkdownDomTableCell() : MarkdownDomNode(MarkdownDomType::kTableCell) {}
  ~MarkdownDomTableCell() override = default;
  bool IsHeader() const { return is_header_; }
  void SetHeader(bool is_header) { is_header_ = is_header; }
  MarkdownTextAlign GetAlign() const { return align_; }
  void SetAlign(MarkdownTextAlign align) { align_ = align; }

 protected:
  bool is_header_{false};
  MarkdownTextAlign align_{MarkdownTextAlign::kUndefined};
};
class MarkdownDomLink final : public MarkdownDomNode {
 public:
  explicit MarkdownDomLink() : MarkdownDomNode(MarkdownDomType::kLink) {}
  ~MarkdownDomLink() override = default;
  const std::string& GetUrl() const { return url_; }
  void SetUrl(std::string_view url) { url_ = url; }
  const std::string& GetTitle() const { return title_; }
  void SetTitle(std::string_view title) { title_ = title; }

 protected:
  std::string url_;
  std::string title_;
};
class MarkdownDomImage final : public MarkdownDomNode {
 public:
  explicit MarkdownDomImage() : MarkdownDomNode(MarkdownDomType::kImage) {}
  ~MarkdownDomImage() override = default;
  std::string_view GetUrl() const { return url_; }
  void SetUrl(std::string_view url) { url_ = url; }
  float GetWidth() const { return width_; }
  void SetWidth(float width) { width_ = width; }
  float GetHeight() const { return height_; }
  void SetHeight(float height) { height_ = height; }
  void SetAltText(std::string_view text) { alt_text_ = text; }
  std::string_view GetAltText() const { return alt_text_; }
  void SetCaption(std::string_view caption) { caption_ = caption; }
  std::string_view GetCaption() const { return caption_; }

 protected:
  std::string url_;
  std::string alt_text_;
  std::string caption_;
  float width_{-1};
  float height_{-1};
};
class MarkdownDomRawText final : public MarkdownDomNode {
 public:
  explicit MarkdownDomRawText(MarkdownDomType type) : MarkdownDomNode(type) {}
  ~MarkdownDomRawText() override = default;
  const std::string& GetText() const { return text_; }
  void SetText(std::string_view text) { text_ = text; }

 protected:
  std::string text_;
};
class MarkdownDomFormula final : public MarkdownDomNode {
 public:
  MarkdownDomFormula() : MarkdownDomNode(MarkdownDomType::kFormula) {}
  ~MarkdownDomFormula() override = default;
  const std::string& GetText() const { return text_; }
  const std::string& GetAltText() const {
    return alt_text_.empty() ? text_ : alt_text_;
  }
  void SetText(std::string_view text, std::string_view alt_text = {}) {
    text_ = text;
    alt_text_ = alt_text;
  }

 protected:
  std::string text_;
  std::string alt_text_;
};
class MarkdownDomHtmlNode final : public MarkdownDomNode {
 public:
  MarkdownDomHtmlNode() : MarkdownDomNode(MarkdownDomType::kInlineHtml) {}
  ~MarkdownDomHtmlNode() override = default;
  const std::string& GetTag() const { return tag_; }
  void SetTag(const std::string_view tag) { tag_ = tag; }
  void AddAttribute(std::string_view name, std::string_view value) {
    attributes_.emplace_back(
        MarkdownHtmlAttribute{std::string(name), std::string(value)});
  }
  const std::vector<MarkdownHtmlAttribute>& GetAttributes() const {
    return attributes_;
  }
  void SetAttributes(std::vector<MarkdownHtmlAttribute>&& attributes) {
    attributes_ = attributes;
  }
  const std::string& GetClass() const {
    static const std::string kEmptyClass;
    for (const auto& [name, value] : attributes_) {
      if (name == "class") {
        return value;
      }
    }
    return kEmptyClass;
  }

 protected:
  std::string tag_;
  std::vector<MarkdownHtmlAttribute> attributes_;
};
class MarkdownDomPlaceHolder final : public MarkdownDomNode {
 public:
  MarkdownDomPlaceHolder() : MarkdownDomNode(MarkdownDomType::kPlaceHolder) {}
  ~MarkdownDomPlaceHolder() override = default;
  void SetData(void* data) { ud_ = data; }
  void* GetData() const { return ud_; }

 protected:
  void* ud_{nullptr};
};

// The tree owns every node it creates, including detached nodes. Links are
// non-owning, so node addresses stay stable and destruction is non-recursive.
class L_EXPORT MarkdownDomTree {
 public:
  MarkdownDomTree() { CreateNode(MarkdownDomType::kSource); }
  MarkdownDomTree(const MarkdownDomTree&) = delete;
  MarkdownDomTree& operator=(const MarkdownDomTree&) = delete;

  MarkdownDomNode* GetRoot() { return nodes_.front().get(); }
  const MarkdownDomNode* GetRoot() const { return nodes_.front().get(); }
  size_t GetNodeCount() const { return nodes_.size(); }

  template <typename T = MarkdownDomNode, typename... Args>
  T* CreateNode(Args&&... args) {
    auto node = std::make_unique<T>(std::forward<Args>(args)...);
    auto* result = node.get();
    nodes_.push_back(std::move(node));
    return result;
  }

  template <typename T = MarkdownDomNode, typename... Args>
  T* AppendChild(MarkdownDomNode* parent, Args&&... args) {
    auto* child = CreateNode<T>(std::forward<Args>(args)...);
    parent->AppendChild(child);
    return child;
  }

 private:
  std::vector<std::unique_ptr<MarkdownDomNode>> nodes_;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_PARSER_MARKDOWN_DOM_NODE_H_

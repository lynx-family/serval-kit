// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <optional>
#include <string_view>

#include "gtest/gtest.h"
#include "markdown/parser/embed/markdown_inline_node.h"
#include "markdown/parser/embed/markdown_inline_parser.h"
namespace serval::markdown::testing {
struct InlineNodeDescriptor {
  std::string content_;
  MarkdownInlineSyntax syntax_;
  std::optional<std::string> url_;
  std::optional<float> width_;
  std::optional<float> height_;
  std::optional<std::string> tag_;
  std::optional<std::string> caption_;
  std::optional<std::vector<MarkdownHtmlAttribute>> attributes_;
  std::optional<std::string> entity_;
  std::vector<InlineNodeDescriptor> children_;
};

std::string MergeContent(const std::vector<InlineNodeDescriptor>& children) {
  std::string text = "";
  for (auto& child : children) {
    text += child.content_;
  }
  return text;
}

InlineNodeDescriptor Root(std::vector<InlineNodeDescriptor> children) {
  return InlineNodeDescriptor{.content_ = MergeContent(children),
                              .syntax_ = MarkdownInlineSyntax::kNone,
                              .children_ = std::move(children)};
}

InlineNodeDescriptor RawText(std::string text) {
  return InlineNodeDescriptor{
      .content_ = text,
      .syntax_ = MarkdownInlineSyntax::kRawText,
  };
}

InlineNodeDescriptor Italic(std::string symbol,
                            std::vector<InlineNodeDescriptor> children) {
  auto text = symbol + MergeContent(children) + symbol;
  return InlineNodeDescriptor{.content_ = text,
                              .syntax_ = MarkdownInlineSyntax::kItalic,
                              .children_ = std::move(children)};
}

InlineNodeDescriptor Bold(std::string symbol,
                          std::vector<InlineNodeDescriptor> children) {
  auto text = symbol + symbol + MergeContent(children) + symbol + symbol;
  return InlineNodeDescriptor{.content_ = text,
                              .syntax_ = MarkdownInlineSyntax::kBold,
                              .children_ = std::move(children)};
}

InlineNodeDescriptor BoldItalic(std::string symbol,
                                std::vector<InlineNodeDescriptor> children) {
  auto text = symbol + symbol + symbol + MergeContent(children) + symbol +
              symbol + symbol;
  return InlineNodeDescriptor{.content_ = text,
                              .syntax_ = MarkdownInlineSyntax::kBoldItalic,
                              .children_ = std::move(children)};
}

InlineNodeDescriptor InlineCode(int32_t count, std::string content) {
  std::string text;
  for (int i = 0; i < count; i++) {
    text += '`';
  }
  text += content;
  for (int i = 0; i < count; i++) {
    text += '`';
  }
  return InlineNodeDescriptor{.content_ = text,
                              .syntax_ = MarkdownInlineSyntax::kInlineCode,
                              .children_ = {RawText(content)}};
}

InlineNodeDescriptor Image(std::string url,
                           std::vector<InlineNodeDescriptor> children) {
  auto text = "![" + MergeContent(children) + "](" + url + ")";
  return InlineNodeDescriptor{.content_ = text,
                              .syntax_ = MarkdownInlineSyntax::kImg,
                              .url_ = url,
                              .children_ = std::move(children)};
}

InlineNodeDescriptor Image(std::string url, std::string extra,
                           std::vector<InlineNodeDescriptor> children) {
  auto text = "![" + MergeContent(children) + "](" + url + extra + ")";
  return InlineNodeDescriptor{.content_ = text,
                              .syntax_ = MarkdownInlineSyntax::kImg,
                              .url_ = url,
                              .children_ = std::move(children)};
}

InlineNodeDescriptor Image(std::string url, float width, float height,
                           std::vector<InlineNodeDescriptor> children) {
  auto text = "![" + MergeContent(children) + "](" + url +
              " width=" + std::to_string(width) +
              " height=" + std::to_string(height) + ")";
  return InlineNodeDescriptor{.content_ = text,
                              .syntax_ = MarkdownInlineSyntax::kImg,
                              .url_ = url,
                              .width_ = width,
                              .height_ = height,
                              .children_ = std::move(children)};
}

InlineNodeDescriptor Image(std::string url, float width, float height,
                           std::string caption,
                           std::vector<InlineNodeDescriptor> children) {
  auto text = "![" + MergeContent(children) + "](" + url +
              " width=" + std::to_string(width) +
              " height=" + std::to_string(height) + ")";
  return InlineNodeDescriptor{.content_ = text,
                              .syntax_ = MarkdownInlineSyntax::kImg,
                              .url_ = url,
                              .width_ = width,
                              .height_ = height,
                              .caption_ = caption,
                              .children_ = std::move(children)};
}

InlineNodeDescriptor Image(std::string url, std::string extra, float width,
                           float height,
                           std::vector<InlineNodeDescriptor> children) {
  auto text = "![" + MergeContent(children) + "](" + url + extra + ")";
  return InlineNodeDescriptor{.content_ = text,
                              .syntax_ = MarkdownInlineSyntax::kImg,
                              .url_ = url,
                              .width_ = width,
                              .height_ = height,
                              .children_ = std::move(children)};
}

InlineNodeDescriptor Image(std::string url, std::string extra, float width,
                           float height, std::string caption,
                           std::vector<InlineNodeDescriptor> children) {
  auto text = "![" + MergeContent(children) + "](" + url + extra + ")";
  return InlineNodeDescriptor{.content_ = text,
                              .syntax_ = MarkdownInlineSyntax::kImg,
                              .url_ = url,
                              .width_ = width,
                              .height_ = height,
                              .caption_ = caption,
                              .children_ = std::move(children)};
}

InlineNodeDescriptor Link(std::string link,
                          std::vector<InlineNodeDescriptor> children) {
  auto text = "[" + MergeContent(children) + "](" + link + ")";
  return InlineNodeDescriptor{.content_ = text,
                              .syntax_ = MarkdownInlineSyntax::kLink,
                              .url_ = link,
                              .children_ = std::move(children)};
}

InlineNodeDescriptor Link(std::string link, std::string extra,
                          std::vector<InlineNodeDescriptor> children) {
  auto text = "![" + MergeContent(children) + "](" + link + extra + ")";
  return InlineNodeDescriptor{.content_ = text,
                              .syntax_ = MarkdownInlineSyntax::kLink,
                              .url_ = link,
                              .children_ = std::move(children)};
}

InlineNodeDescriptor DoubleSquareBracket(
    std::vector<InlineNodeDescriptor> children) {
  return InlineNodeDescriptor{
      .content_ = "[[" + MergeContent(children) + "]]",
      .syntax_ = MarkdownInlineSyntax::kDoubleSquareBrackets,
      .children_ = std::move(children)};
}

InlineNodeDescriptor DoubleBraces(std::vector<InlineNodeDescriptor> children) {
  return InlineNodeDescriptor{.content_ = "{{" + MergeContent(children) + "}}",
                              .syntax_ = MarkdownInlineSyntax::kDoubleBraces,
                              .children_ = std::move(children)};
}

InlineNodeDescriptor Escape(std::string c) {
  return InlineNodeDescriptor{.content_ = "\\" + c,
                              .syntax_ = MarkdownInlineSyntax::kEscape,
                              .children_ = {RawText(c)}};
}

InlineNodeDescriptor Delete(std::vector<InlineNodeDescriptor> children) {
  return InlineNodeDescriptor{.content_ = "~~" + MergeContent(children) + "~~",
                              .syntax_ = MarkdownInlineSyntax::kDelete,
                              .children_ = std::move(children)};
}

InlineNodeDescriptor HtmlTag(std::string tag,
                             std::vector<InlineNodeDescriptor> children,
                             bool closed = true) {
  std::string text = "<" + tag + ">" + MergeContent(children);
  if (closed)
    text += "</" + tag + ">";
  return InlineNodeDescriptor{
      .content_ = text,
      .syntax_ = MarkdownInlineSyntax::kInlineHtml,
      .tag_ = tag,
      .children_ = std::move(children),
  };
}

InlineNodeDescriptor HtmlTag(std::string tag,
                             std::vector<MarkdownHtmlAttribute> attrs,
                             std::vector<InlineNodeDescriptor> children,
                             bool closed = true) {
  std::string text = "<" + tag;
  for (auto& attr : attrs) {
    text += " " + std::string(attr.name) + "=" + '"' + std::string(attr.value) +
            '"';
  }
  text += ">" + MergeContent(children);
  if (closed)
    text += "</" + tag + ">";
  return InlineNodeDescriptor{
      .content_ = text,
      .syntax_ = MarkdownInlineSyntax::kInlineHtml,
      .tag_ = tag,
      .attributes_ = std::move(attrs),
      .children_ = std::move(children),
  };
}

InlineNodeDescriptor HtmlTagSelfClose(std::string tag) {
  std::string text = "<" + tag + " />";
  return InlineNodeDescriptor{
      .content_ = text,
      .syntax_ = MarkdownInlineSyntax::kInlineHtml,
      .tag_ = tag,
  };
}

InlineNodeDescriptor HtmlEntity(const std::string& raw_text,
                                std::string entity) {
  return InlineNodeDescriptor{
      .content_ = raw_text,
      .syntax_ = MarkdownInlineSyntax::kHtmlEntity,
      .entity_ = entity,
  };
}

void Expect(std::string_view text, const InlineNodeDescriptor& node,
            bool completion = false);
TEST(MarkdownInlineParserTest, FormulasKeepLiteralMarkupAndSource) {
  const std::string body = R"(x_1 * \frac{a}{b} + \$ + <b>&amp;</b>)";
  for (const auto& markers : std::vector<std::pair<std::string, std::string>>{
           {"$", "$"}, {"$$", "$$"}, {"\\(", "\\)"}, {"\\[", "\\]"}}) {
    const auto source = markers.first + body + markers.second;
    auto root = MarkdownInlineSyntaxParser::Parse(source);
    ASSERT_EQ(root->Children().size(), 1u) << source;
    auto* child = root->Children().front().get();
    ASSERT_EQ(child->GetSyntax(), MarkdownInlineSyntax::kFormula);
    auto* formula = static_cast<MarkdownFormulaNode*>(child);
    EXPECT_EQ(formula->GetFormula(), body);
    EXPECT_EQ(formula->GetText(), source);
    EXPECT_TRUE(formula->Children().empty());
    EXPECT_EQ(formula->IsDisplayMode(),
              markers.first == "$$" || markers.first == "\\[");
  }
}

TEST(MarkdownInlineParserTest, FormulaBoundariesPreserveCodeLinksAndCurrency) {
  Expect(R"($\frac{x_1}{y})",
         Root({RawText("$"), Escape("f"), RawText("rac{x_1}{y}")}));
  Expect(R"(\(\frac{x_1}{y})",
         Root({RawText(R"(\()"), Escape("f"), RawText("rac{x_1}{y}")}));
  Expect(R"(\$x\$)", Root({Escape("$"), RawText("x"), Escape("$")}));
  for (const auto* source : {"$x", "$$x$", R"(\(x)", R"(\[x)", "$$"})
    Expect(source, Root({RawText(source)}));
  for (const auto* text : {"$5 and $10", "$ x$", "$x $", "$$$x$$$", "$x\ny$"}) {
    auto root = MarkdownInlineSyntaxParser::Parse(text);
    for (const auto& child : root->Children()) {
      EXPECT_NE(child->GetSyntax(), MarkdownInlineSyntax::kFormula) << text;
    }
  }
  auto code = MarkdownInlineSyntaxParser::Parse(R"code(\$x\$ and `$y$`)code");
  EXPECT_EQ(code->Children().back()->GetSyntax(),
            MarkdownInlineSyntax::kInlineCode);
  auto link = MarkdownInlineSyntaxParser::Parse("[link](a$b$c) $x$");
  ASSERT_EQ(link->Children().size(), 3u);
  ASSERT_EQ(link->Children()[0]->GetSyntax(), MarkdownInlineSyntax::kLink);
  EXPECT_EQ(
      static_cast<MarkdownLinkNode*>(link->Children()[0].get())->GetLink(),
      "a$b$c");
  EXPECT_EQ(link->Children()[2]->GetSyntax(), MarkdownInlineSyntax::kFormula);
  auto partial = MarkdownInlineSyntaxParser::Parse("$x **bold**");
  EXPECT_EQ(partial->Children().back()->GetSyntax(),
            MarkdownInlineSyntax::kBold);
}

TEST(MarkdownInlineParserTest, UnclosedFormulasUseMarkdown) {
  for (const auto* marker : {"$", "$$", R"(\()", R"(\[)"}) {
    const std::string prefix = std::string(marker) + "x ";
    Expect(prefix + R"(**bold** _italic_ [link](url) `code` \*)",
           Root({RawText(prefix), Bold("*", {RawText("bold")}), RawText(" "),
                 Italic("_", {RawText("italic")}), RawText(" "),
                 Link("url", {RawText("link")}), RawText(" "),
                 InlineCode(1, "code"), RawText(" "), Escape("*")}));
  }
}

TEST(MarkdownInlineParserTest, FormulaAfterConsumedLinkDestination) {
  for (const auto* source :
       {"{{[label](url}} $x$", "[[label](url]] $x$",
        "<span>[label](url</span> $x$", "[outer [inner](a$b$c)](d$e$f) $x$",
        "[first](url) (plain) [second](a$b$c) $x$"}) {
    SCOPED_TRACE(source);
    auto root = MarkdownInlineSyntaxParser::Parse(source);
    ASSERT_FALSE(root->Children().empty());
    auto* last = root->Children().back().get();
    ASSERT_EQ(last->GetSyntax(), MarkdownInlineSyntax::kFormula);
    EXPECT_EQ(static_cast<MarkdownFormulaNode*>(last)->GetFormula(), "x");
  }
}

TEST(MarkdownInlineParserTest, RepeatedFormulas) {
  constexpr size_t kCount = 16000;
  std::string source;
  for (size_t i = 0; i < kCount; ++i)
    source += "$x$ ";
  auto root = MarkdownInlineSyntaxParser::Parse(source);
  ASSERT_EQ(root->Children().size(), 2 * kCount);
  for (size_t i = 0; i < kCount; ++i) {
    auto* node = root->Children()[2 * i].get();
    ASSERT_EQ(node->GetSyntax(), MarkdownInlineSyntax::kFormula);
    EXPECT_EQ(static_cast<MarkdownFormulaNode*>(node)->GetFormula(), "x");
  }
}

TEST(MarkdownInlineParserTest, CompleteOpenHtmlInsideOut) {
  Expect("", Root({}), true);
  Expect("<tag>", Root({HtmlTag("tag", {}, false)}), true);
  Expect(R"(prefix <span class="red">**1234**)",
         Root({RawText("prefix "),
               HtmlTag("span", {{"class", "red"}},
                       {Bold("*", {RawText("1234")})}, false)}),
         true);
  Expect("<tag>1234</other>",
         Root({HtmlTag("tag", {RawText("1234</other>")}, false)}), true);
  Expect(
      "<tag><tag>1234",
      Root({HtmlTag("tag", {HtmlTag("tag", {RawText("1234")}, false)}, false)}),
      true);
  Expect("<outer><inner>1234</inner>tail ",
         Root({HtmlTag("outer",
                       {HtmlTag("inner", {RawText("1234")}), RawText("tail ")},
                       false)}),
         true);
  Expect("<tag>1234</tag><tag>5678",
         Root({HtmlTag("tag", {RawText("1234")}),
               HtmlTag("tag", {RawText("5678")}, false)}),
         true);
  Expect("<tag>1234<br />5678",
         Root({HtmlTag(
             "tag", {RawText("1234"), HtmlTagSelfClose("br"), RawText("5678")},
             false)}),
         true);
  const std::string_view source = R"(<span class="red"><b>value)";
  auto original = MarkdownInlineSyntaxParser::Parse(source);
  ASSERT_EQ(original->Children().size(), 1u);
  EXPECT_EQ(original->Children()[0]->GetSyntax(),
            MarkdownInlineSyntax::kRawText);
  auto root = MarkdownInlineSyntaxParser::Parse(source, true);
  ASSERT_EQ(root->Children().size(), 1u);
  auto* span = root->Children()[0].get();
  ASSERT_EQ(span->GetSyntax(), MarkdownInlineSyntax::kInlineHtml);
  EXPECT_EQ(span->GetText(), source);
  ASSERT_EQ(span->Children().size(), 1u);
  EXPECT_EQ(span->Children()[0]->GetSyntax(),
            MarkdownInlineSyntax::kInlineHtml);
  EXPECT_EQ(span->Children()[0]->GetText(), "<b>value");
  auto incomplete = MarkdownInlineSyntaxParser::Parse("<span", true);
  EXPECT_EQ(incomplete->Children().front()->GetSyntax(),
            MarkdownInlineSyntax::kRawText);
}

TEST(MarkdownInlineParserTest, Stars) {
  Expect("*italic*normal text",
         Root({Italic("*", {RawText("italic")}), RawText("normal text")}));
  Expect("normal text*italic*",
         Root({RawText("normal text"), Italic("*", {RawText("italic")})}));
  Expect("***bold italic***",
         Root({BoldItalic("*", {RawText("bold italic")})}));
  Expect("normal text*italic*normal text", Root({
                                               RawText("normal text"),
                                               Italic("*",
                                                      {
                                                          RawText("italic"),
                                                      }),
                                               RawText("normal text"),
                                           }));
  Expect("normal text**bold**normal text", Root({
                                               RawText("normal text"),
                                               Bold("*", {RawText("bold")}),
                                               RawText("normal text"),
                                           }));
  Expect("normal text**italic*normal text",
         Root({RawText("normal text*"), Italic("*", {RawText("italic")}),
               RawText("normal text")}));
  Expect("normal text*italic**normal text",
         Root({RawText("normal text"), Italic("*", {RawText("italic")}),
               RawText("*normal text")}));
  Expect(
      "normal text***bold italic*bold**normal text",
      Root({RawText("normal text"),
            Bold("*", {Italic("*", {RawText("bold italic")}), RawText("bold")}),
            RawText("normal text")}));
}

TEST(MarkdownInlineParserTest, Underlines) {
  Expect("___bold italic___",
         Root({BoldItalic("_", {RawText("bold italic")})}));
  Expect("__bold__", Root({Bold("_", {RawText("bold")})}));
  Expect("_italic_", Root({Italic("_", {RawText("italic")})}));
}

TEST(MarkdownInlineParserTest, InlineCode) {
  Expect("`code`", Root({InlineCode(1, "code")}));
  Expect("``code`", Root({RawText("``code`")}));
  Expect("``code``", Root({InlineCode(2, "code")}));
  Expect("``code```", Root({RawText("``code```")}));
  Expect("```code```", Root({InlineCode(3, "code")}));
  Expect("```co`de``block````123```",
         Root({InlineCode(3, "co`de``block````123")}));
}

TEST(MarkdownInlineParserTest, SplitsLiteralTextAtLineBreaks) {
  const InlineNodeDescriptor br{.content_ = "\n",
                                .syntax_ = MarkdownInlineSyntax::kBreakLine};
  Expect(
      "甲\n**乙\n丙**",
      Root({RawText("甲"), br, Bold("*", {RawText("乙"), br, RawText("丙")})}));
  const InlineNodeDescriptor code{
      .content_ = "`\n**甲**\n\n&amp;\n`",
      .syntax_ = MarkdownInlineSyntax::kInlineCode,
      .children_ = {br, RawText("**甲**"), br, br, RawText("&amp;"), br}};
  Expect(code.content_, Root({code}));
  Expect("<span title='甲\n乙'>丙",
         Root({RawText("<span title='甲"), br, RawText("乙'>丙")}));
  auto escaped = Escape("\n");
  escaped.children_ = {br};
  Expect("甲\\\n乙", Root({RawText("甲"), escaped, RawText("乙")}));
}

TEST(MarkdownInlineParserTest, Image) {
  Expect("test![test](url)",
         Root({RawText("test"), Image("url", {RawText("test")})}));
  Expect("![***1234**56*78](url)",
         Root({Image(
             "url", {Italic("*", {Bold("*", {RawText("1234")}), RawText("56")}),
                     RawText("78")})}));
  Expect(
      "![***1234**56*78](url 1234567)",
      Root({Image("url", " 1234567",
                  {Italic("*", {Bold("*", {RawText("1234")}), RawText("56")}),
                   RawText("78")})}));
  Expect(
      "![***1234**56*78](url width=30 height=40)",
      Root({Image("url", " width=30 height=40", 30, 40,
                  {Italic("*", {Bold("*", {RawText("1234")}), RawText("56")}),
                   RawText("78")})}));
  Expect("![](url)", Root({Image("url", "", -1, -1, "", {})}));
  Expect("![](url 'caption')",
         Root({Image("url", " 'caption'", -1, -1, "caption", {})}));
  Expect("![](url 'caption with space')",
         Root({Image("url", " 'caption with space'", -1, -1,
                     "caption with space", {})}));
  Expect("![](url 'caption with space and quote\"')",
         Root({Image("url", " 'caption with space and quote\"'", -1, -1,
                     "caption with space and quote\"", {})}));
  Expect("![](url \"caption with space and quote\\\"\")",
         Root({Image("url", " \"caption with space and quote\\\"\"", -1, -1,
                     "caption with space and quote\\\"", {})}));
  Expect("![](url width=100 'caption')",
         Root({Image("url", " width=100 'caption'", 100, -1, "caption", {})}));
  Expect("![](url width=100 height=100 'caption')",
         Root({Image("url", " width=100 height=100 'caption'", 100, 100,
                     "caption", {})}));
  Expect("![](url width=100 'caption' height=100)",
         Root({Image("url", " width=100 'caption' height=100", 100, 100,
                     "caption", {})}));
}

TEST(MarkdownInlineParserTest, Link) {
  Expect("[link](https://test.cc?aaa=b&ccc=d)",
         Root({Link("https://test.cc?aaa=b&ccc=d", {RawText("link")})}));
  Expect("[**link**](link)",
         Root({Link("link", {Bold("*", {RawText("link")})})}));
  Expect("[![](image)](link)", Root({Link("link", {Image("image", {})})}));
}

TEST(MarkdownInlineParserTest, DoubleSquareBracket) {
  Expect("[12345]", Root({RawText("[12345]")}));
  Expect("[[12345]]", Root({DoubleSquareBracket({RawText("12345")})}));
  Expect("[[[12345]]]",
         Root({RawText("["), DoubleSquareBracket({RawText("12345")}),
               RawText("]")}));
  Expect("*[[12345*]]",
         Root({RawText("*"), DoubleSquareBracket({RawText("12345*")})}));
  Expect("[[*12*345]]", Root({DoubleSquareBracket(
                            {Italic("*", {RawText("12")}), RawText("345")})}));
}

TEST(MarkdownInlineParserTest, DoubleSquareBraces) {
  Expect("{12345}", Root({RawText("{12345}")}));
  Expect("{{12345}}", Root({DoubleBraces({RawText("12345")})}));
}

TEST(MarkdownInlineParserTest, Delete) {
  Expect("~~12345~~", Root({Delete({RawText("12345")})}));
}

TEST(MarkdownInlineParserTest, Escape) {
  Expect("**123\\**",
         Root({RawText("*"), Italic("*", {RawText("123"), Escape("*")})}));
  Expect("**123\\\\**", Root({Bold("*", {RawText("123"), Escape("\\")})}));
}

TEST(MarkdownInlineParserTest, InlineHtml) {
  Expect("<tag>1234</tag>", Root({HtmlTag("tag", {RawText("1234")})}));
  Expect("<tag>**1234**</tag>",
         Root({HtmlTag("tag", {Bold("*", {RawText("1234")})})}));
  Expect("1234<br />5678",
         Root({RawText("1234"), HtmlTagSelfClose("br"), RawText("5678")}));
  Expect(R"(<span class="cls">1234</span>)",
         Root({HtmlTag("span", {{"class", "cls"}}, {RawText("1234")})}));
  Expect(R"(<span class="red">123<span class="bold">456</span>789</span>)",
         Root({HtmlTag("span", {{"class", "red"}},
                       {RawText("123"),
                        HtmlTag("span", {{"class", "bold"}}, {RawText("456")}),
                        RawText("789")})}));
}

TEST(MarkdownInlineParserTest, HtmlEntity) {
  Expect("&lt;", Root({HtmlEntity("&lt;", "<")}));
  Expect("&gt;", Root({HtmlEntity("&gt;", ">")}));
  Expect("&none;", Root({RawText("&none;")}));
  Expect("1234&lt;5678",
         Root({RawText("1234"), HtmlEntity("&lt;", "<"), RawText("5678")}));
  Expect("&#64;", Root({HtmlEntity("&#64;", "\u0040")}));
  Expect("&#65535;", Root({HtmlEntity("&#65535;", "\uffff")}));
  Expect("&#x10ffff;", Root({HtmlEntity("&#x10ffff;", "\U0010ffff")}));
  Expect("&#x110000;", Root({RawText("&#x110000;")}));
  Expect("&#64a;", Root({RawText("&#64a;")}));
}

void ExpectNode(MarkdownInlineNode* node, const InlineNodeDescriptor& desc) {
  EXPECT_EQ(node->GetText(), desc.content_);
  EXPECT_EQ(node->GetSyntax(), desc.syntax_);
  if (node->GetSyntax() == MarkdownInlineSyntax::kImg) {
    auto* img = reinterpret_cast<MarkdownImageNode*>(node);
    if (desc.url_.has_value()) {
      EXPECT_EQ(img->GetUrl(), desc.url_.value());
    }
    if (desc.width_.has_value()) {
      EXPECT_EQ(img->GetWidth(), desc.width_.value());
    }
    if (desc.height_.has_value()) {
      EXPECT_EQ(img->GetHeight(), desc.height_.value());
    }
    if (desc.caption_.has_value()) {
      EXPECT_EQ(img->GetCaption(), desc.caption_.value());
    }
  } else if (node->GetSyntax() == MarkdownInlineSyntax::kLink) {
    auto* link = reinterpret_cast<MarkdownLinkNode*>(node);
    if (desc.url_.has_value()) {
      EXPECT_EQ(link->GetLink(), desc.url_);
    }
  } else if (node->GetSyntax() == MarkdownInlineSyntax::kInlineHtml) {
    auto* tag = reinterpret_cast<MarkdownInlineHtmlTag*>(node);
    if (desc.tag_.has_value()) {
      EXPECT_EQ(tag->GetTag(), desc.tag_.value());
    }
    if (desc.attributes_.has_value()) {
      auto& attrs = desc.attributes_.value();
      EXPECT_EQ(attrs.size(), tag->GetAttributes().size());
      for (uint32_t i = 0; i < attrs.size(); i++) {
        EXPECT_EQ(attrs[i].name, tag->GetAttributes()[i].name);
        EXPECT_EQ(attrs[i].value, tag->GetAttributes()[i].value);
      }
    }
  } else if (node->GetSyntax() == MarkdownInlineSyntax::kHtmlEntity) {
    const auto* entity = reinterpret_cast<MarkdownHtmlEntityNode*>(node);
    if (desc.entity_.has_value()) {
      EXPECT_EQ(entity->GetEntity(), desc.entity_.value());
    }
  }
  ASSERT_EQ(node->Children().size(), desc.children_.size());
  for (size_t i = 0; i < desc.children_.size(); ++i) {
    ExpectNode(node->Children()[i].get(), desc.children_[i]);
  }
}

void Expect(std::string_view text, const InlineNodeDescriptor& node,
            bool completion) {
  auto result = MarkdownInlineSyntaxParser::Parse(text, completion);
  ExpectNode(result.get(), node);
}
}  // namespace serval::markdown::testing

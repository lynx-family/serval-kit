// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "gtest/gtest.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../mock_platform/markdown_tests_platform.h"
#include "../mock_platform/mock_markdown_canvas.h"
#include "../mock_platform/mock_markdown_resource_loader.h"
#include "markdown/draw/markdown_drawer.h"
#include "markdown/element/markdown_paragraph.h"
#include "markdown/layout/markdown_layout.h"
#include "markdown/layout/markdown_selection.h"
#include "markdown/parser/impl/markdown_parser_impl.h"
#include "markdown/style/markdown_style_reader.h"
#include "markdown/utils/markdown_screen_metrics.h"
#include "markdown/utils/markdown_string_utils.h"
#include "markdown/view/markdown_view_measurer.h"
#include "testing/markdown/frame_driven_tests/markdown_case_builder.h"

namespace serval::markdown {

TEST(MarkdownViewMeasurerTest, HtmlCompletionCanBeToggledOnExistingContent) {
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext());
  measurer.SetContent("word <span>tail");
  for (bool enabled : {false, true, false}) {
    measurer.SetEnableSyntaxCompletion(enabled);
    measurer.Measure({});
    EXPECT_EQ(measurer.GetDocument()->GetContentByCharPos(0, 100),
              enabled ? "word tail\n" : "word <span>tail\n");
  }
}

TEST(MarkdownViewMeasurerTest, DashedDecorationScalesWithDensity) {
  const float original = MarkdownScreenMetrics::GetDensity();
  for (float density : {1.f, 3.3125f}) {
    MarkdownScreenMetrics::SetDensity(density);
    auto context = testing::CreateTestMarkdownSharedContext();
    testing::MockMarkdownResourceLoader loader;
    MarkdownViewMeasurer measurer(context, &loader);
    auto config = MarkdownStyleReader::ReadStyle({}, &loader, context.get());
    config.link_.decoration_.text_decoration_style_ =
        MarkdownTextDecorationStyle::kDashed;
    config.link_.decoration_.text_decoration_line_ =
        MarkdownTextDecorationLine::kUnderline;
    measurer.SetStyle(config);
    measurer.SetContent("[dashed underline](url)");
    measurer.Measure({});
    testing::MockMarkdownCanvas canvas(&loader);
    MarkdownDrawer drawer(&canvas, context.get());
    canvas.StartPaint();
    drawer.DrawPage(*measurer.GetDocument()->GetPage());
    canvas.EndPaint();
    int count = 0;
    float painted_end = 0;
    for (const auto& op : canvas.GetJson()[0].GetArray()) {
      if (std::string_view(op["op"].GetString()) != "line")
        continue;
      float start = op["p1"]["x"].GetFloat();
      float end = op["p2"]["x"].GetFloat();
      float cap = op["painter"]["stroke_width"].GetFloat() / 2;
      EXPECT_NEAR(end - start, 2.5f * density, 0.001f);
      if (count > 0)
        EXPECT_GT(start - cap, painted_end);
      painted_end = end + cap;
      ++count;
    }
    EXPECT_GT(count, 1);
  }
  MarkdownScreenMetrics::SetDensity(original);
}

TEST(MarkdownViewMeasurerTest, LoadsShapeRunsAfterParseWithLayoutWidth) {
  class Loader : public testing::MockMarkdownResourceLoader {
   public:
    std::shared_ptr<MarkdownDrawable> LoadImage(const char* src, float width,
                                                float height, float max_width,
                                                float max_height,
                                                float radius) override {
      calls.emplace_back(src);
      EXPECT_FLOAT_EQ(max_width, 300);
      return MockMarkdownResourceLoader::LoadImage(
          src, width, height, max_width, max_height, radius);
    }
    std::shared_ptr<MarkdownDrawable> LoadInlineView(const char* id,
                                                     float width,
                                                     float height) override {
      calls.emplace_back(id);
      EXPECT_FLOAT_EQ(width, 300);
      return std::make_shared<testing::MockImage>(id, 15, 40, width, height, 0);
    }
    std::shared_ptr<MarkdownDrawable> LoadFormula(const char* text, float size,
                                                  uint32_t color, float width,
                                                  bool display) override {
      calls.emplace_back(text);
      EXPECT_FLOAT_EQ(width, std::string_view(text) == "inside" ? 296 : 300);
      return std::make_shared<testing::MockImage>(text, 60, 70, width, -1, 0);
    }
    std::vector<std::string> calls;
  } loader;
  auto context = testing::CreateTestMarkdownSharedContext();
  MarkdownDocument document(context, &loader);
  auto style = MarkdownStyleReader::ReadStyle({}, &loader, context.get());
  style.ref_.block_.margin_left_ = 2;
  style.ref_.block_.margin_right_ = 2;
  style.image_.image_.alt_image_ = "backup";
  style.table_.border_.border_width_ = 0;
  style.truncation_.truncation_.truncation_type_ =
      MarkdownTruncationType::kView;
  style.truncation_.truncation_.content_ = "more";
  document.SetStyle(style);
  document.SetMaxSize(500, 500);
  document.SetMarkdownContent("![](discarded)");
  MarkdownParserImpl::ParseMarkdown("", &document);
  document.SetMarkdownContent(
      "[[![](discarded-reference)]]\n\n![alt](invalid)![](inlineview://"
      "inline)[[ref $inside$]]$x$\n\n![](blockview://block)\n\n| cell |\n| --- "
      "|\n| "
      "![](table-image) |");
  MarkdownParserImpl::ParseMarkdown("", &document);
  ASSERT_TRUE(loader.calls.empty());
  ASSERT_EQ(document.GetParagraphs().size(), 3u);
  EXPECT_EQ(document.GetParagraphs()[0]->GetCharCount(), 3u);
  EXPECT_EQ(document.GetParagraphs()[1]->GetCharStart(), 3u);

  MarkdownLayout layout(&document);
  layout.Layout(300, 0, -1);
  EXPECT_TRUE(loader.calls.empty());

  layout.Layout(300, 500, 1);
  EXPECT_EQ(loader.calls,
            (std::vector<std::string>{"invalid", "backup", "inline", "inside",
                                      "x", "more"}));
  ASSERT_EQ(document.GetInlineViews().size(), 1u);
  loader.calls.clear();

  layout.Layout(300, 500, 2);
  EXPECT_EQ(loader.calls, (std::vector<std::string>{"block"}));
  ASSERT_EQ(document.GetImages().size(), 1u);
  EXPECT_EQ(document.GetImages()[0].url_, "invalid");
  EXPECT_EQ(document.GetImages()[0].char_index_, 0);
  ASSERT_EQ(document.GetInlineViews().size(), 2u);
  EXPECT_EQ(document.GetInlineViews()[0].char_index_, 1);
  EXPECT_EQ(document.GetInlineViews()[1].char_index_, 3);
  EXPECT_EQ(document.GetContentByCharPos(2, 3), "$x$\n");
  EXPECT_GE(document.GetPage()->GetRegion(0)->rect_.GetHeight(), 70);
  EXPECT_FLOAT_EQ(document.GetPage()->GetRegion(1)->rect_.GetWidth(), 300);

  loader.calls.clear();
  layout.Layout(300, 500, -1);
  EXPECT_EQ(loader.calls, (std::vector<std::string>{"table-image"}));
  ASSERT_EQ(document.GetImages().size(), 2u);
  EXPECT_EQ(document.GetImages()[1].url_, "table-image");
}

TEST(MarkdownViewMeasurerTest,
     ParsesImageAltStyleBeforeLoadingItsNestedFormula) {
  class Loader : public testing::MockMarkdownResourceLoader {
   public:
    std::shared_ptr<MarkdownDrawable> LoadFormula(const char* text, float size,
                                                  uint32_t color, float width,
                                                  bool display) override {
      formulas.emplace_back(text);
      EXPECT_FLOAT_EQ(width, 120);
      return nullptr;
    }
    std::vector<std::string> formulas;
  } parse_loader, layout_loader;
  auto context = testing::CreateTestMarkdownSharedContext();
  MarkdownDocument document(context, &parse_loader);
  auto style = MarkdownStyleReader::ReadStyle({}, &parse_loader, context.get());
  style.bold_.base_.font_ = "alt-bold";
  style.inline_code_.block_.padding_left_ = 2;
  style.image_.size_.width_ = 200;
  document.SetStyle(style);
  const std::string content =
      "A![**alt** [link](hidden) `code` ![child](inner) $fallback$](invalid)B"
      "\n\n![$unused$](ok)";
  document.SetMarkdownContent(content);
  MarkdownParserImpl::ParseMarkdown("", &document);
  EXPECT_EQ(parse_loader.font_cache_.count("alt-bold"), 1u);
  EXPECT_TRUE(parse_loader.formulas.empty());
  EXPECT_TRUE(document.GetLinks().empty());
  ASSERT_EQ(document.GetParagraphs().size(), 2u);
  EXPECT_EQ(document.GetParagraphs().front()->GetCharCount(), 3u);
  EXPECT_EQ(document.CharOffsetToMarkdownOffset(2), content.find('B'));

  document.SetResourceLoader(&layout_loader);
  MarkdownLayout layout(&document);
  layout.Layout(120, 2000, -1);
  EXPECT_EQ(layout_loader.formulas, (std::vector<std::string>{"fallback"}));
  EXPECT_TRUE(parse_loader.formulas.empty());
  EXPECT_TRUE(document.GetPage()->GetBorderAttachments().empty());
  ASSERT_EQ(document.GetImages().size(), 1u);
  EXPECT_EQ(document.GetImages().front().url_, "ok");
}

TEST(MarkdownViewMeasurerTest,
     ReferenceResourcesKeepAltTextInTheirOwnParagraph) {
  testing::MockMarkdownResourceLoader loader;
  auto context = testing::CreateTestMarkdownSharedContext();
  MarkdownDocument document(context, &loader);
  document.SetStyle(MarkdownStyleReader::ReadStyle({}, &loader, context.get()));
  document.SetMarkdownContent(
      "A[[$x$]]B\n\n| one | two |\n| --- | --- |\n"
      "| P[[ref [[![inner](first)]] ![outer](second)]]Q | ![outside](other) |");
  MarkdownParserImpl::ParseMarkdown("", &document);
  EXPECT_TRUE(document.GetImages().empty());

  MarkdownLayout layout(&document);
  layout.Layout(400, 500, 1);
  EXPECT_EQ(document.GetContentByCharPos(0, 1), "A");
  EXPECT_EQ(document.GetContentByCharPos(0, 2), "AB\n");
  EXPECT_TRUE(document.GetImages().empty());

  for (int pass = 0; pass < 2; ++pass) {
    layout.Layout(400, 500, -1);
    EXPECT_EQ(document.GetLineTexts(),
              (std::vector<std::string>{"AB", "one two", "PQ outside"}));
    ASSERT_EQ(document.GetImages().size(), 3u);
    EXPECT_EQ(document.GetImages()[0].url_, "first");
    EXPECT_EQ(document.GetImages()[1].url_, "second");
    EXPECT_EQ(document.GetImages()[2].url_, "other");
  }
}

TEST(MarkdownViewMeasurerTest, CopiesAltTextFromLaidOutElementsAfterReparse) {
  auto context = testing::CreateTestMarkdownSharedContext();
  testing::MockMarkdownResourceLoader loader;
  MarkdownDocument document(context, &loader);
  document.SetStyle(MarkdownStyleReader::ReadStyle({}, &loader, context.get()));
  document.SetMarkdownContent(
      "![first](a)\n\n| A | B |\n| --- | --- |\n"
      "| ![left](b) | ![right](c) |\n\n$x$");
  MarkdownParserImpl::ParseMarkdown("", &document);
  MarkdownLayout layout(&document);
  layout.Layout(400, 1000, -1);

  document.SetMarkdownContent("![next](d)");
  MarkdownParserImpl::ParseMarkdown("", &document);
  EXPECT_EQ(document.GetContentByCharPos(0, 6),
            "first\nA B\nleft right\n$x$\n");
  EXPECT_EQ(document.GetLineTexts(),
            (std::vector<std::string>{"first", "A B", "left right", "$x$"}));

  layout.Layout(400, 1000, -1);
  EXPECT_EQ(document.GetContentByCharPos(0, 1), "next\n");
}

TEST(MarkdownViewMeasurerTest, PendingAndReadyFormulaSourceMapping) {
  class Loader : public testing::MockMarkdownResourceLoader {
   public:
    std::shared_ptr<MarkdownDrawable> LoadFormula(const char* formula,
                                                  float font_size,
                                                  uint32_t color, float width,
                                                  bool display) override {
      EXPECT_STREQ(formula, "\nx_1\n");
      EXPECT_TRUE(display);
      EXPECT_GT(font_size, 0);
      EXPECT_GT(width, 0);
      return ready ? std::make_shared<testing::MockImage>("math", 40, 20, width,
                                                          -1, 0)
                   : nullptr;
    }
    bool ready{false};
  } loader;
  testing::MockMarkdownResourceLoader default_loader;
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext(),
                                &loader);
  measurer.SetContent("> $$\n> x_1\n> $$Z");
  measurer.Measure({});
  EXPECT_EQ(measurer.GetDocument()->GetContentByCharPos(0, 100),
            "$$\nx_1\n$$Z\n");
  loader.ready = true;
  measurer.NeedsMeasure();
  measurer.Measure({});
  auto document = measurer.GetDocument();
  EXPECT_EQ(document->GetContentByCharPos(0, 1), "$$\nx_1\n$$");
  EXPECT_EQ(document->CharOffsetToMarkdownOffset(0), 2);
  EXPECT_EQ(document->CharOffsetToMarkdownOffset(1), 15);

  measurer.SetResourceLoader(&default_loader);
  measurer.Measure({});
  EXPECT_EQ(measurer.GetDocument()->GetContentByCharPos(0, 1), "$$\nx_1\n$$");
  EXPECT_EQ(measurer.GetDocument()->CharOffsetToMarkdownOffset(1), 15);
  EXPECT_EQ(measurer.GetDocument()->GetContentByCharPos(0, 100),
            "$$\nx_1\n$$Z\n");
}

TEST(MarkdownViewMeasurerTest, FormulaStreamingAndInheritedStyle) {
  class Loader : public testing::MockMarkdownResourceLoader {
   public:
    std::shared_ptr<MarkdownDrawable> LoadFormula(const char* formula,
                                                  float size,
                                                  uint32_t foreground,
                                                  float width,
                                                  bool display) override {
      formulas.emplace_back(formula);
      font_size = size;
      color = foreground;
      return std::make_shared<testing::MockImage>(formula, 40, 60, width, -1,
                                                  0);
    }
    std::vector<std::string> formulas;
    float font_size{};
    uint32_t color{};
  } loader;
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext(),
                                &loader);
  std::string content = "$$\n\\frac{x_1}{y} *2*";
  measurer.SetContent(content);
  measurer.Measure({});
  EXPECT_TRUE(loader.formulas.empty());
  EXPECT_EQ(measurer.GetDocument()->GetContentByCharPos(0, 1000),
            "$$\nfrac{x_1}{y} 2\n");
  measurer.SetContent(content + "\n$$");
  measurer.Measure({});
  ASSERT_EQ(loader.formulas.size(), 1u);
  const auto& style = measurer.GetDocument()->GetStyle().normal_text_.base_;
  EXPECT_FLOAT_EQ(loader.font_size, style.font_size_);
  EXPECT_EQ(loader.color, style.color_);

  const std::string inline_formula = R"($\frac{x_1}{y*2}$)";
  measurer.SetContent("中" + inline_formula + "文");
  measurer.Measure({});
  auto document = measurer.GetDocument();
  EXPECT_EQ(document->GetContentByCharPos(1, 2), inline_formula);
  EXPECT_EQ(document->CharOffsetToMarkdownOffset(1), 1);
  EXPECT_EQ(document->CharOffsetToMarkdownOffset(2), 18);
  EXPECT_EQ(document->MarkdownOffsetToCharOffset(18), 2);
  EXPECT_GE(document->GetPage()->GetLayoutHeight(), 60);

  loader.formulas.clear();
  measurer.SetContent("`$x$`\n\n```\n$$y$$\n```");
  measurer.Measure({});
  EXPECT_TRUE(loader.formulas.empty());
}

TEST(MarkdownViewMeasurerTest, FormulaWithoutProviderPreservesSource) {
  testing::MockMarkdownResourceLoader loader;
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext(),
                                &loader);
  for (const auto* source : {R"(a$\frac{x_1}{y*2}$b)", R"(a\(x_1\)b)",
                             "$$\nx_1 + y*2\n$$", "\\[\nx_1\n\\]"}) {
    measurer.SetContent(source);
    measurer.Measure({});
    EXPECT_EQ(measurer.GetDocument()->GetContentByCharPos(0, 1000),
              std::string(source) + "\n");
  }
}

TEST(MarkdownViewMeasurerTest, MeasurePlainTextBasic) {
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext());
  measurer.SetSourceType(SourceType::kPlainText);
  measurer.SetContent("hello\n");
  MeasureSpec spec;
  spec.width_ = 200;
  spec.width_mode_ = TEXTRA_LAYOUT_MODE_DEFINITE;
  spec.height_ = MeasureSpec::LAYOUT_MAX_SIZE;
  spec.height_mode_ = TEXTRA_LAYOUT_MODE_INDEFINITE;
  auto size = measurer.Measure(spec);
  EXPECT_GT(size.width_, 0);
  EXPECT_GT(size.height_, 0);
  EXPECT_LE(size.width_, 200);
}

TEST(MarkdownViewMeasurerTest, PaintRangeAcrossPlainTextParagraphs) {
  auto context = testing::CreateTestMarkdownSharedContext();
  testing::MockMarkdownResourceLoader loader;
  MarkdownViewMeasurer measurer(context, &loader);
  measurer.SetSourceType(SourceType::kPlainText);
  measurer.SetContent("abc\ndef\nghi");
  measurer.Measure({});
  auto document = measurer.GetDocument();
  auto style = document->GetStyle().normal_text_.base_;
  style.color_ = 0xff112233;
  document->ApplyStyleInRange(style, {0, 11});

  testing::MockMarkdownCanvas canvas(&loader);
  MarkdownDrawer drawer(&canvas, context.get());
  canvas.StartPaint();
  drawer.DrawPage(*document->GetPage());
  canvas.EndPaint();
  ASSERT_EQ(canvas.GetJson().Size(), 1u);
  std::string painted;
  for (const auto& op : canvas.GetJson()[0].GetArray()) {
    if (std::string_view(op["op"].GetString()) != "glyphs")
      continue;
    EXPECT_EQ(op["painter"]["fill_color"].GetUint(), 0xff112233u)
        << op["text"].GetString();
    painted += op["text"].GetString();
  }
  EXPECT_EQ(painted, "abcdefghi");
}

TEST(MarkdownViewMeasurerTest, Utf16ContentPreservesFollowingParagraph) {
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext());
  std::u16string content = u"ok **test** ";
  content += {0, 0xd800, u'X', 0xdc00};
  content += u" \U0001f600\n\ntail";
  measurer.SetContent(U16StringToU8(content));
  measurer.Measure({});
  EXPECT_EQ(measurer.GetDocument()->GetLineTexts(),
            (std::vector<std::string>{"ok test   X  \U0001f600", "tail"}));
}

TEST(MarkdownViewMeasurerTest, Utf16SyntaxRangeRoundTripsThroughContentRange) {
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext());
  const std::u16string text = u"\U0001f600\n\n```\ncode\U0001f600\n```\n\ntail";
  measurer.SetUtf16Content(text);
  measurer.Measure({});
  auto document = measurer.GetDocument();
  auto ranges = document->GetSyntaxSourceRanges("codeBlock");
  ASSERT_EQ(ranges.size(), 1u);
  const auto range = ranges.front();
  EXPECT_EQ(text.substr(range.start_, range.end_ - range.start_),
            u"```\ncode\U0001f600\n```");
  measurer.SetContentRange(range);
  measurer.Measure({});
  EXPECT_EQ(measurer.GetDocument()->GetLineTexts(),
            (std::vector<std::string>{"code\U0001f600"}));

  measurer.SetContentRange({0, 100});
  measurer.SetContent("abc\n\n```\ncode\n```");
  measurer.Measure({});
  EXPECT_EQ(document->GetSyntaxSourceRanges("codeBlock").front().start_, 4);
  const auto updated =
      measurer.GetDocument()->GetSyntaxSourceRanges("codeBlock");
  ASSERT_EQ(updated.size(), 1u);
  EXPECT_EQ(updated.front().start_, 5);
}

TEST(MarkdownViewMeasurerTest, ConvertsParserProvidedQuoteOffsetsToUtf16) {
  auto context = testing::CreateTestMarkdownSharedContext();
  const std::u16string text = u"😀\n\n> quote😀\n\nafter";
  Utf16SourceOffsets offsets;
  const auto content = U16StringToU8(text, &offsets);
  MarkdownDocument document(context);
  document.SetMarkdownContent(content, offsets);
  auto quote = std::make_shared<MarkdownParagraphElement>();
  quote->SetMarkdownSourceType(MarkdownSyntaxType::kQuote);
  quote->SetMarkdownSourceRange({3, 11});
  document.AddParagraph(quote);
  auto ranges = document.GetSyntaxSourceRanges("quote");
  ASSERT_EQ(ranges.size(), 1u);
  EXPECT_EQ(ranges[0].start_, 4);
  EXPECT_EQ(ranges[0].end_, 13);
  EXPECT_EQ(text.substr(ranges[0].start_, ranges[0].end_ - ranges[0].start_),
            u"> quote😀");

  MarkdownViewMeasurer measurer(context);
  measurer.SetUtf16Content(text);
  measurer.SetContentRange(ranges[0]);
  measurer.Measure({});
  const auto range = measurer.GetDocument()->GetMarkdownContentRange();
  EXPECT_EQ(range.start_, 3);
  EXPECT_EQ(range.end_, 11);
}

TEST(MarkdownViewMeasurerTest, RepeatedAttachmentReadsOnlyMapSourceRanges) {
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext());
  measurer.SetUtf16Content(u"😀abc😀");
  measurer.Measure({});
  const auto document = measurer.GetDocument();
  ValueArray items;
  for (bool source : {true, false}) {
    ValueMap item;
    item.emplace("startIndex", Value::MakeInt(2));
    item.emplace("endIndex", Value::MakeInt(7));
    if (source)
      item.emplace("indexType", Value::MakeString("source"));
    items.emplace_back(Value::MakeMap(std::move(item)));
  }
  auto input = Value::MakeArray(std::move(items));
  for (int i = 0; i < 2; ++i) {
    const auto attachments =
        MarkdownStyleReader::ReadTextAttachments(input.get(), document.get());
    ASSERT_EQ(attachments.size(), 2u);
    EXPECT_EQ(attachments[0]->start_index_, 1);
    EXPECT_EQ(attachments[0]->end_index_, 5);
    EXPECT_EQ(attachments[1]->start_index_, 2);
    EXPECT_EQ(attachments[1]->end_index_, 7);
  }
}

TEST(MarkdownViewMeasurerTest, Utf16ReplacementsPreserveSourceOffsets) {
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext());
  std::u16string text = u"a\U0001f600";
  text += {0, 0xd800, u'b', 0xdc00, u'c'};
  const auto length = static_cast<int32_t>(text.size());
  measurer.SetContentRange({0, length});
  measurer.SetUtf16Content(text);
  measurer.Measure({});
  const auto document = measurer.GetDocument();
  EXPECT_EQ(document->GetMarkdownContent(), "a\U0001f600  b c");
  EXPECT_EQ(document->GetMarkdownContentRange().end_, 7);
  // Only the emoji takes two UTF-16 positions.
  for (int32_t offset = 3; offset <= length; ++offset) {
    EXPECT_EQ(document->MarkdownOffsetToCharOffset(offset), offset - 1);
    EXPECT_EQ(document->CharOffsetToMarkdownOffset(offset - 1), offset);
  }
}

TEST(MarkdownViewMeasurerTest, Utf16ReplacementsAroundCodeBlock) {
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext());
  const std::u16string block = u"```\nx  \n```";
  std::u16string text{u'a', 0, u'\n', u'\n'};
  text += block;
  text += 0xd800;
  measurer.SetUtf16Content(text);
  measurer.Measure({});
  const auto document = measurer.GetDocument();
  const auto content = U8StringToU16(document->GetMarkdownContent());
  EXPECT_EQ(content, u"a \n\n" + block + u" ");
  const auto ranges = document->GetSyntaxSourceRanges("codeBlock");
  ASSERT_EQ(ranges.size(), 1u);
  const auto range = ranges.front();
  EXPECT_EQ(range.end_, static_cast<int32_t>(text.size()));
  EXPECT_EQ(content.substr(range.start_, range.end_ - range.start_),
            block + u" ");
}

TEST(MarkdownViewMeasurerTest, SettersPreservePreviouslyMeasuredDocument) {
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext());
  measurer.SetContent("original content");
  measurer.SetContentID("original-id");
  measurer.SetContentRange({0, 8});
  MeasureSpec spec{.width_ = 200, .width_mode_ = TEXTRA_LAYOUT_MODE_DEFINITE};
  measurer.Measure(spec);
  const auto original_document = measurer.GetDocument();
  ASSERT_NE(original_document, nullptr);

  measurer.SetContentID("updated-id");

  EXPECT_EQ(original_document->GetContentID(), "original-id");
  measurer.Measure(spec);
  const auto updated_id_document = measurer.GetDocument();
  EXPECT_NE(updated_id_document, original_document);
  EXPECT_EQ(updated_id_document->GetContentID(), "updated-id");
  EXPECT_EQ(original_document->GetContentID(), "original-id");

  measurer.SetContent("updated content");
  measurer.SetContentRange({1, 7});

  EXPECT_EQ(updated_id_document->GetMarkdownContent(), "original content");
  EXPECT_EQ(updated_id_document->GetMarkdownContentRange().start_, 0);
  EXPECT_EQ(updated_id_document->GetMarkdownContentRange().end_, 8);

  measurer.Measure(spec);
  const auto updated_document = measurer.GetDocument();
  EXPECT_NE(updated_document, updated_id_document);
  EXPECT_EQ(updated_document->GetMarkdownContent(), "updated content");
  EXPECT_EQ(updated_document->GetContentID(), "updated-id");
  EXPECT_EQ(updated_document->GetMarkdownContentRange().start_, 1);
  EXPECT_EQ(updated_document->GetMarkdownContentRange().end_, 7);
  EXPECT_EQ(updated_id_document->GetMarkdownContent(), "original content");
  EXPECT_EQ(updated_id_document->GetMarkdownContentRange().start_, 0);
  EXPECT_EQ(updated_id_document->GetMarkdownContentRange().end_, 8);
}

TEST(MarkdownViewMeasurerTest, ContentRangeAffectsHeight) {
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext());
  measurer.SetSourceType(SourceType::kMarkdown);
  const std::string content = "line1\n\nline2";
  measurer.SetContent(content);
  MeasureSpec spec;
  spec.width_ = 200;
  spec.width_mode_ = TEXTRA_LAYOUT_MODE_DEFINITE;
  spec.height_ = MeasureSpec::LAYOUT_MAX_SIZE;
  spec.height_mode_ = TEXTRA_LAYOUT_MODE_INDEFINITE;
  auto full = measurer.Measure(spec);

  measurer.SetContentRange({0, 5});
  auto partial = measurer.Measure(spec);

  EXPECT_GT(full.height_, 0);
  EXPECT_GT(partial.height_, 0);
  EXPECT_LE(partial.height_, full.height_);
}

TEST(MarkdownViewMeasurerTest, CaptionRedrawAndTemporaryLineLimit) {
  auto context = testing::CreateTestMarkdownSharedContext();
  class Loader : public testing::MockMarkdownResourceLoader {
   public:
    std::shared_ptr<MarkdownDrawable> LoadInlineView(const char* id,
                                                     float width,
                                                     float height) override {
      return std::make_shared<testing::MockImage>(id, 20, 10, width, height, 0);
    }
  } loader;
  MarkdownViewMeasurer measurer(context, &loader);
  auto style = MarkdownStyleReader::ReadStyle({}, &loader, context.get());
  style.normal_text_.base_.text_overflow_ = MarkdownTextOverflow::kEllipsis;
  style.truncation_.truncation_.truncation_type_ =
      MarkdownTruncationType::kView;
  style.truncation_.truncation_.content_ = "more";
  measurer.SetStyle(style);
  measurer.SetContent(
      "![image](asset 'caption')\n\nThis is a long second paragraph");
  const MeasureSpec spec{.width_ = 80,
                         .width_mode_ = TEXTRA_LAYOUT_MODE_DEFINITE,
                         .height_ = 500,
                         .height_mode_ = TEXTRA_LAYOUT_MODE_AT_MOST};
  measurer.Measure(spec);
  testing::MockMarkdownCanvas canvas(&loader);
  MarkdownDrawer drawer(&canvas, context.get());
  std::string first;
  for (int i = 0; i < 2; ++i) {
    canvas.StartPaint();
    drawer.DrawPage(*measurer.GetDocument()->GetPage());
    canvas.EndPaint();
    EXPECT_EQ(canvas.Status(), TEXTRA_STATUS_OK);
    ASSERT_FALSE(canvas.GetJson().Empty());
    int images = 0;
    std::string text;
    for (const auto& op : canvas.GetJson()[0].GetArray()) {
      const std::string_view name(op["op"].GetString());
      if (name == "image")
        ++images;
      if (name == "glyphs")
        text += op["text"].GetString();
    }
    EXPECT_EQ(images, 1);
    EXPECT_NE(text.find("caption"), std::string::npos);
    if (i == 0)
      first = canvas.GetResult();
    else
      EXPECT_EQ(canvas.GetResult(), first);
  }

  measurer.SetContent("one two three four five six seven eight nine");
  measurer.SetTextMaxLines(1);
  measurer.Measure(spec);
  const auto document = measurer.GetDocument();
  const auto origin = document->GetInlineViewOrigin("more");
  EXPECT_GT(origin.first, 0);
  EXPECT_GE(origin.second, 0);
  ASSERT_EQ(document->GetPage()->GetRegionCount(), 1u);
  auto* region = static_cast<MarkdownPageParagraphRegion*>(
      document->GetPage()->GetRegion(0));
  ASSERT_EQ(region->region_->LineCount(), 1u);
  uint32_t max_lines = 99;
  ASSERT_EQ(textra_paragraph_style_get_max_lines(
                region->region_->paragraph->style(), &max_lines),
            TEXTRA_STATUS_OK);
  EXPECT_EQ(max_lines, 0u);
}

TEST(MarkdownViewMeasurerTest, AlignCustomTruncationViewAtLastLineEnd) {
  auto context = testing::CreateTestMarkdownSharedContext();
  testing::MockMarkdownMainView main_view(context);
  testing::MockMarkdownResourceLoader loader;
  loader.SetMainView(&main_view);
  MarkdownViewMeasurer measurer(context, &loader);
  auto style = MarkdownStyleReader::ReadStyle({}, &loader, context.get());
  style.truncation_.truncation_.truncation_type_ =
      MarkdownTruncationType::kView;
  style.truncation_.truncation_.content_ = "truncation";
  measurer.SetStyle(style);
  measurer.SetContent("first paragraph\n\nsecond paragraph\n\nthird paragraph");
  measurer.SetTextMaxLines(2);
  MeasureSpec spec;
  spec.width_ = 300;
  spec.width_mode_ = TEXTRA_LAYOUT_MODE_DEFINITE;
  spec.height_ = MeasureSpec::LAYOUT_MAX_SIZE;
  spec.height_mode_ = TEXTRA_LAYOUT_MODE_INDEFINITE;
  measurer.Measure(spec);

  const auto document = measurer.GetDocument();
  ASSERT_NE(document, nullptr);
  const auto truncation = std::static_pointer_cast<testing::MockInlineView>(
      document->GetTruncationDelegate());
  ASSERT_NE(truncation, nullptr);
  const auto expected = document->GetInlineViewOrigin("truncation");
  ASSERT_GT(expected.first, 0);
  ASSERT_GT(expected.second, 0);

  measurer.Align();

  EXPECT_FLOAT_EQ(truncation->GetAlignedPosition().x_, expected.first);
  EXPECT_FLOAT_EQ(truncation->GetAlignedPosition().y_, expected.second);
}

TEST(MarkdownViewMeasurerTest, ReportsLineEndIndicesAndContents) {
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext());
  measurer.SetContent("**hello**\n\nworld");
  MeasureSpec spec;
  spec.width_ = 200;
  spec.width_mode_ = TEXTRA_LAYOUT_MODE_AT_MOST;
  spec.height_ = MeasureSpec::LAYOUT_MAX_SIZE;
  spec.height_mode_ = TEXTRA_LAYOUT_MODE_INDEFINITE;

  measurer.Measure(spec);
  auto document = measurer.GetDocument();
  auto line_ends = document->GetLineEndCharIndices();
  auto line_texts = document->GetLineTexts();

  ASSERT_EQ(line_ends.size(), 2u);
  ASSERT_EQ(line_texts.size(), 2u);
  EXPECT_EQ(line_texts[0], "hello");
  EXPECT_EQ(line_texts[1], "world");
  EXPECT_NE(document->GetContentByCharPos(0, line_ends[0]).find("hello"),
            std::string::npos);
  EXPECT_NE(
      document->GetContentByCharPos(line_ends[0], line_ends[1]).find("world"),
      std::string::npos);
}

TEST(MarkdownViewMeasurerTest, LineEndIndicesRespectMaxLines) {
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext());
  measurer.SetContent("first\n\nsecond");
  measurer.SetTextMaxLines(1);
  MeasureSpec spec;
  spec.width_ = 200;
  spec.width_mode_ = TEXTRA_LAYOUT_MODE_AT_MOST;
  spec.height_ = MeasureSpec::LAYOUT_MAX_SIZE;
  spec.height_mode_ = TEXTRA_LAYOUT_MODE_INDEFINITE;

  measurer.Measure(spec);
  auto document = measurer.GetDocument();
  auto line_ends = document->GetLineEndCharIndices();
  auto line_texts = document->GetLineTexts();

  ASSERT_EQ(line_ends.size(), 1u);
  ASSERT_EQ(line_texts.size(), 1u);
  EXPECT_EQ(line_texts[0], "first");
  EXPECT_NE(document->GetContentByCharPos(0, line_ends[0]).find("first"),
            std::string::npos);
}

TEST(MarkdownViewMeasurerTest, CharHitPastWrappedLineEndStaysOnCurrentLine) {
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext());
  measurer.SetSourceType(SourceType::kPlainText);
  measurer.SetContent("abcdefghij");
  MeasureSpec spec;
  spec.width_ = 50;
  spec.width_mode_ = TEXTRA_LAYOUT_MODE_DEFINITE;
  spec.height_ = MeasureSpec::LAYOUT_MAX_SIZE;
  spec.height_mode_ = TEXTRA_LAYOUT_MODE_INDEFINITE;

  measurer.Measure(spec);
  auto page = measurer.GetDocument()->GetPage();
  ASSERT_NE(page, nullptr);
  auto* page_region =
      static_cast<MarkdownPageParagraphRegion*>(page->GetRegion(0));
  ASSERT_NE(page_region, nullptr);
  ASSERT_NE(page_region->region_, nullptr);
  ASSERT_GT(page_region->region_->LineCount(), 1);
  const auto first_line = page_region->region_->Line(0);
  ASSERT_GT((first_line.end_char - first_line.start_char), 0u);

  PointF point{
      page_region->rect_.GetLeft() + first_line.right + 1.f,
      page_region->rect_.GetTop() + (first_line.top + first_line.bottom) / 2.f};
  auto range = MarkdownSelection::GetCharRangeByPoint(
      page.get(), point, MarkdownSelection::CharRangeType::kChar);
  auto line_end = static_cast<int32_t>(page_region->element_->GetCharStart() +
                                       first_line.end_char);

  EXPECT_EQ(range.start_, line_end - 1);
  EXPECT_EQ(range.end_, line_end);
}

TEST(MarkdownViewMeasurerTest, CodeBlockWithBlankLine) {
  auto entry = testing::MarkdownCaseBuilder::LoadSingleCase(
      "markdown/testing/markdown/cases/code_block_with_blank_line");
  ASSERT_FALSE(entry.attributes.markdown.empty());
  MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext());
  measurer.SetContent(entry.attributes.markdown);
  measurer.Measure({.width_ = entry.attributes.width,
                    .width_mode_ = TEXTRA_LAYOUT_MODE_AT_MOST,
                    .height_ = entry.attributes.height,
                    .height_mode_ = TEXTRA_LAYOUT_MODE_AT_MOST});

  const std::vector<std::string> expected = {
      R"(\textbf{加粗文字} \textit{斜体文字} \underline{下划线文字})",
      R"(% 无序列表
\begin{itemize}
  \item 第一项
  \item 第二项
\end{itemize}

% 有序列表
\begin{enumerate}
  \item 步骤一
  \item 步骤二
\end{enumerate})",
      R"(\includegraphics[width=0.8\textwidth]{你的图片路径.jpg})"};
  auto document = measurer.GetDocument();
  const auto ranges = document->GetSyntaxSourceRanges("codeBlock");
  ASSERT_EQ(ranges.size(), expected.size());
  std::vector<std::string> actual;
  for (const auto& element : document->GetParagraphs()) {
    if (element->GetMarkdownSourceType() != MarkdownSyntaxType::kCodeBlock) {
      continue;
    }
    ASSERT_EQ(element->GetType(), MarkdownElementType::kParagraph);
    auto* paragraph =
        static_cast<MarkdownParagraphElement*>(element.get())->GetParagraph();
    actual.emplace_back(paragraph->Text(0, paragraph->CharCount()));
  }
  EXPECT_EQ(actual, expected);
  const auto& source = entry.attributes.markdown;
  for (size_t i = 0; i < ranges.size(); ++i) {
    const auto start =
        UTF8IndexToCIndex(source.c_str(), source.size(), ranges[i].start_);
    const auto end =
        UTF8IndexToCIndex(source.c_str(), source.size(), ranges[i].end_);
    EXPECT_EQ(source.substr(start, end - start),
              "```latex\n" + expected[i] + "\n```");
  }
}

TEST(MarkdownViewMeasurerTest, CodeBlockPreservesBlankLines) {
  const std::vector<std::string> contents = {"first\n\nsecond",
                                             "\nfirst\n\n\nsecond\n"};
  for (const auto& content : contents) {
    for (const auto& suffix : {"```", ""}) {
      SCOPED_TRACE(content + suffix);
      MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext());
      measurer.SetContent("```\n" + content + "\n" + suffix);
      measurer.Measure({.width_ = 320,
                        .width_mode_ = TEXTRA_LAYOUT_MODE_AT_MOST,
                        .height_ = MeasureSpec::LAYOUT_MAX_SIZE,
                        .height_mode_ = TEXTRA_LAYOUT_MODE_INDEFINITE});
      const auto& elements = measurer.GetDocument()->GetParagraphs();
      ASSERT_EQ(elements.size(), 1u);
      EXPECT_EQ(elements[0]->GetMarkdownSourceType(),
                MarkdownSyntaxType::kCodeBlock);
      auto* paragraph =
          static_cast<MarkdownParagraphElement*>(elements[0].get())
              ->GetParagraph();
      EXPECT_EQ(paragraph->Text(0, paragraph->CharCount()), content);
    }
  }
}

TEST(MarkdownViewMeasurerTest, CodeBlockBlankLinesRespectContentRange) {
  const std::string source = "```\nfirst\n\nsecond\n```";
  for (const std::string& content : {"\n", "second"}) {
    SCOPED_TRACE(content);
    MarkdownViewMeasurer measurer(testing::CreateTestMarkdownSharedContext());
    measurer.SetContent(source);
    const auto start =
        content == "\n" ? source.find("\n\n") + 1 : source.find(content);
    measurer.SetContentRange({static_cast<int32_t>(start),
                              static_cast<int32_t>(start + content.size())});
    measurer.Measure({.width_ = 320,
                      .width_mode_ = TEXTRA_LAYOUT_MODE_AT_MOST,
                      .height_ = MeasureSpec::LAYOUT_MAX_SIZE,
                      .height_mode_ = TEXTRA_LAYOUT_MODE_INDEFINITE});
    const auto& elements = measurer.GetDocument()->GetParagraphs();
    ASSERT_EQ(elements.size(), 1u);
    auto* paragraph = static_cast<MarkdownParagraphElement*>(elements[0].get())
                          ->GetParagraph();
    EXPECT_EQ(paragraph->Text(0, paragraph->CharCount()), content);
  }
}

}  // namespace serval::markdown

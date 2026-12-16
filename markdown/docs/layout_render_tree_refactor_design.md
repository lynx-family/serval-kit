# Serval Markdown 排版树与渲染树架构重构方案

> 本文档定义 Serval Markdown 模块从现有扁平化 `MarkdownDocument / MarkdownElement / MarkdownPage` 体系重构为 **DOM 树 -> 排版树 -> 渲染树** 三层架构、并切换至 **LynxTextra 最新主线 C API** 与 **严格双线程隔离** 的完整技术设计方案。

---

## 1. 背景与核心目标

### 1.1 现网架构痛点

1. **`MarkdownDocument` 职责过重且跨线程共享**：`MarkdownDocument` 同时承载解析原文、样式配置、`para_vec_`、链接/图片/内联视图索引、行/字符偏移映射、触摸状态与 `MarkdownPage`，通过 `std::shared_ptr<MarkdownDocument>` 经 `RendererBundle` 在排版线程（`LayoutData`）与渲染线程（`RendererData`）之间共享，存在隐式跨线程访问与数据竞争风险（例如渲染线程修改 `scroll_x_offset_`、排版线程通过 `InheritState` 回读旧 `Document`、`MarkdownCharTypewriterDrawer` 在渲染线程访问 `ResourceLoader`、`ApplyStyleInRange` 就地修改已发布的 `Paragraph` 等）。
2. **解析路径割裂**：外部 `MarkdownParserProvider` 产出 `MarkdownDomNode`，经 `MarkdownConverter` 拍平为 `MarkdownElement`；而内置 `MarkdownParserEmbed`（Discount）和 `ParsePlainText` 直接拼装 `tttext::Paragraph` 与 `MarkdownElement`，两套逻辑重复维护且行为容易漂移。
3. **扁平化结构与 Hack 累积**：`MarkdownConverter::MakeElementPlain` 将块级树强行拍平为 1D `para_vec_`，导致引用块边框依赖临时 `quote_range_ -> quote_borders_` Hack，表格与普通段落分裂为两套绘制/选区/打字机逻辑，且无法在约束变化时复用结构化排版中间态。
4. **强耦合 Textra C++ 头文件与类继承**：`MarkdownDrawable` 直接继承 `tttext::RunDelegate`，`MarkdownView::Draw` / `MarkdownCanvasExtend` / 平台 Canvas 适配器直接依赖 `tttext::ICanvasHelper` 与 `tttext::Painter`，升级 Textra 版本时 ABI 与头文件耦合面过大。

### 1.2 核心设计目标与已对齐决策

| 维度 | 目标决策 |
| --- | --- |
| **上游解析收敛** | 内置 `MarkdownParserEmbed`（Discount）、`ParsePlainText` 与外部 `MarkdownParserProvider` 全部统一输出 `MarkdownDomNode`，形成单一路径：`Source -> DOM -> LayoutTree -> RenderTree`。 |
| **旧体系去留** | 彻底替换旧体系，迁移完成后移除 `MarkdownElement` / `MarkdownPage` / `MarkdownPageRegion`，拆分 `MarkdownDocument` 为排版侧上下文与渲染树快照；保持 `MarkdownView` 对外接口与各端宿主 API 兼容。 |
| **Textra 接入方式** | 升级 Textra 至最新主线分支并通过其 **C API** 接入；引入内部轻量 C++ RAII 封装层（`text/`），使 `MarkdownDrawable` / `MarkdownCanvas` 彻底解耦 `tttext::*` C++ 继承体系。 |
| **跨平台升级节奏** | 全平台纳入设计，分阶段实施：先更新 `DEPS.testing` 跑通 C++ 核心与全量单测，再按 Android / iOS / Harmony / Skity 逐端适配并更新包依赖。 |
| **树基类与内存模型** | DOM 树和排版树沿用 `MarkdownNode` 的侵入式双向链表。外部 Parser 提供的 DOM 节点仍由外部管理。渲染树由 `RenderBlock` 按绘制顺序保存直接子节点的指针数组。排版树与渲染树分别由 `MarkdownLayoutTree` 和 `MarkdownRenderTree` 的节点池管理节点生命周期。 |
| **排版树设计与生命周期** | 排版树按基础排版类型拆分（Block：`block`/`listitem`/`quote`/`table`/`tablerow`/`tablecell`/`paragraph`；Inline：`text`/`placeholder`），实际排版算法与对应节点类放在一起。构建阶段仅做样式匹配与节点合并（纯数据/资源请求）；Textra `Paragraph` 构建与 `placeholder` 资源加载延迟到 `Layout()` 阶段执行。 |
| **Paragraph 跨线程所有权** | 采用 **独占转移（`std::unique_ptr`）**：每次排版由排版树构建 Textra `Paragraph` 与 `LayoutRegion`，生成渲染树时将两者所有权直接 `std::move` 给渲染树，彻底杜绝跨线程共享可变 Textra 对象。 |
| **渲染树模型与折叠** | 渲染树仅保留最简 **2 类节点**：`RenderBlock`（容器、边框/背景/quote线/split线/table行列格/`scroll_x` 裁剪滚动）与 `RenderParagraph`（文本段落、排版结果、内联资源与文本附着）；允许仅排版节点折叠偏移以压平渲染树层级；`enable_region_view` 以渲染树顶层子节点为复用粒度。 |
| **严格双线程隔离** | 纯单向数据流 `Layout -> Render`。渲染树生成后双树零直接交互：`scroll_x` 状态与继承、`RemoveUnusedViews` 全归渲染线程；光标/省略号等在排版期预构建并打包入渲染树；排版线程保留轻量行级动画度量表与 `Align` 列表，永不回读已发布的渲染树。 |
| **分层缓存与脏标记** | 保留 `MarkdownLayoutTree`（构建完成后释放内置 DOM），约束/资源加载/Attachment 变化时直接复用排版树重排并生成新渲染树。 |
| **编译约束** | 严格遵循现网 C++17、`-fno-exceptions`、`-fno-rtti`、`-fvisibility=hidden` 约束（节点下行转换统一使用显式枚举 TypeTag + `static_cast`）。 |

---

## 2. 总体架构与目录重组

### 2.1 端到端数据流架构

```mermaid
flowchart LR
    subgraph LayoutThread["排版线程 (Layout Thread)"]
        Src["Markdown / PlainText"] --> Parser["Unified Parsers\n(Embed / PlainText / External)"]
        Parser --> DOM["MarkdownDomNode 树\n(非托管侵入式树)"]
        Style["MarkdownStyle + Props"] --> Builder["LayoutTreeBuilder\n(样式匹配 & 节点合并)"]
        DOM --> Builder
        Builder --> LTree["MarkdownLayoutTree\n(集中托管排版节点池)"]
        Loader["MarkdownResourceLoader"] --> LTree
        LTree -->|"Layout(Constraints)\n懒加载资源 + 构建 Textra Paragraph"| Gen["RenderTree 生成器\n(折叠仅排版节点 + 快照复制)"]
        Gen -->|"提取轻量纯值"| Metrics["LayoutAnimationMetrics\n+ LayoutAlignList"]
    end

    Gen -->|"独占转移 std::shared_ptr<MarkdownRenderTree>\nvia RendererBundle (mutex swap)"| RTree

    subgraph RenderThread["渲染线程 (Render Thread)"]
        RTree["MarkdownRenderTree\n(集中托管 RenderBlock / RenderParagraph\n+ RenderDocumentSnapshot)"]
        RTree --> Renderer["MarkdownViewRenderer\n(Draw / Typewriter / RegionView)"]
        RTree --> Gesture["MarkdownViewGesture\n(HitTest / Selection / ScrollX)"]
        RTree --> Query["外部查询 API & Exposure\n(Link / Image / Rect / Offset)"]
    end
```

### 2.2 目标目录与模块划分

遵循清晰的分层职责重组 `markdown/include/markdown/` 与 `markdown/src/markdown/`，并在迁移完成后退场旧 `element/` 与 `draw/`：

```text
markdown/
├── include/markdown/ & src/markdown/
│   ├── text/                          # [新增] Textra C API RAII 封装与绘制/委托抽象
│   │   ├── textra_capi_headers.h      # 唯一引入 textra C API 头文件的位置
│   │   ├── text_types.h               # LayoutMode, TextAlign, VerticalAlign, Color 等值类型
│   │   ├── text_style.h/.cc           # TextStyle / TextParagraphStyle (RAII)
│   │   ├── text_paragraph.h/.cc       # TextParagraph (独占 C 句柄)
│   │   ├── text_layout.h/.cc          # TextLayout / TextLayoutContext / TextLayoutRegion / TextLine
│   │   ├── text_drawer.h/.cc          # TextLayoutDrawer / TextPainter
│   │   ├── markdown_canvas.h          # 解耦 tttext::ICanvasHelper 的 MarkdownCanvas 与路径/渐变接口
│   │   ├── markdown_drawable.h        # 解耦 tttext::RunDelegate 的 MarkdownDrawable + C API 桥接器
│   │   └── markdown_context.h         # MarkdownPlatform + MarkdownContext（仅面向 text/ 抽象）
│   ├── parser/                        # [升级] 统一 DOM 产出
│   │   ├── markdown_dom_node.h/.cc    # 补齐内置语法所需的 DOM 节点字段
│   │   ├── markdown_parser.h/.cc      # 外部 Parser 接口与注册表
│   │   ├── markdown_resource_loader.h # 资源加载接口（使用新 MarkdownDrawable）
│   │   └── embed/                     # MarkdownParserEmbed & InlineParser -> 改为输出 DOM 树
│   ├── style/                         # [保留] MarkdownStyle / Reader / Value / Color / Gradient
│   ├── layout/                        # [重构] 排版树节点 + 排版算法 + DOM->排版树构建器
│   │   ├── markdown_layout_tree.h/.cc # 树根、节点池、资源缓存、排版入口、动画度量与 Align 提取
│   │   ├── markdown_layout_node.h/.cc # LayoutNode 基类、类型枚举、约束/结果定义
│   │   ├── layout_block.h/.cc         # LayoutBlock（流式块排版、margin 折叠、边框/背景/scroll_x/split）
│   │   ├── layout_list_item.h/.cc     # LayoutListItem（列表标记/TaskCheckbox、悬挂缩进）
│   │   ├── layout_quote.h/.cc         # LayoutQuote（引用缩进与左侧边框线排版）
│   │   ├── layout_table.h/.cc         # LayoutTable / LayoutTableRow / LayoutTableCell（双遍列宽/行高算法）
│   │   ├── layout_paragraph.h/.cc     # LayoutParagraph（段落构建、占位解析、Textra 排版、截断/省略号）
│   │   ├── layout_inline.h/.cc        # LayoutText / LayoutPlaceholder（内联文本与延迟资源请求）
│   │   ├── layout_tree_builder.h/.cc  # DOM + Style -> LayoutTree（样式匹配、无关节点合并）
│   │   └── layout_metrics.h           # 排版线程专用的 LayoutAnimationMetrics & LayoutAlignItem
│   ├── render/                        # [新增] 渲染树 + 绘制 + 打字机 + 选区/命中 + Attachment
│   │   ├── markdown_render_tree.h/.cc # RenderTree 根、节点池、RenderDocumentSnapshot 快照数据
│   │   ├── markdown_render_node.h/.cc # RenderNode 基类（rect、char_range、坐标与遍历工具）
│   │   ├── render_block.h/.cc         # RenderBlock（容器、背景、四边/引用/表格/分割边框、scroll_x）
│   │   ├── render_paragraph.h/.cc     # RenderParagraph（独占 TextParagraph + TextLayoutRegion + 内联数据）
│   │   ├── render_attachment.h/.cc    # 预解析后的文本附着与内联边框绘制项
│   │   ├── render_drawer.h/.cc        # 统一渲染树绘制器（支持整页与单个顶层节点 RegionView 绘制）
│   │   ├── render_typewriter_drawer.h/.cc # 基于渲染树与预构建光标的打字机/逐行展开绘制器
│   │   ├── render_selection.h/.cc     # 基于 2 类渲染节点的选区、坐标反查、包围盒、文本提取
│   │   └── render_delegates.h/.cc     # 内置绘制代理（列表序号/圆点、TaskCheckbox、图片+Caption、公式降级等）
│   ├── view/                          # [重构] 严格双线程编排层
│   │   ├── markdown_view.h/.cc        # 保持对外 API 兼容，仅在 Bundle 边界传递 RenderTree
│   │   ├── markdown_view_measurer.h/.cc # 仅持有排版侧状态与 MarkdownLayoutTree
│   │   ├── markdown_view_renderer.h/.cc # 仅持有 MarkdownRenderTree，管理 RegionView、ScrollX 迁移与旧 View 回收
│   │   ├── markdown_view_gesture.h/.cc  # 仅依赖 MarkdownRenderTree
│   │   └── markdown_view_animator.h/.cc # 仅运行于排版线程，消费 LayoutAnimationMetrics
│   ├── utils/                         # MarkdownNode、MarkdownValue、Definition、FloatComparison 等
│   └── platform/                      # Android / iOS / Harmony 平台适配层
└── (逐步移除旧 element/ 与 draw/)
```

---

## 3. Textra 主线切换与 C API 适配层设计 (`text/`)

### 3.1 依赖升级策略

1. **Phase 1（C++ 核心与单测先行）**：
   - 更新根目录 `DEPS.testing` 中 `./markdown/third_party/lynx-textra` 的 `commit` 至 `lynx-family/lynx-textra` 最新 `main` 分支（包含最新 C API 头文件与实现）。
   - 更新 `markdown/CMakeLists.txt` 及 `markdown/testing/markdown/mock_textra/CMakeLists.txt`，仅向 `text/` 内部暴露 Textra C API 头文件与符号链接；移除 `markdown/include/markdown/utils/markdown_textlayout_headers.h` 对旧 C++ `<textra/*.h>` 的全局透出。
2. **Phase 6（各端平台适配与包依赖同步）**：
   - **Android**：适配 `MarkdownJavaCanvasHelper` 与 `CreateAndroidMarkdownPlatform()` 至新 `MarkdownCanvas` / Textra C API，同步更新 `markdown/platform/android/serval_markdown/build.gradle` 中 `org.lynxsdk.lynx:lynxtextra` 版本与 `CMakeLists.txt`。
   - **iOS**：适配 `MarkdownCanvasIOS` 与 `CreateIOSMarkdownPlatform()`，更新 `ServalMarkdown.podspec` 中 `LynxTextra` 依赖版本及头文件搜索路径。
   - **Harmony**：严格遵循仓内约束——保持 `markdown/platform/harmony/serval_markdown/oh-package.json5` 中 `"@lynx/lynxtextra": "<new-version>"`，CMake 继续使用 `find_package(lynxtextra CONFIG)` 与 `lynxtextra::lynxtextra`（不硬编码 `oh_modules` 路径、不向 example `build-profile.json5` 引入源码模块），适配 `HarmonyMarkdownCanvas` 与 `CreateHarmonyMarkdownPlatform()`。
   - **macOS / Skity Demo**：适配 Skity Canvas 桥接并更新 `example/macos/DEPS.textra`。

### 3.2 `text/` 轻量 C++ RAII 封装层

原则：**除 `markdown/src/markdown/text/`（及对应平台 Canvas 桥接）外，任何业务代码（`parser/`、`layout/`、`render/`、`view/`）均禁止直接 `#include` Textra 头文件。**

核心封装类映射关系：

| Markdown `text/` 封装类 | 封装职责与生命周期 | 所有权语义 |
| --- | --- | --- |
| `TextFontCollection` / `TextLayoutEngine` | 持有 Textra C API 的 FontManager / FontCollection / TextLayout 句柄；通过 `MarkdownPlatform` 按线程（`thread_local`）或引擎实例提供 | Move-only RAII |
| `TextStyle` / `TextParagraphStyle` | 封装字符级与段落级样式（字号、字重、斜体、颜色、字体句柄、行高、对齐、装饰线、悬挂缩进、省略号等），构造时创建 C 句柄，析构时释放 | Value / Move-only RAII |
| `TextParagraph` | 封装文本段（`AddTextRun`、`AddShapeRun`、`AddGhostShapeRun`、`ApplyStyleInRange`、`GetCharCount`、`GetContent`、`SetParagraphStyle`） | 不可拷贝，独占 `std::unique_ptr`，由 `LayoutParagraph` 构建后 `std::move` 给 `RenderParagraph` |
| `TextLayoutContext` | 封装排版上下文选项（例如 `HarmonyShaperForceLowAPI`、断行/标点策略等） | 栈对象 RAII |
| `TextLayoutRegion` & `TextLine` | 封装排版输出结果（`GetLineCount`、`GetLayoutedWidth/Height`、`GetLine(i)`、`GetCharPosByCoordinateX`、`GetBoundingRectByCharRange`、`IsFullFilled`、`DidExceedMaxLines`） | 不可拷贝，独占 `std::unique_ptr`，与所属 `TextParagraph` 同生共死于 `RenderParagraph` |
| `TextLayoutDrawer` | 封装 Textra C API 段落绘制器（支持整段绘制与指定 `[char_start, char_end]` 片段绘制，供打字机模式使用） | 临时栈对象 |
| `TextPainter` | 封装基础画笔属性（Fill/Stroke 颜色、线宽、虚线/点线样式等），供 `MarkdownCanvas` 与 `RenderDrawer` 使用 | 栈对象 RAII |

### 3.3 解耦 `MarkdownDrawable` 与 `MarkdownCanvas`

1. **`MarkdownDrawable` 彻底脱离 `tttext::RunDelegate` 继承**：
   - 保留 `Measure(MeasureSpec)`、`OnMeasure(MeasureSpec)`、`Align(float x, float y)`、`SetBounds(RectF)`、`GetAdvance()`、`GetAscent()`、`GetDescent()`、`GetVerticalAlign()`、`GetVerticalAlignLength()`。
   - `Draw` 签名改为 `virtual void Draw(MarkdownCanvas* canvas, float x, float y) = 0;`。
   - 当 `TextParagraph::AddShapeRun` / `AddGhostShapeRun` 需要将 `std::shared_ptr<MarkdownDrawable>` 传入 Textra C API 时，由 `text/` 内部通过 **`RunDelegateBridge`（C API vtable + `void* user_data`）** 桥接 `GetAdvance / GetAscent / GetDescent / Draw` 回调；`TextParagraph` 内部持有所有桥接对象与 `std::shared_ptr<MarkdownDrawable>` 的强引用，保证与 `RenderParagraph` 生命周期一致。
2. **`MarkdownCanvas` 统一基础绘图与扩展能力**：
   - 合并原 `tttext::ICanvasHelper` 与 `MarkdownCanvasExtend` 为单一 `MarkdownCanvas` 接口：
     - 状态与变换：`Save`、`Restore`、`Translate`、`Scale`、`ClipRect`、`ClipPath`
     - 基础图元：`DrawLine`、`DrawRect`、`DrawRoundRect`、`DrawCircle`、`DrawOval`、`DrawMarkdownPath`
     - 渐变与委托：`DrawLinearGradientOnRect`、`DrawLinearGradientOnPath`、`DrawDelegateOnPath`
     - 桥接方法：`GetTextraCanvasHandle()`（供 `TextLayoutDrawer` 将原生 Textra Canvas 句柄或 C API 回调表传给 Textra 绘制文字与 RunDelegate）。
   - 平台侧（Android `SerializedJavaCanvasHelper` / iOS `CGContext` / Harmony `OH_Drawing_Canvas` / Mock Canvas）只需实现一套 `MarkdownCanvas` 接口并对接 Textra C API Canvas 适配器，彻底消除双重继承（`NativeCanvasHelper + MarkdownCanvasExtend`）与跨层强转。

---

## 4. 上游统一：DOM 树收敛 (`parser/`)

### 4.1 统一入口

废除 `MarkdownParserImpl::ParseMarkdown` 中的双分支差异，统一为：

```cpp
struct ParsedDomResult {
  MarkdownDomNode* root_{nullptr};
  // 内置 Parser 的节点池；外部 Parser 传入时为空（由 external_parser_ 托管生命周期）
  std::vector<std::unique_ptr<MarkdownDomNode>> owned_nodes_;
  std::shared_ptr<MarkdownParser> external_parser_;
  // 原文 utf-8 byte -> utf-16/char 映射或节点级 source_range_
  bool has_source_ranges_{false};
};
```

三条解析路径全部收敛产出 `ParsedDomResult`：
1. **外部 `MarkdownParserProvider`**：调用 `parser->Parse(content, ud)` 获取 `root_`，并由 `external_parser_` 续命（供延迟解析 `kPlaceHolder` 的不透明 `ud`）。
2. **内置 `MarkdownParserEmbed`（Discount + `MarkdownInlineParser`）**：改造其回调（`OnParagraphStart/Text/End`、表格行解析、内联语法树 `MarkdownInlineNode`）不再直接创建 `tttext::Paragraph` 或写 `MarkdownDocument`，而是生成标准的 `MarkdownDomNode` 树。
3. **`ParsePlainText`**：构造根节点 `kSource` -> `kParagraph` -> `kRawText`（处理换行 `kBreakLine`），直接复用同一套 DOM -> 排版树 -> 渲染树链路。

### 4.2 `MarkdownDomNode` 能力补齐

现有 [markdown_dom_node.h](file:///d:/code/serval-kit/markdown/include/markdown/parser/markdown_dom_node.h) 已覆盖绝大部分节点类型，需补充以下少量字段以确保内置 Parser 100% 特性无损迁移：

- `MarkdownDomFormula`：补充 `delimiter_size_` 与 `is_display_`（兼容行内 `$...$` 与块级 `$$...$$` 公式及源码回退）。
- `MarkdownDomDoubleBraces` / `MarkdownDomDoubleBracket`（或复用 `MarkdownDomRawText` + 附加字段）：明确承载内联视图 `id`（`{{view_id}}`）或角标引用内容（`[[ref]]`）及子节点。
- `MarkdownDomTableCell`：保持 `is_header_`、`align_`，确保单元格内可包含完整内联子树（含链接、图片、公式、行内代码等）。
- `MarkdownDomNode::source_range_`：内置 `MarkdownParserEmbed` 在生成块级与内联 DOM 节点时统一填充 `source_range_`（对应原文字符偏移区间），用于后续在排版树与渲染树中精确生成 `source_offset <-> char_offset` 映射与 `GetSyntaxSourceRanges(tag)`。

---

## 5. 排版树设计 (`layout/`)

### 5.1 内存模型与树结构

- 所有排版树节点继承自 `MarkdownNode`（[markdown_node.h](file:///d:/code/serval-kit/markdown/include/markdown/utils/markdown_node.h)），形成父子兄弟侵入式双向链表。
- `MarkdownLayoutTree` 作为树根与内存宿主：
  - 持有集中式节点池 `std::vector<std::unique_ptr<LayoutNode>> nodes_`，提供 `CreateNode<T>(args...)` 工厂方法，析构时 O(N) 线性释放，无深层递归栈溢出风险。
  - 若存在外部 Parser 的 `kPlaceHolder` 节点，持有 `std::shared_ptr<MarkdownParser> retained_parser_` 确保 `ud` 指针在整个 `LayoutTree` 存活期内有效；内置 Parser 的 DOM 节点池在 `LayoutTree` 构建完成后即可立即释放。
  - 持有解析期元信息：`content_`、`content_id_`、`style_`、语法源码区间列表 `syntax_source_ranges_`、原文-字符偏移表 `source_to_char_map_`、以及排版期可复用的资源缓存（如已加载图片/公式/内联视图/字体句柄缓存，按 key 复用或由 `OnImageLoaded`/`OnFontLoaded` 触发失效）。

### 5.2 排版树节点类型划分与核心字段

按照需求将排版树拆分为 **Block 级 7 类** 与 **Inline 级 2 类**，每个节点文件内聚存放 **数据结构 + 排版算法**：

```mermaid
classDiagram
    class MarkdownNode {
        #parent_
        #previous_ / next_
        #first_child_ / last_child_
        #child_count_
    }
    class LayoutNode {
        +LayoutNodeType type_
        +MarkdownSyntaxType syntax_type_
        +Range source_range_
        +bool is_layout_only_
        +Layout(ctx, constraints)*
    }
    MarkdownNode <|-- LayoutNode

    class LayoutBlock {
        +MarkdownBlockStylePart block_style_
        +MarkdownBorderStylePart border_style_
        +MarkdownBorder border_type_
        +uint32_t background_color_
        +bool scroll_x_
        +float space_after_
        +Layout(ctx, constraints)
    }
    class LayoutListItem {
        +ListMarkerSpec marker_spec_
        +MarkdownTaskState task_state_
        +float resolved_marker_width_
        +Layout(ctx, constraints)
    }
    class LayoutQuote {
        +MarkdownQuoteBorderLineStyle quote_line_style_
        +Layout(ctx, constraints)
    }
    class LayoutTable {
        +MarkdownTableStylePart table_style_
        +MarkdownBlockStylePart header_block_style_
        +MarkdownBlockStylePart cell_block_style_
        +uint32_t header_bg_ / cell_bg_
        +vector~MarkdownTextAlign~ col_aligns_
        +Layout(ctx, constraints)
    }
    class LayoutTableRow {
        +bool is_header_row_
        +Layout(ctx, constraints)
    }
    class LayoutTableCell {
        +bool is_header_
        +MarkdownTextAlign h_align_
        +MarkdownVerticalAlign v_align_
        +Layout(ctx, constraints)
    }
    class LayoutParagraph {
        +ParagraphStyleSpec para_style_
        +MarkdownTextOverflow overflow_
        +MarkdownTextAlign last_line_align_
        +vector~LinkMeta~ links_
        +vector~InlineBorderMeta~ inline_borders_
        +Layout(ctx, constraints)
    }
    class LayoutText {
        +string text_
        +InlineTextStyleSpec style_
        +Range source_range_
    }
    class LayoutPlaceholder {
        +PlaceholderKind kind_
        +PlaceholderPayload payload_
        +InlineTextStyleSpec style_
        +string alt_text_
        +shared_ptr~MarkdownDrawable~ cached_drawable_
    }

    LayoutNode <|-- LayoutBlock
    LayoutBlock <|-- LayoutListItem
    LayoutBlock <|-- LayoutQuote
    LayoutBlock <|-- LayoutTable
    LayoutNode <|-- LayoutTableRow
    LayoutBlock <|-- LayoutTableCell
    LayoutBlock <|-- LayoutParagraph
    LayoutNode <|-- LayoutText
    LayoutNode <|-- LayoutPlaceholder
```

> 说明：`LayoutParagraph` 的子节点即为 `LayoutText` 与 `LayoutPlaceholder`（同一棵 `MarkdownNode` 树，通过 `IsInline()` 区分块级与内联节点）；`LayoutListItem` / `LayoutQuote` / `LayoutTable` / `LayoutTableCell` / `LayoutParagraph` 均继承或组合 `LayoutBoxStyle`（margin/padding/border/background/max_width/scroll_x），共享盒模型计算逻辑。

#### 各节点详细职责

1. **`LayoutBlock`（通用块容器）**：
   - 承载根节点（`kSource`）、有序/无序列表容器（`kOrderedList`/`kUnorderedList`）、分割线（`kSplit`，无子节点仅带顶部边框）、以及任何通用分组块。
   - **是否仅排版节点（`IsLayoutOnly()`）**：当且仅当无边框（`border_type_ == kNone`）、无背景色/背景图、不开启 `scroll_x_`、无裁剪需求时判定为仅排版节点。
2. **`LayoutListItem`（列表项）**：
   - 保存列表层级、编号类型/序号、无序符号类型或 `MarkdownTaskState`（`kUnchecked`/`kChecked`）及样式。
   - 排版时按需创建/缓存列表标记（序号 `TextDelegate`、无序圆点 `UnorderedListMarkDelegate` 或 `TaskListMarkerDelegate`），计算 `marker_width_`：
     - 将标记作为首个 `LayoutParagraph` 的前导 Run（普通列表项使用 GhostShapeRun + 后续块缩进 `marker_width_`；TaskList 使用带 `"[x] "`/`"[ ] "` alt-text 的普通 ShapeRun + `HangingIndent`）。
     - 若首个子节点为非段落块（如嵌套列表、代码块、表格、分割线），自动补齐占位首行段落以正确对齐标记。
   - 若自身无背景/边框，则标记为仅排版节点，将坐标偏移折叠给子节点。
3. **`LayoutQuote`（引用块）**：
   - 继承块级流式排版，保存 `MarkdownQuoteBorderLineStyle`（竖线宽度、颜色、渐变、圆角等）与 `quote_.block_` / `quote_.border_`。
   - 排版后直接生成一个带左引用线样式的 `RenderBlock` 包裹其全部子渲染节点（支持嵌套引用自动缩进叠加），**彻底删除旧版 `quote_range_ -> quote_borders_` Hack 与独立 `border_views_`！**
4. **`LayoutTable` / `LayoutTableRow` / `LayoutTableCell`（表格三层）**：
   - 保留完整结构化三层：`LayoutTable` -> `LayoutTableRow` -> `LayoutTableCell` -> `LayoutParagraph`。
   - **排版算法内聚在 `layout_table.cc`**：
     - Pass 1（列宽测算）：遍历所有 `LayoutTableCell` 的 `LayoutParagraph`，测算自然宽度与最小宽度，结合表格 `max_width` / `min_width` / `shrink` / `scroll_x` 规则分配每列宽度 `col_widths_[c]`。
     - Pass 2（单元格定宽排版与行高对齐）：以 `col_widths_[c]` 对每个 `LayoutTableCell` 执行定宽排版，汇总每行最大高度 `row_heights_[r]`，再依据 `v_align_`（Top/Center/Bottom）计算每个单元格内 `RenderParagraph` 的纵向偏移。
     - 溢出与 `max_lines` / `max_height` 截断：逐行累加行数与高度，超出时按现有语义标记 `full_filled_` 并终止后续行排版。
5. **`LayoutParagraph`（段落）**：
   - 覆盖 DOM 的 `kParagraph`、`kHeader`（H1-H6）、`kCodeBlock`（含 `scroll_x` 与矩形边框背景）、`kPlaceHolder`（块级替换视图）、以及表格单元格内部段落。
   - 持有段落级样式（行高、行高规则 `RulerType`、对齐、`last_line_align_`、`text_indent`、`hanging_indent`、`direction`、`word_break`、`overflow`、截断样式配置）、以及在样式匹配阶段收集的：
     - `links_`：`{url, char_start_in_para, char_count}`
     - `inline_borders_`：行内代码/带边框 `span` 的字符区间与边框背景样式
     - `style_overrides_`：支持 `ApplyStyleInRange` 记录的局部样式覆写区间
   - **排版算法内聚在 `layout_paragraph.cc`**：
     1. 依据当前可用宽度 `delegate_width`（注意：`scroll_x` 模式下委托测算使用容器可视宽度，正文使用无限/max_width 测算）解析所有 `LayoutPlaceholder` 子节点，调用 `MarkdownResourceLoader` 加载并测量 `MarkdownDrawable`（支持图片失败回退 Alt 文本段落、图片 + Caption 复合 Drawable、公式加载失败回退源码文本、InlineView、外部 ReplacementView）。
     2. 创建 `std::unique_ptr<TextParagraph>`，按序写入 `LayoutText` 与 `LayoutPlaceholder` 对应的 TextRun / ShapeRun / GhostShapeRun，应用 `style_overrides_`，同步记录 `char_start`、`char_count`、每个 ShapeRun 的 `alt_text` 与字符偏移，并更新全局字符游标。
     3. 解析截断配置（文本截断符或自定义截断视图 `truncation_delegate_`），调用 `TextLayoutEngine` 排版生成 `std::unique_ptr<TextLayoutRegion>`。
     4. 若发生溢出且需在前一段落补省略号（`ForceAppendEllipsis`），在提交给渲染树前直接对前一段重新以截断样式重排。
     5. 创建 `RenderParagraph`，将 `TextParagraph` 与 `TextLayoutRegion` 的 `std::unique_ptr` 所有权直接 `std::move` 移交。
6. **`LayoutText` & `LayoutPlaceholder`（内联 2 类）**：
   - `LayoutText`：保存合并后的 UTF-8 文本、解析完毕的 `InlineTextStyleSpec`（字体、字号、字重、斜体、前景色、背景色、装饰线、垂直对齐、基线偏移等）、以及源码区间 `source_range_`。
   - `LayoutPlaceholder`：通过 `PlaceholderKind` 枚举区分：
     - `kImage`（url、desire_width/height、alt_text、caption、image_style、embed_options）
     - `kInlineView`（id_selector、is_block、font_size）
     - `kFormula`（formula_text、delimiter_size、display_mode、font_size、color）
     - `kReplacement`（`void* ud`、node_id、font_size、is_block）
     - `kInlineSpace`（行内边框左右 padding 占位符）
     - `kListMarker`（列表项内置标记代理）
     - `kDoubleBracketRef`（`[[ref]]` 角标/引用渲染代理）

### 5.3 DOM -> 排版树的样式匹配与节点合并规则 (`LayoutTreeBuilder`)

`LayoutTreeBuilder` 深度优先遍历 `MarkdownDomNode` 树，维护样式继承栈：

1. **样式匹配**：按 DOM 节点类型、嵌套上下文（如 `Quote` 内段落、`OrderedList`/`UnorderedList` 内列表项与层级、`Header` 的 `hn_`、`TableCell` 的 `is_header_`、`InlineHtml` 的 `span class`）匹配 `MarkdownStyle`，计算最终盒模型样式与文本样式。
2. **排版无关节点合并**：
   - **内联层合并**：DOM 中的 `kBold`、`kItalic`、`kBoldItalic`、`kDelete`、`kInlineCode`、`kLink`、`kInlineHtml`、`kEscape`、`kHtmlEntity` 在排版树中**不产生容器节点**：
     - 它们仅修改当前内联样式栈或向所属 `LayoutParagraph` 注册元信息（`kLink` 注册 `LinkMeta`；`kInlineCode` / 带边框 `span` 在前后插入 `kInlineSpace` 占位并注册 `InlineBorderMeta`）。
     - 相邻的 `kRawText` / `kEscape` / `kHtmlEntity` / `kBreakLine` 若最终解析出的 `InlineTextStyleSpec` 完全一致，直接合并拼接为单个 `LayoutText` 节点，大幅减少节点数量与 TextRun 碎片。
   - **首尾间距清理**。开启 `trimParagraphSpaces` 时，构建完块树后从两端跳过空块，沿透明容器清理到各自首个需要绘制的块。保留根盒内边距和 `LayoutText` 中的原始空白。

### 5.4 分层脏标记与跨 Measure 缓存复用

在 `MarkdownViewMeasurer` 中维护分层脏位图（`uint32_t dirty_flags_`）：

| 触发变更的 API | 标记脏位 | Measure 执行动作 |
| --- | --- | --- |
| `SetContent` / `SetContentRange` / `SetParserType` / `SetSourceType` / `SetEnableSyntaxCompletion` / `SetTrimParagraphSpaces` | `kDirtyParse \| kDirtyStyle \| kDirtyLayout` | 全量：`Parse -> DOM -> LayoutTreeBuilder -> Layout -> RenderTree`（随后释放内置 DOM） |
| `SetStyle` / `SetContentID` | `kDirtyParse \| kDirtyStyle \| kDirtyLayout`（注：因不缓存内置 DOM，改样式触发重新解析构建排版树；若后续需要高频改样式可平滑扩展为保留 DOM） | 重建 `LayoutTree` -> `Layout` -> `RenderTree` |
| `width/height` 约束变化 / `SetMaxHeight` / `SetTextMaxLines` / `SetPaddings` / `SetEnableBreakAroundPunctuation` / `SetResourceLoader` | `kDirtyLayout` | **直接复用 `MarkdownLayoutTree`** -> 重新执行 `Layout()` -> 生成新 `RenderTree` |
| `OnImageLoaded(url)` / `OnFontLoaded(family, w, s)` | `kDirtyLayout`（同时按 url/font 精准失效对应 `LayoutPlaceholder` 缓存或字形缓存） | **直接复用 `MarkdownLayoutTree`** -> 仅重加载失效资源并重排 -> 生成新 `RenderTree` |
| `ApplyStyleInRange(style, start, end)` | 向 `LayoutTree` 写入局部样式覆写 + `kDirtyLayout` | **直接复用 `MarkdownLayoutTree`** -> 重建受影响段落并生成新 `RenderTree`（绝不就地修改已发布的 `RenderTree`！） |
| `SetTextAttachments` / `SetMarkdownEffect` | `kDirtyAttachments`（或 `kDirtyLayout`） | 复用 `LayoutTree` 重排或仅在生成 `RenderTree` 阶段重新解析 Attachments（无需重解析 Markdown） |

---

## 6. 渲染树设计与层级压缩 (`render/`)

### 6.1 最简 2 类节点模型

渲染树的两种具体节点 `RenderBlock` 和 `RenderParagraph` 都继承 `RenderNode`。节点由 `MarkdownRenderTree` 的节点池统一持有。构建时只在末尾追加子节点，因此子节点在父块中的下标保持稳定。通过父块和下标即可在常数时间内访问相邻节点。

```cpp
enum class RenderNodeType : uint8_t {
  kBlock = 0,
  kParagraph = 1,
};

class RenderNode {
 public:
  virtual ~RenderNode() = default;
  RenderNodeType GetType() const;
  const RenderBlock* GetParent() const;
  const RenderNode* GetChild(size_t index) const;

 private:
  int32_t index_in_parent_{0};
  const RenderBlock* parent_{nullptr};
  // 相对父 RenderBlock 的局部矩形，根节点相对页面原点
  RectF rect_{};
  PointF page_origin_{};
  Range char_range_{};
};
```

#### 1. `RenderBlock`（容器与视觉盒节点）

承载一切非纯文本的视觉与滚动/裁剪能力：

- **背景信息**：`background_color_`、可选 `std::shared_ptr<MarkdownBackgroundDrawable> background_drawable_`、`border_radius_`。
- **边框信息**：支持通用矩形/单边边框（`MarkdownBorder` + `MarkdownBorderStylePart`）与引用竖线样式（`std::optional<MarkdownQuoteBorderLineStyle>`），以及可选的四边独立线宽/颜色（用于表格外框、单元格网格线、表头分割线、水平分割线 `split`）。
- **水平滚动能力 (`scroll_x`)**：
  - `bool scroll_x_{false}`
  - `RectF viewport_rect_`（可视裁剪区）
  - `float content_width_{0}`（实际内容宽度，`max_scroll_offset = max(0, content_width - viewport_width)`）
  - `float scroll_x_offset_{0}`（**仅在渲染线程读写**，用于绘制平移、命中偏移与子视图滚动同步）
  - `uint32_t scroll_id_`（稳定滚动槽位标识，用于渲染线程切换渲染树时继承偏移量）
- **子节点**由 `std::vector<const RenderNode*> children_` 按绘制顺序保存。绘制和命中查询共用这份数组。纵向互不重叠的子节点支持按 Y 二分定位。表格行及有重叠的块逐个比较子节点。段落是叶子节点，无需分配子节点数组。

#### 2. `RenderParagraph`（文本段落渲染节点）

承载单个文本段落的全部渲染与查询数据：

- **独占 Textra 排版产物**：
  - `std::unique_ptr<TextParagraph> paragraph_`（由排版树 `std::move` 移交，渲染期只读）
  - `std::unique_ptr<TextLayoutRegion> layout_region_`（依赖同节点的 `paragraph_`，析构顺序保证先释放 `layout_region_` 再释放 `paragraph_`！）
- **段内渲染/查询快照数据**：
  - `std::vector<RenderInlineAttachment> inline_borders_`（本段内联代码/span 边框背景，已转换为段内相对字符区间）
  - `std::vector<RenderShapeAltText> shape_alt_texts_`（`{offset_in_para, alt_text}`，供选区复制/文本提取）
  - `std::vector<std::shared_ptr<MarkdownDrawable>> drawables_`（强引用本段所有内联图片、公式、InlineView、列表标记、ReplacementView，保证绘制与 `SetBounds` 期间存活）
  - `MarkdownTextOverflow overflow_`
  - `bool is_block_placeholder_{false}`（标识由块级替换视图包装成的单字符段落，用于排除文本选区或对齐计算）

### 6.2 仅排版节点折叠规则与双树映射表

在 `LayoutTree` 生成 `RenderTree` 时，遍历采用 **坐标累积传递 `(accumulated_x, accumulated_y)`**：
- 若某容器节点 `IsLayoutOnly() == true`（无背景、无边框、无引用线、无 `scroll_x`/裁剪、且非需要独立视觉框的容器），则 **不创建 `RenderBlock`**，直接把自身偏移叠加后递归生成其子节点的渲染节点并挂到当前最近的父 `RenderBlock` 下。
- 若存在 `RenderBlock`，子节点坐标相对该 `RenderBlock` 原点记录，同时缓存 `page_origin_`。

完整映射关系：

| 排版树节点 | 渲染树产物 | 折叠 / 视觉处理说明 |
| --- | --- | --- |
| `LayoutBlock` (Root) | `RenderBlock` (Root) | 始终作为 `MarkdownRenderTree` 根节点，记录页面 `layout_width/height`、`max_width/height`。 |
| `LayoutBlock` (普通容器 / List) | **通常折叠（不生成节点）** | 仅当配置了背景/边框/`scroll_x` 时才生成 `RenderBlock`；否则 margin/padding 直接折叠进子节点坐标。 |
| `LayoutBlock` (Split `---`) | `RenderBlock` (叶子节点) | 无子节点，仅携带顶部边框样式与 `rect_`。 |
| `LayoutListItem` | **通常折叠（不生成节点）** | 标记已嵌入首段 `LayoutParagraph`，自身偏移（含后续块 `marker_width_` 缩进）折叠进子节点；仅当自身带边框/背景时生成 `RenderBlock`。 |
| `LayoutQuote` | `RenderBlock` | 携带左侧引用线样式（及可选背景），包裹其内部全部子渲染节点；彻底消除旧 `quote_borders_` 独立层。 |
| `LayoutTable` | `RenderBlock` (`kTable`) | 承载表格外框/圆角/外背景及 `scroll_x_` 裁剪滚动视口。 |
| `LayoutTableRow` | `RenderBlock` (`kTableRow`) | 承载行高矩形、奇偶行/表头行背景、行底部分割线，以及 `[char_start, char_count]`（供打字机按行渐进显隐与外框高度裁剪）。 |
| `LayoutTableCell` | `RenderBlock` (`kTableCell`)（无独立背景/边框时可折叠，保留单元格内 `RenderParagraph`） | 若单元格有独立边框/背景则生成 `RenderBlock`；其内嵌 `RenderParagraph` 携带按 `v_align_` 计算后的 `rect_`。 |
| `LayoutParagraph` | `RenderParagraph`（若带块级边框/背景/CodeBlock `scroll_x`，外包一层 `RenderBlock`） | `RenderParagraph` 专注文本段落本身；代码块边框、背景、`scroll_x` 统一复用 `RenderBlock` 能力，避免职责重复。 |
| `LayoutText` / `LayoutPlaceholder` | **全部收口进 `RenderParagraph`** | 不生成独立渲染节点，转为 `TextParagraph` 内的 TextRun/ShapeRun 以及 `RenderParagraph` 与快照上的资源表。 |

### 6.3 渲染树根快照 (`RenderDocumentSnapshot`)

为保证渲染线程与外部调用 `MarkdownView` 查询方法时 **100% 不触碰排版树或 `MarkdownDocument`**，`MarkdownRenderTree` 在生成时一次性打包以下只读快照：

| 快照字段 | 消费方（全部在渲染线程） |
| --- | --- |
| `layout_width_`, `layout_height_`, `max_width_`, `max_height_`, `line_count_`, `total_char_count_`, `full_filled_` | `MarkdownViewRenderer`、可见区域裁剪、选区上限 |
| `std::string content_`, `std::string content_id_` | `GetContent()`, `GetContentID()` |
| `std::vector<RenderLinkSnapshot> links_` (`url`, `content` 预提取或通过 `RenderParagraph` 读取, `char_start`, `char_count`) | `GetLinkUrl()`, `GetLinkContent()`, `GetLinkBoundingRect()`, `OnTap`, `UpdateExposure` |
| `std::vector<RenderImageSnapshot> images_` (`url`, `char_index`, `origin`, `bounds`, `std::shared_ptr<MarkdownDrawable>`) | `GetAllImageUrl()`, `GetImageByTouchPosition`, `UpdateExposure`, `SetBounds`, `RemoveUnusedViews` |
| `std::vector<RenderInlineViewSnapshot> inline_views_` (`id`, `char_index`, `is_block`, `origin`, `bounds`, `std::shared_ptr<MarkdownDrawable>`) | `SetBounds`, `RemoveUnusedViews`, 滚动区更新子视图位置 |
| `RenderTruncationSnapshot truncation_` (`std::shared_ptr<MarkdownDrawable>`, `origin`, `bounds`) | `SetBounds`, `RemoveUnusedViews` |
| `RenderTypewriterSnapshot typewriter_` (`MarkdownTypewriterCursorStyle`, `std::shared_ptr<MarkdownDrawable> custom_cursor`, `std::shared_ptr<MarkdownDrawable> default_cursor`) | `RenderTypewriterDrawer` 绘制与光标 `SetBounds`（**零 `ResourceLoader` 调用！**） |
| `std::vector<RenderAttachment> attachments_` & `border_attachments_`（`kSource` 索引已在生成期全部归一化为 `kParsedContent` 索引） | `RenderDrawer` 背景/前景层绘制、`GetTextClickRangeByTouchPosition` |
| `std::vector<std::pair<Range, Range>> source_char_map_` | `CharOffsetToSourceOffset()`, `SourceOffsetToCharOffset()` |
| `std::unordered_map<MarkdownSyntaxType, std::vector<Range>> syntax_source_ranges_` | `GetSyntaxSourceRanges(tag)` |
| `std::vector<RenderBlock*> scroll_x_blocks_` | `MarkdownViewGesture` 水平滚动命中与 `MarkdownViewRenderer` 切换渲染树时的 `scroll_x` 状态迁移 |
| `std::vector<RenderNode*> top_level_regions_`（即 `root_` 的直接子节点索引表，按 Y 轴单调有序） | 二分查找可见区（`enable_region_view` 分片视图复用、可见性曝光、打字机脏分片通知） |

### 6.4 统一绘制、打字机、选区与 `enable_region_view`

1. **`RenderDrawer`（统一递归绘制器）**：
   - `DrawTree(const MarkdownRenderTree&)`：从 `root_` 递归遍历；对 `RenderBlock` 依次执行背景 -> 裁剪/滚动平移（`scroll_x`） -> 递归绘制子节点 -> 边框/引用线；对 `RenderParagraph` 绘制背景层内联边框 -> `TextLayoutDrawer` 绘制段落 -> 前景层内联边框；并在整树/分片维度绘制背景/前景层 `attachments_`。
   - `DrawTopLevelNode(const MarkdownRenderTree&, uint32_t index)`：直接绘制 `top_level_regions_[index]`，平移 `-node->rect_.GetLeft(), -node->rect_.GetTop()`，完美替代原 `DrawRegion`，且不再需要单独的 `DrawQuoteBorder` 与 `border_views_`！
2. **`RenderTypewriterDrawer`（继承 `RenderDrawer`）**：
   - 依赖每个 `RenderNode` 自带的 `[char_start_, char_count_]`：
     - 若 `node->char_start_ >= max_char_count_`，整棵子树直接跳过（包括表格未显示的行 `RenderBlock(kTableRow)`！）。
     - 若 `RenderBlock(kTable)` 存在部分隐藏行，按最后一个可见 `RenderBlock(kTableRow)` 的底边动态收敛表格外框高度。
     - 若 `RenderParagraph` 跨过 `max_char_count_`，调用 `TextLayoutDrawer` 的截断字符数绘制接口，并在末端绘制预打包在 `RenderTypewriterSnapshot` 中的光标（自定义光标或默认光标）。
3. **`RenderSelection`（统一选区与命中查询）**：
   - 替换原 `MarkdownSelection` 中针对 `ParagraphRegion` 与 `TableRegion` 的两套分支逻辑：
     - **坐标命中 (`GetCharRangeByPoint`)**：沿 `RenderNode` 树向下查找包含点 `p`（或纵轴最近）的节点；遇到 `scroll_x` 的 `RenderBlock` 自动扣除 `scroll_x_offset_`；递归直至叶子 `RenderParagraph`，调用 `TextLayoutRegion` / `TextLine::GetCharPosByCoordinateX`。
     - **字符区间求选区矩形 (`GetSelectionRectByCharPos`)**：利用每个节点的 `[char_start_, char_count_]` 剪枝递归收集所有相交 `RenderParagraph` 的行矩形，并在穿过 `scroll_x` 的 `RenderBlock` 时统一应用平移与 `viewport_rect_` 裁剪。
     - **字符区间提取文本 (`GetContentByCharPos`)**：按中序遍历相交的 `RenderParagraph`，结合 `shape_alt_texts_` 拼接返回，行/单元格/段落间自动补齐分隔符。
4. **`enable_region_view`（区域子视图虚拟化）**：
   - 以 `top_level_regions_`（即 `root_` 的直接子节点）为虚拟化复用单位；若某顶层节点是 `scroll_x` 的 `RenderBlock`，使用 `CreateScrollXRegionView()`，否则使用 `CreateRegionSubView()`。
   - 由于 `top_level_regions_` 按 Y 单调不重叠，视口可见区间与动画步进变更区间均可直接 O(log N) 二分查找。

---

## 7. 严格双线程隔离与单向数据流协议

### 7.1 线程所有权与零交互契约

```mermaid
sequenceDiagram
    participant LT as 排版线程 (Layout Thread)
    participant Bundle as RendererBundle (Mutex)
    participant RT as 渲染线程 (Render Thread)

    Note over LT: 持有 MarkdownViewMeasurer<br/>MarkdownLayoutTree<br/>MarkdownViewAnimator<br/>LayoutAnimationMetrics + LayoutAlignList

    LT->>LT: OnMeasure(spec)
    LT->>LT: LayoutTree::Layout() -> 生成全新 RenderTree<br/>(TextParagraph/LayoutRegion 独占 move 入 RenderTree)
    LT->>LT: 提取纯值 LayoutAnimationMetrics + LayoutAlignList
    LT->>Bundle: PublishRendererBundle(std::move(new_render_tree), anim_state...)
    Note over LT: 排版线程立即释放对 RenderTree 的所有引用!<br/>此后永不读取或写入该 RenderTree

    LT->>LT: Align(x, y): 仅遍历 LayoutAlignList (含 InlineView/Image/Truncation/CustomCursor)
    LT->>LT: OnLayoutFrame(ts): Animator 查 LayoutAnimationMetrics 计算动态高度

    RT->>Bundle: ConsumeRendererBundleIfNeeded()
    Bundle-->>RT: 移交 new_render_tree 所有权给渲染线程
    RT->>RT: 1. 从 old_render_tree 迁移 scroll_x_offset_ 到 new_render_tree
    RT->>RT: 2. 对比新旧 RenderTree 的 Drawable/View 集合 -> RemoveUnusedViews()
    RT->>RT: 3. 对新 RenderTree 内所有 Image/InlineView/Truncation/Cursor 执行 SetBounds()
    RT->>RT: 4. RebindRegionViews() + UpdateExposure() + Draw()
```

### 7.2 关键跨线程边界问题与解决方案

1. **排版线程打字机动态高度 & `Align()`（零回读渲染树）**：
   - 在生成 `MarkdownRenderTree` 的收尾阶段（仍处于排版线程且尚未发布），同步提取两份轻量纯值结构留在排版线程：
     - **`LayoutAnimationMetrics`**：
       - `total_char_count_`
       - `std::vector<int32_t> line_end_char_indices_`（供 `kLineExpand`）
       - `std::vector<LineStepMetric> lines_`（每行记录 `{char_start, char_end, line_top, line_bottom, line_right, baseline, region_bottom}`，按 `char_end` 单调有序）
       - `SizeF custom_cursor_size_` 与 `MarkdownVerticalAlign custom_cursor_align_`
       - 排版线程在后续动画帧 `OnMeasure` 中，仅需对 `lines_` 做 O(log L) 二分即可算出任意 `animation_step` 对应的 `typewriter_height` 与 `custom_cursor_position_`，**不再在排版线程构造 `MarkdownCharTypewriterDrawer`、也不再持有任何渲染树引用！**
     - **`LayoutAlignList`**：
       - 保存需要参与 `Align()` 的 `std::vector<LayoutAlignItem>`（包含所有普通内联视图、图片、**自定义截断视图 `truncation_delegate_`** 及各自预计算坐标，另加 `custom_typewriter_cursor_` 弱/共享引用）。
       - **特别注意**：严格覆盖 `truncation_delegate_` 的截断末行坐标，确保 `MarkdownViewMeasurerTest.AlignCustomTruncationViewAtLastLineEnd` 行为完全一致。
2. **`scroll_x_offset_` 状态迁移（纯渲染线程闭环）**：
   - `scroll_x_offset_` 仅存在于 `RenderBlock` 中，由 `MarkdownViewGesture` 在渲染线程手势拖动时更新。
   - 当 `MarkdownViewRenderer` 在渲染线程切换为新 `MarkdownRenderTree` 时，遍历旧渲染树的 `scroll_x_blocks_`（按 `scroll_id_` / 顺序槽位匹配），将有效的 `scroll_x_offset_` 迁移并 clamp 到新渲染树对应的 `RenderBlock` 中，同时刷新该滚动块内子视图的 `SetBounds`。
   - 彻底消除旧版 `MarkdownDocument::InheritState` 的跨线程竞态。
3. **旧平台子视图回收 `RemoveUnusedViews`（移至渲染线程）**：
   - 此前 `RemoveUnusedViews` 在排版线程的 `OnMeasure` 中调用 `handle_->RemoveSubView(view)`，可能导致渲染线程正在绘制的旧视图被提前移除。
   - 重构后，在渲染线程消费新 `RenderTree` 并替换旧 `RenderTree` 时，对比新旧 `RenderDocumentSnapshot` 中的视图集合（`images_`、`inline_views_`、`truncation_`），将不再被新渲染树使用的 `MarkdownPlatformView*` 从 `handle_` 移除。
4. **`MarkdownDrawable` 的线程使用约定**：
   - `Measure()` 与 `Align()`：仅在排版线程调用。
   - `SetBounds()` 与 `Draw()`：仅在渲染线程调用。
   - 排版期加载出的 `MarkdownDrawable` 在写入 `RenderTree` 后，排版线程不再修改其渲染状态；若后续重排需要重新 `Measure` 同一资源句柄（例如宽度变化），仅当该 `MarkdownDrawable` 支持无状态重测或按需创建轻量代理实例（对于有内部 `measure_result_` 状态且可能被旧渲染树读取的 Drawable，在 `use_count() > 1` 时重新请求或将测量结果外置于 `RunDelegateBridge` 值对象中，避免 `Measure()` 写入 `measure_result_` 与渲染线程读 `GetAdvance()` 冲突！）。
   - **关键细节**：`RunDelegateBridge` 在构造 `TextParagraph` 时直接拷贝当次 `MeasureResult {width, height, baseline}` 的值副本，渲染树 `RenderImageSnapshot` / `RenderInlineViewSnapshot` 也直接拷贝 `bounds_` 值副本，从而彻底阻断 `MarkdownDrawable::measure_result_` 的跨线程读写竞争！

---

## 8. 分阶段实施计划与验证方案

为降低重构风险、确保每个阶段均可编译并通过持续集成门禁，建议按 7 个阶段渐进落地：

### Phase 0：基准基线与测试护栏
- 运行 `source tools/envsetup.sh`、`./hab sync . --target testing` 及 `markdown/tools/run_unittests.sh`，记录全部现有单测与 28 组 `frame_driven_tests` 基线结果。
- 补齐关键边界回归用例（嵌套引用、复杂表格+`scroll_x`+打字机、自定义截断视图 `AlignCustomTruncationViewAtLastLineEnd`、双线程并发 Measure/Draw 压力测试）。

### Phase 1：升级 Textra 主线依赖 & 搭建 `text/` C API 封装层
- 更新 `DEPS.testing` 中 `lynx-textra` 至最新 `main` commit，同步 `mock_textra/CMakeLists.txt`。
- 实现 `markdown/include/markdown/text/` 与 `markdown/src/markdown/text/` 全套 RAII 封装类与 `MarkdownCanvas` / `MarkdownDrawable` 新抽象。
- 适配 `testing/markdown/mock_platform/`（`MockMarkdownCanvas`、`MockRunDelegate`、`MarkdownTestsPlatform`）至新 `text/` 接口。
- **验收**：`text/` 单元测试通过（C API 创建/排版/截断/绘制/选区查询/内存无泄漏）。

### Phase 2：上游解析器统一收敛到 DOM 树 (`parser/`)
- 补齐 `MarkdownDomNode` 字段（公式、内联视图/角标、源码区间）。
- 将内置 `MarkdownParserEmbed`（Discount）与 `ParsePlainText` 改造为产出 `MarkdownDomNode` 树。
- **验收**：DOM 解析单测 + `markdown_inline_parser_tests` + `markdown_parity_tests` 全绿，验证内置解析与外部 DOM 解析产出等价结构。

### Phase 3：实现排版树 (`layout/`) 与渲染树 (`render/`) 核心
- 实现 `MarkdownLayoutTree`、`LayoutNode` 及 7 类 Block + 2 类 Inline 节点与内聚排版算法。
- 实现 `LayoutTreeBuilder`（样式匹配 + 排版无关节点合并 + 空段落/空白裁剪）。
- 实现 `MarkdownRenderTree`、`RenderBlock`、`RenderParagraph`、仅排版节点折叠逻辑、`RenderDocumentSnapshot`、以及 `LayoutAnimationMetrics` / `LayoutAlignList` 提取。
- **验收**：新增专项单测覆盖节点池内存释放、仅排版节点折叠层级验证、表格双遍排版、引用边框、懒加载占位、Textra `Paragraph` 独占转移与无跨线程引用断言。

### Phase 4：实现新绘制/打字机/选区 (`render/`) 并切换 `view/` 双线程编排
- 实现 `RenderDrawer`、`RenderTypewriterDrawer`、`RenderSelection`、`RenderAttachment`。
- 改造 `MarkdownViewMeasurer`（持有 `MarkdownLayoutTree` + 分层脏标记）、`MarkdownViewRenderer`（持有 `MarkdownRenderTree` + 顶层子节点 `RegionView` 虚拟化 + 渲染线程 `scroll_x` 迁移 + `RemoveUnusedViews`）、`MarkdownViewGesture`、`MarkdownView`。
- **验收**：全部 `single_point_tests`（含 `AlignCustomTruncationViewAtLastLineEnd`）与 28 组 `frame_driven_tests` 黄金快照全量通过；在 TSAN / 多线程并发压测下连续并发 `OnMeasure`/`OnLayoutFrame` 与 `Draw`/`OnRendererFrame`/`OnPan` 零数据竞争。

### Phase 5：清理旧体系 (`element/` & `draw/`)
- 移除废弃的 `MarkdownDocument`、`MarkdownElement`、`MarkdownPage`、`MarkdownPageRegion`、`MarkdownTableRegion`、`MarkdownDrawer`、`MarkdownLayout` 及旧 `markdown_textlayout_headers.h`。
- 整理 `markdown/src/CMakeLists.txt` 与公共头文件导出清单 `markdown/include/markdown/markdown.h`。
- 运行 `markdown/tools/format.sh`、`markdown/tools/check.sh` 与 `markdown/tools/run_unittests.sh`。

### Phase 6：全平台适配与包依赖更新
- **Android**：更新 `MarkdownJavaCanvasHelper`、`AndroidMarkdownPlatform`、`AndroidMarkdownMeasurer`、`AndroidServalMarkdownView`，升级 `build.gradle` 中 Textra 依赖并执行 `markdown/tools/android_build.sh`。
- **iOS**：更新 `MarkdownCanvasIOS`、`IOSMarkdownPlatform`、`ServalMarkdown.podspec`（同步更新 `source_files` 新增 `text/`、`render/` 并移除已删目录），执行 `markdown/tools/ios_build.sh`。
- **Harmony**：更新 `HarmonyMarkdownCanvas`、`HarmonyMarkdownPlatform`、`harmony/serval_markdown/CMakeLists.txt` 及 `oh-package.json5` 中的 `"@lynx/lynxtextra"` 版本（严格保持 OHPM 依赖与 `find_package(lynxtextra CONFIG)` 约定），使用 `cd markdown/example/harmony && ohpm install && python3 scripts/build.py --modules serval_markdown` 验证构建。
- **macOS / Skity Demo**：更新 Skity Canvas 适配层与 `markdown/tools/macos_build.sh`。

---

## 9. 核心风险与规避措施

| 风险点 | 潜在影响 | 规避措施 |
| --- | --- | --- |
| **Textra C API 功能缺口** | 现有部分特性（如 `AddGhostShapeRun`、精确 `RulerType`、`ApplyStyleInRange`、局部片段绘制、自定义截断 RunDelegate）若在新主线 C API 中签名不同或缺失，会阻塞迁移 | Phase 1 第一步先盘点 Textra 最新 `main` 分支 C API 头文件清单，建立逐项 API 映射表；若有缺口优先向 Textra 主线补充 C API 或在 `text/` 适配层显式隔离。 |
| **2 类渲染节点表达表格的边界细节** | 表格外框圆角裁剪、奇偶行/表头背景、单元格边框去重（避免相邻单元格双倍线宽）、打字机模式下未完全显示表格时的动态高度与外框收敛 | 在 `RenderBlock` 上增加轻量 `RenderSemanticHint`（`kTable`/`kTableRow`/`kTableCell`）及边级绘制掩码（`border_edges_mask`），使表格绘制与普通 `RenderBlock` 共享同一套绘制管线同时精准还原像素细节。 |
| **`MarkdownDrawable::measure_result_` 跨线程复用竞态** | 排版树缓存并重用 `MarkdownDrawable` 重测时若写入成员变量，而旧渲染树仍在读取 `GetAdvance()`，会产生竞态 | 排版期写入 `RunDelegateBridge` 与渲染快照的尺寸/包围盒全部采用值拷贝（`MeasureResult` / `RectF`）；渲染线程 `Draw` 与 `SetBounds` 仅读取值拷贝，不读排版侧可变测量缓存。 |
| **黄金快照像素/坐标微小漂移** | 统一 DOM 路径 + 真正块级 `LayoutQuote` / `LayoutTable` 排版后，个别 margin 折叠或空段落行为可能与旧 `MakeElementPlain` 有细微差异 | 在 Phase 2/Phase 4 对比全部 28 组 `frame_driven_tests` 的 `ground_truth.json`，逐项区分「需严格对齐的回归」与「旧 Hack 修复带来的合理改进」。 |
| **外部自定义 `MarkdownParser` 生命周期** | 外部 Parser 的 `kPlaceHolder` 节点可能携带仅在 Parser 存活期有效的 `void* ud` | `MarkdownLayoutTree` 通过 `std::shared_ptr<MarkdownParser>` 托管外部 Parser 生命周期，直到该 `LayoutTree` 销毁，确保跨 Measure 重排时 `ud` 始终合法。 |

# 新 layout/render tree 迁移缺口

检查日期：2026-11-09。

本文记录 `MarkdownLayoutNode` / `MarkdownRenderNode` 相对于旧
`MarkdownDocument`、`MarkdownPage`、`MarkdownLayout`、`MarkdownDrawer` 和
`MarkdownSelection` 链路的剩余缺口，作为后续迁移清单。结论来自当前代码的静态核对。

“底层已有”表示可以通过新树接口完成布局、绘制或几何查询；“尚未接入”表示生产
View 仍通过旧 Document 调用这项能力。后续完成一项迁移时，应同步更新本清单及其代码依据。
新树的使用方式和线程约定见 [README](README.md)。

当前底层已有的能力包括：

- 段落、列表、表格和 quote 的布局及绘制；盒模型、横向/纵向排列和 margin 折叠。
- 最大行数、高度约束、clip/ellipsis 截断，以及通过 paragraph 配置的自定义 ellipsis delegate。
- 节点移动、视口裁剪、横向滚动及对应的文字几何查询。
- 重建 render tree 后按稳定的节点 sign 恢复横向滚动位置，并按新视口限幅。
- 字符、词、句、段落命中，选区矩形、普通文本提取和行尾字符索引。
- 逐行文本、行号与字符索引互查，以及跟随渲染坐标和裁剪的选区整体包围盒。
- 源码与解析后字符索引互查、按块语法查询源码范围，以及源码附件范围转换。
- 按字符预算绘制、表格逐行显现、动画高度与光标位置计算，以及光标绘制。
- 节点文本附件、根节点全局附件、节点装饰和 quote 复杂边框附件；前景/背景层、渐变和虚线。
- paragraph 内 shape run / drawable 的布局和绘制。
- 文档级链接、图片元数据登记及枚举；点击和可视区域查询沿用旧 Document 的字符范围逻辑。
- 在 paragraph 节点登记替代文本，并在复制时替换 shape run、block view 等占位字符。
- 在现有 render tree 按字符范围更新绘制样式，保留既有布局和字形。
- Inline/Block View 登记、按 ID 定位和枚举、动画显隐及移动/滚动后的 bounds 更新；自定义截断 view 单独登记并定位。

附件沿用旧版绘制方式：所属节点查询行矩形，再调用 `DrawOnMultiLines()`，使用所属节点
当前的 canvas 裁剪。点击查询按字符索引和添加顺序匹配带 `id` 的附件。这些行为是当前约定。

G1（源码索引映射）底层已完成。DOM 转换按实际生成的字符登记映射，保留代码块、
引用、有序列表、无序列表和表格的源码范围。Document 与 render owner 使用同一套
双向查询和区间边界规则。发布时可用 `SetSourceMap(document.GetSourceMap())`
保存完整快照，布局截断和 Document 重解析均不影响快照。附件解析可直接使用该快照，
将 `kSource` 范围转换为所属节点的局部字符范围。
[源码映射](../parser/markdown_source_map.h)、[DOM 转换测试](../../../testing/markdown/single_point_tests/markdown_converter_tests.cc)、
[边界与附件测试](../../../testing/markdown/single_point_tests/markdown_render_semantic_tests.cc)

G2（链接、图片语义查询）底层已完成：[Render owner](markdown_render_node_owner.h)
提供 `Link` / `Image` 值记录、`AddLink()` / `AddImage()`、`GetLinks()` /
`GetImages()` / `GetAllImageUrl()`，以及点击和可视区域查询。记录使用绝对字符索引，
链接范围为 exclusive end，图片占一个字符；图片资源由 shared pointer 保持生命周期。
[查询实现](../../../src/markdown/render/markdown_render_node_owner.cc) 沿用旧 Document 逻辑：
点击按命中的字符索引匹配，区域查询按左上角与右下角命中形成的字符范围筛选，
不额外检查可见矩形或区域面积。点击返回 const 元数据指针。
DOM 到 owner 的自动登记和生产调用方接入仍归 I1–I2。

G3（Inline/Block View 管理）底层已完成：[Render owner](markdown_render_node_owner.h)
提供 `InlineView` 登记、按 ID 定位和枚举、`GetVisibleInlineViews()`、
`AlignChildViews()` 和按子树/动画预算更新的平台 bounds。
`SetTruncationView()` 单独登记自定义截断 view；[Layout paragraph](../layout/markdown_layout_paragraph.h)
在排版交接时把实际截断位置及所属 render paragraph 直接登记到 owner。
定位按保存的局部位置和当前节点坐标换算，跟随移动与滚动，查询不遍历树。
[回归测试](../../../testing/markdown/single_point_tests/markdown_render_view_tests.cc) 覆盖普通/块视图、
动画、子树 bounds 和最后一行末尾的自定义截断位置。生产登记和调用方接入仍归 I1–I2。

G4（带替代文本的复制）底层已完成：[Layout paragraph](../layout/markdown_layout_paragraph.h)
和 [Render paragraph](markdown_render_paragraph.h) 分别保存段落相对字符索引与替代文本，
`TakeRenderTree()` 按值复制对应段落的数据。[段落文本提取](../../../src/markdown/render/markdown_render_paragraph.cc)
沿用旧的一字符替换规则，直接遍历本段落的替换记录。
空替代文本删除占位字符，复制范围使用原始字符索引，段落换行和表格分隔保持现有行为。
生产 converter 的替代文本登记仍归 I1。

G5（范围样式更新）底层已完成：[Render node](markdown_render_node.h) 的
`ApplyStyleInRange(const tttext::Style&, Range)` 按绝对字符范围分发更新，
[Render paragraph](markdown_render_paragraph.h) 将样式直接写入 paragraph 对应范围。
[实现](../../../src/markdown/render/markdown_render_paragraph.cc) 沿用 Textra 的样式范围更新，
后续绘制直接读取更新后的 paragraph 样式，不重新排版或发布新树。
颜色、背景和装饰等绘制属性生效；已有字形、行布局及几何查询保持不变。
共享同一 paragraph 的 render tree 会观察到相同的样式更新；更新与绘制在 render
线程执行，生产 View 的调用方接入仍归 I2。

G6（重建后的滚动状态继承）底层已完成。[Render owner](markdown_render_node_owner.h)
的 `GetScrollState()` 保存当前根子树内的局部横向偏移，`ApplyScrollState()`
按新旧树可滚动节点中均唯一的非零 sign 匹配。恢复时复用 `SetScrollXOffset()`
按新滚动范围限幅并更新后代坐标。[回归测试](../../../testing/markdown/single_point_tests/markdown_render_tree_tests.cc)
覆盖节点重排、嵌套滚动、视口变化和重复 sign。转换器分配稳定 sign 与生产 View
替换 render owner 时恢复快照分别归 I1 和 I2。

G7（辅助查询接口）底层已完成。布局完成后可调用 `GetLineTexts()`、
`GetCharIndexByLineIndex()` 和 `GetLineIndexByCharIndex()`。表格按行计数，
中间行尾索引归前一行，最终行尾索引对应总行数。[Layout node](../layout/markdown_layout_node.h)

渲染端的 `GetSelectionClosedRectByCharPos()` 对指定类型和坐标系的选区矩形取并集。
生产测量和手势调用方的接入归 I2。[Render node](markdown_render_node.h)、
[行查询测试](../../../testing/markdown/single_point_tests/markdown_layout_animation_tests.cc)、
[选区测试](../../../testing/markdown/single_point_tests/markdown_render_scroll_tests.cc)

生产链路的接入缺口如下。底层能力完成后，仍需要更新这些调用方。

| 编号 | 缺口 | 当前情况与待补内容 | 代码依据 |
| --- | --- | --- | --- |
| I1 | DOM 到新 layout tree 的转换 | 当前 converter 仍构造旧 Document/Element。需要生成新 layout 节点和 paragraph，应用样式、装配资源，并把附件归属及语义数据接到新树使用的适配层。现有 `attachments` / `effect` 属性也仍装配到旧 Page。 | [解析转换](../../../src/markdown/parser/markdown_parser.cc) 的 `ConvertDomTree()`、`MarkdownConverter`；[View](../../../src/markdown/view/markdown_view.cc) 的 `UpdateTextAttachments()`。 |
| I2 | View 测量、渲染、交互与线程交接 | `MarkdownViewMeasurer` 仍调用旧 `MarkdownLayout`；`RendererBundle` 仍传递 `MarkdownDocument`。需要接入新树 owner，并把手势、选择手柄、动画控制、曝光和事件回调连接到新数据及几何查询。上述交互组件已有实现，可逐项适配。 | [Measurer](../../../src/markdown/view/markdown_view_measurer.cc) 的 `Measure()`；[View](../view/markdown_view.h) 的 `RendererBundle`；[Renderer](../../../src/markdown/view/markdown_view_renderer.cc)；[Gesture](../../../src/markdown/view/markdown_view_gesture.cc)。 |
| I3 | 可见区域管理与局部重绘 | 旧 Renderer 提供 region view 回收、可见区域筛选和动画变化区域重绘。新树已有节点绘制和几何查询，尚未迁移对应的调度及平台 view 管理。 | [Renderer](../../../src/markdown/view/markdown_view_renderer.cc) 的 `UpdateVisibleRegionViews()`、`UpdateRegionViewsByAnimationStep()`；[Document](../../../src/markdown/element/markdown_document.cc) 的 `GetChangedRegionsWhenAnimationUpdated()`、`GetShowedRegions()`、`GetShowedExtraContents()`。 |

建议按以下顺序推进；这是迁移建议，尚未开始的项目均保留为待办。

1. [x] 完成 G1–G7 的底层数据和查询能力。
2. [ ] 接通 I1：DOM 转换、样式和资源装配，以及附件属性接入。
3. [ ] 接通 I2，在生产 View 中接入交互、线程交接、G5 范围样式更新和 G6 滚动状态继承。
4. [ ] 补齐 I3 的可见区域调度和局部重绘。

语义索引、资源登记和状态迁移建议由文档级适配层组织。layout 节点继续负责布局与动画几何，
render 节点负责绘制、滚动状态和几何查询。自定义截断 view 应与普通 inline view 分别处理；
迁移子视图对齐时，应覆盖 `MarkdownViewMeasurerTest.AlignCustomTruncationViewAtLastLineEnd`
对应的最后一行末尾位置回归。

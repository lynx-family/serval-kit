# G21 块视图占满外部传入的排版宽度

实现说明 · 基于 `03e4270` 及 G21 改动 · [能力对照](markdown_document_tree_capabilities.md#group-g) · [资源与子视图定位](layout_render_tree_refactor_design_v2.md#resources)

**宿主按传给 `MarkdownLayoutTree::Layout` 的宽度测量 `blockview://`，Textra 按当前正文列宽为它预留一行。** 横向从 `Align(origin)` 的 `origin.x_` 开始，覆盖根节点左右的 margin 和 padding。纵向位置跟随所在行。列表、引用和段落的缩进只影响正文。视图在原段落中仍占一个字符，保留源码范围和前缀绘制顺序。

## 宽度和位置

以列表已有一行正文、下一行放置块视图为例。假设宿主分配 370 px，根节点左右 margin 分别为 3 和 7 px，左右 padding 分别为 16 和 24 px。引用再扣左 12、右 8 px，两级列表的标记列分别占 20 和 24 px。以下区间都采用页面坐标，右端不包含在内。

| 对象 | 横向区间 | 宽度 | 用途 |
| --- | --- | ---: | --- |
| 根节点边框盒 | [3, 363) | 360 | 根节点扣除左右 margin 后的范围 |
| 根内容区 | [19, 339) | 320 | 扣除左右 padding 后的正文区域 |
| 引用正文 | [31, 331) | 300 | 引用内普通段落排版 |
| 两级列表正文 | [75, 331) | 256 | 普通文字、图片和 `inlineview://` 的可用宽度 |
| 块视图的行内占位 | [75, 331) | 256 | Textra 断行和字符定位 |
| 块视图本身 | [0, 370) | 370 | 宿主测量、定位和画布绘制 |

若传入 `Align({100, 50})`，块视图在宿主中的横向范围为 [100, 470)，段落正文为 [175, 431)。画布按页面坐标绘制，块视图仍从 0 开始。

当外部宽度为 300 px，根节点的 `max_width_` 为 200 px，左 padding 为 5 px，其他间距为零时，根节点边框盒宽 205 px，块视图仍宽 300 px。

## 哪些视图使用通栏宽度

[MarkdownLayoutTreeBuilder::AppendPlaceholder](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L238) 在创建占位节点前，将列表项首行起始和表格单元格内的 `blockview://` 转成 `InlineView`，设置 `is_block_ = false`。原始 DOM 保持不变。后续排版直接使用节点上的标记。转换后的视图使用 `MarkdownInlineViewWrapper`、局部宽度和 `kAtMost` 测量，计入普通对象对齐，不生成块视图矩形。

| 场景 | 排法 |
| --- | --- |
| 列表项首行起始的 `blockview://` | 当作行内视图，和标记共享首行。标记在右侧时也按实际正文列定位。 |
| 表头和正文单元格中的 `blockview://` | 当作行内视图，预排按单元格上限，复排按定宽后的内容宽度。只对齐最终排入的对象。 |
| 其他 `blockview://`，包括已有正文的列表项后续行 | 按外部传入的宽度加载和定宽测量，在本段保留一个字符。 |
| `inlineview://`、外部 `Replacement`、图片和公式 | 保持各自原有的测量规则。 |

[StartsListItem](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L151) 沿父节点查找列表标记，支持首段嵌在引用中的情况。段首间距和双中括号引用不占字符。若视图之前已有文字或其他占字符的对象，或列表项中已有正文段落，该视图仍按块级排版。

## 从排版到渲染

每轮排版后，先调用 `Align` 定位块视图，再调用 `BuildRenderTree` 传递已记录的矩形。

```cpp
tree->Layout({width, height, max_lines, context});
tree->Align({left, top});
auto render = tree->BuildRenderTree();
```

1. **排版。** [MarkdownLayoutTree::Layout](../src/markdown/layout/markdown_layout_tree.cc#L16) 把传入的 `width_` 保存到 `LayoutConstraints::block_view_width_`。根节点和子块的间距及 `max_width_` 只影响局部 `width_`。块视图按通栏宽度调用 [LoadInlineView](../src/markdown/layout/markdown_layout_inline.cc#L135) 和 [Measure](../src/markdown/layout/markdown_layout_inline.cc#L29)，宿主使用 `kDefinite`。Textra 收到的占位宽度为正文列宽，高度和基线取自宿主。根盒仍受自身的 `max_width_` 限制，块视图可以超出根盒。
2. **对齐。** [Align](../src/markdown/layout/markdown_layout_tree.cc#L27) 传入文档在宿主中的绝对原点，递归时保持该参数不变。[各块](../src/markdown/layout/markdown_layout_block.cc#L43)将自身 `border_rect_` 的左上角加到父节点的边框盒原点上。根节点以文档原点为基准。段落以内容区原点为基准，按字符顺序对齐实际排入的对象。普通对象使用 Textra 的最终偏移。带图注的图片还要加上图注位置和水平对齐产生的偏移。
3. **记录矩形。** [LayoutParagraph::AlignContent](../src/markdown/layout/markdown_layout_paragraph.cc#L178) 使用 `Align` 传入的 `origin.x_` 作为块视图左边缘，顶部取段落内容区绝对纵坐标加占位的 `GetYOffset()`。调用实际对象的 `Align`，保存全局字符下标、实测矩形和对象。重复调用 `Align` 从本轮布局重新计算，偏移不会累加。
4. **发布与绘制。** 每个 [RenderNode](../include/markdown/render/markdown_render_node.h#L46) 都复制对齐时的宿主绝对原点。`RenderBlock` 使用边框盒原点，`RenderParagraph` 使用内容区原点。[RenderParagraph](../include/markdown/render/markdown_render_paragraph.h#L65) 保存块视图矩形，绘制时减去段落内容区的宿主原点，转换回画布局部坐标。占位本身不绘制。字符前缀只显示下标小于前缀长度的块视图。

对齐后，用 [LayoutBlock::GetOrigin()](../include/markdown/layout/markdown_layout_block.h#L69) 读取宿主坐标。块节点记录边框盒左上角。需要内容区坐标时，[LayoutBlock::GetContentOrigin()](../include/markdown/layout/markdown_layout_block.h#L70) 在该点上加 `content_rect_` 的偏移。行内节点不保存原点。段落将可见对象的绝对坐标直接传给对象的 `Align`，通栏块视图的矩形由段落单独记录。重新排版时清除上一轮的坐标，本轮未排入的块节点保持 `{0, 0}`。

在 Render Tree 中，`GetRect()` 相对于保留的父节点，`GetPageOrigin()` 相对于页面，`GetOrigin()` 包含传给 `Align` 的宿主偏移。重新对齐 Layout Tree 后，已发布的 Render Tree 保留原坐标。

旧 Document 的 `GetInlineViews()` 和独立的 `GetTruncationDelegate()`、`GetTruncationOrigin()` 路径保持原样。新树单独保存自定义截断视图的段内矩形。`Align` 使用宿主坐标定位，[UpdateTruncationBounds](../src/markdown/render/markdown_render_tree.cc#L124) 使用页面坐标发布边界，无需先调用 `Align`。

## 文本矩形

[渲染段落](../src/markdown/render/markdown_render_paragraph.cc#L132)按排版时记录的占位符类型跳过块视图。字符框、选区行框、外接矩形和文字附件都使用这一规则，调用 `Align` 前后结果一致。只选中块视图时没有文本框。若横向滚动使文字和块视图处于同一行，视图两侧的文字分别取框。块视图仍占一个字符，复制时仍展开替代文本。对齐和绘制继续使用 `GetBlockViews()` 中的实际矩形。

## 回归测试

- [块视图与文字附件](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2808)验证跨行和同一行内的文字框、附件宽度与对齐前查询。

- [折叠中间块后的坐标](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L201)验证根节点、嵌套块与普通段落的原点，以及重复对齐后两份渲染快照的独立性。
- [文本和间距后的行内视图](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1973)验证分隔线和段落的原点、跨行对象的绝对坐标，以及限行时跳过被截断的视图。
- [建树时的视图类型](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1942)在排版前检查列表项起始、文字和引用标记后的视图、嵌套引用、表头、正文单元格以及普通段落。
- [嵌套列表和引用](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1697)覆盖根节点两侧不对称的 margin 和 padding、非零宿主偏移、重复对齐、改变宽度、整段截断和旧快照的前缀绘制。
- [列表首行](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1792)和[表格单元格](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1842)验证两个行内视图例外。
- [根节点和段落限宽时的通栏绘制](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1874)和[普通对象对齐](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1910)核对宿主对齐和画布绘制位置。

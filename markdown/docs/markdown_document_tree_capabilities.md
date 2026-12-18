# Markdown DOM Tree、Layout Tree、Render Tree 与 MarkdownDocument 能力对照

基于 `p/ktz/markdown_new_dom_capi` 的 `cf9fe3f` 及本次分片查询改动，2026-12-18。

**新树可以独立完成 Markdown 和纯文本解析、在给定宽高和行数限制下排版、整页绘制和按字符数绘制前缀。当前 View 仍使用 Document，直接切换会丢失文档查询和交互能力。** 最先要定的是字符编号规则。即使列表画面相同，链接起点、复制结果和动画步数也可能不同。

在 321 项原有行为中，**🟢 226 项具备，🟡 56 项行为有差异，🟡 16 项部分具备，🔴 23 项缺失**。另列 8 个未在仓库生产调用点找到的旧方法和 🟢 32 项新增或增强能力。下表按可单独验证的行为计数，同一处修复可能覆盖多行。各项未按使用频次、开发成本或风险加权，数量不能换算成迁移完成率。

| 范围 | 合计 | 🟢 具备 | 🟡 差异 | 🟡 部分 | 🔴 缺失 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 解析、样式、布局和资源（A–I） | 197 | 153 | 40 | 3 | 1 |
| 文档查询与内容提取（J–L） | 49 | 35 | 7 | 5 | 2 |
| 绘制、附件和动画度量（M–N） | 29 | 18 | 9 | 2 | 0 |
| 滚动、视图和事件接入（O–R） | 46 | 20 | 0 | 6 | 20 |
| **合计** | 321 | 226 | 56 | 16 | 23 |

## 比较范围

- **现用链路**从 [MarkdownViewMeasurer::Measure](../src/markdown/view/markdown_view_measurer.cc#L138) 出发。[默认 Markdown](../src/markdown/parser/markdown_parser.cc#L1054) 走 Embed，外部 Parser 在启用 Provider 且命名匹配时经 Converter，纯文本另走 ParsePlainText。三者都进入 MarkdownDocument、MarkdownLayout、MarkdownPage。查询、绘制及 View 对这些结果的消费也在范围内。
- **新树链路**从 [MarkdownParserDiscount::Parse](../src/markdown/parser/embed/markdown_parser_discount.cc#L414) 或外部 DOM 进入 [MarkdownLayoutTreeBuilder::Build](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L195)，随后 [Layout、Align 和 BuildRenderTree](../src/markdown/layout/markdown_layout_tree.cc#L16)，最后 [MarkdownRenderTree::Draw](../include/markdown/render/markdown_render_tree.h#L114)。[CMake 已编入相关源码](../src/CMakeLists.txt#L7)。[View 的提交对象](../src/markdown/view/markdown_view.cc#L353) 仍携带 Document，[绘制入口](../src/markdown/view/markdown_view_renderer.cc#L642) 仍取 Page。
- **🟢 具备**表示新路径已能独立完成该行所述行为。**🟡 差异**表示两边都处理，但规则或结果有变化。**🟡 部分**表示已有局部实现，仍缺必要步骤。**🔴 缺失**表示新链路没有等价操作或输出。在 View 接入项中，缺失指现有消费者尚不能用新树完成该操作。只出现在设计稿中的能力不计入实现。
- 默认以 Embed 为基准，外部解析器另见 H。源位置按 Unicode 码点计，字符区间采用左闭右开。全文解析字符、实际排版字符、动画已显示字符、复制出的字符串长度分别比较。未把同一语义的 getter、setter 和各平台转发重复计数。

### 三棵树分别提供什么

| 阶段 | 已有结果 | 迁移时还需要补齐 |
| --- | --- | --- |
| DOM Tree | 纯文本逐行建段、块和行内语法树、源区间、链接标题、图片元数据、含定界符的公式原文 | — |
| Layout Tree | 构建时按原文码点区间切片、嵌套布局盒、块节点对齐后的绝对坐标、已排版的字符范围、行数和逐行文本、溢出时末元素的处理策略、按渲染字符数或打字机帧查询动态高度、段内源码映射、链接和块视图矩形 | 全文解析字符范围、按 ID 查询宿主对象 |
| Render Tree | 整页绘制、按字符显示前缀、默认和自定义打字机光标、当前版本的原文和内容 ID、按全局或段内区间取文并展开替代文本、按全局区间修改文字颜色和背景色、按页面坐标查询字符下标和区间、源码与排版字符区间双向换算、全局链接与已加载图片的登记和视口查询、行内视图与块级视图及替换视图的登记、链接和图片及全局文字附件的点击查询、全局和段内文字附件、按区间查询字符框、选区行框和可见行框的外接矩形、节点实时全局偏移、绝对原点和块视图矩形快照、可横滚区域列表、视口裁剪、按点定位、横滚方向判断、偏移限幅、惯性滚动、重排时的偏移继承、首次挂载和横滚时的 drawable 边界更新、按根节点的直接子节点分片并按字符、节点、视口和动画步查询分片 | 选区交互与点击事件回调、逐行动画所需的几何数据、RegionView 分片接入 |

## 同输入实测

使用仓库的 [MockMarkdownShaper 和测试 Context](../testing/markdown/mock_platform/markdown_tests_platform.cc#L14) 对跑了 26 组输入，以下列出关键结果。旧侧用 MarkdownViewMeasurer 和 MarkdownDrawer，新侧手工串接 Parse、Build、Layout、BuildRenderTree、Draw。两侧使用同一份默认样式和同一个 mock 加载器，显式启用代码横滚、关闭图片 alt 显示，公式加载返回空。默认宽高上限为 300 × 1000，密度为 1。宽度分别读旧测量值与新根盒，未模拟线上字体或平台实机。

| 输入或条件 | Document | 三树 | 对应项 |
| --- | --- | --- | --- |
| `abc`，宽度上限 300 | 宽 51，高 30 | 根盒和正文均宽 51，高 30 | C14 |
| 空字符串 | 0 × 0 | 0 × 0 | C15 |
| `中😀[a](url)` | 3 字符，链接 [2,3) | 3 字符，链接 [2,3) | J03、L01 |
| `- [a](url)` | 2 字符，链接 [1,2) | 1 字符，链接 [0,1) | E17 |
| `1. [a](url)` | 3 字符，链接 [2,3) | 1 字符，链接 [0,1) | E18 |
| `- [x] [a](url)` | 2 字符，链接 [1,2) | 1 字符，链接 [0,1) | E19 |
| `- [ ]` | 1 字符，1 行，高 30 | 0 字符，1 行，高 14 | E14 |
| `[[abc]]` | 0 字符，0 行 | 0 字符，1 行，画出 abc | B27 |
| 围栏内连续 a–z、A–Z，宽 100 | 1 行，高 60，滚动宽 754 | 1 行，高 60，滚动宽 754，视口宽 100 | D16 |
| 三行两列表格，无行数限制 | 表宽 54，高 120 | 表宽 57，高 124 | F23 |
| 同一表格，全文限 1 行 | 高 40，Page 仍记 3 行、6 字符 | 高 42，实际记 1 行、2 字符 | F21 |
| 两列表格正文仅一张 20 × 10 的图和一个字母，定宽后图片可用宽度变化 | 加载器调用 1 次 | 预排和定宽排版各调用 1 次 | G04 |
| `![alt](img width=20 height=10)`，密度 2 | 请求 40 × 20，最大高 -1 | 请求 40 × 20，最大高 1000 | G07、G08 |
| `a![alt](invalid)b`，加载失败且关闭 enableAltText | 显示 ab | 显示 ab | G16 |
| `a $x$ b $$z$$` | z 的 display 为真，回退保留定界符 | z 的 display 为假，回退保留定界符 | G27、G28 |
| 独立的 `$$x+y$$` | display 为真，回退画 `$$x+y$$` | display 为真，回退画 `$$x+y$$` | G26、G28 |
| a–z 连续小写，宽 60，限 1 行 | 画出 `ab…` | 画出 `ab…` | I04 |
| `abc\n\ndef`，限 1 行或限高 30 | 两种约束均画出 `abc…` | 两种约束均画出 [`abc…`](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2096)，溢出标志为真 | I05、I06 |

表格的三行分别为 a/b、c/d、e/f，首行为表头。新树的链接位置可从 Render Tree 的 GetLinks 读取。图片统计为宿主加载接口调用次数，实际网络请求数取决于宿主缓存。旧表格限行后仍记录的字符和行数也不代表屏幕实际可见量。

### 纯文本输入（A12）

使用 `MarkdownParserDiscount parser(SourceType::kPlainText)`，将 `parser.Parse(source)` 的结果直接交给同一个 LayoutTreeBuilder。根节点与 Markdown 同为 `kSource`，每行生成一个 `tight` 段落，LF 归入对应段落。空串没有段落，文末换行不额外建段。

另用 11 组纯文本对跑，覆盖空串、换行、字面标记、空白、CRLF、Unicode 和窄宽度折行。行数、字符数、高度和绘制文字一致。`# A\n\n[b](u)` 两侧均为 3 行、11 字符、高 90，原样绘制标题和链接标记。短文本和空文档宽度见 C14、C15。见[解析测试](../testing/markdown/single_point_tests/markdown_parser_discount_tests.cc#L40)和[排版绘制测试](../testing/markdown/single_point_tests/markdown_parser_discount_tests.cc#L75)。

### 段落宽度（C14、C15）

两条链路[按段落对齐方式确定宽度](../include/markdown/utils/markdown_platform.h#L14)。在 300 的宽度上限下，Markdown 和纯文本中的 `abc` 左对齐或设置 `start` 时宽 51，居中、右对齐、`end` 和 `justify` 时宽 300。见[六种对齐方式对跑测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1040)。

根盒按已排入的子块及其间距取最大宽度。有可见块视图时，根盒保留自身限宽后的可用宽度，块视图占满外部传入的排版宽度。带边框或背景的段落保留整块绘制区域，表格单元格内的段落使用已分配的列宽。默认样式下空文档宽度为零。见[限行和重排测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1068)。

### View 内边距（C16）

[`root` 样式](../src/markdown/style/markdown_style_reader.cc#L1446)的 `paddingLeft`、`paddingTop`、`paddingRight`、`paddingBottom` 与其他块样式一样按 dp 读取。`SetPaddings(left, top, right, bottom)` 直接按像素覆盖这四项，后续 `SetStyle` 保留显式设置的内边距，包括零值。

根内边距只在整篇文档外计算一次，`normalText` 内边距仍逐段计算。[两段文本测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1085)中，根盒左、上、右、下内边距分别为 7、11、13、17，正文区域为 60 × 70。两条链路均测得 80 × 98，首段文字从 (12, 13) 开始。[空文档](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1122)也保留根内边距。

### 普通段落的间距和盒样式（C04、C17）

内置 Markdown 和纯文本均[逐个顶层普通段落应用 normal_text_.block_](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L413)。普通段落默认保留样式中的段后距，`SetTight(true)` 只取消该段的段后距，保留 margin 和 padding。列表的 tight 控制项间距，段落标记独立生效。见[混合段距测试](../testing/markdown/single_point_tests/markdown_parser_discount_tests.cc#L114)。

在上下 padding 各 10、段后距 12 时，新旧链路的三个 Markdown 正文段落均高 174，三行纯文本均高 150。此处以旧 Embed 为基准。[旧外部 Converter](../src/markdown/parser/markdown_parser.cc#L850) 将块样式设给 Source，[展平时](../src/markdown/parser/markdown_parser.cc#L1019)只把上下间距分给首尾子元素。外部 DOM 经新 Builder 后按顶层普通段落应用，迁移时需另行核对。

### 首尾间距清理（C22、C23）

`SetTrimParagraphSpaces` 默认关闭。开启后，[构建 Layout Tree](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L207) 时从根盒的首尾子节点分别向内查找。首端清除上外边距和上内边距，尾端清除下外边距、下内边距和段后距。沿途空块的上下间距都清除。遇到首个需要绘制的块时，清除该块朝外一侧的间距后停止，保留它的内部布局。

切换开关后重建树生效。[根盒内边距和段间距](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1152)、[文本空白](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1207)均保留。带背景或边框的块、[引用线和列表标记](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1252)、[分隔线和表格](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1305)都可以成为清理的终点。

### 嵌套段落样式和块级底色（D03、D15）

引用和列表中的标题、代码块沿用容器的段落默认样式、行高、对齐和段后距。引用与列表嵌套时引用优先。文字 run 保留标题或代码的字体和前景色，块本身保留各自的边距、边框和底色。见[嵌套样式测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1335)。

正文、标题、代码块和独立段落的底色覆盖整个边框盒。[引用和列表](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L252)由容器填色，[表格](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L320)按表、行或单元格填色。构建段落时，块级底色不写入默认文字样式。行内样式保留原有继承规则，链接等可继承 `normalText` 的底色，也可[显式指定行内底色](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1402)。D15 保留差异标记，记录整块填色与旧版按文字填色的区别。

### 按实际段落方向处理 start 对齐（C14）

普通段落的 `start` 先用 `AtMost` 排版。Textra 解析出段落方向后，只有 RTL 段落会[按定宽再排一次](../src/markdown/layout/markdown_layout_paragraph.cc#L129)。两次排版共用文字和已测量的行内对象，使用相同的行数上限。表格单元格已按列宽排版，无需重排。

[方向测试](../testing/markdown/single_point_tests/markdown_layout_block_tests.cc#L687)中，可用宽度为 100，文字宽度为 42。RTL 段落的文字从 58 排到 100，段落宽度为 100。显式左对齐或 LTR 段落中的同一段文字从 0 排到 42，段落宽度为 42。

### 横向滚动代码块的排版（D16）

开启 `scrollX` 后，代码行可以超过视口。指定正值 `maxWidth` 时按该宽度换行。未指定时，无单独末行对齐的 `AtMost` 段落直接使用 Textra 的宽度上限。[RTL 的 start 对齐](../testing/markdown/single_point_tests/markdown_layout_block_tests.cc#L735)重排时使用自然宽度和可视内容宽度中的较大值，保留显式换行。

[宽度对照测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1446)中，52 个字母的自然宽度为 728，左右内边距和边框共 26。视口宽 100 时滚动宽度为 754，设置 `maxWidth=140` 后排成 6 行，滚动宽度为 166。

横向溢出不占用额外的行数预算。[右对齐和重排测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1492)覆盖窄视口、宽视口和关闭横滚。[内联视图](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1520)仍按可视内容宽度测量。滚动手势和偏移管理见 [O 横向滚动](#group-o)。

### 表格预排与定宽排版的段落复用（G04）

同一次表格排版中，纯文本段落直接复用。含占位节点的段落比较两次传给资源的可用宽度，只有宽度变化时才重建。[图片加载测试](../testing/markdown/single_point_tests/markdown_layout_table_tests.cc#L309)中，预排宽度为 40，定宽后列宽为 48，扣除左右内边距后仍为 40，加载器只调用 1 次。内容宽度缩到 20 时，加载器分别收到 40 和 20。

### 独立段落的 `<p>` 样式（B22、B23、T15、T21–T27）

`<p class="card">正文</p>` 独占一段时，按完整类名查找样式。段落的默认字号和颜色可被覆盖，已生成的行内文字保留自己的样式。标签前后混有正文、同段有多个标签或类名未命中时，仍按原段落样式排版。见[样式覆盖和混排测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L506)。

匹配的类样式会覆盖段落四边的 margin、padding 和宽度约束。类里未设置 `maxWidth` 时，段落取消原有的样式限宽，仍受父容器可用宽度限制。以[四边间距测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L563)为例，容器宽 200，左右外边距为 11 和 13，左右内边距为 9 和 7，正文可用宽度为 160。`abc` 实测宽 51，加上内外边距后占宽 91。后续普通段落仍按原样式限宽 100。

独立 `<p>` 与代码块共用盒样式处理。内容限宽 90、左内边距 5、四边实线宽 2 时，[边框盒宽度为 99](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L757)。背景色和背景图覆盖整个边框盒，透明段落也能按圆角裁剪。构建时传入 MarkdownContext 可绘制线性渐变，URL 背景图还需要资源加载器。见[背景与裁剪测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L812)。

用 9 组输入对跑，段落默认样式、行高、缩进、对齐和绘制文字均一致。引用块的首尾间距仍有 C21、D05 所述差异。设置行高 46、上下外边距 6 和 8、上下内边距 3 和 5 时，独立段落两侧均高 60。放入引用块后，旧链路高 60，新树高 73。

### 独占段落的双花括号（B24、B25、T28、T29）

普通段落的唯一直接子节点是 `{{…}}` 时，[BuildParagraph](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L431) 先为整段应用 `doubleBraces` 的段落和盒样式，再将花括号内的子节点交给行内构建器。引用或列表中的普通段落也适用。内部粗体和链接仍按行内语法排版，`tight` 仍取消段后距。见[跨行绘制测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L850)和[替换节点编号测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L942)。

用 7 组输入对跑模拟画布。上外边距为 6 时，`{{a}}{{b}}` 在旧 Document 中给段落增加 12 的上外边距，新树保留原段落间距。`{{a<br>b}}` 在新树中只绘制一次整段背景和边框。前后有其他文字、嵌套在强调中或位于标题时，仍按[行内盒](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L921)处理。

### 基础行内 HTML（T16–T20）

新树按小写标签名复用已有行内样式。用 7 组输入对跑模拟画布，设置粗体颜色为 `#123456`、斜体字号为 23。绘制 `<strong>AA<em>BB</em>CC</strong>DD` 时，新树中前三组文字都使用粗体颜色，仅 BB 的字号变为 23，DD 恢复为黑色、字号 17。旧 Document 四组均为黑色、字号 17。见[嵌套样式测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L652)。

`<code>` 使用行内代码盒样式，内容仍按行内语法解析，例如 `&amp;` 会解码为 `&`。反引号代码和纯文本输入中的 HTML 标签按原文显示。见[行内代码盒测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L710)和[混排与纯文本测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L733)。

### 当前版本的原文和内容 ID（J01、J02）

调用 [BuildRenderTree(sourceContent, sourceContentID)](../src/markdown/layout/markdown_layout_tree.cc#L148) 时传入完整的解析输入和对应的业务 ID。Render Tree 持有两份字符串，省略参数时对应值为空。截断只影响已排版区间，原文保留所有标记、空白和未排入的段落。重排时传入新 ID，旧树仍返回原 ID。

### 源码映射与文字附件（J07–J12、M08）

[行内解析器](../src/markdown/parser/embed/markdown_inline_parser.cc#L569)将字面文本按换行拆成 RawText 和 BreakLine，保留每个换行的原文位置。跨行行内代码中的标记仍按字面显示。引用前缀不会计入下一行的正文，见[行内节点测试](../testing/markdown/single_point_tests/markdown_inline_parser_tests.cc#L438)、[DOM 源区间测试](../testing/markdown/single_point_tests/markdown_parser_discount_tests.cc#L262)和[旧版偏移测试](../testing/markdown/single_point_tests/markdown_parity_tests.cc#L109)。

行内构建器按原始片段记录源码区间和段内字符区间。即便文字合并，实体、换行和转义仍有各自的边界。生成 Render Tree 时，[按排版段落的全局字符区间换算](../src/markdown/render/markdown_render_tree.cc#L88)，只保留已排入的部分。超过末尾的偏移取最后一个映射的终点，无映射时返回 0。[重排测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2142)验证旧树保留原来的截断位置。

以 `甲**乙**` 和 `[丙](url)丁` 中间隔两个换行的输入为例，源码区间 `[2, 14)` 和排版字符区间 `[1, 3)` 都只标记乙、丙。[跨段附件测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2027)对比了两种索引的画布指令。负端点沿用相对当前可见字符末尾的规则。

### 已排文字的区间样式（J13）

[MarkdownRenderTree::ApplyStyleInRange](../src/markdown/render/markdown_render_tree.cc#L144) 接收全局已排字符区间 `[start, end)`，把与区间相交的部分分配给各段落，包括表头和表体单元格。重叠区间内，后设置的同一属性覆盖先前的值，文字颜色和背景色可以分别设置。整页和前缀绘制都使用这些样式，见[跨段测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2361)和[截断测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2399)。

样式只对当前 Render Tree 生效。[绘制段落](../src/markdown/render/markdown_render_paragraph.cc#L263)时临时应用样式，绘制后恢复，使[同一次排版生成的其他树](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2379)保持原样。接口不触发重排。调整字体、字号等影响字形或行宽的属性仍需重新排版。

### 全局取文、段落取文与替代文本（H12、J14–J22）

[RenderParagraph::GetText](../src/markdown/render/markdown_render_paragraph.cc#L86) 接收段内已排字符区间 `[start, end)`。例如 `甲![图示](pic)乙` 占三个字符，取 `[1, 2)` 得到「图示」，取 `[2, 3)` 得到「乙」。关闭图片替代文本显示只影响绘制。空替代文本输出空串，行内间距和双中括号引用不占字符。

段落在构建时保存已排入的占位符位置、块视图标记和替代文本。查询上限取当前排版的段尾，不含截断标记和未排入的内容。重排后旧树保留原结果。

[MarkdownRenderTree::GetText](../src/markdown/render/markdown_render_tree.cc#L138) 接收全局已排字符区间。[块节点](../src/markdown/render/markdown_render_block.cc#L153)按字符结束位置二分查找第一个相交子节点，沿文档顺序访问相交分支，跳过零字符节点。[段落](../src/markdown/render/markdown_render_paragraph.cc#L117)按段内区间拼接文字。选到完整段尾时，按[父块指定的分隔符](../src/markdown/render/markdown_render_block.cc#L172)补空格或换行。同行非空单元格之间用空格，格内段落之间及行末用换行，已有换行时不重复补换行。补入的分隔符不占字符下标。例如两段「甲乙」和「丙丁」取 `[1, 3)` 得到 `乙\n丙`，取 `[2, 4)` 得到 `丙丁\n`。

[列表项](../src/markdown/layout/markdown_layout_list_item.cc#L175)保存[标记的替代文本](../src/markdown/layout/markdown_layout_list_item.cc#L95)。全局取文选中列表项的首个正文字符时，由列表项在正文前插入标记。嵌套项共用首字符时，按从外到内的顺序插入。无序项使用 `- `，有序项保留实际编号与标点并补空格，任务项使用 `[ ] ` 或 `[x] `。同一项的后续段落不重复标记，首个子块是[多段落表格](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2761)时也遵循这一规则。标记不占字符下标，只有标记的空项没有可选正文。段内取文只返回正文和占位符替代文本。

### 从字符区间查文本矩形（K09–K13、T30）

[段落取框](../src/markdown/render/markdown_render_paragraph.cc#L132)时跳过已加载的块视图和块级替换视图。只选中块视图时，字符框和选区行框均返回空数组，外接矩形为空。若同一行的块视图两侧都有文字，则分别返回两侧的文字框。段内和全局文字附件沿用同一规则。列表首行起始和表格内已转成行内视图的对象仍参与取框。

[GetTextCharBoundingRect](../src/markdown/render/markdown_render_tree.cc#L217) 接收全局已排字符区间 `[start, end)`。它按文档顺序逐行返回选中字符的包围框，查询单个字符可传 `[i, i + 1)`。上下沿取自 Textra 给出的字符范围。以[文字和图片混排](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1767)为例，行高为 36 时，单选文字得到高度 11，单选图片得到高度 20，整行选中时得到两者的外接矩形。

字符框使用段落的实时全局偏移转换到页面坐标，保留[视口外的完整矩形](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1837)。空区间和排版截断后未排入的字符没有矩形。

[逐行矩形和外接矩形](../src/markdown/render/markdown_render_tree.cc#L222)共用取文的子节点区间查找逻辑。[滚动容器](../src/markdown/render/markdown_render_block.cc#L205)按当前全局偏移计算视口与祖先裁剪区域的交集，向下传递裁剪结果。[段落](../src/markdown/render/markdown_render_paragraph.cc#L205)二分定位首个相交行，使用自己的全局偏移将行框转成页面坐标后逐行裁剪。完全移出视口的行保留在原位置，横向移出时宽度为零，纵向移出时高度为零，坐标落在最近的视口边缘。即使嵌套视口互不相交，结果仍按文档顺序保留这些空框。`GetTextBoundingRect` 只合并可见部分。取文和附件分发保留视口外的已排内容，见[跨子树区间测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2693)。

### 从页面坐标查字符和区间（K04–K08、O08）

[GetCharIndexByPoint](../src/markdown/render/markdown_render_tree.cc#L207) 和 [GetCharRangeByPoint](../src/markdown/render/markdown_render_tree.cc#L212) 使用与字符行框相同的页面坐标。没有可命中的文字时，分别返回 `-1` 和空区间 `[0, 0)`。[渲染节点](../src/markdown/render/markdown_render_block.cc#L113)向下传递同一页面触点，各自用当前全局偏移换算局部坐标。普通块优先比较纵向距离，距离相同再比较横向距离。绘制和命中共用[按绘制顺序保存的子节点数组](../include/markdown/render/markdown_render_block.h#L45)，数组扩容后[节点地址和兄弟顺序保持稳定](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L535)。互不重叠的纵向子节点用[二分查找](../src/markdown/render/markdown_render_block.cc#L139)定位，负外边距造成[子节点重叠](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2551)时逐个比较。段内按最近行定位，点在行尾外仍停在本行。

Render Tree 始终保留[表格行](../include/markdown/layout/markdown_layout_table.h#L43)和[单元格](../include/markdown/layout/markdown_layout_table.h#L62)。行节点按 X 坐标[二分查找单元格右边界](../src/markdown/render/markdown_render_block.cc#L139)，共用边界归左列。[内边距](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2485)归所在单元格，选定单元格后按 Y 坐标定位[格内段落](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2517)。

表格行和普通块共用命中逻辑。二分定位后，跳过不含字符的子节点。触点落在空单元格时选横向最近的非空单元格，等距选左侧。整行无字符时跳过该行。选列耗时为 O(log n + k)，n 是列数，k 是查找过程中跳过的[连续空列](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2731)数。

默认返回单字符区间 `[i, i + 1)`。`kWord` 沿用旧版的单字符行为。`kSentence` 按触点前后最近的句末符扩展，句末符属于前一句。`kParagraph` 返回命中段落的已排区间。图片和视图各占一个下标，复制时展开的替代文字不参与定位。见[中英文混排和占位符测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2632)和[纯文本空行测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2670)。

[段落](../src/markdown/render/markdown_render_paragraph.cc#L32)从触点减去全局偏移，按已排内容定位字符。视口裁剪影响绘制和可见行框查询。比如第二列[只露出左侧内边距](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2575)时，点击该处仍能命中第二列的首字符，并可查询其字符框，此时选区行框贴在视口右边缘，宽度为零。命中范围止于排版截断处。见[嵌套滚动测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2614)和[截断测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2651)。

## 切换前优先核对

1. **先确定字符和行的定义（E、F、J、K）。** 列表标记不再计入正文、表格限行后只统计已排入的行，都会改变后续下标。先确定是否兼容旧编号，再补齐全文字符范围和行尾序列。Android [测量](../src/markdown/platform/android/markdown_native.cc#L170) 和 iOS [测量](../src/markdown/platform/ios/MarkdownMeasurer.mm#L383) 仍直接调用 Document 获取逐行文本，切换后可在 Layout 结束时调用 `MarkdownLayoutTree::GetLineTexts()`。
2. **把查询所需的数据随排版结果交给 View（J–P）。** [创建渲染段落](../src/markdown/layout/markdown_layout_paragraph.cc#L231)时收集全局链接、成功加载的图片和视图，同时传递占位符替代文本、行内绘制附件和已对齐的块视图矩形。表格行和单元格已保留在渲染树中，还需向 View 提供行列查询、对象坐标及滚动关系。点击、曝光、选区、逐行动画可共享这些数据。
3. **补齐测量和资源约定（C、D、G、H、I）。** 重点看引用缩进、溢出事件、图片最大高度和混排公式的展示模式。外部替换对象的存活期要覆盖重排。普通视图、图片、自定义截断视图及光标分别检查布局侧 Align 和渲染侧 SetBounds。
4. **接入整页和分片绘制（M、N、Q、R）。** 先让测量、渲染、手势使用同一版结果，再比对两种绘制模式。现有 [Animator](../src/markdown/view/markdown_view_animator.cc#L73) 的速度、帧率、初始步和过渡算法，[暂停与恢复](../src/markdown/view/markdown_view.cc#L173)、[曝光去重](../src/markdown/view/markdown_view.cc#L415)、[选区手柄样式](../src/markdown/view/markdown_view_gesture.cc#L76) 和 [View 池](../src/markdown/view/markdown_view_renderer.cc#L387) 可以沿用。主要缺口是输入数据与调用衔接。

### 旧链路的边界

- C10 在字号 10、宽度 35、正文左对齐、末行右对齐时，`甲**乙**丙丁` 排成两行。旧链路按 Textra 的段尾标记逐行调整，首行也右移了 5 像素。新树只调整最后一条可见行，首行仍从 0 开始。两边的末行右边界都是 35。
- [按语法取范围](../src/markdown/element/markdown_document.cc#L325) 识别 codeBlock、quote、unorderedList、orderedList、table 五个名字，实际只扫描扁平元素。默认路径在[生成段落](../src/markdown/parser/embed/markdown_parser_embed.cc#L764)时写入来源，引用和列表通常已展平，[生成表格](../src/markdown/parser/embed/markdown_parser_embed.cc#L774)也未写同样字段。本次示例只有代码块稳定取到范围。不能把五个名字都当作已完整覆盖。
- [按点取词](../src/markdown/layout/markdown_selection.cc#L34)与取字符共用分支，未另计分词。旧[文字附件点击](../src/markdown/element/markdown_document.cc#L626)检查非空 ID 和范围，未单独按 clickable 过滤。
- [外部 Converter](../src/markdown/parser/markdown_parser.cc#L242) 的普通列表标记已用 ghost run，任务标记仍计字符。E17–E19 的默认输入实测不能直接套到外部 Parser。
- 新树仍调用 [Embed 样式函数](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L521) 和 [MarkdownParagraphElement、MarkdownRefDelegate](../src/markdown/layout/markdown_layout_inline.cc#L106)。[重排保留旧绘制结果](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1451)有测试，未据此推断全量不可变、并发安全或跨次布局缓存。

### 验证范围

执行了 `source tools/envsetup.sh`、`./hab sync . --target testing` 和 `markdown/tools/run_unittests.sh`，35 套共 469 个 C++ 测试全部通过。其中 DOM 2、Discount 14、Builder 81、LayoutTree 20、LayoutBlock 27、LayoutTable 10、RenderTree 111，共 265 个。现有测试分别验证各层，尤其可参考[默认列表与图片复制](../testing/markdown/single_point_tests/markdown_parity_tests.cc#L60)、[自定义截断对齐](../testing/markdown/single_point_tests/markdown_view_measurer_tests.cc#L428)、[无 Align 时的截断边界](../testing/markdown/single_point_tests/markdown_view_renderer_tests.cc#L209)、[渲染版本与选区](../testing/markdown/single_point_tests/markdown_view_tests.cc#L418)。除上面的对跑样本和现有用例外，结论来自静态调用链核对，未做三端像素或性能对比。

## 分项统计与索引

| 分组 | 合计 | 🟢 具备 | 🟡 差异 | 🟡 部分 | 🔴 缺失 |
| --- | ---: | ---: | ---: | ---: | ---: |
| [A 输入与解析](#group-a) | 17 | 15 | 2 | 0 | 0 |
| [B 文字与行内样式](#group-b) | 32 | 27 | 5 | 0 | 0 |
| [C 段落与盒模型](#group-c) | 24 | 22 | 2 | 0 | 0 |
| [D 标题、引用、代码与分隔线](#group-d) | 20 | 14 | 6 | 0 | 0 |
| [E 列表与任务项](#group-e) | 19 | 12 | 7 | 0 | 0 |
| [F 表格](#group-f) | 31 | 24 | 7 | 0 | 0 |
| [G 资源、图片与公式](#group-g) | 28 | 19 | 7 | 1 | 1 |
| [H 外部 Parser 与替换节点](#group-h) | 12 | 8 | 3 | 1 | 0 |
| [I 截断与溢出](#group-i) | 14 | 12 | 1 | 1 | 0 |
| [J 源码、字符与取文](#group-j) | 22 | 18 | 2 | 1 | 1 |
| [K 行、命中与几何查询](#group-k) | 15 | 11 | 2 | 1 | 1 |
| [L 链接、图片与曝光](#group-l) | 12 | 6 | 3 | 3 | 0 |
| [M 整页绘制与外部附件](#group-m) | 11 | 7 | 3 | 1 | 0 |
| [N 前缀绘制与动画度量](#group-n) | 18 | 11 | 6 | 1 | 0 |
| [O 横向滚动](#group-o) | 10 | 8 | 0 | 1 | 1 |
| [P 子视图与手势](#group-p) | 16 | 9 | 0 | 1 | 6 |
| [Q RegionView 分片](#group-q) | 10 | 3 | 0 | 2 | 5 |
| [R View 接入与事件](#group-r) | 10 | 0 | 0 | 2 | 8 |

另见 [S 旧类另有的方法](#group-s) 和 [T 新树独有或增强的能力](#group-t)。逐项的「旧」「新」链接指向当前工作区的实现、接口或测试。缺失项的新侧链接用于定位最近的数据结构或接入位置。

<a id="group-a"></a>

## A 输入与解析

[`Build(root, style, context, {start, end})`](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L195) 按完整原文的 Unicode 码点取左闭右开区间，省略范围时构建全文。同一份 DOM 可重复切片。构建时直接跳过范围外的子树，退出时移除[只包含语法标记的空容器和行内间距](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2980)。普通文本按交集截取，[实体和图片](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2892)、公式及占位符与区间相交时整项保留。切片的排版字符从 0 开始，源码映射仍指向原文，`BuildRenderTree` 继续接收完整原文。

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| A01 | Markdown 全文 | 🟢 具备 | Embed 调用 Discount | Discount 生成 DOM，再交给 Builder | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L55) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L89) |
| A02 | 空输入 | 🟢 具备 | 无正文段落 | 仅有 Source 根，零行 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L84) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L90) |
| A03 | 重复解析 | 🟢 具备 | 清空上次解析数据 | 每次 Parse 创建新 DOM | [旧](../src/markdown/element/markdown_document.cc#L262) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L414) |
| A04 | Unicode 源位置 | 🟢 具备 | UTF-8 字节转码点 | 共享同一映射函数 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L79) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L52) |
| A05 | 跨行文本 | 🟢 具备 | 拼接正文行并去行尾空格 | 同样处理空格和制表符 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L689) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L254) |
| A06 | 跨行引用前缀 | 🟢 具备 | 补偿去掉的标记 | 记录拼接字节的原位置 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1340) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L260) |
| A07 | 行内语法补全 | 🟢 具备 | 按开关补未闭合 HTML | 构造 Parser 时传开关 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1036) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L273) |
| A08 | 反斜线转义 | 🟢 具备 | 反斜线后保留正文 | 取 Escape 子文本 | [旧](../src/markdown/parser/embed/markdown_inline_parser.cc#L737) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L27) |
| A09 | HTML 实体解码 | 🟢 具备 | 输出解码值 | DOM 保存解码值 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1317) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L320) |
| A10 | 行内显式换行 | 🟢 具备 | 插入换行符 | BreakLine 写入换行符 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1296) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L37) |
| A11 | 未闭合公式的流式解析 | 🟢 具备 | 未配对时按普通语法处理 | 复用行内解析器 | [旧](../testing/markdown/single_point_tests/markdown_view_measurer_tests.cc#L293) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L273) |
| A12 | PlainText 源类型 | 🟢 具备 | 按行保留换行，不解释标记 | 通过 SourceType::kPlainText 输入，逐行建段并保留换行和源码范围 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1522) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L382) |
| A13 | 正文源范围裁剪 | 🟢 具备 | content-range 按源字符切片 | Build 按原文码点区间截取文本，保留行内样式、链接和源码坐标 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1303) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L134) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2825) |
| A14 | 代码块源范围裁剪 | 🟡 差异 | 按行取交集，选中非末行文字后补换行 | 逐行裁剪，换行符自身也要落在区间内 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L597) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2869) |
| A15 | 表格源范围裁剪 | 🟢 具备 | 按首行起点整表纳入 | 表格起点在区间内时构建整表 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L631) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2910) |
| A16 | 列表中途起截 | 🟢 具备 | 去掉范围外标记，保留缩进 | 从项内开始时隐藏标记并保留缩进，后续项沿用原编号 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L650) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2935) |
| A17 | 分隔线源范围裁剪 | 🟡 差异 | 按已处理位置判断 | 按分隔线自身的源码起点判断 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L307) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2922) |

<a id="group-b"></a>

## B 文字与行内样式

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| B01 | 字体族 | 🟢 具备 | 按族名请求字体 | 共享 SetTextStyle，需传 Context | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L410) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L534) |
| B02 | 特殊字重 | 🟢 具备 | 传给 LoadFont | 同一字体请求逻辑 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L412) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L534) |
| B03 | 字号 | 🟢 具备 | 设置 TextSize | 同一文字样式函数 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L422) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L534) |
| B04 | 文字颜色 | 🟢 具备 | 设置前景色 | 同一文字样式函数 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L425) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L534) |
| B05 | 文字底色 | 🟢 具备 | 按 run 设置 | 行内样式可继承或显式设置 run 底色 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L428) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L534) |
| B06 | 强调加粗 | 🟢 具备 | 应用 bold 样式 | 作用域继承 bold | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1482) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L278) |
| B07 | 强调斜体 | 🟢 具备 | 应用 italic 样式 | 作用域继承 italic | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1487) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L286) |
| B08 | 粗斜组合 | 🟢 具备 | 先粗后斜 | 相同应用顺序 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1484) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L282) |
| B09 | 删除线 | 🟢 具备 | 实线，使用当前前景色 | 同样设置删除线 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1489) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L289) |
| B10 | 嵌套样式恢复 | 🟢 具备 | 对子节点复制文字样式 | 退出栈帧后恢复父样式 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1481) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L133) |
| B11 | 链接文字样式 | 🟢 具备 | 应用 link.base | 进入作用域时设置 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1065) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L293) |
| B12 | 链接装饰线 | 🟢 具备 | 设置线型、颜色和粗细 | 共享 SetDecorationStyle | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1071) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L294) |
| B13 | 虚线装饰密度换算 | 🟢 具备 | 按 dp 换算线段与间隔 | 复用同一函数 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L465) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L294) |
| B14 | 嵌套装饰应用顺序 | 🟡 差异 | 链接或 span 在子内容后覆盖装饰 | 进入父范围时设置，子样式可再覆盖 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1072) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L294) |
| B15 | 行内代码 | 🟢 具备 | 保留字面内容，套用 inlineCode | 同一行内解析器，应用盒样式 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1235) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L297) |
| B16 | HTML br | 🟢 具备 | 换行 | 将 br 转成换行符 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1359) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L39) |
| B17 | HTML mark | 🟢 具备 | 应用高亮样式 | 按 mark 创建行内盒 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1361) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L327) |
| B18 | HTML span 单类 | 🟢 具备 | 按 class 查样式 | 按类名查 span 样式 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1374) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L340) |
| B19 | span 多类 | 🟡 差异 | Embed 用整个 class 查找，Converter 按空格拆分 | 统一按空格或制表符逐个应用 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1375) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L333) |
| B20 | span 装饰线 | 🟢 具备 | 支持单类装饰线 | 共享装饰线转换 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1395) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L346) |
| B21 | 未定义样式的 HTML 标签 | 🟢 具备 | 透传子内容 | 仍遍历子节点，新增标签见 T16–T20 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1399) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L133) |
| B22 | 独占段落的 p.class | 🟢 具备 | 按类覆盖段落样式 | 唯一直接子节点为 `<p>` 时按完整 class 值匹配，在行内内容生成后覆盖段落默认样式 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1046) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L541) |
| B23 | p.class 的垂直间距 | 🟢 具备 | 覆盖段落上下 margin 和 padding | 覆盖上下 margin 和 padding，左右间距见 T15 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L743) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L566) |
| B24 | 双花括号文字 | 🟢 具备 | 应用 doubleBraces 样式 | 独占段落与行内混排均应用 doubleBraces 文字样式 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1414) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L300) |
| B25 | 双花括号垂直外边距 | 🟡 差异 | 每个双花括号的上下外边距累加到所在段落 | 仅独占段落时按 doubleBraces 覆盖上下外边距，混排时不改变段落外边距 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1411) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L431) |
| B26 | 双方括号徽标 | 🟢 具备 | 独立委托绘制，不占正文字符 | 使用 ghost run 和同一委托 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1429) [新](../src/markdown/layout/markdown_layout_inline.cc#L107) |
| B27 | 仅含徽标的段落 | 🟡 差异 | 零字符时普通段落被丢弃 | 可占一行并绘制 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L329) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L81) |
| B28 | 徽标内富文本 | 🟡 差异 | 递归排版子节点 | 提取纯标签文字，嵌套样式及对象丢失 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1437) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L50) |
| B29 | 行内水平留白 | 🟢 具备 | 左右空白不占字符 | InlineSpace 为 ghost run | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1158) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L247) |
| B30 | 行内圆角描边 | 🟢 具备 | 边框附件 | 复用 CreateInlineAttachment | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1225) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L368) |
| B31 | 行内背景渐变 | 🟢 具备 | 支持带背景的语法样式 | 同一背景解析器，需要 Context | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1216) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L367) |
| B32 | 跨行背景连续性 | 🟢 具备 | 按总宽连续绘制 | 保存各行矩形及总宽 | [旧](../src/markdown/draw/markdown_drawer.cc#L424) [新](../src/markdown/render/markdown_render_paragraph.cc#L198) |

<a id="group-c"></a>

## C 段落与盒模型

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| C01 | 定行高 | 🟢 具备 | 显式设置行高 | 共享 SetParagraphMetrics | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L380) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L521) |
| C02 | 对象撑开行高 | 🟢 具备 | 含图片等占位至少达到给定行高 | 非 ghost 对象设置 AtLeast | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1151) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L199) |
| C03 | 行间距 | 🟢 具备 | 行后间距 | 共享段落配置 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L383) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L521) |
| C04 | 正文段间距 | 🟢 具备 | 设置段后间距 | 普通段落默认按样式设段后距，tight 段落为零 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L365) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L423) |
| C05 | 段落排版方向 | 🟢 具备 | 设置书写方向 | 共享段落配置 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L389) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L521) |
| C06 | 水平对齐 | 🟢 具备 | 含 start、end、justify | 共享对齐转换 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L392) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L521) |
| C07 | 首行缩进 | 🟢 具备 | 正值生效 | 共享段落配置 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L395) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L521) |
| C08 | 单词内断行 | 🟢 具备 | 支持 break-all | 共享文字配置 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L433) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L534) |
| C09 | 标点两侧断行 | 🟢 具备 | 测量时从 MarkdownContext 读取开关并写入文档 | 每次排版按同一开关创建段落和图注，切换后可复用 Layout Tree | [旧](../src/markdown/view/markdown_view_measurer.cc#L131) [段落](../src/markdown/layout/markdown_layout_paragraph.cc#L55) [图注](../src/markdown/layout/markdown_layout_inline.cc#L88) [重排测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L963) |
| C10 | 末行单独对齐 | 🟢 具备 | 排版后按段尾标记应用 `lastLineAlignment` | 只调整最后一条可见行。正文为 `justify` 时，自然单行和限为一行均应用末行对齐 | [旧](../src/markdown/layout/markdown_layout.cc#L251) [样式](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L509) [排版](../src/markdown/layout/markdown_layout_paragraph.cc#L150) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L983) |
| C11 | Harmony 低版本整形开关 | 🟢 具备 | 取 Context 配置 | 预排和正式排版均读取 | [旧](../src/markdown/layout/markdown_layout.cc#L478) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L24) |
| C12 | 可用宽度约束 | 🟢 具备 | 扣除横向边距后排版 | 父子逐层扣减 | [旧](../src/markdown/layout/markdown_layout.cc#L122) [新](../src/markdown/layout/markdown_layout_block.cc#L172) |
| C13 | 可用高度约束 | 🟢 具备 | 传递剩余高度 | 按已放置子块递减 | [旧](../src/markdown/layout/markdown_layout.cc#L129) [新](../src/markdown/layout/markdown_layout_block.cc#L124) |
| C14 | 短文本自适应宽度 | 🟢 具备 | 左对齐和 start 按内容取宽，其他对齐用可用宽度 | 左对齐和 LTR 的 start 按内容取宽，RTL 的 start 按定宽重排 | [旧](../src/markdown/layout/markdown_layout.cc#L244) [段落](../src/markdown/layout/markdown_layout_paragraph.cc#L129) [根盒](../src/markdown/layout/markdown_layout_block.cc#L255) |
| C15 | 空文档宽度 | 🟢 具备 | 默认宽度为零 | 默认宽度为零 | [旧](../src/markdown/layout/markdown_layout.cc#L27) [新](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1068) |
| C16 | View 独立内边距 | 🟢 具备 | SetPaddings 写入 root，Page 按根内边距排版 | 根盒读取 root.block，独立于普通段落样式 | [View](../src/markdown/view/markdown_view_measurer.cc#L116) [Page](../src/markdown/layout/markdown_layout.cc#L27) [根盒](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L255) |
| C17 | 普通段落盒样式 | 🟢 具备 | normalText.block 逐顶层普通段落应用 | Markdown 和纯文本均按顶层普通段落应用，独立于 tight | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L197) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L413) |
| C18 | 块最大宽度 | 🟢 具备 | 限制可用内容宽 | 按盒样式限宽 | [旧](../src/markdown/layout/markdown_layout.cc#L149) [新](../src/markdown/layout/markdown_layout_block.cc#L175) |
| C19 | 相邻非负上下外边距 | 🟢 具备 | 取较大值 | 非负时仍取较大值 | [旧](../src/markdown/layout/markdown_layout.cc#L127) [新](../src/markdown/layout/markdown_layout_block.cc#L15) |
| C20 | 相邻负外边距 | 🟡 差异 | 直接取较大值 | 最大正值加最小负值 | [旧](../src/markdown/layout/markdown_layout.cc#L127) [新](../src/markdown/layout/markdown_layout_block.cc#L15) |
| C21 | 容器首尾间距 | 🟡 差异 | 分摊至首尾元素 | 父子独立，非根包含末子底边距 | [旧](../src/markdown/parser/markdown_parser.cc#L1017) [新](../src/markdown/layout/markdown_layout_block.cc#L158) |
| C22 | 首段去顶空白 | 🟢 具备 | 清首段上外边距和内边距 | 构建时从首端清到首个需要绘制的块，保留根内边距 | [旧](../src/markdown/element/markdown_document.cc#L778) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L129) |
| C23 | 尾段去底空白 | 🟢 具备 | 清尾段下外边距、内边距、段后距 | 构建时从尾端清到最后一个需要绘制的块，同时清除段后距 | [旧](../src/markdown/element/markdown_document.cc#L785) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L117) |
| C24 | 重排保留旧绘制结果 | 🟢 具备 | 旧 Page 保持旧元素 | 旧 RenderParagraph 保持独立段落和区域 | [旧](../src/markdown/layout/markdown_layout.cc#L48) [新](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1451) |

<a id="group-d"></a>

## D 标题、引用、代码与分隔线

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| D01 | 标题分级 | 🟢 具备 | H1 至 H6 基础样式 | 复用 GetHNStyle | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L969) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L408) |
| D02 | 标题块样式 | 🟢 具备 | 按级别取外边距等 | 复用 GetHNBlockStyle | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L989) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L409) |
| D03 | 嵌套标题或代码的段落样式 | 🟢 具备 | 引用优先，其次为列表 | 按容器设置段落样式，保留标题或代码的文字样式 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L720) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L420) |
| D04 | 引用正文 | 🟢 具备 | 套用 quote 基础样式 | 子段落继承引用样式 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L642) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L279) |
| D05 | 引用缩进 | 🟡 差异 | 首层含左边框，额外层叠加 indent | 每层盒子都加 indent 和自身内外边距 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L133) [新](../src/markdown/layout/markdown_layout_quote.cc#L11) |
| D06 | 引用实线 | 🟢 具备 | 按引用范围画竖线 | 引用块挂线附件 | [旧](../src/markdown/draw/markdown_drawer.cc#L130) [新](../src/markdown/layout/markdown_layout_quote.cc#L23) |
| D07 | 引用虚线 | 🟡 差异 | 逐段画小矩形 | 走统一路径绘制，虚线间距计算改变 | [旧](../src/markdown/draw/markdown_drawer.cc#L139) [新](../src/markdown/render/markdown_render_block.cc#L92) |
| D08 | 引用线首尾收缩 | 🟢 具备 | 按 shrink 缩短 | 两端均收缩 | [旧](../src/markdown/draw/markdown_drawer.cc#L127) [新](../src/markdown/render/markdown_render_block.cc#L25) |
| D09 | 引用线圆角 | 🟡 差异 | 按 radius 画圆角矩形 | 正半径触发圆头线帽 | [旧](../src/markdown/draw/markdown_drawer.cc#L131) [新](../src/markdown/render/markdown_render_block.cc#L92) |
| D10 | 嵌套引用线范围 | 🟡 差异 | 外层额外边线，内层按段落边框 | 每个引用节点按自身盒高画线 | [旧](../src/markdown/layout/markdown_layout.cc#L65) [新](../src/markdown/layout/markdown_layout_quote.cc#L23) |
| D11 | 围栏代码字面量 | 🟢 具备 | 去反引号围栏，正文不解析行内样式 | RawText 保留正文 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L580) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L203) |
| D12 | 代码块内部空行 | 🟢 具备 | 显式换行 | 插入 BreakLine | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L600) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L210) |
| D13 | 未闭合围栏 | 🟢 具备 | 保留余下代码 | 仅排除实际闭合行 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L585) [新](../testing/markdown/single_point_tests/markdown_parser_discount_tests.cc#L306) |
| D14 | 代码块边框 | 🟢 具备 | 矩形及圆角描边 | 实线边框和圆角 | [旧](../src/markdown/draw/markdown_drawer.cc#L184) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L43) |
| D15 | 代码块背景范围 | 🟡 差异 | 文本 run 底色 | 代码块整块填色，代码文字 run 不设置块底色 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L595) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L47) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1402) |
| D16 | 代码块按内容宽度横滚 | 🟢 具备 | 按 maxWidth 或自然宽排版 | 文字可超出视口，按 maxWidth 或自然宽度排版，单独记录滚动宽度 | [旧](../src/markdown/layout/markdown_layout.cc#L232) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L101) |
| D17 | 分隔线厚度 | 🟢 具备 | 顶边框占高度 | 独立线条占高度 | [旧](../src/markdown/layout/markdown_layout.cc#L140) [新](../src/markdown/layout/markdown_layout_split.cc#L11) |
| D18 | 分隔线行数 | 🟢 具备 | 不消耗文本行 | 同样不计行 | [旧](../src/markdown/layout/markdown_layout.cc#L296) [新](../src/markdown/layout/markdown_layout_split.cc#L19) |
| D19 | 分隔线绘制宽度 | 🟡 差异 | 以边框区域为基准 | 使用内容盒，受 padding 和圆头影响 | [旧](../src/markdown/draw/markdown_drawer.cc#L191) [新](../src/markdown/layout/markdown_layout_split.cc#L28) |
| D20 | 分隔线段后距 | 🟢 具备 | 取普通文本段后距 | 同样赋给分隔线 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L317) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L292) |

<a id="group-e"></a>

## E 列表与任务项

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| E01 | 有序起始编号 | 🟢 具备 | 使用列表起始下标 | 起始下标加同级序号 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L211) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L375) |
| E02 | 递增编号 | 🟢 具备 | 同级递增 | 按兄弟序号递增 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L141) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L375) |
| E03 | 编号格式 | 🟢 具备 | 数字、字母、罗马数字 | 复用编号函数 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L224) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L375) |
| E04 | 混合编号 | 🟢 具备 | 随嵌套层级循环 | 按层级取模 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L829) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L373) |
| E05 | 无序项目符号 | 🟢 具备 | 实心圆、圆环、方形 | 共用标记委托 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L813) [新](../src/markdown/layout/markdown_layout_list_item.cc#L89) |
| E06 | 混合项目符号 | 🟢 具备 | 随嵌套层级循环 | 按层级取模 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L808) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L385) |
| E07 | 勾选状态 | 🟢 具备 | 区分已选和未选 | 任务状态进 DOM 及标记 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L794) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L119) |
| E08 | 复选框大小 | 🟢 具备 | 按任务样式配置 | 共用任务标记委托 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L801) [新](../src/markdown/layout/markdown_layout_list_item.cc#L84) |
| E09 | 复选框颜色 | 🟢 具备 | 框色和勾色 | 共用绘制委托 | [旧](../src/markdown/element/markdown_run_delegates.cc#L17) [新](../src/markdown/layout/markdown_layout_list_item.cc#L84) |
| E10 | 标记与正文间隔 | 🟢 具备 | 使用标记边距 | 标记列预留间隔 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L816) [新](../src/markdown/layout/markdown_layout_list_item.cc#L113) |
| E11 | 标记垂直对齐 | 🟢 具备 | 按行内对齐方式排版 | 按首行度量定位 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L819) [新](../src/markdown/layout/markdown_layout_list_item.cc#L42) |
| E12 | 换行悬挂缩进 | 🟢 具备 | 设置悬挂缩进 | 正文列预留标记宽度 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1014) [新](../src/markdown/layout/markdown_layout_list_item.cc#L125) |
| E13 | 子块首行无普通文字的列表项 | 🟡 差异 | 先产生标记段落再排子块 | 标记寻找首个已排文字行 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L91) [新](../src/markdown/layout/markdown_layout_list_item.cc#L18) |
| E14 | 空任务项 | 🟡 差异 | 复选框作为一字符段落 | 只放标记，占一行、零字符 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L259) [新](../src/markdown/layout/markdown_layout_list_item.cc#L167) |
| E15 | 嵌套缩进 | 🟡 差异 | 层数乘配置或推导的 indent | 祖先逐项预留标记列，额外层另加缩进 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L145) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L340) |
| E16 | 紧凑和宽松列表间距 | 🟡 差异 | 忽略 tight 回调 | 宽松列表给项加段后距 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L74) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L363) |
| E17 | 无序标记字符数 | 🟡 差异 | 默认 Embed 的形状占一字符 | 标记独立绘制，零字符 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L820) [新](../src/markdown/layout/markdown_layout_list_item.cc#L175) |
| E18 | 有序编号字符数 | 🟡 差异 | 默认 Embed 的编号文字计入字符 | 整个编号在正文之外 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L846) [新](../src/markdown/layout/markdown_layout_list_item.cc#L175) |
| E19 | 任务标记字符数 | 🟡 差异 | 任务框占一字符 | 标记在正文之外 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L804) [新](../src/markdown/layout/markdown_layout_list_item.cc#L175) |

<a id="group-f"></a>

## F 表格

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| F01 | 表头识别 | 🟢 具备 | 首行为表头 | 单元格携带 header 标志 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L882) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L232) |
| F02 | 表格列切分 | 🟢 具备 | 按竖线切分，跳过转义 | 共用 SplitTableRow | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L885) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L224) |
| F03 | 列对齐语法 | 🟢 具备 | 按冒号推导左中右 | 共用 ParseTableAlignments | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L892) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L225) |
| F04 | 不等长表格行 | 🟢 具备 | 以表头列数为准 | 短行补空，长行截断 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L934) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L236) |
| F05 | 表内富文本 | 🟢 具备 | 单元格运行行内解析器 | 按单元格构建行内内容 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L950) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L248) |
| F06 | 表头独立字样 | 🟢 具备 | 使用表头文字样式 | 按单元格选表头样式 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L911) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L493) |
| F07 | 列宽共享 | 🟢 具备 | 全列统一宽度 | 复用 column_widths | [旧](../src/markdown/layout/markdown_layout.cc#L345) [新](../src/markdown/layout/markdown_layout_table.cc#L149) |
| F08 | 列宽需求 | 🟡 差异 | 预排后取最大区域宽 | 整形后取最大固有宽 | [旧](../src/markdown/layout/markdown_layout.cc#L324) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L72) |
| F09 | 窄列优先分配 | 🟢 具备 | 满足窄列，剩余均分 | FitColumns 同策略 | [旧](../src/markdown/layout/markdown_layout.cc#L358) [新](../src/markdown/layout/markdown_layout_table.cc#L21) |
| F10 | 表格最小宽度 | 🟢 具备 | 不足时各列均分增量 | 按净宽补齐 | [旧](../src/markdown/layout/markdown_layout.cc#L388) [新](../src/markdown/layout/markdown_layout_table.cc#L123) |
| F11 | 单元格最大宽度 | 🟢 具备 | 限制列需求 | 限制各单元格固有宽度 | [旧](../src/markdown/layout/markdown_layout.cc#L377) [新](../src/markdown/layout/markdown_layout_table.cc#L53) |
| F12 | 表头盒约束 | 🟡 差异 | 测量统一使用正文单元格配置 | 表头 padding 和最大宽度独立 | [旧](../src/markdown/layout/markdown_layout.cc#L359) [新](../src/markdown/parser/builder/markdown_layout_table_builder.cc#L100) |
| F13 | 文本宽度取整 | 🟢 具备 | 向上取整后排文字 | 保留小数列界，仅文字取整 | [旧](../src/markdown/layout/markdown_layout.cc#L400) [新](../src/markdown/layout/markdown_layout_table.cc#L203) |
| F14 | 单元格二次排版 | 🟢 具备 | 使用最终列宽 | 最终分配列宽后排版 | [旧](../src/markdown/layout/markdown_layout.cc#L407) [新](../src/markdown/layout/markdown_layout_table.cc#L156) |
| F15 | 横滚表格自然宽度 | 🟢 具备 | 可超过视口，受表格 maxWidth 限制 | 滚动时扩展列宽预算 | [旧](../src/markdown/layout/markdown_layout.cc#L232) [新](../src/markdown/layout/markdown_layout_table.cc#L110) |
| F16 | 行高 | 🟢 具备 | 取最高格再计内边距 | 取最大格盒高 | [旧](../src/markdown/layout/markdown_layout.cc#L417) [新](../src/markdown/layout/markdown_layout_table.cc#L161) |
| F17 | 单元格水平对齐 | 🟢 具备 | 在段落应用对齐 | 写入段落对齐 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L915) [新](../src/markdown/parser/builder/markdown_layout_table_builder.cc#L124) |
| F18 | 单元格垂直对齐 | 🟢 具备 | 顶、中、底 | 按格子剩余高度偏移 | [旧](../src/markdown/layout/markdown_layout.cc#L439) [新](../src/markdown/layout/markdown_layout_table.cc#L175) |
| F19 | 每行计一个文档行 | 🟢 具备 | 单元格折行不加行 | 行内不套用文档行数上限 | [旧](../src/markdown/layout/markdown_layout.cc#L287) [新](../src/markdown/layout/markdown_layout_table.cc#L152) |
| F20 | 限行时参与定宽的行 | 🟡 差异 | 全表参与 | 先排除超过行数预算的行 | [旧](../src/markdown/layout/markdown_layout.cc#L348) [新](../src/markdown/layout/markdown_layout_table.cc#L88) |
| F21 | 限行时的结果范围 | 🟡 差异 | 裁高度，仍统计整表行和字符 | 只累计实际排入的行和字符 | [旧](../src/markdown/layout/markdown_layout.cc#L287) [新](../src/markdown/layout/markdown_layout_table.cc#L142) |
| F22 | 限高时单元格内容 | 🟡 差异 | 格内不限高，表整体判溢出 | 逐行传递剩余高度，可在格内截断 | [旧](../src/markdown/layout/markdown_layout.cc#L409) [新](../src/markdown/layout/markdown_layout_table.cc#L154) |
| F23 | 网格线占位 | 🟡 差异 | 线画在已有格上 | 行列边线参与盒尺寸 | [旧](../src/markdown/draw/markdown_drawer.cc#L258) [新](../src/markdown/layout/markdown_layout_table.cc#L116) |
| F24 | 纯色表背景 | 🟢 具备 | 整表填色 | 表块背景 | [旧](../src/markdown/draw/markdown_drawer.cc#L233) [新](../src/markdown/parser/builder/markdown_layout_table_builder.cc#L50) |
| F25 | 表头和正文行底色 | 🟢 具备 | 分别填色 | 非棋盘模式按行填色 | [旧](../src/markdown/draw/markdown_drawer.cc#L320) [新](../src/markdown/parser/builder/markdown_layout_table_builder.cc#L72) |
| F26 | 棋盘色叠加 | 🟡 差异 | 棋盘底上再画表头和正文背景 | 棋盘色替代行底色，透明色也生效 | [旧](../src/markdown/draw/markdown_drawer.cc#L369) [新](../src/markdown/parser/builder/markdown_layout_table_builder.cc#L106) |
| F27 | 整表外框 | 🟢 具备 | FullRect | 表块四边 | [旧](../src/markdown/draw/markdown_drawer.cc#L277) [新](../src/markdown/parser/builder/markdown_layout_table_builder.cc#L55) |
| F28 | 横向分隔线 | 🟢 具备 | 全框可选横线 | 非首行的上边 | [旧](../src/markdown/draw/markdown_drawer.cc#L293) [新](../src/markdown/parser/builder/markdown_layout_table_builder.cc#L82) |
| F29 | 纵向分隔线 | 🟢 具备 | 全框可选纵线 | 非首列的左边 | [旧](../src/markdown/draw/markdown_drawer.cc#L301) [新](../src/markdown/parser/builder/markdown_layout_table_builder.cc#L103) |
| F30 | 行底线模式 | 🟢 具备 | 每行下划线 | 行下边框 | [旧](../src/markdown/draw/markdown_drawer.cc#L310) [新](../src/markdown/parser/builder/markdown_layout_table_builder.cc#L67) |
| F31 | 圆角裁剪 | 🟢 具备 | 扩展画布 ClipPath | 圆角表保留渲染块并裁剪 | [旧](../src/markdown/draw/markdown_drawer.cc#L360) [新](../src/markdown/render/markdown_render_block.cc#L321) |

<a id="group-g"></a>

## G 资源、图片与公式

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| G01 | 延迟创建对象 | 🟢 具备 | 排版时解析占位请求 | AppendToParagraph 时加载 | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L29) [新](../src/markdown/layout/markdown_layout_inline.cc#L21) |
| G02 | 普通占位字符 | 🟢 具备 | 图片、视图、公式各占一字符 | 非 ghost 对象加一 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1150) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L196) |
| G03 | 列表内可用宽度 | 🟢 具备 | 图片等扣标记宽度 | 在正文列统一扣除 | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L22) [新](../src/markdown/layout/markdown_layout_list_item.cc#L125) |
| G04 | 预排和复排的加载次数 | 🟡 差异 | 同一 pending 首次加载后复用 | 占位资源可用宽度不变时复用预排段落，变化时重建并重新请求 | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L29) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L86) |
| G05 | 图片 URL | 🟢 具备 | 传给 Loader | 传给 Loader | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L109) [新](../src/markdown/layout/markdown_layout_inline.cc#L74) |
| G06 | 图片默认宽高 | 🟢 具备 | 未指定时使用图片样式 | 使用相同默认值 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1135) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L218) |
| G07 | 显式图片宽高 | 🟢 具备 | Embed 对源尺寸执行 DPToPx | 构建图片占位时分别将显式宽、高从 dp 换算为 px | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1133) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L218) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L177) |
| G08 | 图片最大高度 | 🟡 差异 | Embed 传 -1 | 使用剩余布局高度 | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L106) [新](../src/markdown/layout/markdown_layout_inline.cc#L75) |
| G09 | 图片圆角 | 🟢 具备 | 半径传给宿主 | 半径传给宿主 | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L111) [新](../src/markdown/layout/markdown_layout_inline.cc#L76) |
| G10 | 主图失败换备用图 | 🟢 具备 | 请求 altImage | 再次请求备用 URL | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L112) [新](../src/markdown/layout/markdown_layout_inline.cc#L79) |
| G11 | 图注文字 | 🟢 具备 | 创建图注段落 | 使用相同 ImageWithCaption | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L144) [新](../src/markdown/layout/markdown_layout_inline.cc#L92) |
| G12 | 图注上下位置 | 🟢 具备 | 读取 captionPosition | 传入 caption.position | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L146) [新](../src/markdown/layout/markdown_layout_inline.cc#L93) |
| G13 | 图注水平对齐 | 🟢 具备 | 按图注样式对齐 | 传入 caption.align | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L147) [新](../src/markdown/layout/markdown_layout_inline.cc#L94) |
| G14 | 图注样式继承 | 🟢 具备 | 在所在 run 上覆盖图注样式 | 先继承图片所在位置的文字样式，再应用 imageCaption 样式 | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L133) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L227) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1560) |
| G15 | 纯图片段落自动居中 | 🟡 差异 | 无普通文本时水平和垂直居中，包括连续多图 | 构建时仅在段落的唯一直接子节点为真实图片时设置水平和垂直居中，多图保留原对齐 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L751) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L449) [单图](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1582) [其他情况](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1608) |
| G16 | 禁用图片替代文本 | 🟢 具备 | 加载失败时不显示 alt | 关闭 enableAltText 后仍尝试备用图，加载失败时保留零宽占位和原始 alt，不绘制替代文本 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1087) [新](../src/markdown/layout/markdown_layout_inline.cc#L43) [开关测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1625) [备用图测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1023) |
| G17 | 图片 alt 内的富文本 | 🟡 部分 | 加入替代符并独立解析行内语法 | DOM 可留子树，回退只创建普通文本 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1095) [新](../src/markdown/layout/markdown_layout_inline.cc#L46) |
| G18 | 替代文本按原图尺寸适配 | 🔴 缺失 | 按目标框和比例缩小 | 没有定宽高回退框 | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L160) [新](../src/markdown/layout/markdown_layout_inline.cc#L46) |
| G19 | inlineview 协议 | 🟢 具备 | 提取 ID，按行内视图加载 | InlineView 载荷和包装器 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1118) [新](../src/markdown/layout/markdown_layout_inline.cc#L138) |
| G20 | blockview 协议 | 🟢 具备 | 按块视图加载 | 按外部传入的宽度测量宿主，按正文列宽占位 | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L58) [新](../src/markdown/layout/markdown_layout_inline.cc#L134) |
| G21 | 块视图在列表内的宽度 | 🟡 差异 | 单独处理悬挂缩进 | 建树时将列表项首行起始和表格内的块视图转成行内视图，其他块视图占满外部传入的宽度 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1131) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L238) [通栏实现](markdown_block_view_layout.md) |
| G22 | 空视图 ID | 🟡 差异 | 直接忽略 | 仍会创建请求 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1122) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L209) |
| G23 | 视图加载失败 | 🟡 差异 | 空委托，alt 可复制 | 非空 alt 也参与显示 | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L48) [新](../src/markdown/layout/markdown_layout_inline.cc#L43) |
| G24 | 行内公式请求 | 🟢 具备 | 向宿主传公式体 | 相同 LoadFormula 接口 | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L72) [新](../src/markdown/layout/markdown_layout_inline.cc#L122) |
| G25 | 公式文字样式 | 🟢 具备 | 传入继承的字号和颜色 | 读取当前 run 的字号和颜色 | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L72) [新](../src/markdown/layout/markdown_layout_inline.cc#L122) |
| G26 | 独占一段的展示公式 | 🟢 具备 | 传 display=true | 提升为块公式，传 true | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1268) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L275) |
| G27 | 混排展示公式 | 🟡 差异 | 按定界符传 display | 按是否为独立块判断，混排传 false | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1269) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L121) |
| G28 | 公式失败回退 | 🟢 具备 | 显示含定界符的原文 | 加载失败时绘制含定界符的原文 | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L78) [新](../src/markdown/layout/markdown_layout_inline.cc#L129) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2424) |

<a id="group-h"></a>

## H 外部 Parser 与替换节点

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| H01 | 按名称选择解析器 | 🟡 部分 | 编译开关下查 Provider、传 ud、缺省回退 Embed | 能直接 Build 外部 DOM，现有分派仍去 Converter | [旧](../src/markdown/parser/markdown_parser.cc#L1039) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L194) |
| H02 | 外部 DOM 块结构输入 | 🟢 具备 | Converter 遍历根和子节点 | Builder 可直接消费根及后继 | [旧](../src/markdown/parser/markdown_parser.cc#L413) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L253) |
| H03 | 外部表格逐格标头 | 🟢 具备 | 读取每格 IsHeader | 允许同一行混合表头与正文 | [旧](../src/markdown/parser/markdown_parser.cc#L351) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L481) |
| H04 | 外部单元格覆盖列对齐 | 🟢 具备 | 单格优先 | 单格、列、基础样式依次决议 | [旧](../src/markdown/parser/markdown_parser.cc#L359) [新](../src/markdown/parser/builder/markdown_layout_table_builder.cc#L21) |
| H05 | 外部图片缺省尺寸 | 🟡 差异 | Converter 直接传 DOM 尺寸 | 缺省改取图片样式尺寸 | [旧](../src/markdown/parser/markdown_parser.cc#L474) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L218) |
| H06 | 替换节点 ID | 🟢 具备 | 按遍历序列编号，表格结构节点单独处理 | 按本次构建的遍历顺序编号，与布局节点 ID 独立。切片与全文的替换节点 ID 可能不同 | [旧](../src/markdown/parser/markdown_parser.cc#L415) [新](../include/markdown/parser/builder/markdown_layout_tree_builder.h#L85) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2956) |
| H07 | 替换节点无 data | 🟢 具备 | 回退传节点地址 | 同样使用节点地址 | [旧](../src/markdown/parser/markdown_parser.cc#L202) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L158) |
| H08 | 替换数据存活期 | 🟡 差异 | 别名 shared_ptr 保留 Parser 至解析请求 | 借用裸指针，调用者须覆盖每轮排版 | [旧](../src/markdown/parser/markdown_parser.cc#L202) [新](../include/markdown/parser/builder/markdown_layout_tree_builder.h#L19) |
| H09 | 行内替换加载 | 🟢 具备 | 向宿主传 data、ID 和尺寸 | 调用 LoadReplacementView | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L85) [新](../src/markdown/layout/markdown_layout_inline.cc#L141) |
| H10 | 行内替换对齐 | 🟢 具备 | 设置 Middle | 设置 Middle 并包装 | [旧](../src/markdown/parser/markdown_parser.cc#L485) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L154) |
| H11 | 块替换的选区语义 | 🟡 差异 | 占一字符，隐形 V 加 ghost 对象 | 独立段落中的替换视图占一字符，保留替代文本，跳过文本矩形查询 | [旧](../src/markdown/parser/markdown_parser.cc#L223) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L467) |
| H12 | 替换结果的 alt 回填 | 🟢 具备 | 保存返回的 alt_text 供取文 | 保存宿主返回的 alt_text 并按占位符位置取文 | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L90) [新](../src/markdown/layout/markdown_layout_inline.cc#L147) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1136) |

<a id="group-i"></a>

## I 截断与溢出

`LayoutBox::overflow_` 表示是否溢出。溢出时，`text_overflow_` 记录最后一个实际排入的元素的处理策略。段落沿用自身的 `kClip` 或 `kEllipsis`，表格沿用[正文单元格的配置](../src/markdown/parser/builder/markdown_layout_table_builder.cc#L42)，分隔线使用 `kClip`。没有溢出或没有元素排入时，该字段为空。View 仍通过 Document 发送溢出事件。

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| I01 | 段落行数上限 | 🟢 具备 | 按段落样式设置 maxLines | 共享段落样式函数 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L386) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L521) |
| I02 | 全文行数预算 | 🟢 具备 | 按已排行数扣减 | 对子树传 remaining_lines | [旧](../src/markdown/layout/markdown_layout.cc#L34) [新](../src/markdown/layout/markdown_layout_block.cc#L125) |
| I03 | 排版后恢复段落行数设置 | 🟢 具备 | 临时覆盖再恢复 | 保存并恢复原值 | [旧](../src/markdown/layout/markdown_layout.cc#L491) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L147) |
| I04 | 段内文字省略符 | 🟢 具备 | 文字截断传给 Textra | Ellipsis 且为 Text 时设置 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L354) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L523) |
| I05 | 跨段行数耗尽 | 🟢 具备 | 可在上一段末行补省略符 | 最外层排版溢出时，给最后一个完整排入的段落补一次省略符，同步宽度和字符终点 | [旧](../src/markdown/layout/markdown_layout.cc#L508) [新](../src/markdown/layout/markdown_layout_block.cc#L239) [嵌套段落测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2067) |
| I06 | 下一段高度不足 | 🟢 具备 | 会尝试 ForceAppendEllipsis | 下一段未排入时补在上一段末行。已有段内截断、Clip 或末块为表格、分隔线时跳过 | [旧](../src/markdown/layout/markdown_layout.cc#L150) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L243) [限高测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2037) |
| I07 | Clip 末行部分可见 | 🟢 具备 | 显式允许末行超高，整页裁剪 | 保留部分可见的末行，超出页面的部分由画布裁掉，不补省略符。完全不可见的行不计入字符范围 | [旧](../src/markdown/layout/markdown_layout.cc#L477) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L118) [限高和前缀绘制测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2203) |
| I08 | 溢出状态计算 | 🟡 差异 | 结合 BreakPage、后继块及 Page 状态 | 按段落行、是否满区及子盒溢出汇总 | [旧](../src/markdown/layout/markdown_layout.cc#L493) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L160) |
| I09 | 溢出事件 | 🟡 部分 | 满足 FullFilled 等条件回调 OnTextOverflow | 根布局盒提供可用于回调的溢出策略，尚未接入 View 回调 | [旧](../src/markdown/layout/markdown_layout.cc#L50) [新](../src/markdown/layout/markdown_layout_block.cc#L211) [跨段与重排](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2139) [表格](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2162) |
| I10 | 自定义截断视图加载 | 🟢 具备 | 按实际段宽延迟 LoadInlineView | 建树时保存视图 ID。全文溢出后，仅在最后一个可截断段落按实际可用宽度加载一次 | [旧](../src/markdown/element/markdown_document.cc#L311) [配置](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L203) [加载](../src/markdown/layout/markdown_layout_paragraph.cc#L253) |
| I11 | 自定义截断视图测量 | 🟢 具备 | 按段宽 Measure 并设置省略委托 | 按段宽以 AtMost 测量，Textra 用实测宽高和基线为末行留位，截断视图不占正文字符 | [旧](../src/markdown/element/markdown_document.cc#L295) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L256) [限行测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2326) |
| I12 | 截断末行坐标 | 🟢 具备 | GetTruncationOrigin 加上末段偏移 | 末行对齐后保存视图在段落内容区内的矩形，渲染段落可独立查询。视图放不下时不记录位置 | [旧](../src/markdown/element/markdown_document.cc#L126) [定位](../src/markdown/layout/markdown_layout_paragraph.cc#L272) [查询](../include/markdown/render/markdown_render_paragraph.h#L69) |
| I13 | 自定义截断 Align | 🟢 具备 | 独立于普通内联视图定位 | 将段落内容区的宿主原点加上截断偏移，单独对齐。被挤出末行的普通视图不参与对齐 | [旧](../src/markdown/view/markdown_view_measurer.cc#L212) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L205) [混排测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2394) |
| I14 | 自定义截断 SetBounds | 🟢 具备 | 无需先 Align 即可发布 | 渲染树按页面坐标发布边界，支持在绘制前独立调用。前缀未到截断处时清空边界并跳过绘制 | [旧](../src/markdown/view/markdown_view_renderer.cc#L169) [边界](../src/markdown/render/markdown_render_tree.cc#L181) [绘制](../src/markdown/render/markdown_render_paragraph.cc#L315) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2276) |

<a id="group-j"></a>

## J 源码、字符与取文

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| J01 | 读取当前渲染版本的原文 | 🟢 具备 | GetContent 读已提交文档 | GetSourceContent 返回构建时传入的完整 Markdown 或纯文本 | [旧](../src/markdown/view/markdown_view.cc#L606) [新](../include/markdown/render/markdown_render_tree.h#L43) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2168) |
| J02 | 内容 ID 读取 | 🟢 具备 | GetContentID 读已提交文档 | GetSourceContentID 返回该渲染版本的内容 ID | [旧](../src/markdown/view/markdown_view.cc#L613) [新](../include/markdown/render/markdown_render_tree.h#L44) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2142) |
| J03 | 排版后字符区间 | 🟢 具备 | 各段起点及末行终点 | 布局块和渲染节点有全局半开区间 | [旧](../src/markdown/layout/markdown_selection.cc#L233) [新](../include/markdown/render/markdown_render_node.h#L42) |
| J04 | 截断后的全局字符计数 | 🟡 差异 | 按元素原始起点加末区域长度 | 逐块累计已排入字符，补省略符后更新末段及祖先的字符终点 | [旧](../src/markdown/layout/markdown_selection.cc#L238) [新](../src/markdown/layout/markdown_layout_block.cc#L263) |
| J05 | 全量解析字符范围 | 🔴 缺失 | 段落及表格保留排版前全文字符数 | 仅累加已排字符，未排兄弟无完整区间 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L758) [新](../src/markdown/layout/markdown_layout_block.cc#L229) |
| J06 | 按语法标签取源范围 | 🟡 部分 | GetSyntaxSourceRanges 扫扁平元素，实际返回受限 | 节点有类型和源范围，无按 tag 聚合查询 | [旧](../src/markdown/element/markdown_document.cc#L325) [新](../include/markdown/layout/markdown_layout_node.h#L41) |
| J07 | 源偏移转字符偏移 | 🟢 具备 | MarkdownOffsetToCharOffset | Render Tree 按源码区间二分查询已排版字符偏移 | [旧](../src/markdown/element/markdown_document.cc#L552) [新](../src/markdown/render/markdown_render_tree.cc#L163) [表格测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2132) |
| J08 | 字符偏移转源偏移 | 🟢 具备 | CharOffsetToMarkdownOffset | 同一份映射支持按字符偏移或区间反查源码 | [旧](../src/markdown/element/markdown_document.cc#L580) [新](../src/markdown/render/markdown_render_tree.cc#L111) |
| J09 | 语法间隙的首尾归属 | 🟢 具备 | Inclusive 与 Exclusive 区分边界 | 区间起点取后一片段的开头，右开终点取前一片段的末尾 | [旧](../src/markdown/element/markdown_document.cc#L567) [新](../src/markdown/render/markdown_render_tree.cc#L41) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2027) |
| J10 | 图片和内联视图的源区间折算 | 🟢 具备 | 整段语法映成一个字符 | 图片和视图各占一个字符，角标和行内留白不占字符 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1153) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L195) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2112) |
| J11 | 跨行公式的源区间折算 | 🟢 具备 | 补偿各行前缀后映成一个字符 | 按原文首尾码点记录整段公式，引用前缀计入源区间 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1275) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L305) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2126) |
| J12 | 实体的非等长源映射 | 🟡 差异 | 从实体开头只登记一个源码码点 | 保留整个实体的源码区间，反查实体末尾时可覆盖完整语法 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1317) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L162) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2087) |
| J13 | 已生成内容的区间改样式 | 🟢 具备 | ApplyStyleInRange 作用于普通段落，跳过表格 | 按全局已排字符区间修改文字颜色和背景色，覆盖所有相交段落及表格单元格 | [旧](../src/markdown/element/markdown_document.cc#L525) [新](../src/markdown/render/markdown_render_tree.cc#L144) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2361) |
| J14 | 按全局区间取可见正文 | 🟢 具备 | 按最后已排字符裁切 | 按全局已排字符区间拼接各段的交集，排除截断后的正文 | [旧](../src/markdown/layout/markdown_selection.cc#L592) [新](../include/markdown/render/markdown_render_tree.h#L87) [跨段测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2242) [截断测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2272) |
| J15 | 复制时的段落分隔 | 🟢 具备 | 完整段尾补换行 | 取到完整段尾补换行，已有换行时不重复添加 | [旧](../src/markdown/layout/markdown_selection.cc#L608) [新](../src/markdown/render/markdown_render_paragraph.cc#L117) [纯文本测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2265) |
| J16 | 复制时的表格分隔 | 🟢 具备 | 格间空格，行末换行 | 同行非空单元格之间用空格，格内分段和行末用换行 | [旧](../src/markdown/layout/markdown_selection.cc#L614) [新](../src/markdown/render/markdown_render_block.cc#L172) [跨格测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2255) [格内分段](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2517) |
| J17 | 复制无序标记 | 🟢 具备 | 展开为减号和空格 | 选到列表项首字符时补减号和空格 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L793) [新](../src/markdown/layout/markdown_layout_list_item.cc#L95) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2288) |
| J18 | 复制有序编号 | 🟢 具备 | 编号是正文的一部分 | 使用绘制时的编号与标点，后接空格，多段正文只补一次 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L846) [新](../src/markdown/layout/markdown_layout_list_item.cc#L95) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2310) |
| J19 | 复制任务状态 | 🟢 具备 | 展开为已选或未选前缀 | 按任务状态补 `[x] ` 或 `[ ] ` 前缀 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L804) [新](../src/markdown/layout/markdown_layout_list_item.cc#L95) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2300) |
| J20 | 复制图片替代文本 | 🟢 具备 | 将形状替换为 alt | 按段内位置展开图片 alt，关闭显示时仍保留 | [旧](../src/markdown/element/markdown_element.cc#L17) [新](../src/markdown/render/markdown_render_paragraph.cc#L86) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1625) |
| J21 | 复制内联视图替代文本 | 🟢 具备 | 按形状位置读 alt | 行内和块级视图均按一个字符展开替代文本 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1125) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L229) [行内](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2185) [块级](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1697) |
| J22 | 复制公式原文 | 🟢 具备 | 保留公式定界符 | 向宿主传公式体，取文时展开含定界符的原文 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1265) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L373) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2205) |

<a id="group-k"></a>

## K 行、命中与几何查询

`GetLineTexts()` 在排版后即可调用，无需先对齐或构建 Render Tree。它按文档顺序逐段返回实际排入的每一行，去掉两端的 CR 和 LF，保留空行和空格。列表标记只附加到已有的首行。表格按行、列顺序遍历单元格，格内的每个段落和自动折行都分别取文。空表格行没有段落行时不产生文本。排版限行仍按表格行计算，因此返回条数可能与根盒的 `line_count_` 不同。[省略后的末行](../testing/markdown/single_point_tests/markdown_layout_tree_tests.cc#L575)截止到实际排入的字符，省略号和自定义截断视图不计入文本。

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| K01 | 已排逻辑行数 | 🟢 具备 | Page 汇总 | 根 LayoutBox.line_count 可读，表格限行差异见 F | [旧](../src/markdown/layout/markdown_selection.cc#L249) [新](../src/markdown/layout/markdown_layout_block.cc#L228) |
| K02 | 全文行尾字符序列 | 🟡 部分 | 按段落行和表格行汇总 | 可读段内行及部分表格行界，无统一序列 | [旧](../src/markdown/layout/markdown_selection.cc#L256) [新](../src/markdown/layout/markdown_layout_table.cc#L68) |
| K03 | 逐行文本 | 🟡 差异 | 表格每行合并为一条文本 | Layout Tree 逐段按实际排版行取文，单元格内的折行各返回一条 | [旧](../src/markdown/element/markdown_document.cc#L212) [新](../src/markdown/layout/markdown_layout_tree.cc#L45) [段落](../testing/markdown/single_point_tests/markdown_layout_tree_tests.cc#L485) [表格](../testing/markdown/single_point_tests/markdown_layout_tree_tests.cc#L539) |
| K04 | 页面点到最近区域 | 🟢 具备 | 按 y 找最近区域 | 逐层选择最近的子节点，普通块先比较纵向距离，再比较横向距离 | [旧](../src/markdown/layout/markdown_selection.cc#L93) [新](../src/markdown/render/markdown_render_block.cc#L139) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2453) |
| K05 | 段内点到字符 | 🟢 具备 | 就近行内定位，越行尾留在本行 | 二分查找最近行，再按行内横坐标取字符，下标不越过本行末尾 | [旧](../src/markdown/layout/markdown_selection.cc#L29) [新](../src/markdown/render/markdown_render_paragraph.cc#L32) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2453) |
| K06 | 表格点到单元格 | 🟡 差异 | 定位行、列和格内行，空单元格取自身起始下标 | 按 X 二分选列，再按 Y 选格内段落。空单元格取横向最近的非空列，等距向左 | [旧](../src/markdown/layout/markdown_selection.cc#L54) [新](../src/markdown/render/markdown_render_block.cc#L139) [内边距](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2485) [连续空列](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2731) |
| K07 | 点到句子范围 | 🟢 具备 | 按中英文句末符扩展 | 按触点两侧最近的句末符取已排区间，占位符计一个字符 | [旧](../src/markdown/layout/markdown_selection.cc#L720) [新](../src/markdown/render/markdown_render_paragraph.cc#L52) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2632) |
| K08 | 点到段落范围 | 🟢 具备 | 返回段落或所在单元格范围 | 返回命中段落的全局已排区间，包括表格单元格内的段落 | [旧](../src/markdown/layout/markdown_selection.cc#L41) [新](../src/markdown/render/markdown_render_paragraph.cc#L18) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2682) |
| K09 | 字符区间到字形框 | 🟢 具备 | CharBounding 用字符实际上下沿 | GetTextCharBoundingRect 逐行返回选中字符的包围框，计入滚动偏移，保留视口外的部分 | [旧](../src/markdown/layout/markdown_selection.cc#L517) [查询](../src/markdown/render/markdown_render_tree.cc#L217) [段内计算](../src/markdown/render/markdown_render_paragraph.cc#L156) [混排测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1767) |
| K10 | 字符区间到逐行行框 | 🟢 具备 | LineBounding 支持跨段取矩形 | GetTextLineBoundingRect 按文档顺序返回跨段行框，使用整行高度和页面坐标。附件共用区间查找逻辑 | [旧](../src/markdown/layout/markdown_selection.cc#L510) [区间查找](../src/markdown/render/markdown_render_block.cc#L153) [查询](../src/markdown/render/markdown_render_tree.cc#L222) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1726) |
| K11 | 字符区间到选区框 | 🟢 具备 | 按滚动视口裁剪，完全移出的行在边缘保留零宽或零高矩形 | 按段落全局偏移和视口边缘裁剪行框，完全移出的行仍保留空框和原有顺序 | [旧](../include/markdown/layout/markdown_selection.h#L164) [裁剪](../include/markdown/render/markdown_render_node.h#L99) [嵌套视口](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1837) [上下边缘](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2788) |
| K12 | 多行合并外接矩形 | 🟢 具备 | GetSelectionClosedRectByCharPos | GetTextBoundingRect 遍历时直接合并可见行框，无可见内容时返回空矩形 | [旧](../src/markdown/layout/markdown_selection.cc#L213) [新](../src/markdown/render/markdown_render_tree.cc#L235) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1726) |
| K13 | 跨单元格区间矩形 | 🟢 具备 | 加入格位置及格内偏移 | 按段落的页面坐标取行框，包含各列位置、内边距与垂直对齐偏移 | [旧](../src/markdown/layout/markdown_selection.cc#L526) [新](../src/markdown/render/markdown_render_paragraph.cc#L185) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1794) |
| K14 | 区间到布局区域序列 | 🔴 缺失 | 返回区域、字符基址、偏移和行底 | 无此组合结果 | [旧](../src/markdown/layout/markdown_selection.cc#L640) [新](../include/markdown/render/markdown_render_node.h#L42) |
| K15 | 静态页面原点 | 🟢 具备 | Page 存区域绝对位置 | `GetPageOrigin()` 返回静态页面坐标，`GetOrigin()` 返回对齐时的宿主绝对坐标 | [旧](../include/markdown/element/markdown_page.h#L49) [新](../include/markdown/render/markdown_render_node.h#L45) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L201) |

<a id="group-l"></a>

## L 链接、图片与曝光

[全局列表](../src/markdown/layout/markdown_layout_paragraph.cc#L223)以本次排版结果为准。截断穿过链接时只保留已排部分，未排入的链接和图片不登记。缩短绘制前缀或滚动视口不会改变列表。[重排测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2985)验证不同渲染结果各自保留原有范围和文案。

`GetLinksByViewRect` 和 `GetImageByViewRect` 接收页面坐标下的视口矩形，按[文档顺序](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3477)返回指向本棵树中记录的只读指针。URL 相同、位置不同的记录分别返回。查询考虑[当前滚动偏移和各级裁剪](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3533)，只要有一部分可见就返回，仅接触边界时跳过。旧版取两个角命中的字符区间，可能把跨行链接的空白和已裁掉的表格列算入结果，因此这两项标为行为有差异。

[`GetClickTargetByPoint`](../src/markdown/render/markdown_render_tree.cc#L426) 接收页面坐标，按[链接、图片、全局文字附件](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3587)的优先级返回一个目标。文字按命中字符的可见行框判断，图片按完整 drawable 的可见区域判断。[空单元格和单元格内留白](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2541)不会触发相邻链接。默认查询全部已排字符，打字机播放时传入与绘制相同的 `max_char_count`，负范围附件随当前显示进度移动。View 仍通过 Document 分发点击事件。

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| L01 | 非空链接 URL 和段内范围 | 🟢 具备 | 记录 URL 和段内起点、长度 | LayoutParagraph.links_ 记录局部区间 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1075) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L259) |
| L02 | 零长度链接登记 | 🟡 差异 | Embed 增加链接时未判断字符数 | 只保存非空区间 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1074) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L257) |
| L03 | 全局链接列表 | 🟢 具备 | GetLinks 和 GetLinkUrl 按文档遍历，包括表内 | GetLinks 按文档顺序保存 URL、标题和全局已排字符区间，包含表格内链接 | [旧](../src/markdown/view/markdown_view.cc#L639) [新](../include/markdown/render/markdown_render_tree.h#L88) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2940) |
| L04 | 链接可读文字 | 🟢 具备 | GetContent 展开链接内替代文本 | GetContent 按段内范围展开替代文本，排除列表标记和段尾分隔符 | [旧](../src/markdown/element/markdown_document.cc#L29) [新](../src/markdown/render/markdown_render_tree.cc#L369) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2940) |
| L05 | 链接外接矩形 | 🟢 具备 | 按全局链接范围查询 | 将链接的全局 range_ 传给 GetTextBoundingRect，按当前滚动和裁剪计算 | [旧](../src/markdown/view/markdown_view.cc#L665) [新](../src/markdown/render/markdown_render_tree.cc#L243) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2940) |
| L06 | 链接点击 | 🟡 部分 | 字符命中链接后回调 URL 和内容 | 在可见字符上命中链接，返回 URL 和可读文字，尚未接入回调 | [旧](../src/markdown/view/markdown_view_gesture.cc#L177) [新](../src/markdown/render/markdown_render_tree.cc#L426) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3508) |
| L07 | 成功图片登记 | 🟢 具备 | 按 URL、全局字符位置、Drawable 登记 | 仅登记已排入且加载成功的图片，保留原 URL、全局字符位置和图注包装前的 Drawable | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L121) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L230) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2973) |
| L08 | 图片 URL 枚举 | 🟢 具备 | 枚举登记图片，备用图仍报原 URL | 按 GetImages 顺序读取 url_，重复 URL 分别保留，备用图仍使用原 URL | [旧](../src/markdown/element/markdown_document.cc#L354) [新](../include/markdown/render/markdown_render_tree.h#L89) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1030) |
| L09 | 图片点击 | 🟡 部分 | 按单字符位置匹配并回调 URL | 按图片可见边界命中并返回原 URL，带链接的图片优先命中链接，尚未接入回调 | [旧](../src/markdown/view/markdown_view_gesture.cc#L183) [新](../src/markdown/render/markdown_render_tree.cc#L426) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1076) |
| L10 | 视口内查链接 | 🟡 差异 | 按矩形两角对应字符范围求交 | 逐行判断链接与视口是否相交，跨行链接只返回一次 | [旧](../src/markdown/element/markdown_document.cc#L75) [新](../src/markdown/render/markdown_render_tree.cc#L375) [跨行测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3508) |
| L11 | 视口内查图片 | 🟡 差异 | 按图片字符位置过滤 | 用 drawable 的完整边界与视口求交，包含图注和两侧留白 | [旧](../src/markdown/element/markdown_document.cc#L95) [新](../src/markdown/render/markdown_render_tree.cc#L412) [图注测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1072) |
| L12 | 文字附件点击 | 🟡 部分 | 命中有 ID 的全局附件，回调其 ID | 按添加顺序命中首个 ID 非空的全局附件，支持源码范围和负端点，尚未接入回调 | [旧](../src/markdown/element/markdown_document.cc#L619) [新](../src/markdown/render/markdown_render_tree.cc#L426) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3623) |

<a id="group-m"></a>

## M 整页绘制与外部附件

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| M01 | 整页绘制 | 🟢 具备 | Drawer 遍历区域 | RenderTree 从根节点开始绘制，段落负责文字及附件 | [旧](../src/markdown/draw/markdown_drawer.cc#L17) [新](../src/markdown/render/markdown_render_tree.cc#L267) |
| M02 | 普通文本绘制 | 🟢 具备 | 调用 LayoutDrawer | 整段调用 DrawLayoutPage | [旧](../src/markdown/draw/markdown_drawer.cc#L389) [新](../src/markdown/render/markdown_render_paragraph.cc#L271) |
| M03 | 图文混排绘制 | 🟢 具备 | Textra 调度形状委托 | 保留段落和已排 run | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L14) [新](../src/markdown/layout/markdown_layout_inline.cc#L62) |
| M04 | 整页矩形裁剪 | 🟡 差异 | 每次绘制都按测量尺寸与上限的交集裁剪 | 排版溢出或单个字形超宽时在根节点裁剪。通栏块视图保留页面的全部可用宽度 | [旧](../src/markdown/draw/markdown_drawer.cc#L20) [裁剪范围](../src/markdown/layout/markdown_layout_tree.cc#L185) [绘制](../src/markdown/render/markdown_render_block.cc#L214) [通栏测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2226) |
| M05 | 背景层附件绘制 | 🟡 差异 | 全局背景先于页面内的块背景和正文 | 各段落在块背景之上依次绘制全局背景、段内背景、正文 | [旧](../src/markdown/draw/markdown_drawer.cc#L24) [新](../src/markdown/render/markdown_render_paragraph.cc#L260) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1545) |
| M06 | 前景层附件绘制 | 🟡 差异 | 在所有区域画完后统一绘制全局前景 | 各段落在正文之后依次绘制段内前景、全局前景，后续块可覆盖前一段的前景 | [旧](../src/markdown/draw/markdown_drawer.cc#L58) [新](../src/markdown/render/markdown_render_paragraph.cc#L299) [顺序测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1922) |
| M07 | 传入全局 text-mark-attachments | 🟢 具备 | 解析数组并挂到 Page | RenderTree 持有附件，两端均非负时在添加时分发并缓存段内行框。清空全局附件会保留段内样式 | [旧](../src/markdown/view/markdown_view.cc#L301) [解析](../src/markdown/style/markdown_style_reader.cc#L1669) [挂载](../src/markdown/render/markdown_render_tree.cc#L198) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1545) |
| M08 | 附件使用源文索引 | 🟢 具备 | 按源位置和首尾规则转换 | 传入 MarkdownContext 时保留 `indexType=source`，挂载时由 Render Tree 换算并分发到段落 | [旧](../src/markdown/style/markdown_style_reader.cc#L1687) [转换](../src/markdown/render/markdown_render_tree.cc#L201) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2027) |
| M09 | 附件跨段连续绘制 | 🟢 具备 | 计算全局范围的多行总宽 | 按段落分发局部字符区间、行框、累计偏移和总宽，绘制时继承祖先的裁剪和滚动 | [旧](../src/markdown/draw/markdown_drawer.cc#L424) [分发](../src/markdown/render/markdown_render_tree.cc#L235) [跨段测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1612) [滚动测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1678) |
| M10 | 附件负索引 | 🟢 具备 | 相对当前展示终点求位置 | 任一端点为负时，按本帧可见范围解析，`-1` 表示右开端点。每层先画固定附件，再画动态附件，各组内保持添加顺序。绘制结束后清空本帧分发的动态附件，包括跳过的段落 | [旧](../src/markdown/draw/markdown_drawer.cc#L409) [分发与清理](../src/markdown/render/markdown_render_tree.cc#L271) [绘制顺序](../src/markdown/render/markdown_render_paragraph.cc#L247) [回退测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1870) [清理测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L1969) |
| M11 | markdown-effect | 🟡 部分 | 转换为前景附件 | RenderTree 可以挂载转换后的前景附件，View 的 effect 更新仍只传给 Page | [旧](../src/markdown/view/markdown_view.cc#L19) [新](../src/markdown/render/markdown_render_paragraph.cc#L299) |

<a id="group-n"></a>

## N 前缀绘制与动画度量

普通 `Draw(canvas, context, count)` 只绘制前缀。需要光标时，先在布局侧为当前进度[准备打字机帧](../include/markdown/render/markdown_render_tree.h#L173)，自定义光标使用与布局树对齐相同的文档原点。绘制同一帧可复用已测量的光标。步数、内容完成状态或[滚动偏移](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3060)变化后重新准备帧。目标为块视图或光标完全移出裁剪区时隐藏光标。

布局完成后，`layout->GetHeightByCharCount(count)` 返回页面顶部到最后一个已显示字符所在行底的距离。表格按整行计高。首次查询部分高度时，Layout Tree 记录普通行和表格行的全局字符终点与行底，之后二分查找，重排后重新生成。查询无需先调用 `Align`。进度达到或超过本次已排字符总数时，返回完整页面高度，包含根节点底部内边距。

光标可见时，`GetHeightByCharCount(count, true)` 取下一个字符所在的文本行或表格行底部。光标尺寸和对齐方式不影响高度。光标移到最后一个字符时，底部内边距仍等到该字符显示后才计入。已有帧可用 `GetTypewriterHeight(frame)` 直接读取进度和光标显隐。预取时可直接传入预测进度与光标显隐，无需准备新帧。View 的高度过渡仍由旧链路驱动。

```cpp
auto frame = tree->PrepareTypewriterFrame(context, count, content_complete);
float height = layout->GetTypewriterHeight(frame);
float target_height = layout->GetHeightByCharCount(predicted_count, has_cursor);
frame.AlignCursor(document_origin);
tree->Draw(canvas, context, frame);
```

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| N01 | 按已排字符画前缀 | 🟢 具备 | 逐行累计至上限 | Draw(max_char_count) 使用全局上限 | [旧](../src/markdown/draw/markdown_typewriter_drawer.cc#L91) [新](../src/markdown/render/markdown_render_paragraph.cc#L254) |
| N02 | 跨块前缀 | 🟢 具备 | 到达上限停止 | 按节点区间跳过后续兄弟 | [旧](../src/markdown/draw/markdown_drawer.cc#L53) [新](../include/markdown/render/markdown_render_node.h#L123) |
| N03 | 附件随字符揭示 | 🟢 具备 | 只画可见范围，保持总宽 | 全局和段内附件共用前缀绘制逻辑，只在段内范围部分可见时重取可见行框 | [旧](../src/markdown/draw/markdown_drawer.cc#L431) [新](../src/markdown/render/markdown_render_paragraph.cc#L211) |
| N04 | 表格随进度控制边框高度 | 🟢 具备 | 根据可见行确定表框高度 | 保留表块时查行末和底边 | [旧](../src/markdown/draw/markdown_typewriter_drawer.cc#L193) [新](../src/markdown/render/markdown_render_block.cc#L224) |
| N05 | 分隔线位于字符上限 | 🟡 差异 | 旧正文达到上限后终止后续区域 | 零字符节点在恰好到达终点时仍绘制 | [旧](../src/markdown/draw/markdown_typewriter_drawer.cc#L102) [新](../include/markdown/render/markdown_render_node.h#L126) |
| N06 | 列表标记揭示时机 | 🟡 差异 | 默认 Embed 按标记字符推进 | 标记跟随列表项绘制，无独立字符步 | [旧](../src/markdown/draw/markdown_typewriter_drawer.cc#L96) [新](../src/markdown/render/markdown_render_block.cc#L315) |
| N07 | 向逐行动画提供行末 | 🟡 部分 | GetLineEndCharIndices 驱动 line-expand | 布局树已记录动态高度对应的行末，尚未向逐行动画提供行末数组 | [旧](../src/markdown/view/markdown_view.cc#L560) [新](../src/markdown/render/markdown_render_paragraph.cc#L254) |
| N08 | 默认打字机光标 | 🟢 具备 | 生成并绘制省略号光标 | 默认省略号使用目标字符的字号，连续相同字号复用已测量的光标 | [旧](../src/markdown/draw/markdown_typewriter_drawer.cc#L219) [新](../src/markdown/render/markdown_render_tree.cc#L477) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3014) |
| N09 | 自定义光标加载测量 | 🟢 具备 | 排版时加载且测量 | 每次页面排版按外部宽高加载光标，以外部宽度为上限测量一次。加载失败时隐藏 | [旧](../src/markdown/layout/markdown_layout.cc#L51) [新](../src/markdown/layout/markdown_layout_tree.cc#L28) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2558) |
| N10 | 光标跟随可见字符 | 🟡 差异 | 按最后可见字符框取右沿 | 还有正文时取下一个已排字符的左沿，到达当前末尾时取末字右沿 | [旧](../src/markdown/draw/markdown_typewriter_drawer.cc#L173) [新](../src/markdown/render/markdown_render_tree.cc#L503) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3089) |
| N11 | 光标行尾换行 | 🟡 差异 | 宽度不足时移至下一行 | 跟随下一个字的实际换行和跨段位置，光标宽度不触发额外换行 | [旧](../src/markdown/draw/markdown_typewriter_drawer.cc#L19) [新](../src/markdown/render/markdown_render_tree.cc#L503) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2558) |
| N12 | 光标垂直对齐 | 🟢 具备 | 按顶、底、居中或基线定位 | 按目标字所在行的顶部、底部、中心或基线定位 | [旧](../src/markdown/draw/markdown_typewriter_drawer.cc#L25) [新](../src/markdown/render/markdown_render_tree.cc#L523) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2611) |
| N13 | 流式结束时光标显隐 | 🟢 具备 | 结合步数和 contentComplete | 零步和空文档隐藏。已显示到末尾时，流式内容保留光标，内容完成后隐藏 | [旧](../src/markdown/draw/markdown_typewriter_drawer.cc#L81) [新](../src/markdown/render/markdown_render_tree.cc#L496) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2558) |
| N14 | 自定义光标 Align | 🟢 具备 | 布局侧按缓存位置对齐 | AlignCursor 将帧内光标位置加上宿主传入的文档原点 | [旧](../src/markdown/view/markdown_view.cc#L261) [新](../include/markdown/render/markdown_render_tree.h#L160) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2558) |
| N15 | 自定义光标 SetBounds | 🟢 具备 | 渲染侧更新或清空边界 | 传入打字机帧即可在绘制前或绘制时按页面坐标设置光标边界，隐藏时清空 | [旧](../src/markdown/view/markdown_view_renderer.cc#L598) [新](../src/markdown/render/markdown_render_tree.cc#L336) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2558) |
| N16 | 普通行动态高度 | 🟡 差异 | 按当前行底及光标底取高 | 有光标时取下一字符所在行底，隐藏时取最后一个已显示字符所在行底，终点返回完整高度 | [旧](../src/markdown/draw/markdown_typewriter_drawer.cc#L170) [新](../src/markdown/layout/markdown_layout_tree.cc#L115) [嵌套与重排](../testing/markdown/single_point_tests/markdown_layout_tree_tests.cc#L16) [裁剪](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2203) |
| N17 | 表格动态高度 | 🟡 差异 | 按当前字符所在行底计算 | 按整行计高，光标跨到下一表格行时提前计入该行高度 | [旧](../src/markdown/draw/markdown_typewriter_drawer.cc#L158) [新](../src/markdown/layout/markdown_layout_tree.cc#L92) [换行与空格子](../testing/markdown/single_point_tests/markdown_layout_table_tests.cc#L102) [跨行光标](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2653) |
| N18 | 高度过渡预取 | 🟢 具备 | 为预测动画步求目标高度 | 按预测步数和光标显隐查询目标高度，无需准备预测帧 | [旧](../src/markdown/view/markdown_view.cc#L242) [新](../src/markdown/layout/markdown_layout_tree.cc#L115) [预取](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2511) |

<a id="group-o"></a>

## O 横向滚动

[GetScrollableRegions()](../include/markdown/render/markdown_render_tree.h#L45) 返回当前渲染树中可横滚的块，按树的先序排列，父块在子块之前。列表直接引用树内节点，可以读取各自的局部视口、内容宽度和横向偏移。未排入的块、仅裁剪的块和内容恰好放下的块均不登记。每次建树独立收集，列表下标只在该渲染结果内有效。

`GetScrollableRegionByPoint(point)` 使用页面坐标，按绘制顺序从后往前查找。视口随祖先滚动，受祖先裁剪，自身滚动只移动内容。嵌套时优先命中可见的内层视口，未命中返回 `nullptr`。

`CanScroll(point, motion)` 只判断同一个命中区域。手指向左拖时 X 位移为负，向右为正。水平位移非零、绝对值不小于垂直位移且该方向还有滚动余量时返回 `true`。即使余量小于本次位移也可以滚动。查询不修改偏移，内层到达边界时也不会自动改选外层。

在可写的 Render Tree 上按点取得 `RenderBlock` 后，拖动期间可用 `SetScrollXOffset(起始偏移 + 水平位移)` 更新内容位置。传入值是相对初始位置的绝对偏移，向左为负。方法会中断惯性，按视口与内容边界限幅，实际位置发生变化时返回 `true`。

松手时调用 `StartScrollInertia(velocity_x)`，速度单位为像素每秒，方向与拖动一致。速度按指数衰减，时间常数为 200 毫秒，到达边界或降至每秒 5 像素时停止。调用方逐帧传入距上一帧的毫秒数，`AdvanceScrollInertia(elapsed_ms)` 返回是否需要重绘，`HasScrollInertia()` 表示是否需要下一帧。再次按下时可调用 `StopScrollInertia()`。当前 View 仍走 Document，尚未接入这套帧更新。

[BuildRenderTree](../src/markdown/layout/markdown_layout_tree.cc#L148) 生成的新树滚动偏移为零。需要继承时，在渲染线程换树前单独调用 `next->InheritScrollState(*displayed)`，读取当前显示树的最新偏移并按新视口限幅。新树只继承偏移，旧树保留自己的偏移和惯性。

重排和重新解析都按 `LayoutBlock::GetId()` 匹配。新旧块都可横滚且 `GetType()` 相同时才继承偏移。渲染节点展平、可滚列表的下标变化都不影响匹配。文档 ID 和源码不参与判断，因此在前面插入同类型的块时，偏移会跟随原来的排版节点 ID。

每个渲染节点的 [`GetGlobalOffset()`](../include/markdown/render/markdown_render_node.h#L47) 返回节点左上角在页面中的当前位置，包含祖先滚动。块的 `GetGlobalContentOffset()` 还计入自身滚动。排版时的 `GetPageOrigin()` 和对齐时的 `GetOrigin()` 保持不变，见[嵌套滚动测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3413)。

手动滚动、惯性滚动和重排继承改变偏移后，滚动块直接遍历子节点。每个子节点按父块当前内容原点和自身局部位置重新计算全局偏移。段落在同一次遍历内用这个偏移更新每个 drawable 的 `SetBounds`，无需重新排版或 `Align`。打字机尚未显示自定义截断视图时，滚动会保持其隐藏状态。见[嵌套表格](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2543)、[偏移继承](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2601)、[截断视图](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2630)、[图片与公式](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2663)和[块视图与替换视图](../testing/markdown/single_point_tests/markdown_inline_view_tests.cc#L146)。

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| O01 | 滚动视口与内容宽分开 | 🟢 具备 | 区域有视口及实际内容边界 | 保留 viewport_rect 和 content_width | [旧](../src/markdown/layout/markdown_layout.cc#L203) [新](../include/markdown/render/markdown_render_block.h#L71) |
| O02 | 绘制时应用偏移 | 🟢 具备 | 先裁剪再水平平移 | 同样执行 ClipRect、Translate | [旧](../src/markdown/draw/markdown_drawer.cc#L41) [新](../src/markdown/render/markdown_render_block.cc#L300) |
| O03 | 激活可滚动状态 | 🟢 具备 | 内容超视口才标记为可滚动 | 开启横滚且内容宽度大于视口宽度时激活，并登记到渲染树 | [旧](../src/markdown/layout/markdown_layout.cc#L203) [新](../src/markdown/layout/markdown_layout_block.cc#L70) [嵌套与重排](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3094) [表格](../testing/markdown/single_point_tests/markdown_layout_block_tests.cc#L576) |
| O04 | 按点定位横滚目标 | 🟢 具备 | 遍历可滚区域的视口 | 按页面坐标命中最上层的可见横滚视口 | [旧](../src/markdown/view/markdown_view_gesture.cc#L297) [新](../src/markdown/render/markdown_render_tree.cc#L105) [嵌套表格](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3137) |
| O05 | 按区域读取偏移 | 🟡 部分 | GetScrollXRegionOffset | 通过块的 GetScrollXOffset 读取偏移，尚无旧区域序号映射 | [旧](../src/markdown/element/markdown_document.cc#L402) [新](../include/markdown/render/markdown_render_block.h#L75) |
| O06 | 写偏移并限幅 | 🟢 具备 | SetScrollXRegionOffset 按两侧边界夹取 | SetScrollXOffset 按块的视口和内容宽度限幅，并返回偏移是否变化 | [旧](../src/markdown/element/markdown_document.cc#L418) [新](../src/markdown/render/markdown_render_block.cc#L234) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3199) |
| O07 | 重排继承滚动 | 🟢 具备 | 按区域序号和元素类型恢复 | 按 LayoutBlock 的 ID 和类型匹配滚动块，并按新视口限幅 | [旧](../src/markdown/element/markdown_page.cc#L18) [新](../src/markdown/render/markdown_render_tree.cc#L125) [重排](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3298) [换树](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3351) [重解析](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3379) |
| O08 | 横滚后点命中补偿 | 🟢 具备 | 反向扣除水平偏移 | 按节点当前全局偏移换算触点，视口外的已排字符也可命中 | [旧](../include/markdown/layout/markdown_selection.h#L84) [新](../src/markdown/render/markdown_render_block.cc#L113) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2614) |
| O09 | 横滚后子视图位置 | 🟢 具备 | 刷新区域内内联视图边界 | 滚动偏移变化后递归更新滚动区域内的块背景、列表标记、段落占位对象和可见的截断视图 | [旧](../src/markdown/element/markdown_document.cc#L443) [偏移更新](../src/markdown/render/markdown_render_block.cc#L234) [递归遍历](../src/markdown/render/markdown_render_block.cc#L244) [边界](../src/markdown/render/markdown_render_paragraph.cc#L18) |
| O10 | 横滚后选区跟随 | 🔴 缺失 | 重算选区和手柄 | 查询会反映最新滚动偏移，尚未接入选区与手柄刷新 | [旧](../src/markdown/view/markdown_view_gesture.cc#L251) [新](../src/markdown/render/markdown_render_tree.cc#L222) |

<a id="group-p"></a>

## P 子视图与手势

渲染线程可在首次挂载或继承滚动偏移后调用 [`UpdateDrawableBounds()`](../src/markdown/render/markdown_render_tree.cc#L327)，从根节点递归更新所有已排入的 drawable，直接使用缓存的页面坐标，无需先调用 `Align()` 或 `Draw()`。横滚时从发生位移的块开始递归，同步更新后代节点的全局偏移。传入字符数时，普通占位对象保留完整边界，截断视图按显示进度更新或清空。传入[打字机帧](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L3075)还会设置自定义光标的位置。逐帧绘制只更新截断视图和光标。

[`MarkdownRenderTree::GetInlineViews()`](../include/markdown/render/markdown_render_tree.h#L92) 按文档顺序返回成功加载且最终排入的视图，重复 ID 分别登记。每条记录包含 ID、全局字符下标、实际块级标记和加载器返回的原始视图指针。指针在该渲染树存活期间有效。图片走 `GetImages()`，[截断视图](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2488)和[打字机光标](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2627)单独管理。

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| P01 | 内联视图的基线 | 🟢 具备 | 按宿主垂直对齐方式测量 | 复用 MarkdownInlineViewWrapper | [旧](../include/markdown/element/markdown_run_delegates.h#L249) [新](../src/markdown/layout/markdown_layout_inline.cc#L153) |
| P02 | 已加载内联视图登记 | 🟢 具备 | 保存 ID、字符位置、块标志、对象 | Render Tree 统一登记行内和块级视图，列表首行和表格内按行内视图登记 | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L51) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L253) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3657) |
| P03 | 替换视图登记 | 🟢 具备 | 以节点编号作为 ID | 将本次构建的节点编号转为十进制字符串，与普通视图一起登记 | [旧](../src/markdown/layout/markdown_drawable_layout.cc#L92) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L32) [重排测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3699) |
| P04 | 普通对象原点 | 🟢 具备 | 按一个字符的字形框取左上角 | 段落边框盒原点加内容区偏移和 Textra 最终偏移 | [旧](../src/markdown/element/markdown_document.cc#L111) [新](../src/markdown/layout/markdown_layout_paragraph.cc#L191) |
| P05 | 块视图原点 | 🟢 具备 | 文档内 x 固定为 0 | 文档内 x 为 0，宿主坐标取 `Align` 传入的 `origin.x_` | [旧](../src/markdown/element/markdown_document.cc#L120) [新](../src/markdown/layout/markdown_layout_tree.cc#L144) [定位](../src/markdown/layout/markdown_layout_paragraph.cc#L190) [位置快照](../include/markdown/render/markdown_render_paragraph.h#L65) |
| P06 | 内联视图布局对齐 | 🟢 具备 | 遍历已加载视图并 Align | 按最终可见字符范围向对象转发 Align | [旧](../src/markdown/view/markdown_view_measurer.cc#L197) [新](../src/markdown/layout/markdown_layout_tree.cc#L144) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1792) |
| P07 | 图片布局对齐 | 🟢 具备 | 按字符原点调用 Align | 普通图片按行内位置对齐，带图注图片另计图注偏移 | [旧](../src/markdown/view/markdown_view_measurer.cc#L205) [新](../src/markdown/element/markdown_run_delegates.cc#L356) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L1910) |
| P08 | 内联视图渲染边界 | 🟢 具备 | 渲染线程独立 SetBounds | 首次挂载可统一更新行内、块级和替换视图的完整边界，横滚时只更新受影响的子树 | [旧](../src/markdown/view/markdown_view_renderer.cc#L157) [新](../src/markdown/render/markdown_render_paragraph.cc#L19) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L3029) |
| P09 | 图片渲染边界 | 🟢 具备 | 渲染线程独立 SetBounds | 首次挂载和横滚时均可更新图片边界，带图注时只取图片区域 | [旧](../src/markdown/view/markdown_view_renderer.cc#L163) [图注](../src/markdown/element/markdown_run_delegates.cc#L360) [测试](../testing/markdown/single_point_tests/markdown_layout_tree_builder_tests.cc#L2800) |
| P10 | 移除失效的宿主子视图 | 🔴 缺失 | 对新旧图片与视图集合做差集 | 已有图片与视图列表，View 尚未接入差集处理 | [旧](../src/markdown/view/markdown_view.cc#L496) [新](../include/markdown/render/markdown_render_tree.h#L35) |
| P11 | 长按选中初始字符 | 🔴 缺失 | 按触点进入选区 | 已能查询触点下的字符，长按手势仍使用 Page | [旧](../src/markdown/view/markdown_view_gesture.cc#L546) [新](../src/markdown/render/markdown_render_tree.cc#L207) |
| P12 | 程序化选区范围 | 🟡 部分 | 按渲染版本和可见步数钳制 | 有根字符终点，未交给 Gesture | [旧](../src/markdown/view/markdown_view.cc#L582) [新](../include/markdown/render/markdown_render_node.h#L42) |
| P13 | 拖动选区端点 | 🔴 缺失 | 按点重新定位并支持两端交换 | 可按点定位，尚未接入手柄拖动和端点交换 | [旧](../src/markdown/view/markdown_view_gesture.cc#L567) [新](../src/markdown/render/markdown_render_tree.cc#L207) |
| P14 | 显示选区高亮 | 🔴 缺失 | 根据选择矩形更新子视图 | 已有可见行框，尚未接入高亮子视图 | [旧](../src/markdown/view/markdown_view_gesture.cc#L652) [新](../src/markdown/render/markdown_render_tree.cc#L222) |
| P15 | 定位选区手柄 | 🔴 缺失 | 按首尾选区矩形更新 | 已有逐行矩形，尚未接入手柄定位 | [旧](../src/markdown/view/markdown_view_gesture.cc#L604) [新](../src/markdown/render/markdown_render_tree.cc#L222) |
| P16 | 读取选中文字 | 🔴 缺失 | 按选区返回替代文本展开后的内容 | 选区尚未接入跨段取文 | [旧](../src/markdown/view/markdown_view_gesture.cc#L138) [新](../include/markdown/render/markdown_render_paragraph.h#L61) |

<a id="group-q"></a>

## Q RegionView 分片

[分片接口](../include/markdown/render/markdown_render_tree.h#L196)直接复用 Render 根节点的子节点数组，按绘制顺序从 0 编号。`GetRegions()` 返回全部分片，`GetRegionCount()` 和 `GetRegion(i)` 返回数量和指定节点。整张表格作为根的直接子节点时，表格内的行、单元格和段落都归入同一分片。用 `GetRegionIndexByNode()` 可从任意后代回查分片，根节点本身返回 `-1`。

[`GetRegionRect(i)`](../src/markdown/render/markdown_render_tree.cc#L559) 返回页面坐标下的完整矩形，计入根节点的横滚偏移，分片自身滚动只移动内部内容。视口和动画查询沿用旧版的分片编号闭区间，首尾都包含，空结果为 `{-1, -1}`。字符区间仍为左闭右开。

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| Q01 | 字符定位分片 | 🟢 具备 | GetRegionIndexByCharIndex | 按直接子节点的全局字符终点二分查找，跳过无字符分片，未命中返回 `-1` | [旧](../src/markdown/element/markdown_document.cc#L620) [新](../src/markdown/render/markdown_render_tree.cc#L576) [表格测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3781) |
| Q02 | 视口定位分片 | 🟢 具备 | GetShowedRegions 包含临近区域 | 按页面纵坐标二分查找，要求分片从上到下排列且互不重叠。视口边缘落在间距内时包含两侧分片 | [旧](../src/markdown/element/markdown_document.cc#L697) [新](../src/markdown/render/markdown_render_tree.cc#L585) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3806) |
| Q03 | 视口定位额外引用线 | 🔴 缺失 | GetShowedExtraContents | 引用线归块，未提供独立可见范围 | [旧](../src/markdown/element/markdown_document.cc#L737) [新](../src/markdown/layout/markdown_layout_quote.cc#L23) |
| Q04 | 分片绘制 | 🟡 部分 | 按 Region 取矩形、裁剪、平移并画附件 | 可按分片取节点和页面矩形，在父坐标画子树，尚未接入分片画布的裁剪、平移和附件绘制 | [旧](../src/markdown/draw/markdown_drawer.cc#L65) [新](../include/markdown/render/markdown_render_node.h#L51) |
| Q05 | 引用线分片绘制 | 🟡 部分 | 独立的额外边线 Drawable | 块内能画，未接独立边线视图 | [旧](../src/markdown/draw/markdown_drawer.cc#L109) [新](../src/markdown/render/markdown_render_block.cc#L307) |
| Q06 | 按前后动画步找变化区域 | 🟢 具备 | 含负索引附件扩展和反向步进 | 按前后步数定位首尾分片，支持回退，并按负索引附件的最小端点向前扩展 | [旧](../src/markdown/element/markdown_document.cc#L668) [新](../src/markdown/render/markdown_render_tree.cc#L610) [测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3831) |
| Q07 | 动画局部重绘 | 🔴 缺失 | 仅请求受影响的可见分片 | 可查到变化分片范围，尚未接入可见分片刷新 | [旧](../src/markdown/view/markdown_view_renderer.cc#L581) [新](../src/markdown/render/markdown_render_tree.cc#L610) |
| Q08 | 滚动局部重绘 | 🔴 缺失 | 按 Region 请求重绘或整页回退 | 可由滚动块回查所属分片，尚未请求宿主局部或整页重绘 | [旧](../src/markdown/view/markdown_view_renderer.cc#L259) [新](../src/markdown/render/markdown_render_tree.cc#L567) |
| Q09 | 视口创建和回收分片 | 🔴 缺失 | 裁剪范围驱动可见项及普通、横滚视图池 | 现有池绑定 Page 区域 | [旧](../src/markdown/view/markdown_view_renderer.cc#L440) [新](../include/markdown/render/markdown_render_tree.h#L35) |
| Q10 | 换文档重绑分片 | 🔴 缺失 | 重新绑定持有 Document 的 Drawable | 无 RenderTree 绑定路径 | [旧](../src/markdown/view/markdown_view_renderer.cc#L322) [新](../include/markdown/render/markdown_render_tree.h#L35) |

<a id="group-r"></a>

## R View 接入与事件

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| R01 | 资源加载器注入 | 🟡 部分 | View 设置 Measurer 再传给 Document | 排版使用 Context，View 的 setter 未同步到该字段 | [旧](../src/markdown/view/markdown_view.cc#L88) [新](../src/markdown/layout/markdown_layout_inline.cc#L100) |
| R02 | 测量入口 | 🔴 缺失 | 按输入类型创建 Document，返回 Page 尺寸 | 未选择新链路，也未适配 LayoutBox 测量值 | [旧](../src/markdown/view/markdown_view_measurer.cc#L161) [新](../include/markdown/layout/markdown_layout_tree.h#L45) |
| R03 | 解析结束事件 | 🔴 缺失 | 解析和可选 trim 后、排版前回调 | 新解析和构建未接 OnParseEnd | [旧](../src/markdown/view/markdown_view_measurer.cc#L173) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L194) |
| R04 | 发布布局结果 | 🔴 缺失 | RendererBundle 持有 Document 和本帧状态 | BuildRenderTree 有结果，未进入传递通道 | [旧](../src/markdown/view/markdown_view.cc#L353) [新](../src/markdown/layout/markdown_layout_tree.cc#L148) |
| R05 | 渲染侧切换版本 | 🔴 缺失 | Renderer 与 Gesture 使用同一提交文档 | 未共同消费同一 RenderTree | [旧](../src/markdown/view/markdown_view.cc#L383) [新](../include/markdown/render/markdown_render_tree.h#L25) |
| R06 | 整页绘制入口 | 🔴 缺失 | ViewRenderer 创建普通或打字机 Drawer | 未调用 RenderTree.Draw | [旧](../src/markdown/view/markdown_view_renderer.cc#L642) [新](../include/markdown/render/markdown_render_tree.h#L114) |
| R07 | 实际可见矩形 | 🔴 缺失 | 页面大小、布局上限和宿主裁剪相交 | 未按新布局结果计算 | [旧](../src/markdown/view/markdown_view_renderer.cc#L182) [新](../include/markdown/render/markdown_render_tree.h#L35) |
| R08 | 链接进出曝光 | 🔴 缺失 | 按 URL 和起点比较前后集合，带文案 | 可查询视口内的链接和文案，尚未接入新旧集合比较与事件回调 | [旧](../src/markdown/view/markdown_view.cc#L455) [新](../include/markdown/render/markdown_render_tree.h#L95) |
| R09 | 图片进出曝光 | 🔴 缺失 | 按 URL 和字符位置比较前后集合 | 可查询视口内的图片，尚未接入新旧集合比较与事件回调 | [旧](../src/markdown/view/markdown_view.cc#L430) [新](../include/markdown/render/markdown_render_tree.h#L96) |
| R10 | 动画步数上限 | 🟡 部分 | 按 Page 字符数设置 Animator | 根有已排字符终点，口径及接入待处理 | [旧](../src/markdown/view/markdown_view.cc#L234) [新](../include/markdown/render/markdown_render_node.h#L42) |

<a id="group-s"></a>

## S 旧类另有的方法

以下方法在旧类中有实现。检索当前仓库的生产源码，未见 View 或平台层调用这些 Document 方法。仓库外是否使用未知，单独列为兼容性检查项。

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| S01 | 通过 ID 查单个视图原点 | 🔴 缺失 | GetInlineViewOrigin 兼顾截断视图 | 无 ID 查询 | [旧](../src/markdown/element/markdown_document.cc#L147) [新](../include/markdown/render/markdown_render_tree.h#L35) |
| S02 | 枚举视图原点 | 🔴 缺失 | GetAllInlineViewOrigin | 无汇总 | [旧](../src/markdown/element/markdown_document.cc#L171) [新](../include/markdown/render/markdown_render_tree.h#L35) |
| S03 | 枚举视图 ID | 🟡 部分 | GetAllInlineViewId 包含截断视图 | 可从 GetInlineViews 枚举正文视图 ID，截断视图独立管理 | [旧](../src/markdown/element/markdown_document.cc#L173) [新](../include/markdown/render/markdown_render_tree.h#L92) |
| S04 | 按步查询可见内联视图 | 🔴 缺失 | GetVisibleInlineViews 兼顾光标、截断与完成状态 | 无可见 ID 列表 | [旧](../src/markdown/element/markdown_document.cc#L652) [新](../include/markdown/render/markdown_render_tree.h#L35) |
| S05 | 行号转行尾字符 | 🔴 缺失 | GetCharIndexByLineIndex | 无全文转换 | [旧](../src/markdown/layout/markdown_selection.cc#L311) [新](../include/markdown/render/markdown_render_tree.h#L35) |
| S06 | 字符转行号 | 🔴 缺失 | GetLineIndexByCharIndex | 无全文转换 | [旧](../src/markdown/layout/markdown_selection.cc#L376) [新](../include/markdown/render/markdown_render_tree.h#L35) |
| S07 | 安全边距内判断可滚动 | 🔴 缺失 | TouchPointCanScroll | 无安全边距 API | [旧](../src/markdown/element/markdown_document.cc#L382) [新](../include/markdown/render/markdown_render_block.h#L71) |
| S08 | Document 自带的触摸滚动状态机 | 🔴 缺失 | OnTouchEvent 管理按下、移动、结束 | 无同类入口，现有 View 走 Gesture | [旧](../src/markdown/element/markdown_document.cc#L470) [新](../include/markdown/render/markdown_render_block.h#L71) |

<a id="group-t"></a>

## T 新树独有或增强的能力

这些增量相对于默认 Document 路径单列。部分属于内部结构改进，仍需上层接入才能对宿主开放。

| 编号 | 最小能力 | 结论 | Document 链路 | 三树链路 | 依据 |
| --- | --- | --- | --- | --- | --- |
| T01 | 内置解析器输出可遍历 DOM | 🟢 新增 | 默认 Embed 直接生成元素 | 内置和外部可共用 DOM 到 Layout 的入口 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L55) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L414) |
| T02 | DOM 池统一持有脱树节点 | 🟢 新增 | 旧默认链路无此中间产物 | 独立节点也存活到树销毁 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L55) [新](../testing/markdown/single_point_tests/markdown_dom_tree_tests.cc#L22) |
| T03 | 代码围栏 info | 🟢 新增 | 旧默认链路跳过首行 | DOM 保留 info，Builder 尚未消费 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L580) [新](../src/markdown/parser/embed/markdown_parser_discount.cc#L204) |
| T04 | 行内链接标题留存 | 🟢 新增 | Document 链接记录未保存 title | DOM 与 Layout 均保存标题 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1075) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L259) |
| T05 | 显式嵌套布局盒 | 🟢 新增 | Converter 最后展平 | 引用、列表和表格保留层级和局部坐标，对齐后可读取边框盒与内容区在宿主中的绝对原点 | [旧](../src/markdown/parser/markdown_parser.cc#L970) [新](../src/markdown/layout/markdown_layout_block.cc#L134) [块节点原点](../include/markdown/layout/markdown_layout_block.h#L69) |
| T06 | 自动方向下的标记列镜像 | 🟢 新增 | 标记作为段内 run | 整形后依据首行解析方向移动标记列 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L820) [新](../src/markdown/layout/markdown_layout_list_item.cc#L140) |
| T07 | 单格独立背景 | 🟢 新增 | 旧默认绘制按行或整表处理 | 支持混合表头行的独立填充 | [旧](../src/markdown/draw/markdown_drawer.cc#L320) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L72) |
| T08 | 合并连续文字节点 | 🟢 新增 | 按行内节点追加文字 | 同一语义作用域且源连续才合并 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1325) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L177) |
| T09 | 无样式中间块折叠 | 🟢 新增 | 按扁平区域绘制 | 合并偏移，保留需要绘制的祖先、带标记的列表项、表格行和单元格 | [旧](../src/markdown/draw/markdown_drawer.cc#L32) [新](../src/markdown/layout/markdown_layout_block.cc#L83) |
| T10 | 不等宽的四边块边框 | 🟢 新增 | 普通块使用单一宽度及边框类型 | RenderBlock 可画互不重叠的边条 | [旧](../src/markdown/draw/markdown_drawer.cc#L165) [新](../src/markdown/render/markdown_render_block.cc#L284) |
| T11 | 单独布局子树 | 🟢 新增 | 常规入口按整页排版 | 可在 LayoutBlock 上直接 Layout | [旧](../src/markdown/layout/markdown_layout.cc#L23) [新](../src/markdown/layout/markdown_layout_block.cc#L233) |
| T12 | 布局与绘制节点各自编号 | 🟢 新增 | 主要以 Page 区域序号寻址 | 同树内按 ID 查节点，无跨树稳定映射 | [旧](../include/markdown/element/markdown_page.h#L44) [新](../src/markdown/layout/markdown_layout_tree.cc#L199) |
| T13 | span 的垂直对齐 | 🟢 新增 | Embed 未读取 span.align | 为 span 文字设置 verticalAlignment | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1381) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L347) |
| T14 | 外部有序列表右括号分隔符 | 🟢 新增 | Converter 生成句点后缀 | 手工传入的 DOM 可指定右括号，内置 Parser 仍写句点 | [旧](../src/markdown/parser/markdown_parser.cc#L746) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L377) |
| T15 | p.class 的水平间距 | 🟢 新增 | 仅覆盖上下间距 | 独立 `<p>` 同时应用左右 margin 和 padding，影响内容起点及可用宽度 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L743) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L566) |
| T16 | HTML 粗体 | 🟢 新增 | 透传子内容 | `<b>`、`<strong>` 使用 bold 样式 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1399) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L316) |
| T17 | HTML 斜体 | 🟢 新增 | 透传子内容 | `<i>`、`<em>` 使用 italic 样式 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1399) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L318) |
| T18 | HTML 删除线 | 🟢 新增 | 透传子内容 | `<s>`、`<del>`、`<strike>` 复用 Markdown 删除线 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1399) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L320) |
| T19 | HTML 下划线 | 🟢 新增 | 透传子内容 | `<u>`、`<ins>` 使用当前文字颜色绘制实线 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1399) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L322) |
| T20 | HTML 行内代码 | 🟢 新增 | 透传子内容 | `<code>` 使用 inlineCode 的文字和盒样式 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1399) [新](../src/markdown/parser/builder/markdown_layout_inline_builder.cc#L324) |
| T21 | p.class 的最小宽度 | 🟢 新增 | 类样式未覆盖此项 | 把 minWidth 传给盒模型，内容宽度仍受可用宽度限制 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L740) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L39) |
| T22 | p.class 的最大宽度 | 🟢 新增 | 类样式未覆盖此项 | 用类的 maxWidth 覆盖原限宽，默认 0 表示不额外限宽 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L740) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L40) |
| T23 | p.class 的实线边框 | 🟢 新增 | 类样式未覆盖此项 | 按指定颜色绘制，四边宽度计入布局 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L740) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L49) |
| T24 | p.class 的圆角裁剪 | 🟢 新增 | 类样式未覆盖此项 | 即使没有边框或底色，也保留圆角裁剪 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L740) [新](../src/markdown/layout/markdown_layout_block.cc#L79) |
| T25 | p.class 的背景色 | 🟢 新增 | 类样式未覆盖此项 | 按边框盒范围填充底色 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L740) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L32) |
| T26 | p.class 的背景渐变 | 🟢 新增 | 类样式未覆盖此项 | 按边框盒范围绘制线性渐变 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L740) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L568) |
| T27 | p.class 的背景图片 | 🟢 新增 | 类样式未覆盖此项 | 通过资源加载器按边框盒尺寸加载 URL 图片 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L740) [新](../src/markdown/style/markdown_gradient.cc#L616) |
| T28 | 双花括号的段落样式 | 🟢 新增 | 行内文字使用 doubleBraces 样式 | 独占段落时同时应用行高、对齐和段后距 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1414) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L562) |
| T29 | 双花括号的整段盒样式 | 🟢 新增 | 左右留白和背景按行内附件处理 | 独占段落时应用四边间距和宽度约束，跨行共用背景和边框 | [旧](../src/markdown/parser/embed/markdown_parser_embed.cc#L1415) [新](../src/markdown/parser/builder/markdown_layout_tree_builder.cc#L433) |
| T30 | 文本矩形排除块视图 | 🟢 新增 | 按行内占位范围计算 | 字符框、行框、外接矩形和文字附件跳过块视图，仍保留字符下标和替代文本 | [旧](../src/markdown/layout/markdown_selection.cc#L508) [新](../src/markdown/render/markdown_render_paragraph.cc#L165) [通栏视图](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2808) [替换视图](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L2883) |
| T31 | 按触点和位移判断能否横滚 | 🟢 新增 | 开始横滚手势前检查命中和手势方向 | 额外检查目标在拖动方向上是否还有滚动余量 | [旧](../src/markdown/view/markdown_view_gesture.cc#L213) [新](../src/markdown/render/markdown_render_tree.cc#L117) [边界测试](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3171) |
| T32 | 横向惯性滚动 | 🟢 新增 | 松手后结束拖动 | 块按松手速度和帧间隔更新偏移，支持触边停止和手动中断 | [旧](../src/markdown/view/markdown_view_gesture.cc#L493) [新](../src/markdown/render/markdown_render_block.cc#L252) [触边](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3232) [帧率](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3250) [中断](../testing/markdown/single_point_tests/markdown_render_tree_tests.cc#L3280) |

# Serval Markdown 排版树与渲染树重构设计 V2

设计提案 · 基于 serval-kit `500a268` · [原设计](layout_render_tree_refactor_design.md)

**阅读导航**　[总体架构](#architecture) · [提交协议](#delivery) · [解析与偏移](#offsets) · [排版算法](#layout) · [资源与缓存](#resources) · [几何与查询](#geometry) · [绘制与动画](#painting) · [推演](#scenario) · [Textra](#textra) · [迁移](#rollout) · [验收](#verification)

## 1. 建议方案与范围

建议保留原设计的三层结构和两类渲染节点。**排版树保存可重复计算的输入，每次重排独立生成一份渲染快照。一次提交同时确定页面几何、文本索引和动画基准。** 渲染线程独立维护滚动、选区、曝光和平台视图。切换 Textra C API 单独验收，避免在同一次对比中混入解析、排版和字体后端三种变化。

最先要通过的场景是用户暂停在一张横向滚动过的表格上，期间图片加载完成、容器变窄、打字机前进两步。恢复时必须一次看到新宽度、新图片和最新进度。旧帧仍能正确响应选择，跳过的页面不能挂载子视图，表格偏移只能继承自屏幕上最后一版。第 3 节给出提交协议，第 9 节用具体数值推演。

| 评审项 | 建议决策 | 直接影响 |
| --- | --- | --- |
| DOM 和排版树 | 三种入口归一为 DOM 语义，按来源保留差异。首次构建后释放可释放的 DOM | 改宽度复用排版树。外部一次性占位数据单独处理 |
| 排版结果 | 排版过程中允许试排和回退，完成截断后统一冻结 | 表格预排、上一段补省略号均不会修改已发布对象 |
| 双线程 | 排版线程独占输入和度量，渲染线程独占当前快照与交互态。中间有一个待消费槽 | 动画更新不携带树，不能覆盖未消费的树 |
| 虚拟化 | 分片是渲染树的索引，首版从顶层子节点生成，保留回退到整页的能力 | 不要求所有兄弟节点的绘制范围互不重叠 |
| 文本后端 | 先在现有 C++ 后端建立窄接口和行为基线，再对锁定版本实现 C 后端 | 可独立比较两种树和两种后端。能力未齐时保留可用路径 |
| 迁移完成条件 | 各平台和离线测量调用方均完成迁移后，再移除旧对象和兼容层 | 删除代码与切换默认实现分开提交 |

**对外承诺**。保留现有 Android、iOS、Harmony 宿主属性编号、回调载荷、测量单位、查询坐标和暂停语义。保留 C++ 调用方的过渡入口，单列源码和二进制兼容性检查。涉及行为变更的项目见第 11 节，不能随结构重构静默上线。

**首版范围**。支持整篇解析、按约束重排、完整查询、整页与分片渲染、逐字与逐行动画，以及无主视图测量。首版允许每次几何变化重建全部段落结果。增量 Markdown 解析、跨代复用已排版的 Textra 句柄、任意节点独立重排、改变分词和双向文本交互规则均留到有独立基线后处理。

<a id="architecture"></a>

## 2. 从现有实现确定边界

### 2.1 需要保留和拆开的行为

| 仓内依据 | 当前行为 | 设计约束 |
| --- | --- | --- |
| [MarkdownViewMeasurer](../src/markdown/view/markdown_view_measurer.cc) | 约束变化可进入 `InitialDocument → Parse → Layout`。宽高数值用浮点比较，模式未单独进入比较 | 分开解析键与约束键，模式参与比较。保留 `DidLayoutInLastMeasure()` 的可观测含义 |
| [MarkdownView](../src/markdown/view/markdown_view.cc) 和 [头文件](../include/markdown/view/markdown_view.h) | `LayoutData`、`RendererBundle`、`RendererData` 共享文档。测量、进度和曝光标签都可发布，`Draw` 和渲染帧都可消费 | 锁目前只保护换包。把几何提交与纯状态更新区分开，同一版可有多次进度更新 |
| [MarkdownDocument](../src/markdown/element/markdown_document.cc) | `InheritState` 从旧 Page 读取滚动，`ApplyStyleInRange` 修改旧段落，`TrimParagraphSpaces` 清理首尾盒间距 | 滚动留在渲染侧，局部样式重建后再提交。trim 保留文本本身 |
| [外部解析](../src/markdown/parser/markdown_parser.cc) 与 [内置解析](../src/markdown/parser/embed/markdown_parser_embed.cc) | 外部 DOM 经 `MakeElementPlain` 展开，内置解析直接写段落。普通列表标记、源码范围、纯文本换行存在差异 | 统一构建器，逐项约定来源语义。先记录差异，再决定是否统一对外结果 |
| [资源解析](../src/markdown/layout/markdown_drawable_layout.cc) 与 [Drawable](../include/markdown/element/markdown_drawable.h) | 已有延迟加载。`Measure` 写入对象的 `measure_result_`，绘制包装类仍会读尺寸 | 保留按实际宽度加载的时机。拆开测量对象、冻结尺寸、绘制资源和原生视图身份 |
| [MarkdownLayout](../src/markdown/layout/markdown_layout.cc) 与 [MarkdownSelection](../src/markdown/layout/markdown_selection.cc) | 表格先预排再定宽。行数按表格行累计，字符按行内各单元格累计。末段可能需要回补省略号 | 分开行预算、逻辑字符和可绘制范围。试排不能多记字符或触发重复事件 |
| [打字机](../src/markdown/draw/markdown_typewriter_drawer.cc) | 光标使用最后一个已显示字符的包围盒、行基线、可用宽度以及表格行底。默认省略号在计算时创建并测量 | 仅有行尾坐标无法定位行中光标。预计算必要的字符锚点，禁止渲染期排版 |
| [渲染器](../src/markdown/view/markdown_view_renderer.cc) 与 [手势](../src/markdown/view/markdown_view_gesture.cc) | 子视图保存文档和动画成员地址，选区使用已消费文档。宿主可解绑、重绑或关闭分片 | 子视图改为校验绑定代次，手势和查询只读同一帧，解绑不丢失已提交的内容 |
| [Android 离线测量](../src/markdown/platform/android/markdown_native.cc) 与 [iOS 离线测量](../src/markdown/platform/ios/MarkdownMeasurer.mm) | 直接调用 `measurer.GetDocument()->GetLineTexts()` | 排版侧保留按需生成的行文本出口，不能要求离线调用方创建 Renderer |

### 2.2 目标数据流

```mermaid
flowchart TB
  subgraph LT["排版线程"]
    In["输入值与变更版本"] --> Dom["ParsedDom"]
    Dom --> Tree["LayoutTree · 可复用结构与样式"]
    Tree --> Pass["LayoutPass · 试排、定宽、截断"]
    Resources["资源测量端"] --> Pass
    Pass --> Freeze["Finalize · 校验并拆分产物"]
    Freeze --> Local["LayoutSummary · 尺寸、行、光标、对齐项"]
    Local --> Frame["FrameState · 当前动画与曝光配置"]
    Freeze --> Snapshot["RenderSnapshot · 独占句柄与索引"]
  end
  Snapshot --> Slot["待消费槽 · 按代合并"]
  Frame --> Slot
  subgraph RT["渲染线程"]
    Slot --> Current["PresentedFrame · 当前快照与帧状态"]
    State["RenderState · 滚动、选区、视图、曝光"] --> Geometry["坐标变换与可见性"]
    Current --> Geometry
    Geometry --> Paint["整页绘制 / RegionView"]
    Geometry --> Query["命中 / 选择 / 宿主查询"]
  end
```

`LayoutPass` 是一次执行的临时工作区。它按排版节点 ID 保存约束、盒子、候选段落和回退信息，冻结后即可释放。它不构成第四棵长期维护的树。这里的“线程”代表串行执行域，平台允许两者运行在同一物理线程上，仍执行相同的发布和消费步骤。

### 2.3 模块、对象和生命周期

以下名称为拟议内部接口。实现沿用 [C++17 编译约束](../src/CMakeLists.txt)，禁用异常、RTTI，失败显式返回状态。枚举标签和对应工厂决定具体类型。

| 模块 | 拥有的数据 | 允许引用的对象 | 生命周期终点 |
| --- | --- | --- | --- |
| `parser/` | `ParsedDom`、原文、节点来源信息、可选外部 Parser | 当前解析使用的原文和外部节点 | 构建完成，未解析的外部占位按第 4 节续期 |
| `layout/` | `LayoutTree`、输入版本、样式值、资源请求、源码映射片段 | 排版线程资源端口、只读文本数据 | 输入失效或销毁 |
| `layout/` | `LayoutPass`、候选盒子、段落、试排 Region | 本次树和后端会话 | 成功移交或失败回收 |
| `view/` 排版侧 | `LayoutSummary`、`MarkdownViewAnimator`、对齐端口 | 纯值和排版端资源 ID | 下次成功重排或销毁 |
| `render/` | `RenderSnapshot`、两类节点、查询索引、文本结果 | 冻结的值、绘制句柄、资源标识 | 未消费被替换，或渲染侧最终释放 |
| `view/` 渲染侧 | `PresentedFrame`、`RenderState`、平台视图绑定 | 当前快照、宿主句柄、渲染端注册表 | 换代、解绑或销毁，分别处理 |
| `text/` 与 `platform/` | 文本后端、Canvas 适配、资源端口 | 明确标注拥有或借用的原生对象 | 按后端与平台的线程要求释放 |

DOM 继续用公开的 [MarkdownNode](../include/markdown/utils/markdown_node.h) 和 [MarkdownDomNode](../include/markdown/parser/markdown_dom_node.h)。排版树和渲染树沿用侵入式父子、兄弟关系，各自由根对象的 `vector<unique_ptr<Node>>` 持有节点，移动指针不移动节点。只允许 Builder 增删连接，禁止跨树挂载和重复挂载。冻结后向访问者仅暴露只读遍历或 ID，隔离基类可变的 `GetFirstChild()` 等接口。深嵌套用显式栈遍历，析构由池线性完成。

**跨边界允许的共享**限于不可变原文、样式值、资源数据及受平台约束的资源租约。选择的 ID 只在对应版本内有效。禁止传递排版节点指针、对 Parser 内存的 `string_view`、Loader、事件监听器、测量缓存或指向 Animator 成员的地址。

### 2.4 一段带列表、链接和图片的引用

以内置解析入口的 `> - [文](url) ![图](img)` 为例，假设图片加载成功，列表容器和列表项均无独立装饰。下图展示目标结构，方括号中的范围使用解析后的字符位置。

```text
DOM                                LayoutTree                      RenderSnapshot
Source                             Block(root)                     RenderBlock(root)
└─ Quote                           └─ Quote                        └─ RenderBlock(quote)
   └─ UnorderedList                   └─ Block(list)                  └─ RenderParagraph [0,4)
      └─ ListItem                        └─ ListItem                     ├─ link [1,2) → url
         └─ Paragraph                       └─ Paragraph [0,4)           └─ image [3,4) → img
            ├─ Link → 文                       ├─ Marker [0,1)
            ├─ 空格                            ├─ Text "文" [1,2)
            └─ Image                           ├─ Space [2,3)
                                               └─ Image [3,4)
```

右侧最后两行是段落索引，只有 Block 和 Paragraph 是渲染节点。左侧链接样式在排版时只作用到“文”，即使文本存储连续也要保留该边界。列表层和列表项的缩进累计到段落原点，引用线由 Quote 的实际外框绘制。复制 `[0,4)` 得到 `- 文 图\n`。若图片暂未就绪，正文仍保留一个图片槽。若给列表项加独立边框，渲染树多保留一个 Block，其子段落局部坐标随之改变，页面字符索引不变。

<a id="delivery"></a>

## 3. 一次重排如何提交

### 3.1 三类版本和两份产物

- `inputRevision` 在影响排版结果的输入变化时递增，用于识别过期的解析、资源结果和回调重入。可复用结构另有解析键，改宽不必重解析。
- `generation` 在本次排版成功并准备发布完整快照时递增。即使内容 ID 未变，字体、宽度变化也产生新代。空文档是有效的新代。
- `sequence` 在同一代每次发布帧状态时递增。动画允许倒退，不能用 `step` 的大小判断新旧。

宿主另有仅在渲染线程递增的 `bindingEpoch`，区分主视图解绑前后的异步绘制回调。业务字段 `contentID` 不承担并发控制。

```cpp
// 拟议的数据契约，省略构造与错误返回类型。
struct LayoutProduct {
  LayoutSummary summary;                   // 仅留在排版线程
  std::unique_ptr<RenderSnapshot> snapshot; // 只移交一次
};

struct FrameState {
  uint64_t generation;
  uint64_t sequence;
  MarkdownAnimationType type;
  int32_t step;
  bool content_complete;
  bool expose_links;
  bool expose_images;
  std::optional<CursorPlacement> cursor;    // 节点 ID、局部矩形、绘制资源 ID
};

struct PendingFrame {
  std::unique_ptr<RenderSnapshot> replacement; // 空指针表示沿用本代快照
  FrameState state;                           // 完整值，允许单独替换
};
```

`LayoutSummary` 包含实测尺寸、排版字符上限、动画行表、必要的光标度量、`AlignItem[]` 和可选的逐行文本。`RenderSnapshot` 包含根、节点池、文本结果、几何、源码和查询索引、资源描述。两者在同一个 `Finalize` 里由最终布局结果提取，不经两次排版。独立测量调用可选择只产出 Summary，在排版线程释放临时文本结果。

### 3.2 排版事务

1. 串行读取输入版本、约束和脏标记。若命中缓存，只更新动画值、动态高度和帧状态，不清空待消费快照。
2. 按需解析、构建或复用树。保留 `OnParseEnd` 在正文占位资源加载之前的回调顺序。首版在原本会进入完整测量的请求上保留一次该通知，缓存命中次数另记，纯动画测量不发。
3. 执行 `LayoutPass`。试排结果只存在本次工作区。完成末行回退、表格定宽、资源定位和索引校验后，生成两份产物。溢出事件按最终结果发一次。
4. 在每个可能回调宿主的边界后检查 `inputRevision`。重入 Setter 只排队下一轮测量。旧任务不清除新脏位，不覆盖上次成功结果。已通知的解析完成事件不撤回。
5. 成功后替换排版侧 Summary，更新 Animator 上限及行末步数，按新上限计算完整帧状态，再发布同代快照。失败时保留已提交的尺寸和帧，首次失败返回空尺寸。错误不伪装成内容清空，重试由输入变化或显式刷新驱动，避免逐帧死循环。

### 3.3 单槽合并协议

一个 `MarkdownView` 有一个串行生产者、一个串行消费者。与现在的 [PublishRendererBundle / ConsumeRendererBundleIfNeeded](../src/markdown/view/markdown_view.cc) 共用相同的宿主触发点。槽外保留最近发布的版本水位，即使槽刚被取空，也能识别迟到状态。

```text
publishFull(snapshot, state)
  require snapshot.generation == state.generation
  lock
    require state.generation > published.generation
    displaced = move(pending)
    pending = {move(snapshot), state}
    published = version(state)
  unlock
  retireUnpresented(displaced)

publishState(state)
  lock
    if state.generation != published.generation or state.sequence <= published.sequence
      ignore
    else
      if pending is empty
        pending = {null, state}
      else
        pending.state = state         // 保留 pending.replacement
      published = version(state)
  unlock

consume()
  if paused or alreadyPresenting
    return
  lock
    next = takeAndClear(pending)
  unlock
  if next is empty or version(next) <= presentedVersion
    return
  if next has no replacement and next.generation != current.generation
    report invariant violation and discard
  else
    present(next)
```

初始没有快照，首个有效代从 1 开始。首排前的进度和标签保存在排版侧，随第一份完整状态发出。取走新树后、安装前又收到同代新步数时，该步数留在槽中供下次消费。消费过程禁止嵌套换代，宿主同步请求 Draw 时仅可读取已完整安装的帧，或延迟重绘。

锁内只移动指针、复制小型值和更新水位。**不得在锁内析构旧树、调用平台、调用后端或发送事件。** 未上屏的快照从未绑定原生视图，丢弃时释放其资源租约，不执行 `RemoveSubView`。允许任意线程释放的值可以原地销毁，有亲和性的句柄通过资源端口投递到所属执行域。已上屏树由渲染侧退役。退役任务计入峰值内存，销毁前排空。

### 3.4 渲染侧状态转换

| 操作 | 当前帧与待消费槽 | 必须发生的动作 |
| --- | --- | --- |
| `OnRendererFrame` / `Draw` | 未暂停时至多取一次 | 先校验代次并准备几何，再切换当前帧。回调只看到完整帧 |
| 仅更新状态 | 树和静态索引不变 | 更新可绘制范围、光标、选区边界、曝光配置和受影响分片 |
| 新树 | 从当前已呈现帧迁移状态 | 比对资源绑定，更新滚动和选区，换绑分片，发布 Bounds，更新曝光，释放旧资源 |
| `PauseRenderUpdate` | 当前帧保持，槽继续合并 | 仍可选择和滚动当前内容。所有查询读取已呈现版本 |
| `ResumeRenderUpdate` | 同步消费最新可用组合 | 一次更新后请求绘制，跳过中间代的视图与曝光事件 |
| 无宿主测量 / `SetView` | 允许先测后绑 | 已有主视图时延续现有防重复绑定约定。新绑定恢复已有选区和分片，按需请求测量 |
| `DetachView` | 保留可重绑的快照与逻辑选择 | 遵守现有停止使用旧宿主的排版操作这一前置条件。失效绑定代次，取消拖动，清理旧宿主子视图、视图池和曝光集合 |
| 最终销毁 | 停止发布，取空槽，退役当前帧 | 先取消监听、时钟和异步请求，再按所属线程清理端口与后端资源。迟到回调检查弱生命周期标记 |

`GetAnimationStep()` 仍读排版推进值，`GetRenderedAnimationStep()` 读当前帧。`GetContent()`、`GetContentID()`、链接和文本查询不主动消费待发布结果。`OnDrawStart/End` 延续现有排版帧及完成条件，不能误用为原生像素已经提交的通知。监听器注册和解绑要与两侧调度串行化，按原有线程派发事件，跨线程传递时复制参数，不能捕获旧文档地址。

<a id="offsets"></a>

## 4. 解析、样式和字符契约

### 4.1 三种入口，共用构建器

| 入口 | 生产的结构 | 保留的特殊行为 |
| --- | --- | --- |
| Discount + InlineParser | 块回调维护父节点栈，内联结果写入对应段落或单元格，表格保留行列、表头和列对齐 | 解析完整原文，构建 Layout Tree 时按原文码点区间应用 `content_range`。保留引用前缀、缩进、代码块空行、转义竖线、未闭合语法和语法补全 |
| `ParsePlainText` | 每个 `SplitLines` 片段一个段落，原有换行留在对应片段 | 不解析 Markdown，不对结尾换行再造一个空段落。单独验证连续换行、空串和范围参数 |
| 外部 `MarkdownParserProvider` | 借用外部根并用同一访问器读取。允许根本身是占位节点 | 保留 `MARKDOWN_ENABLE_PARSER_PROVIDER` 开关及未注册时走内置解析的行为。当前外部入口接收完整原文，不能擅自对其预切片 |

内置 Parser 将公式的原文、分隔符长度、展示模式和分行偏移保存在内部元数据表，避免修改公开 DOM 类的布局。`{{...}}` 按带样式的内联内容处理，`[[...]]` 保留角标子段落。内联和块级原生视图来自图片语法的 `inlineview://` 与 `blockview://`。一个 DOM 节点可对应多个不连续的源码片段。

构建器以先序遍历维护块、文本样式和语义范围栈。按已有标题级别、列表层级、引用、表头、HTML class、行内格式及局部覆盖的顺序解析具体字段，区分未设置和显式零值。相邻文字只有在最终样式、链接、装饰、来源映射和复制语义都可兼容时才合并 Run。合并后仍保留原始片段边界。仅清理确无字符、视觉、列表标记、分隔或定位作用的空节点。

树上保存字体与背景图请求描述。样式解析所需的字体仍可在构建阶段通过排版侧字体缓存预取。例如图片 alt 中的粗体字体需要在解析阶段可用，alt 内嵌公式则只在图片失败且需要绘制 alt 时请求。两者的 Loader 可能不同，不能把构建时的 Loader 捕获进延迟执行的闭包。

外部节点先验证父子关系、环、重复挂载和表格维度，再访问具体字段。公开 DOM 的类型枚举不能验证任意 C++ 对象的真实派生类，调用方仍需满足现有类型契约。对无效的结构返回解析错误，不继续无界递归。外部节点 ID 按当前 Converter 的访问点生成，在合并、裁剪前确定，防止 `LoadReplacementView` 收到不同编号。

### 4.2 外部占位的所有权

[现有接口](../include/markdown/parser/markdown_parser.h) 只要求 Parser 存活时占位数据有效。[RetainsParserOwnedReplacementDataUntilLayout](../testing/markdown/single_point_tests/markdown_converter_tests.cc) 还验证了高度为零时仍保留 Parser、实际加载后释放。给整棵排版树永久绑定 Parser 会改变这条可观察行为。

1. 构建时拷贝普通字段。每个待解析 Replacement 单独持有与当前 Parser 共享所有权的 `data ? data : node` 借用，另存稳定的外部节点编号。销毁临时 DOM 包装后，只有待解析请求保留 Parser。
2. 没有可排空间时不调用 Loader，不消耗借用。有空间时在排版侧调用一次，复制返回的 alt，提取资源端口，清除借用。最后一个借用消失时释放 Parser，任何快照都不能引用该数据。
3. 同一轮表格定宽通过测量端重测已解析资源，不再用旧 `ud` 请求第二次。下次重排若需重载已消费的一次性占位，首版对该外部文档重新调用 Provider。外部 `parser_ud` 仍按宿主原有有效期管理。没有 Provider 的直接 DOM 转换只允许在调用方保证有效期间使用，不能缓存裸节点到下一次任务。

### 4.3 四种位置和两种文本

| 名称 | 单位及坐标原点 | 用途 |
| --- | --- | --- |
| `ByteOffset` | 原文 UTF-8 字节 | Discount、切片、传给 Textra 的字节数 |
| `SourceOffset` | 完整原文的 Unicode 码点 | `contentRange`、语法范围、源码附件 |
| `CharOffset` | 解析后全局码点槽位，段落按文档序，表格按行再按列 | 动画、链接、选区和 `ApplyStyleInRange` |
| `ParagraphOffset` / `LineOffset` | 分别相对段首和行首的码点 | 后端查询与局部绘制，仅在 `text/` 边界换算 |

所有有效范围为半开区间 `[start,end)`。用不同类型包装各索引，先在有符号域检查范围和加法溢出，再转后端无符号类型。合法输入按码点计，不能用 UTF-16 长度、字节数或字形数代替。组合字符和 emoji 的移动粒度沿用现有接口。

每个段落产生 `TextSpan[]`。每段记录来源区间、解析区间、映射类型、可选替代文本和语义 ID。先用段内位置建表，再按最终文档序累积段首。**表格试排、同段回退都不递增全局游标。** 逻辑文本索引覆盖截断后的剩余正文，几何索引只覆盖排版结果。构建阶段通过文本码点长度、普通 Shape 的一个槽和 Ghost 的零槽计算，排版后与后端字符数核对。

| 片段 | 占位方式 | 复制行为 |
| --- | --- | --- |
| 普通文本、转义、实体、显式换行 | 计实际输出的码点。语法标记可造成源码空隙 | 输出解析后的文本 |
| 图片、原生视图、公式和替换节点 | 每个普通 Shape 占一个槽，资源就绪前后保持长度 | 使用 alt，公式保留带分隔符的源码。Caption 与图片回退的内部文字不再计入全局索引 |
| 内置无序标记、任务标记 | 普通 Shape 占一个槽 | 分别为 `- `、`[ ] ` 或 `[x] ` |
| 内置有序标记 | 序号文本计入字符，左右留白为 Ghost | 保留实际编号文本 |
| 外部普通列表标记 | 现有 Converter 使用 Ghost，空项保留必要的承载空格。任务项仍为普通 Shape | 首版保留外部路径原有复制结果，统一标记语义另行评审 |
| 行内边框留白、角标等 Ghost | 不分配普通字符槽，锚在相邻边界 | 不凭视觉宽度插入可复制字符 |

`GetContent` 返回当前帧原文。`GetParsedContent` 依据已排版片段展开 alt，沿用 [GetLayoutRegionContentByCharPos](../src/markdown/layout/markdown_selection.cc) 的边界判断，完整段落和末列后加换行，非末列后加空格。补出的分隔符不占动画步数。选中部分段落时不凭视觉换行插入换行符。`GetLineTexts` 用同一份复制逻辑逐行提取并去掉边缘换行，按需在排版线程产出。

**映射查找**。可映射片段按两侧结束位置分别有序，二分寻找首个 `end > offset` 的片段。线性片段用相对偏移。整段折叠为一个 Shape 时，起点映射到槽首，内部其余位置映射到槽尾。落在语法空隙时，起点取后片段起点，排他终点取前片段终点，越过末尾取最后终点。保留旧接口无映射返回 0 的行为，内部用缺失标记区分真实的 0。嵌套语法范围单独存表，不加入二分序列。`GetSyntaxSourceRanges` 延续 `codeBlock`、`quote`、`orderedList`、`unorderedList`、`table` 的标签契约。

以 [ImageSourceMappingUsesUnicodeCharacterOffsets](../testing/markdown/single_point_tests/markdown_parity_tests.cc) 的 `中😀![img](url)b` 为例，源码 `[2,13)` 映射到解析区间 `[2,3)`。源码偏移 7 对应字符 3，字符 2 和 3 分别反查到 2 和 13。复制 `[2,3)` 得到 `img`。另用 `> $$\n> x_1\n> $$Z` 验证跨行公式，加载前后字符 1 都反查到源码 15。

<a id="layout"></a>

## 5. 排版树与一次排版的算法

### 5.1 节点划分和测量接口

复用目前留空的 [markdown_layout_node.h](../include/markdown/layout/markdown_layout_node.h) 作为入口。树上只存跨排版有效的数据，盒子实测值、实际标记宽度、临时段落和已加载 Drawable 放在 Pass 中。段落的内联子序列用紧凑的 `Text | Placeholder` 值数组表示，避免为每个短文本分配带五个关系指针的节点。它们仍是排版树的逻辑叶子，遍历器按原序访问。

| 排版节点 | 持久字段和算法 | 冻结后的产物 |
| --- | --- | --- |
| `Block` | 根、列表容器、通用分组、分隔线。分发剩余约束，合并兄弟间距 | 根和有绘制语义的盒子生成 `RenderBlock`，纯分组可折叠 |
| `ListItem` | 层级、起始编号、任务状态、标记样式。首段放标记，后续子块扣除标记宽 | 标记并入段落，必要时保留外框 |
| `Quote` | 引用缩进、上下间距、左线、背景及嵌套内容 | 一个带完整引用线几何的 `RenderBlock` |
| `Table` | 列约束、表头与正文样式、横向滚动、网格绘制策略 | 外框、视口和行列索引 |
| `TableRow` | 行内最大高度、表头标记、行级动画范围 | 行 Block，记录行底、背景和边线 |
| `TableCell` | 行列号、水平与垂直对齐、内容段落 | 单元格几何索引及内层段落，有独立视觉语义时保留 Cell Block |
| `Paragraph` | 正文、标题、代码、占位段、单元格正文。记录段落样式、Run、链接、装饰和溢出策略 | 一个 `RenderParagraph`，滚动、裁剪或块装饰由外层 Block 负责 |
| `Text` / `Placeholder` | UTF-8 片段或资源请求、样式 ID、来源、alt、占位种类 | 后端 Run、索引和绘制资源，不产生独立渲染节点 |

```text
layout(node, constraints, pass) -> BoxResult | LayoutError

constraints = {width, widthMode, height, heightMode, remainingLines,
               delegateWidth, isLastInDocument}
BoxResult   = {contentRect, borderRect, viewportRect, inkBounds,
               usedLines, laidOutEnd, trailingMargin, spaceAfter,
               overflowReason, lastEligibleParagraph}
```

上层分配可用宽高和行预算，下层返回消耗量。无限制、剩余为零和具体上限是三种状态。传入的 `textMaxLines <= 0` 表示无限制，内部预算消耗至 0 时停止，不能把 0 直接交给表示“无限行”的后端。所有尺寸采用现有布局单位，传给后端前确保有限、非负。

### 5.2 盒模型与嵌套块

1. 沿用 [Measure](../src/markdown/view/markdown_view_measurer.cc) 的归一化。无限高使用 `LAYOUT_MAX_SIZE`，无限宽且宽度非正时同样处理。正的 `maxHeight` 取与宿主上限的较小值，非正则撤销额外限制。根 padding 只在根扣一次。
2. 将样式转为四边有效宽度。左线只扣左边，顶线只扣上边，矩形扣四边。内容宽为 `max(0, parentWidth − marginsX − borderX − paddingX)`，再受正的 `maxWidth` 限制。已扣除的引用缩进、列表缩进不能在段落重复应用。
3. 对相邻可参与排版的块，间距为 `prev.spaceAfter + max(prev.marginBottom, next.marginTop)`。首项无前驱，末项不额外附加下一项间距。透明容器在旧展开规则下只把纵向首尾边距传给首尾可见子块。独立画框的容器在自身内容区排子块。
4. 列表首项非段落或仅含任务标记时，保留承载标记的首段。段内悬挂缩进和后续块缩进共享同一次实测值。内联资源扣除已占用的标记宽，若剩余非正，返回空尺寸，避免 Loader 将零误认为无限制。块级替换沿用独立对齐规则。
5. 引用框从首个已排子块的外框顶部延伸至最后一个已排子块的外框底部，末段按现有规则清除 `spaceAfter`。嵌套引用逐层计算。截断只缩短受影响的祖先框。分隔线即使没有文本也保留边框、高度和相对顺序。
6. `trimParagraphSpaces` 在构建 Layout Tree 时生效。从根盒的首尾子节点分别向内清除顶部 margin、padding 和底部 margin、padding、`spaceAfter`，直到各自遇到的第一个需要绘制的块（含该块）。保留根盒内边距、段内首尾空格和代码缩进。只修改新树上的盒样式。

**兼容风险**。旧 `MarkdownLayout::Layout` 用 `paddings_.bottom_` 初始化纵向游标，另在最大高度中扣除上下 padding。先以不对称 padding 和有边框的嵌套块建基线。首版由兼容计算函数复现旧值，按顶部起排的修正独立评审。不可通过修改已有黄金结果掩盖差异。

### 5.3 段落与跨块截断

段落先确定可视宽度，再请求资源，按最终尺寸写入普通文本、Shape 和 Ghost。左对齐和 `start` 首次使用 `AtMost`。若 `start` 段落的实际方向为 RTL，复用已整形的段落和行内资源，按 `Definite` 重排一次。两次使用相同的行数上限，末行对齐应用于最终排版结果。表格单元格始终使用列宽。

横向滚动段落用可视内容宽度约束资源。正文优先使用显式最大宽。未指定最大宽时，无单独末行对齐的 `AtMost` 段落直接使用 Textra 的宽度上限。定宽排版、RTL 重排和单独末行对齐都需要有限的右边界，取自然宽度（含首行缩进）和可视内容宽度中的较大值。

```text
对每个流式子块
  若已用完预算，记录仍有后续内容并停止
  试排当前块，区分完整、部分可见、零行、后端错误
  若是后端错误，废弃本轮候选
  若有可提交内容，登记候选并扣除预算
  若内容未排完或后继无法容纳，记录截断原因并停止
在冻结前
  按截断原因和末块类型决定保留、裁剪或重建末段
  重新计算受影响的祖先尺寸、行表、字符终点和资源位置
  校验通过后一次移交
```

| 情形 | 处理规则 |
| --- | --- |
| 恰好排完最后一个块 | 即使触及预算，也不因预算为零凭空补截断符 |
| 同段超限 | 按段落自身上限与剩余全局行数的较小值排版。`clip` 保留允许溢出的末行并限制绘制范围，`ellipsis` 使用后端最终可见末行 |
| 下一块因剩余高度不足未排出 | 对照旧 `ForceAppendEllipsis`，只回退至紧邻的可用段落，先移除其候选结果再重建。不能越过表格或分隔线修改更早段落 |
| 仅全局行数用尽 | 保留旧循环提前退出与后端实际报告的截断区别。单独验证恰好满行且有后续段落的通知和省略号 |
| 首块零行或无可用高度 | 不读末行、不加载无处安放的占位、不为不存在的行创建对齐项。空结果和后端错误分别处理 |
| 自定义截断 | 最终布局必须能给出截断代理真实偏移。记录独立 `TruncationPlacement`，无有效截断时显式取消，避免用坐标零值表示不存在 |

按需记录 `overflowReason`、`hasMoreContent` 和 `notifyOverflow`，分别服务裁剪、动画上限和事件。旧路径的 `full_filled_` 与“还有未排字符”不完全等价。回退最多处理一次末段，不在失败后循环缩短文本。以最终区域的有效宽度重新计算父框、滚动极限和测量宽度。

### 5.4 表格两遍排版

基线为 [MarkdownLayout::LayoutTable](../src/markdown/layout/markdown_layout.cc)。表格保留行列结构，不把单元格交给普通纵向流依次摆放。

1. **规范化矩阵**。按入口既有列数规则处理短行、缺列和转义竖线。无行或无列直接返回空结果，避免访问首行和除零。空单元格有格子，允许没有文本 Region。每格的逻辑起点按行优先确定一次。
2. **预排**。对每格用 `min(delegateWidth, cellMaxWidth)` 约束占位资源，未设最大宽时忽略该上限。用空 Region 完成文本整形，按段落最大固有宽计算列需求 `d[j]`。保留本轮预排段落，含占位节点时记录传给资源的可用宽度。
3. **分配列宽**。设列数为 `n`，横向内边距总和为 `P`，内容预算 `B = max(0, W − P)`。将需求升序排列，依次固定不超过当前剩余均分宽的列并扣除其需求，剩余列共享上限 `cap`。全部列均已固定时只受单元格最大宽限制。恢复原列序，`w[j] = min(d[j], cap, cellMaxWidth)`。若总宽不足 `clamp(tableMinWidth − P, 0, B)`，按旧优先级把差额均分给所有列。
4. **定宽排版**。按 `ceil(w[j])` 排版，格子边界仍用原始浮点宽累加。复用本轮预排段落，只有占位资源可用宽度变化时才重建。已交给渲染树的段落不参与后续轮次的复用。每行正文高取该行各格最大值，再加上下 padding。居中、底部的纵向偏移分别为剩余高度的一半、全部。水平方向遵循表头、单元格和列对齐的既有优先级，后端已执行的对齐不得重复应用。
5. **提交行与网格**。表格每行占一个全局行预算，多行单元格仍贡献一个行末步。内部保留单元格自己的文本行用于命中。网格由表格统一分配边线，外框只画一次，内部共享边只归一侧。圆角裁剪、表头和交替行背景都基于最终行矩形。

例如总宽 320，三列左右 padding 各 5，正文预算是 290。自然需求为 40、140、220 时，先固定 40，剩余两列各取 125，最终格宽为 50、135、135。第二遍只改变换行和几何，不增加链接、额外占位记录或字符数。

**保留既有裁剪口径**。旧实现先计算整表，再依据行数和高度限制外部区域，末区域是表格时 `GetPageCharCount()` 可包含整表字符。首版分别保存整表逻辑范围、兼容的页面字符上限和实际裁剪框。不得直接用“最后一个可见单元格的字符终点”替换旧查询上限。若后续要跳过不可见行，需先定义其对复制、行展开和曝光的影响。表格宽度小于 padding 总和时将正文预算钳到零，空格子不向 Loader 发送无限宽请求。

<a id="resources"></a>

## 6. 资源、平台视图和缓存失效

### 6.1 一次占位请求产出什么

[MarkdownResourceLoader](../include/markdown/parser/markdown_resource_loader.h) 返回的是 `shared_ptr<MarkdownDrawable>`。其下可能是图片绘制对象、复合代理，也可能是真实原生视图。首版在适配层增加资源分类，旧宿主继续使用原有入口。

| 产物 | 所在侧 | 允许的动作 |
| --- | --- | --- |
| `MeasureEndpoint` | 排版 | 受约束测量，读取垂直对齐，向宿主排版端执行 Align |
| `RunMetrics` | 两侧各持值 | 记录宽、高、原始基线、应用行内对齐后的基线和内容偏移，Textra measure 回调只返回值 |
| `PaintResource` | 冻结后移交渲染 | 绘制图片、标记、公式或已排好的复合内容，不能访问可变测量缓存 |
| `ViewKey` 和渲染租约 | 渲染 | 查找宿主原生视图、设置 Bounds、隐藏和解绑。纯绘制资源没有此项 |

`ResourceKey` 描述可共享内容，包含资源种类、URI 或公式正文、字体与颜色、展示模式、期望尺寸、影响该资源的约束、密度、Loader 版本和资源版本。`PlacementId` 描述本次出现位置，同一张图出现两次有两个位置。`ViewKey` 由平台确认底层视图身份，不能用 URL 或临时 C++ 包装对象地址代替。多个出现位置若指向同一原生视图，要求宿主提供独立实例或走该宿主已验证的兼容路径，禁止两个位置交替改写同一 Bounds。

排版侧按请求保留可重放的资源描述和不可变加载结果，测量结果另以具体约束为键。仅提高行数上限时，已解析的请求无需再次加载，只解析新进入排版范围的资源。表格第二遍对同一资源重新测量，不能重复注册图片或创建第二个原生视图。新一轮测量若改变了 Loader 依赖的宽度等参数，则重新请求。不可重放的外部数据按第 4.2 节重新获取。

**旧 Drawable 的兼容原则**。仅复制宽高仍不足以隔离 `ImageWithCaption::Draw` 等对原对象的读取。纯绘制对象可为每代创建独立实例并在测量后移交。复用的原生视图必须分出独立的布局端与渲染端，靠值传输尺寸，宿主负责原生线程调度。旧实现若无法保证并发安全，该宿主保持旧路径或使用经验证的同线程串行模式。不能根据 `use_count()` 判断线程安全，也不能把所有 `MarkdownDrawable*` 强转为 `MarkdownPlatformView*`。

### 6.2 资源回退与子视图定位

- 图片按来源保留请求参数和回退次序。内置图先尝试原 URL，再按配置用备用图，失败后按 alt 子段落或空占位处理。外部图沿用其 alt 文本策略。Caption、角标、alt 内部排版有独立局部范围，不污染正文索引。
- 公式传给 Loader 时去掉分隔符，保存字号、颜色和展示模式。未就绪时以相同样式绘制完整源码，仍占一个槽。宿主显式刷新后重试。图文和公式的内部文本布局必须在冻结前完成。
- 内联视图按周围字体和垂直对齐计算基线，保留原始测量基线，避免反复重排累加偏移。块视图保留自身基线，按[通栏方案](markdown_block_view_layout.md)分别计算宿主宽度和行内占位宽度。图片与原生视图分别保存真实内容矩形。
- 截断视图从独立通道提取。旧适配器需要同时遍历 `GetInlineViews()`、图片和 `GetTruncationDelegate()`，用 `GetTruncationOrigin()` 读取末行位置。新实现由末段原点加实际截断偏移生成。自定义动画光标也有独立条目，按当前步决定是否出现。

`AlignItem = {placementId, measureEndpointId, unscrolledOrigin}` 只留在排版侧。`RenderPlacement = {placementId, ownerNode, localBounds, paintId, optionalViewKey}` 随树发布。两者从同一份最终几何导出。渲染侧无需等待 Align 即可调用 `SetBounds`，滚动只更新渲染位置。不可见原生视图设空 Bounds 或按平台约定隐藏，不能缩小 Bounds 使图片被拉伸，部分可见时通过父视口裁剪。

换树时对比**实际挂载**和新帧所需的 `ViewKey`，包括图片、内联、替换、截断和光标。保留的视图更新位置，移除的视图按容器所有权解绑一次。失效旧分片绑定后才回收资源。Loader 若在请求期就产生宿主副作用，必须提供取消未呈现资源的路径，验证被覆盖和失败两种情况。

### 6.3 失效矩阵

将“请求一次宿主测量”和“使结构缓存失效”拆成两个操作。Setter 只标记最早失效阶段，后续阶段按依赖关系执行。多次变化在下一次 Measure 合并，无法确定来源的显式 `MarkDirty()` 保守全量刷新。

| 输入变化 | 最早失效点 | 首版动作 |
| --- | --- | --- |
| 原文、来源类型、Parser 名称或参数、内容范围、语法补全 | 解析 | 新 DOM、新排版树，清除旧文本范围覆盖，重算全部索引 |
| 全局样式、密度、trim、影响样式解释的上下文 | 样式构建 | 内置 DOM 已释放时重解析，避免从旧样式值反推继承链。更换 Loader 同时失效依赖 Loader 的样式资源 |
| 宽高或模式、padding、最大高度、行数、标点策略 | 排版 | 复用可重放的结构，重建几何和文本结果。比较归一化值及模式，浮点规则沿用现有工具 |
| 图片或字体完成、公式重试 | 资源解析和排版 | 失效对应请求、字形相关度量和依赖的样式值，按新版本重排。外部一次性请求遵循第 4.2 节 |
| `ApplyStyleInRange` | 段内样式和排版 | 无已测内容时延续空操作。以当前逻辑文本版本记录半开区间覆盖，在写 Run 前按调用顺序合成，首版重排整页。保留旧表格分支的作用范围 |
| 附件、Effect | 快照构建 | 不重新解析 Markdown。首版复用排版树并重建整份结果，避免回读旧树。只更新装饰层的独立提交留待性能验证 |
| 仅变更 `contentID` | 快照身份 | 首版沿用完整提交，刷新对外 ID 和滚动迁移条件，不能在发布前改变查询结果 |
| 进度、完成态、曝光标签 | 帧状态 | 已有对应动画度量时只发状态。动态高度请求宿主测量，内部复用 Summary |
| 开启动画或变更需重新测量的光标样式 | 动画度量 | 缺少所需锚点或资源时触发一次重排，此后推进不重排 |
| 选区样式、RegionView 开关、视口变化、水平拖动 | 渲染 | 仅更新渲染状态和受影响视图，不访问排版树 |

缓存按 View 持有最近一棵可复用排版树和最近一次有效 Summary。首版不缓存已发布 Paragraph、Region 或可变 Drawable。将 `OnImageLoaded(url)`、`OnFontLoaded(family,weight,style)` 统一送回排版执行域。内部异步请求有版本时校验 Loader 代次和资源键，无版本的旧回调只作失效提示，不能把旧资源直接写进当前结果。保持各宿主原有请求测量的调度约定，检查是否已有外层触发，避免漏刷或重复请求。

<a id="geometry"></a>

## 7. 渲染树、坐标与查询

### 7.1 冻结规则和索引

`RenderBlock` 持有局部盒、背景、绘制边、裁剪、可选滚动描述和表格或引用语义。`RenderParagraph` 持有后端文本结果、行度量、局部 Run 和资源定位。每个节点记录相对父内容原点的矩形、未滚动的绘制边界、全局字符区间和父 ID。段落内容、语法索引与原文按需共享只读存储。

只有**全部**满足以下条件才折叠容器。它没有背景、边框、裁剪和滚动，不建立独立的命中、绘制排序、可见性或动画边界，且其信息能完全下放给子节点或索引。折叠时把局部偏移加到孩子一次，保留原顺序。零字符分隔线、空格子定位信息、表格行和带引用线的容器不可丢失。

| 索引 | 内容与使用者 |
| --- | --- |
| `paragraphsByChar` | 按段首有序的非空段落范围，映射到渲染节点。用于取文、矩形和分片失效 |
| `flowEntries` | 按文档序排列的段落行组和表格行，表格行指向有序的格子边界。用于纵向最近项和逐行动画 |
| `links / images / placements` | URL、局部或全局范围、复制文本或资源 ID 和所属节点。保留相同 URL 的多处出现 |
| `sourceMap / syntaxRanges` | 由第 4 节生成的只读表，独立于 RenderBlock 折叠结果 |
| `scrollBlocks` | 滚动身份、可视框、外框和受影响位置区间。当前偏移单独放在 `RenderState` |
| `regions` | 分片根 ID、页面绘制边界、顺序、覆盖字符、滚动能力及跨片装饰引用。只在本代有效 |

冻结校验包括所有节点可达且唯一、父指针与兄弟顺序一致、字符范围不越界、有效行范围有序、表格索引与格数一致、所有原生子视图和绘制资源都有合法所有者。空行可有重复终点，不能假定严格递增。

### 7.2 坐标和滚动

建立共享的 `GeometryResolver`，整页绘制、分片、命中、选区、附件、曝光和原生视图至少共用以下变换。坐标均为宿主本地布局单位，屏幕可见框由 [GetViewRectInScreen](../include/markdown/view/markdown_platform_view.h) 提供，调用侧不再重复转换密度。

```text
页面静态原点 = 从根到节点的局部偏移之和
页面显示点   = 静态原点 + 局部点 + 所有作用于该内容的祖先水平平移
局部命中点   = 页面触点 − 静态原点 − 上述水平平移
分片绘制点   = 页面显示点 − 分片静态原点
最终可见框   = 页面边界 ∩ 宿主可见框 ∩ 各级视口 ∩ 当前动画裁剪
```

每个滚动块先按父变换放置固定视口，再对内容应用自身平移。视口不随自己平移，后代视口受祖先平移影响。沿用现有带符号的坐标约定。当内容外框为 `[L,R]`、同一坐标系的视口为 `[l,r]` 时，可滚动平移区间为 `[r−R, l−L]`，无溢出时回到 0。拖动时只重算受影响的原生视图、选区、附件和分片。

同一排版树内用稳定块 ID 迁移滚动。跨重解析时先核对文档身份，再用块类型、来源锚点和上下文指纹匹配，指纹相同还要比对实际片段。仅继承唯一匹配项并按新范围钳制。文档身份改变、对应关系不唯一或视口已容纳完整内容时清零。无显式 ID 时，仅相同原文或可验证的追加前缀允许继承。旧逻辑按区域序号和类型继承，插入同类块后行为有差异，需按第 11 节单独对比。

### 7.3 命中与查询语义

1. **选择定位**先按纵向距离找段落或表格行，再按横向位置找格子，最后在具体段落内找文本行。正文空隙可找最近行，实际点击链接、图片和附件必须通过可见几何校验。空格子使用表级起点加格内偏移并检查边界，不能把空格误判为相邻链接。
2. **行内位置**由后端把区域坐标换成段落内插入点。当请求的是字符且触点在折行右侧，限制在该非空行最后一个字符，避免跳到下一行。`kWord` 沿用当前与 `kChar` 相同的路径，句子复用当前分隔规则，段落在表格内限制到单元格。
3. **矩形**先求与每行的交集，再取行高矩形或紧包围盒。`kSelection` 需要按水平视口裁剪，`kLineBounding` 和 `kCharBounding` 保留计算装饰和原生位置所需的完整几何。曝光和绘制再与可见框求交。链接数组保持 URL、内容和矩形同序，无有效矩形时保留空项。
4. **选区与点击**按已呈现进度限制选择范围，负端点按当前约定退出选区。换树重新验证现有选区并计算手柄，拖动目标失效时取消拖动。点击优先退出已有选区，再依次检查链接、图片和文字附件。保留外部监听器拦截与 `DoTap/DoPan/DoLongPress` 直达分支。
5. **曝光**在渲染侧保存 `{url, charIndex, copiedLinkText}`，身份沿用 URL 加字符位置。消失回调用旧文本，无需靠别名指针保活整份旧树。新树或标签变化触发立即检查，其他帧沿用当前节流。可见框清空时发送对应消失事件。

<a id="painting"></a>

## 8. 绘制、分片与动画

### 8.1 单一绘制入口

`Draw(snapshot, frame, renderState, optionalRegion, canvas)` 先确定目标裁剪框和分片原点，再按同一绘制计划执行。每个带变换的步骤都有成对的 Save/Restore，提前返回和后端错误也要恢复画布。

1. 按 [MarkdownDrawer](../src/markdown/draw/markdown_drawer.cc) 的全页顺序绘制背景附件、行内边框附件。
2. 按文档序处理引用线、块装饰和正文。进入滚动块时先裁剪再平移，区分固定视口和随内容滚动的边框。表格将棋盘格、表头、分割线、外框和单元格文本按旧绘制顺序生成指令。
3. 对文本行取 `行范围 ∩ 本帧展示范围`。空交集跳过，完整行走整行绘制，部分行只画相应片段。无字符分隔线按文档位置和揭示边界决定是否绘制，静态模式必须可见。
4. 画前景附件和光标。光标只由其锚点所在分片绘制一次，跨分片时旧位置也要刷新。宿主选区高亮和手柄延续独立视图层。

**附件必须保留两种解析时机**。源码附件先在排版侧按 [ReadTextAttachments](../src/markdown/style/markdown_style_reader.cc) 转换，起点 inclusive、终点 exclusive。解析后仍为负值的索引延迟到绘制帧，按 `max(0, frameLimit + index + 1)` 计算，故 `-1` 指向本帧末尾。保留未裁剪范围的累计行宽与每行前缀宽，再裁剪到动画进度与分片，避免渐变每行、每片重新起色。文字点击沿用现有 ID 和匹配顺序。负索引点击与绘制的差异先加测试，不随本次迁移改写。

### 8.2 RegionView 与整页等价

- 首版把每个顶层可绘制子树作为一个候选分片。引用线和表格装饰由所属块绘制。引用内嵌滚动表格时，滚动命中依据 `scrollBlocks`，不能只检查顶层节点。宿主要求独立滚动子视图而无法表达嵌套时，该页使用整页路径并记录原因。
- 以分片绘制边界建立按 Y 排序的索引，保留文档绘制序号。无重叠且上下边界单调时，二分查找第一项再顺序扫描，代价为 `O(log R + K)`。边界重叠时首版线性收集并按绘制序处理。若跨片装饰、圆角或覆盖顺序不能保持，合并关联分片或在创建任何分片前回退整页。
- 沿用现有普通池与横滚池、每池 16 的容量及可见区容差作为初始参数。复用前清除旧 Drawable 和回调。平台自定义 Drawable 仅保存渲染会话弱引用与 `{bindingEpoch, generation, regionId, bindSerial}`。每次复用递增 `bindSerial`，过期回调直接退出。空视口回收分片，视口外不得残留独立引用线。
- 动画变化从 `min(oldStep,newStep)` 到 `max(oldStep,newStep)` 查找受影响分片，加上前后光标、发生变化的跨片附件和表格外框。若只有进度在同一普通段推进，只重绘该片。新树、模式切换或宿主重绑才要求全量校验。
- 长引用可能只有一个顶层分片。先用子树绘制边界剪枝，记录最大单片高度和每帧访问行数。只有数据表明这是瓶颈，才把引用等按垂直区间拆片，并复用完整引用线的渐变和虚线相位。

### 8.3 动画度量与动态高度

维护三个上限。`logicalEnd` 代表全部解析内容，`pageEnd` 对齐现有 `GetPageCharCount`，`frameLimit` 在静态模式取 `pageEnd`，动画模式取 `clamp(step,0,pageEnd)`。几何可见性另受视口裁剪。已呈现的选区不能使用下一代的动画上限。

| 排版侧数据 | 产生方法 | 消费方式 |
| --- | --- | --- |
| `lineEnds[]` | 普通段落每行一个全局终点，表格每行取下一行首格起点，最后一行取表格终点 | [MarkdownViewAnimator](../src/markdown/view/markdown_view_animator.cc) 按行数推进，再映射到字符步数 |
| `lineMetrics[]` | 每条实际文本行记录全局范围、所属节点、行顶、基线、行底、可选表格行底 | 按文档字符序查找当前文字行，表格的空间顺序不能代替字符序 |
| `cursorAnchors[]` | 逐字模式使用目标字符的左边界和字号，末字还需右边界。逐行模式按行末进度定位下一字 | 计算行中光标和换行位置。不可用整行右边界线性插值 |
| `cursorResources[]` | 自定义光标每次页面布局测一次。默认光标按有效字号、颜色、字体版本和宽度去重并预排 | 按资源 ID 选择已排结果，渲染线程不访问 Loader，也不创建临时文本段落 |

`step > 0` 且还有已排字符时，用 `frameLimit` 定位下一个字的左沿，跨行、跨段和跨单元格时跟随目标字。到达当前已排末尾时取最后一个字的右沿。光标宽度不影响换行，垂直位置按目标行的 top、center、bottom 或 baseline 计算。默认省略号直接使用目标字符的字号，到达末尾时使用最后一个字的字号。已配置自定义光标但加载失败时保留原空占位语义。位置用可选值表示，`(0,0)` 可以是有效坐标。

零步无光标。显示部分内容时，光标可见就取下一字符所在的文本行或表格行底部，光标隐藏就取最后一个已显示字符所在的行底。光标高度和对齐方式不影响动态高度。达到上限返回完整实测高度。内容尚未完成时，即使进度到达当前末尾仍按原约定显示光标。`GetAnimationStepAfter(duration)` 只预测目标高度，不覆盖当前光标。高度过渡继续由 Animator 处理。逐字模式下表格行首小于 `frameLimit` 就显示该行框，单元格正文按各自区间揭示，外框只延伸到已显示行底。

逐字锚点最坏需要 `O(C)` 额外值，C 为排版字符数。关闭动画时不建逐字表，逐行模式按行存储。基准测试要单独统计提取字符框的时间与内存。后端逐字符查询若反复扫描整行，优先提供批量能力，再评估长行输入，不能仅凭二分查行就宣称整套算法是对数复杂度。

<a id="scenario"></a>

## 9. 端到端推演

采用同一文档的一张表格，初始视口为 `[10,310]`，内容为 `[10,470]`，可滚动区间 `[-160,0]`。第 7 代已呈现，平移为 −90，动画步数为 22。

| 顺序 | 排版侧动作 | 待消费槽 | 渲染侧可观察结果 |
| --- | --- | --- | --- |
| 1 | 无 | 空 | 暂停更新，选区、查询仍取第 7 代、第 22 步 |
| 2 | 图片就绪，生成第 8 代 | 树 8，步 22 | 原视图继续显示，无新视图挂载 |
| 3 | 容器变窄，重排产生第 9 代 | 树 9，步 22 | 第 8 代未呈现，释放其租约，不移除第 7 代视图 |
| 4 | 连续发布第 23、24 步和新曝光标签 | 树 9，步 24，最新标签 | 旧帧仍可滚动，用户把平移改为 −110 |
| 5 | 无 | 恢复后取空 | 从第 7 代迁移最后的 −110，消费第 9 代、第 24 步 |
| 6 | 第 9 代回退到第 19 步 | 仅状态 9，步 19 | 下一帧撤销多画的文本，清理旧光标及越界选择 |

假定第 9 代因列宽重分配，视口变为 `[10,270]`，内容变为 `[10,340]`，平移合法范围为 `[-70,0]`，因此新帧采用 −70。若一个原生视图的静态页面横坐标是 130，则排版 Align 仍为 130，渲染 Bounds 左侧为 60。触点 65 反算到未滚动页面的 135，再减静态原点 130 得局部横坐标 5。若第 24 步的光标静态横坐标为 150 且仍在该滚动块中，显示横坐标应为 80。整页和分片的页面结果必须一致。

<a id="textra"></a>

## 10. Textra 边界与 C API 迁移

### 10.1 版本证据与选择

[DEPS.testing](../../DEPS.testing) 已将 LynxTextra 固定在 `7374b1bce21df1cedf7d131b1cbcc836d6074e48`。本次核对时本机依赖工作树为 `aacb462`，与锁定版本不同。以下按本地 Git 中**锁定提交**的 `public/textra/capi/` 和 `src/capi/` 核对，结论限于接口与源码，尚未证明当前平台包导出相同符号。可以从仓库根目录复核，无需切换工作树。

```bash
git -C markdown/third_party/lynx-textra rev-parse HEAD
git -C markdown/third_party/lynx-textra ls-tree -r --name-only 7374b1b public/textra/capi
git -C markdown/third_party/lynx-textra show 7374b1b:public/textra/capi/textra_common.h
git -C markdown/third_party/lynx-textra show 7374b1b:public/textra/capi/textra_run_delegate.h
```

目标仍是使用主线 C API。先在锁定提交做能力验证，需要补齐的功能进入上游后再选取通过验证的具体提交和对应发布包。记录提交、ABI 主次版本、平台包版本和实测后端，不把浮动分支作为可重现构建输入。

### 10.2 最小后端接口

`text/` 只对业务层暴露值类型和可移动的拥有型结果。保留 `CppTextBackend` 作为迁移期基准，再实现 `CTextBackend`。同一份快照由单一后端生成和绘制，运行中不能按段混用句柄。

```text
TextBackend.layout(ParagraphSpec, ResolvedRun[], Constraints) -> TextResult | Error
TextResult.metrics()                                        -> RegionMetrics
TextResult.line(index)                                      -> LineMetrics
TextResult.bounds(line, ParagraphRange, mode)                -> Rect
TextResult.hit(line, regionX)                               -> ParagraphOffset
TextResult.truncationPlacement()                            -> OptionalPlacement | Unsupported
TextPainter.draw(result, DrawTarget, optionalLineSlice)     -> Status
```

`ParagraphSpec` 含样式、文本、标记和省略配置。`TextResult` 独占应用侧的 Region、必要的 Paragraph 引用及依赖租约。后端内部可以保留依赖引用。排版侧完成所有查询和摘要提取后一次移动，渲染侧只能查询、绘制和销毁，不能继续排版。绘制时传入作用域内有效的 `DrawTarget`，不把 Canvas 放进快照。

### 10.3 锁定版本的接口对照

下表中函数均位于 `public/textra/capi`，可由对应的 `textra_*.h` 复核。

| 能力 | C 接口或限制 | 适配与验收 |
| --- | --- | --- |
| 引擎与字体 | `textra_text_layout_create` 使用字体源 options，无公开 FontCollection 句柄 | 选择与字体、Canvas 完全相符的 backend。区分初始化失败与运行时不支持 |
| 文本与占位 | `textra_paragraph_add_text_run`、`textra_paragraph_add_shape_run`、`textra_paragraph_add_ghost_shape_run` | 正文统一 GENERAL。字节长度与字符范围分别检查，验证 Ghost 不移动逻辑游标 |
| 样式与行高 | `textra_paragraph_style_set_line_height`、`textra_paragraph_style_set_hanging_indent`、`textra_paragraph_apply_style` | 范围编辑仅支持部分绘制属性，字号、字体、字距等需重新建段。首版直接从合成样式建 Run |
| 断行与约束 | `textra_text_context_set_feature`、`textra_text_layout_layout`、`textra_layout_region_get_metrics` | 区分 API status 与布局 flow。只在编入对应后端时配置 Harmony 低版本塑形等专属开关 |
| 行信息与命中 | `textra_text_line_get_metrics`、`textra_text_line_get_bounds`、`textra_text_line_hit_test` | 使用 Region 加行号。范围和命中结果相对段首，矩形为区域内 LTRB。命中可以返回行末插入点 |
| 逐字绘制 | `textra_layout_drawer_draw_region`、`textra_layout_drawer_draw_line` | 局部绘制范围相对行首。段内行范围 `[12,20)` 显示到 15 时，查询传 `[12,15)`，绘制传 `[0,3)` |
| 省略配置 | `textra_paragraph_style_set_ellipsis`、`textra_paragraph_style_set_ellipsis_delegate` | 两种配置互相覆盖。必须另验截断是否发生、真实代理位置和跨段回补能力 |
| 句柄状态 | Region 保留依赖。仍被引用的段落再次排版或编辑可能返回 `BUSY` | 表格两遍和末段回退各建新结果。独立排版使用新上下文，避免旧 Region 在另一线程释放时仍复用原上下文 |
| 绘制委托 | `textra_run_delegate_create` 使用 `measure/draw/destroy`，draw 提供 x 和基线 y，Canvas 借用 | 回调不可重入排版或绘制，不能依赖回调中的原生 Canvas 强转，不能保留借用参数 |

### 10.4 需要通过原型验证的四项能力

| 缺口 | 原型和通过条件 | 未通过的处理 |
| --- | --- | --- |
| 末行对齐 | 对照 `ModifyHorizontalAlignment`，验证独立的末行平移能同时保持文字、标记、紧包围盒和命中一致。覆盖 RTL、居中、缩进 | 不等价的组合保留旧后端，申请后端提供准确能力 |
| 跨段补省略号与截断视图定位 | 头文件没有直接对应 `StripByEllipsis`、`UpdateLayoutedSize` 和截断代理位置查询的完整组合。验证约束重建能否得到同样的可见末行和代理矩形 | 不用行右端减视图宽度估算，不等到 Draw 才获知 Align 位置。缺失能力阻止相应平台切换 |
| 复合 Drawable | 角标、图注、alt、公式降级可能嵌套文本绘制。先在排版期准备子结果，直接图元通过平台绘制端输出，子文本在外层 Draw 返回后按受控顺序重放 | 若不能保持裁剪、混合顺序或 Android 录制顺序，需有序命令缓冲或上游支持。禁止回调中再次进入 Drawer |
| 跨线程资源 | 测试同一后端上排版 A、绘制 A 时排版 B、丢弃未消费 B、退役 A、清理字体缓存。分别验证默认字体、导入字体、原生句柄与释放线程 | 同一可变对象必须外部串行。首版按代隔离有状态会话，缓存清理在安全点进行，仍无法隔离时不启用双线程新路径 |

### 10.5 生命周期、错误与兼容

- RAII 包装按 C 句柄类型绑定对应 `destroy`，禁止拷贝。可扩展结构清零并写入 `struct_size`，回调表按各自要求填版本。创建成功且配置 destroy 时按对应契约转交 userdata，失败由调用方回收。借用对象必须覆盖全部使用期。先释放结果，再释放其仍需的资源租约，测试销毁次数恰好一次。
- 排版异常可能已有部分行，失败时丢弃候选 Region 并重置或销毁上下文。`BUSY` 记录调用序列并排查所有权，不能无限重试。`UNSUPPORTED`、`BACKEND_MISMATCH` 在启用前的能力检查中阻止切换。绘制错误可能已留下像素，只允许在清空后的下一帧完整重绘，不能在同一画布上直接补画旧路径。
- [MarkdownView::Draw](../include/markdown/view/markdown_view.h) 暴露 `tttext::ICanvasHelper*`，`MarkdownDrawable` 继承 `tttext::RunDelegate`，`MeasureSpec` 还暴露 `tttext::LayoutMode`。直接替换虚函数签名或基类会影响现有 C++ 客户端。过渡期用旧入口转接内部 `DrawTarget`，保留 `MarkdownSelection::CharRangeType` 等调用形式。对导出类型的布局、虚表、头文件和符号分别检查，无法维持 ABI 时通过明确的版本边界发布，不能把源码适配当作二进制兼容证明。
- 当前 [mock_textra](../testing/markdown/mock_textra/CMakeLists.txt) 收集的是 `src/textlayout` 下的 C++ 源文件，[测试平台](../testing/markdown/mock_platform/markdown_tests_platform.cc) 还直接注入 Mock Shaper。保留这条确定性测试路径，增加单独链接真实 C API 实现及可用后端的集成目标，做符号链接和首段排版、绘制冒烟测试。不得仅加入 C 头文件就宣称切换成功。

<a id="rollout"></a>

## 11. 分阶段替换与回退

### 11.1 可独立评审的实施顺序

首个可运行切片选用纯文本两段、一次改宽、一次进度更新和一次暂停恢复。它能贯穿测量、提交、绘制、取文和分片。表格、引用和真实资源在同一条链路上逐步加入。解析器迁移和 C 后端原型可以独立开发，启用时一次只切一个维度。

| 阶段 | 主要变更 | 完成条件 | 回退点 |
| --- | --- | --- | --- |
| P0 固化基线 | 在 [single_point_tests](../testing/markdown/single_point_tests) 和 [帧驱动](../testing/markdown/frame_driven_tests/markdown_frame_driver.cc) 增加观察字段和可重复的输入回放 | 记录依赖 SHA、旧路径运行结果、已知失败、宿主回调顺序、性能与资源计数 | 仅撤回新增测试设施 |
| P1 收口接口 | 建立 `text/` 的 C++ 适配、`LayoutSummary`、资源分类和渲染侧视图差集。先让旧路径提供值接口 | Android、iOS 离线测量不再取 Document。旧路径结果和回调顺序与 P0 一致 | 保留旧入口适配器 |
| P2 最小闭环 | 实现段落、Block、Finalize、单槽协议与纯文本新路径。加入 `render/`、新几何查询和整页绘制 | 纯文本、换行、空内容、暂停、状态覆盖、解绑重绑和持有旧帧的测试通过 | 默认仍走旧路径 |
| P3 统一输入和块布局 | 引入内置与外部 DOM 访问器，迁移列表、引用、表格、占位、源码映射和截断 | 按来源与旧路径对照字符、资源请求、盒子、复制和溢出，覆盖第 5、6 节 | 默认仍走旧路径，按用例定位差异 |
| P4 接通交互并验证并发 | 将 Renderer、Gesture、Animator、RegionView、附件、曝光和平台资源端口接入新路径 | C++ 后端下新旧结果等价，整页与分片等价，受支持宿主通过并发及释放检查 | 按平台关闭新树，已有实例保持原路径直到销毁 |
| P5 引入 C 后端 | 在新树下单独接入真实 C API，补足第 10 节能力，逐端验证打包和运行 | 同一树分别走两个后端完成对照，平台头文件、导出符号、ABI、字体和 Canvas 一致 | 保留新树和 C++ 后端，连同平台依赖版本成组回退 |
| P6 清理旧路径 | 完成兼容发布后移除旧模型、旧 Draw 和过渡开关，整理构建与测试 | 无生产调用依赖旧 Document、Element、Page 或旧头文件，全部平台可构建，旧测试断言已有等价覆盖 | 回退独立清理提交，必要时恢复上一组已验证包 |

**开关与对照方式**。采用内部构建选项或实例创建时的实现选择，首版不新增公开 Prop。支持三组可执行组合，分别为旧路径加 C++、新路径加 C++、新路径加 C。对比在两个独立测试实例中重放相同请求和录制的资源响应，不在真实页面上双跑 Loader、注册两套子视图或重复发事件。切换只发生在实例创建或完整重建边界。包缺少所需符号时在构建或链接阶段阻止启用，运行期开关不能修复缺失的链接符号。

### 11.2 文件级改造清单

| 当前目录或文件 | 迁移目标和删除条件 |
| --- | --- |
| [parser/markdown_parser.cc](../src/markdown/parser/markdown_parser.cc)、[parser/embed](../src/markdown/parser/embed) | 抽离 DOM 访问器和样式解析，保留注册与语法识别。所有入口可生成新树后删除 `MakeElementPlain` 和直接构造段落的分支 |
| [layout/](../src/markdown/layout) | 新增树构建器、布局工作区、块流、段落、表格和冻结逻辑。资源测量从 `markdown_drawable_layout.cc` 迁入排版侧 |
| [element/](../include/markdown/element) | Document 的源数据归解析和排版，几何及文本归快照，触摸归渲染。迁出 Context、Drawable、附件和委托后才删除旧模型 |
| [draw/](../src/markdown/draw) 与原 `markdown_selection.cc` | 提取 `render/` 中的 GeometryResolver、查询索引、绘制器及分片计划。Canvas、Path 和渐变能力需明确接收模块 |
| [view/](../src/markdown/view) | View 只编排输入、帧交接及事件。Measurer、Renderer 和 Gesture 分别持有各自执行域的数据，独立测试交接协议 |
| [核心 CMake](../src/CMakeLists.txt)、[测试 CMake](../testing/markdown/CMakeLists.txt)、[Podspec](../../ServalMarkdown.podspec) | 新目录首次出现时同步加入源码清单。测试目录当前只收集指定层级，新增子目录需注册。C 后端专属源按选项编译，避免旧包引用新符号 |
| [公开入口](../include/markdown/markdown.h) 和平台头 | 用最小客户端编译头文件，核对导出符号、构造、测量和 Draw。平台全部完成迁移后收窄 [旧头文件汇总](../include/markdown/utils/markdown_textlayout_headers.h) |

### 11.3 平台包与运行验证

当前 [Android Gradle](../platform/android/serval_markdown/build.gradle)、[iOS Podspec](../../ServalMarkdown.podspec)、[Harmony OHPM](../platform/harmony/serval_markdown/oh-package.json5) 声明的 Textra 版本均为 `0.3.0-rc.1`。它们和测试依赖分开管理，版本号相同也需逐端检查实际包。

| 平台 | 接入重点 | 必测场景 |
| --- | --- | --- |
| Android | [CMake](../platform/android/serval_markdown/CMakeLists.txt)、JNI 初始化、Java Canvas 录制与回放、字体和图片 ID，核对 `compileOnly` 与运行时提供者 | 真实 APK 加载符号，混合文本、图注、渐变与子视图顺序，主线程解绑，离线逐行文本 |
| iOS | 保持 Objective-C 公开头可用，检查 CoreText 和 CGContext 生命周期、静态链接与 Pod 源码列表 | 离线测量、主视图复用、原生图片与动画图片、points 坐标、截断视图 |
| Harmony | 继续使用 OHPM 的 `"@lynx/lynxtextra": "x.x.x"` 固定版本，[CMake](../platform/harmony/serval_markdown/CMakeLists.txt) 通过 `find_package(lynxtextra CONFIG)` 和 `lynxtextra::lynxtextra` 接入 | 不向示例 build-profile 加 Textra 源模块，不硬编码 so 路径。验证低版本塑形开关、字体借用、ArkUI 手势和 HAR 消费 |
| macOS / Skity | [DEPS.textra](../example/macos/DEPS.textra) 复用锁定的上游依赖，校验 Skity 和塑形后端、字体及 Canvas 回调匹配 | 示例启动、表格横滚、路径裁剪、渐变和复合 Run。不能用平台包测试替代自绘验证 |

### 11.4 明确分开评审的行为变化

| 项目 | 兼容基线 | 建议变更与决策条件 |
| --- | --- | --- |
| 滚动继承 | 旧 Page 按区域序号和类型恢复 | 改为第 7.2 节的身份匹配与范围限制。验证前置插入、重复块、流式追加和更换 ID |
| 表格跨限制的查询 | 保留整表计数和旧裁剪规则 | 若要只暴露可见行，需同时确认选择、动画、复制和曝光四项预期 |
| 首尾间距与空内容 | 保持旧 trim、列表和换行语义 | 不对称 padding、纯文本计数边界和空格子返回值分别补测试后单独修正 |
| 局部样式 | 旧接口直接改段落，调用点未统一请求重排 | 改为下一次成功提交时生效。明确调用后到消费前仍显示旧帧，并验证宿主只请求一次测量 |
| 点击与曝光 | 保留事件载荷、优先级和现有标签过滤 | 以实际可见几何消除裁剪区误命中、按动画进度过滤曝光等改动需独立验证，不能默认为旧行为 |
| 资源请求与事件 | 保留按需加载、首次可排宽度、现有解析事件顺序 | 若缓存改变宿主观察到的次数，先以录制事件对照，明确哪些命中可省略。不得因试排新增点击、曝光或资源挂载 |

<a id="verification"></a>

## 12. 验收与测试计划

以下是实现阶段的验收要求。本文只给出设计与静态核对结果，不报告尚未运行的测试或性能数据。

### 12.1 三组对照

- **同一后端对比新旧树**。固定输入、样式、资源响应、字体和时间戳，逐帧比较尺寸、字符映射、行末位置、滚动、绘制命令、子视图 Bounds、查询结果和事件序列。输出首个差异所在的输入步骤、节点路径、行号和前后值。
- **同一树对比 C++ 与 C 后端**。使用等价的实际字体和塑形后端。对比段落几何与命中，补上真机渲染的截图对照。Mock Shaper 结果不能直接作为所有平台的像素基准。
- **同一帧对比整页与分片**。分片绘制结果转换回页面坐标，按实际裁剪和合成顺序比较。允许视图容器 ID 等内部差异，不允许漏画、重复装饰、光标残影和触摸偏移。

静态核对 [markdown_case_tests.cc](../testing/markdown/frame_driven_tests/markdown_case_tests.cc) 有 **30 个**显式注册的 `MarkdownCaseUnittest`。[cases](../testing/markdown/cases) 下另有 `code_block_with_blank_line` 含黄金文件但未在该文件注册。P0 记录可执行文件实际测试清单，确认该样例是否补注册。比较时关闭黄金生成选项，任何预期变更都要附原始差异和理由，禁止整批刷新。

### 12.2 回归矩阵

| 主题 | 已有测试或样例 | 需要新增的判定 |
| --- | --- | --- |
| 源码、链接与复制 | [markdown_parity_tests.cc](../testing/markdown/single_point_tests/markdown_parity_tests.cc)、`PendingAndReadyFormulaSourceMapping` | 逐偏移验证中文、emoji、实体、语法空隙、折叠图片、跨行公式、空表格和末行截断。链接的 URL、文本和范围一一对应 |
| DOM 与外部替换 | [markdown_converter_tests.cc](../testing/markdown/single_point_tests/markdown_converter_tests.cc) 中的 `UsesStableConverterNodeIdForReplacement`、`RetainsParserOwnedReplacementDataUntilLayout`、`LoadsReplacementsWithTableAndParagraphWidths` | 使用高度 0 再恢复、表内与表外首次加载宽度 300 和 340、已消费数据后再次改宽、Provider 禁用和异常输入 |
| 资源时序 | [markdown_view_measurer_tests.cc](../testing/markdown/single_point_tests/markdown_view_measurer_tests.cc) 中的 `LoadsShapeRunsAfterParseWithLayoutWidth`、`ParsesImageAltStyleBeforeLoadingItsNestedFormula`、`ReferenceResourcesKeepAltTextInTheirOwnParagraph` | 只增加行数上限时未失效资源不重复加载。备用图、角标内图片保留登记行为，alt 内未使用的公式不加载，内部文本不挤占正文字符 |
| 子视图 | [MarkdownViewMeasurerTest.AlignCustomTruncationViewAtLastLineEnd](../testing/markdown/single_point_tests/markdown_view_measurer_tests.cc)、[MarkdownViewRendererTest.PublishesCustomTruncationBoundsWithoutAlign](../testing/markdown/single_point_tests/markdown_view_renderer_tests.cc) | 同时记录普通内联、图片、截断和光标位置。截断代理与末行基准一致，不调用 Align 也能发布 Bounds。取消截断后隐藏并回收旧视图 |
| 滚动与基线 | [markdown_inline_view_tests.cc](../testing/markdown/single_point_tests/markdown_inline_view_tests.cc) 的 `TableScrollUpdatesBoundsWithoutLayout`、`AlignsUsingSurroundingFontSizeAfterRelayout` | 滚动 −30 后 Bounds 横移 −30，测量和 Align 次数不变。多次改宽不累积基线偏移，嵌套滚动正反变换互逆 |
| 表格、引用与装饰 | `normal_table_links`、`table_escape_pipe_short_align`、`normal_quote_code`、`hr_only_blocks`、`text_attachments_negative_index` | 多行单元格只占一个行步。半行揭示、零宽、空首格、嵌套引用内表格、跨片渐变和边线共享均有断言 |
| 逐帧与选区 | [markdown_view_tests.cc](../testing/markdown/single_point_tests/markdown_view_tests.cc) 的 `PausedSelectionUsesRenderedAnimationState`、`SelectionUsesRenderedDocumentUntilNextRendererFrame`、`AnimationRedrawsOnlyChangedRegionAfterRendererFrame` | 重放第 9 节。完整树后追加状态不丢树，消费过程中到达新状态不丢步，回退进度清除旧光标，预取高度不改变当前光标 |
| 生命周期 | `DetachedDocumentSurvivesViewAndBindsNewView`、`RebindsRegionViewsWhenDocumentChanges`、`ExposureEndsWhenHostClipMissesRenderedContent` | 解绑后调用旧分片、同池复用后调用旧回调、视口从文档首部跳到底部、空视口、旧链接消失时文本仍正确 |
| 后端与故障 | 新增真实 C API 集成测试和失败注入后端 | `BUSY`、`UNSUPPORTED`、错误 backend、部分行失败、资源回调重入、销毁与取消。失败不发布半棵树，不重复释放，不遗留锁 |

依赖旧 Page 内部字段的测试先保留为旧路径基准，再在新接口上建立等价断言。测试数据取自同一输入，期望值由旧基准或独立计算给出，不能用新代码自身输出验证自身。

### 12.3 并发、内存和性能

使用可控制的同步点复现四种次序，分别在“取走槽后尚未安装”“旧帧绘制中”“替换同一原生视图时”“解绑后迟到回调”暂停一侧，放行另一侧。Mock 记录执行域、generation、sequence、绑定代次和资源销毁计数。再用支持的工具链分别运行 ThreadSanitizer 与 AddressSanitizer，补足两侧并行循环、真实后端和平台资源测试。

| 负载 | 记录指标 | 可直接验证的条件 |
| --- | --- | --- |
| 长文首屏、同宽重复测量、交替宽度 | Parse、Build、Layout、Finalize 时间，构建次数，峰值内存 | 同一输入和约束重复测量不新建树。可重放的内置文档改宽不重解析 |
| 逐字、逐行、动态高度和预取 | 每帧耗时、锚点大小、后端调用计数、区域重绘数 | 纯步进不重新解析或排版，不调用资源加载。普通段内步进只重绘变化分片 |
| 宽表、嵌套引用、横滚和视口跳转 | 试排和定宽次数、遍历节点数、活跃视图数 | 每次试排不新增挂载，滚动不触发测量，离屏后视图和资源可回收 |
| 暂停期间连续重排、恢复和销毁 | 待消费槽深度、存活快照数、退役队列、资源总量 | 待消费完整快照至多一份。当前帧、取出中的帧、构建中和等待释放的对象分别计数，销毁并排空后归零 |

性能基线使用同一设备、构建类型和输入，分开记录冷启动及预热后的 p50、p95 与峰值。以 P0 实测波动区间设定各平台预算。超出预算时先定位解析、字符框提取、表格排版、视图绑定或后端开销，再决定是否切换默认路径。没有测量证据前不承诺提速比例。

### 12.4 实施阶段的验证命令

从仓库根目录执行，按 [仓库约定](../../AGENTS.md) 在构建或单测前准备环境。C++ 验证使用 testing 依赖。

```bash
source tools/envsetup.sh
./hab sync . --target testing
git -C markdown/third_party/lynx-textra rev-parse HEAD
markdown/tools/run_unittests.sh
./markdown/build/testing/markdown/markdown_tests --gtest_list_tests
```

平台构建在对应平台工具链中分别执行。每个独立构建环境先完成前两步，再选择相应脚本。

```bash
source tools/envsetup.sh
./hab sync .
markdown/tools/android_build.sh
markdown/tools/ios_build.sh
markdown/tools/harmony_build.sh
markdown/tools/macos_build.sh
```

Harmony HAR 使用示例工程，发布构建另加 `--publish_har --version <version>`。

```bash
source tools/envsetup.sh
./hab sync .
cd markdown/example/harmony
ohpm install
python3 scripts/build.py --modules serval_markdown
```

代码改动完成后从仓库根目录运行 `markdown/tools/format.sh`，检查差异，再用 `markdown/tools/check.sh` 检查最新提交。若后续有公开属性变更，只能向 [markdown_props.json](../tools/markdown_props.json) 末尾追加并运行 `markdown/tools/props_generator.py`。本方案无需新增公开属性。

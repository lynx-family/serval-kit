# Layout and render trees

Remaining Document-to-tree migration work is tracked in
[the migration gap checklist](MIGRATION_GAPS.md).

`MarkdownLayoutNode` and its paragraph/list/quote/table subclasses belong to the
layout thread. They measure content, resolve constraints, truncate it and align
nodes' absolute positions and character offsets. They do not draw, keep scroll
offsets, or answer hit/selection queries.

Create layout nodes through `MarkdownLayoutNodeOwner::CreateNode<T>()` and set
the root with `SetRoot()`. The owner holds every layout node, including detached
or unlinked nodes. Parent/child links only describe tree structure.

After completing layout and truncation, call `TakeRenderTree(render_owner)` with
a caller-created `MarkdownRenderNodeOwner*`. It returns a non-owning root
pointer and sets `render_owner->GetRoot()`. The owner holds all created render
nodes, keeping any existing nodes until the caller clears or destroys it.
Each call creates independent render nodes and copies geometry and border values.
Paragraphs, completed line regions and measured list markers are shared, so the
same completed layout can produce multiple render trees. Render paragraphs hold
a const region reference; keep paragraph content and measured resources unchanged
while render trees use them. Drawing style updates write directly to shared
paragraphs, as described below. Nodes do not own their children, and neither tree
retains nodes from the other tree.

The `TTTextContext` stays as a value member on the layout paragraph. Its lifetime
covers layout and subsequent ellipsis shaping. Render nodes do not retain it.

`Align()` belongs to layout. `TakeRenderTree()` refreshes alignment using the
layout node's current origin/character offset, then copies the results. Render
nodes update geometry with `SetPosition()`, `SetSize()` and `SetBounds()`.
Positions/bounds are relative to the parent, or absolute for the root. Size
changes the viewport without reflowing measured content. Moving or scrolling a
render subtree updates its presentation coordinates, keeping character indices
and layout nodes unchanged. `Render()` uses a node-local canvas; its parent or
platform view supplies the origin.

After `Layout()`, `GetLineTexts()` returns one string per laid-out line,
including empty lines. Each table row contributes one string even when a cell
wraps. Text extraction applies paragraph replacement text and trims leading
and trailing CR/LF from each complete line. Spaces and tabs are preserved.

`GetCharIndexByLineIndex(i)` returns the absolute, exclusive end of line
`i` (zero-based within the queried node). Negative line numbers return the
node's starting index and out-of-range positive numbers return the laid-out end.
`GetLineIndexByCharIndex(pos)` returns the first line ending at or after
`pos`. At or beyond the final end it returns the line count. For example, with
line ends `[2, 4, 6]`, positions 2, 3 and 6 map to lines 0, 1 and 3.

On the render thread, `GetSelectionClosedRectByCharPos(start, end)` encloses the
selection rectangles for the absolute character range `[start, end)`. It
defaults to absolute coordinates and viewport-clipped selection rectangles.
Pass the same rectangle type and coordinate mode as `GetSelectionRectByCharPos()`
for other bounds. An empty selection yields an empty rectangle.

Animation runs on the layout thread. `GetLineEndCharIndices()` collects line
ends from completed layout, including one animation step per table row, and
works before `Align()`. After `Align()`,
`CalculateTypewriterInfo(visible_chars, cursor_metrics)` uses absolute character
ranges to locate the target element. Only that path is queried, and absolute
positions provide its geometry without accumulating preceding siblings' offsets.
The query returns only the visible height, cursor position in the queried
subtree, and cursor bounds local to its paragraph. Cursor metrics contain
measured size, baseline and vertical alignment, without retaining a drawable.
Omit the metrics
to calculate height without a cursor. Prefetch height uses the same query with
the predicted character count.

For an in-range character index the cursor starts at that character's bounds
and shares its baseline. At or beyond the laid-out character count, layout uses
the last line directly, including an empty trailing line. The cursor follows
that line's right edge for LTR or its left edge for RTL and uses its baseline;
no character hit testing or bounds query is needed. Vertical alignment uses the
target character's metrics while revealing text and the last line's metrics
after completion.

Follow the existing `RendererBundle` handoff: publish animation steps and the
computed cursor bounds as values with the matching content. Visible height stays
on the layout thread for measurement and height transitions. No per-node info
is allocated or transferred each frame. Render takes `max_char_count` and
`cursor_bounds`, dispatches the character budget through its own tree, and
draws the cursor once at the entry node after drawing the content. Descendants
receive `DrawParams`, which contains no cursor resource or cursor bounds. Only
character budgets and canvas data travel through the content tree. Content uses
`[0, max_char_count)`, while backgrounds and borders include the element at
`max_char_count`. At a paragraph or table-row boundary, the next element's
decoration is revealed before its first character, regardless of cursor
visibility. Once all characters are drawn, decorations remain fully revealed.
The entry node locates the cursor's render element by
character index, applies its current position/scroll offsets and clips against
its ancestor viewports. It does not measure or calculate cursor text geometry.
Pass the cursor resource with empty bounds when hiding it so its previous
platform bounds are cleared.

`GetScrollViewportByCharPos(absolute_index)` exposes the same render geometry
query for other character-anchored drawing. It returns the target element's
absolute content origin, cumulative scroll offset, and the intersection of its
clipping viewports, including ancestors above the queried subtree. A missing
viewport means no clipping; an empty viewport means completely clipped. All
values reflect the current render positions, sizes and scroll offsets.

Table rendering finds the current row by its existing character range and uses
that row's render bounds for clipping, including the table's bottom inset. No
separate row index or height cache is transferred or maintained.

Nodes expose `SetSign(int)` / `GetSign()` for caller-assigned identity tags,
defaulting to zero. Handoff copies each layout node's sign to its corresponding
render node, preserving identity when other nodes are truncated. Subsequent sign
changes belong to each tree independently.

To keep horizontal scroll positions across a rebuild, assign each scrollable
node a stable, nonzero sign. On the render thread, capture the current owner's
`GetScrollState()` before releasing it and call `ApplyScrollState(state)` on
the replacement owner before its first draw or child-view alignment. The
snapshot stores each node's local offset by value. A sign must be unique among
scrollable nodes under the active root in both trees to match. Matches survive
reordering, and each restored offset is clamped to the new viewport and content
width. Unmatched nodes keep their current offsets.

Publish the caller-created `unique_ptr<MarkdownRenderNodeOwner>` through the
host's thread handoff. Keep this owner alive while using its `GetRoot()`. On the
render thread, configure backgrounds and quote/table painting styles and use
the render tree for drawing, scrolling, hit testing and
selection. Pass a `MarkdownCanvasExtend` in `RenderParams` when the canvas
supports extended clipping. The render tree does not retain a MarkdownContext.

```cpp
// Layout thread.
MarkdownLayoutNodeOwner layout_owner;
auto* layout = layout_owner.CreateNode(context);
layout_owner.SetRoot(layout);
// Create and attach child nodes through layout_owner.CreateNode<T>(...).
layout->Layout(params);
layout->Align({.absolute_position = origin, .absolute_char_pos = 0});
// Cursor metrics were measured on the layout thread; they contain no drawable.
auto frame = layout->CalculateTypewriterInfo(visible_chars, &cursor_metrics);
auto render_owner = std::make_unique<MarkdownRenderNodeOwner>();
layout->TakeRenderTree(render_owner.get());
layout_owner.Clear();
// Publish render_owner, visible_chars and frame.cursor_bounds through the host.

// Render thread.
auto* render = render_owner->GetRoot();
render->SetBackground(background);
render->SetPosition(updated_origin);
render->Render({.canvas = canvas, .max_char_count = visible_chars, .cursor = cursor,
                .cursor_bounds = frame.cursor_bounds,
                .canvas_extend = canvas_extend});
render_owner->Clear();
```

Textra's shared line records refer to paragraph runs. Keep paragraph content and
completed layout unchanged while a published render tree uses it. Textra updates paragraph
shaping caches during layout: use fresh paragraph inputs for another layout pass
while an older render tree is alive, even if only its constraints change. Debug
builds assert this invariant. The layout owner can be cleared or destroyed after
publishing; render owners keep paragraphs, regions and measured resources alive
independently of the layout context. Each owner releases all its nodes on
`Clear()` or destruction, regardless of their links. Clear or destroy each owner
on its corresponding thread. Use fresh marker inputs when remeasuring while
render trees still use the previous measured resources. Background drawables and
cursor resources belong to the render thread and are never stored on layout
nodes.

`MarkdownRenderNode::ApplyStyleInRange(style, range)` updates drawing styles on
the existing render tree. Pass a `tttext::Style` and an absolute parsed character
range with an exclusive end. Containers dispatch to their paragraphs, including
table cells; each render paragraph writes the style directly into its intersecting
paragraph range through Textra's `ApplyStyleInRange()`. Later updates override
attributes supplied in earlier updates and retain attributes omitted from the
new style.

The style update persists in the paragraph and drawing reads it directly. Render
trees sharing the same paragraph observe the same style changes. Apply updates
and draw on the render thread. No layout pass or new render tree is required;
selection geometry,
character indices, scroll offsets and typewriter budgets keep their existing
values. Drawing properties read by Textra, such as text/background colors,
decorations, text stroke, shadow, skew and baseline offset, take effect.
Font selection, size, weight and other shaping/measurement properties retain
the existing shaped glyphs and layout; this API does not reshape them.

Each layout/render paragraph stores its own alternative text records. Register
`SetShapeRunAltString(char_offset, text)` in increasing character order, using
indices relative to that paragraph. A record replaces one parsed character,
including a shape run or the selectable character for a block view; empty text
removes it from copied content. Use `RemoveLastShapeRunAltString()` to discard the last
record at a matching index, or `ClearShapeRunAltStrings()` when replacing content.
`GetShapeRunAltStrings()` exposes the records stored on that paragraph.

`TakeRenderTree()` copies these values into the corresponding render paragraphs.
`GetContentByCharPos()` retains absolute parsed character indices and directly
scans the paragraph's replacement records. Replacement text does not change
layout, character counts or later selection indices. Paragraph newlines and table
separators keep their existing copy behavior. Published paragraphs retain their
own records after layout paragraphs are cleared or their replacement data
changes. Populate new paragraphs during DOM
conversion; the production converter still uses the legacy Document registry.

`MarkdownSourceMap` maps between absolute Unicode character offsets in the
original Markdown and in the parsed content. Ranges use an exclusive end.
DOM conversion records the source spans supplied by the parser for text, line
breaks, images and replacement views, using the number of characters actually
emitted. When publishing the render tree, call
`render_owner->SetSourceMap(document.GetSourceMap())` to copy the map for that
content. The owner keeps the full map through truncation and clears it with
`ClearSemanticData()` or `Clear()`.

Use `GetSourceMap().MarkdownOffsetToCharOffset()` and
`CharOffsetToMarkdownOffset()` for individual offsets. In gaps, the default
`kInclusive` selects the next span's start and `kExclusive` selects the
previous span's end. At the start of a mapped span both select its start.
Offsets outside the map resolve to the nearest endpoint. An empty map returns
zero. `MarkdownRangeToCharRange()` uses an inclusive start and exclusive end.
`GetSyntaxSourceRanges(tag)` returns the original ranges of `codeBlock`,
`quote`, `orderedList`, `unorderedList` or `table` in document order.

`MarkdownRenderNodeOwner` also holds document-level link and image metadata.
Register `Link{url, content, char_range}` with `AddLink()` and
`Image{url, char_index, drawable}` with `AddImage()` when assembling the owner.
Ranges use absolute parsed character indices from `Align()`, with exclusive
ends; an image occupies one character. Images retain a shared measured drawable,
and links retain their displayed text as a value. These records do not retain
layout nodes or raw paragraph pointers. Populate each newly published owner;
`TakeRenderTree()` transfers geometry and does not register semantic data.
After publication, metadata and queries belong to the render thread.

`GetLinkByTouchPosition()` and `GetImageByTouchPosition()` return const metadata
pointers, or `nullptr` for no hit. Pass a point relative to the root's viewport.
Both follow the legacy Document lookup: resolve the nearest character through
`GetCharRangeByPoint()`, then match the first link range or image index.
`GetLinksByViewRect()` and `GetImageByViewRect()` take an absolute view rectangle.
They resolve its top-left and bottom-right corners to characters, form the range
`[top_left.start, bottom_right.end)`, then select overlapping link ranges or image
indices within that range. These queries use the tree's current hit testing after
moves and scrolling, without an additional visible-bounds or rectangle-area test.

`GetLinks()`, `GetImages()` and `GetAllImageUrl()` enumerate all registered data,
including hidden content and duplicate URLs. Hits and rectangle results follow
insertion order. Returned pointers remain valid until the corresponding metadata
vector is changed or the owner is cleared/destroyed. Use `ClearSemanticData()` to
replace records while retaining nodes; `Clear()` releases both. When reusing an
owner for different content, clear its old semantic data and populate records
with the new tree's character indices.

Register ordinary inline/block views with
`AddInlineView({id, absolute_char_index, is_block_view, drawable})`. The owner
keeps a shared drawable; `GetInlineViews()` enumerates these records.
`GetInlineViewOrigin(id)` returns an absolute `PointF` from the current character
bounds, or `{0, 0}` when the character/ID has no layout. Block views retain the
legacy x = 0 convention. `GetAllInlineViewId()` and `GetAllInlineViewOrigin()`
preserve insertion order, including registered content omitted by truncation.
`AlignChildViews()` aligns ordinary views, images and the custom truncation
delegate using their current origins.

Custom truncation views remain separate: use `SetTruncationView(id, drawable)`
and query `GetTruncationDelegate()` / `GetTruncationOrigin()`. Configure the same
drawable as the paragraph's ellipsis on the layout thread. When truncation is
laid out, handoff records the delegate, its fixed paragraph-local origin and
the owning render paragraph directly in the owner. This includes ellipsis appended to the last full paragraph
when a following block is truncated. The query adds current node positions and
scroll offsets to the stored origin in O(1), without traversing the tree.
Each handoff replaces this position record, including when an owner retains
nodes from earlier trees. Truncation IDs are included in ID enumeration;
their origins are enumerated only when the legacy nonzero-origin rule matches.

`GetVisibleInlineViews(animation_step, content_complete)` follows the legacy
character-budget rule. The step is relative to the root; ordinary views appear
when their absolute index is below the visible character end. Set
`SetTypewriterCursorId()` to include a cursor ID while content is incomplete or
the budget has not reached the laid-out end. A laid-out custom truncation view
appears at that end. This query does not filter by viewport rectangles.

Call `UpdateInlineViewBounds()` after moving/scrolling the render tree, or pass
the changed subtree to update only its views. Its optional `animation_step`
argument updates visible views with their measured sizes and sets empty bounds
on views beyond the budget. The root update also hides omitted ordinary views
and inactive truncation views. Platform views use empty bounds to update their
visibility. Node bounds/scroll setters continue to update geometry; callers
schedule the platform bounds update. `ClearSemanticData()` clears all view/ID
registrations along with links and images; `Clear()` also releases the nodes.

Render nodes own their text attachments and box decorations. Configure them on
the render thread with `AddAttachment()` or `SetAttachments()` after publishing
the tree. Use `ClearAttachments()` to remove them. Attachments are not shared or
copied when another render tree is built. Attach a global mark to the root, and
attach a mark belonging to one element to that element's render node.

`MarkdownTextAttachment::start_index_` and `end_index_` are an exclusive-end
character range relative to the owning node. For source-indexed attributes,
pass the owner's source map and the node's `GetAbsoluteCharPos()` to
`MarkdownStyleReader::ReadTextAttachments()`. For a programmatic attachment,
call `ResolveSourceRange(map, node->GetAbsoluteCharPos())` before adding it.
Negative parsed indices use the
owner's current visible character count (`-1` is the visible end). A positive
range retains its full decoration length during partial reveal, so gradients
and calculated lengths do not change as characters appear. As in the legacy
drawer, the owner queries line bounding rectangles, converts them to its content
coordinates, and calls `DrawOnMultiLines()`. These rectangles reflect child
positions and scroll offsets. Drawing uses the owner's current canvas clip;
a root attachment does not inherit a descendant's viewport or table clipping.

Background attachments draw after the owner's background/border and before its
content; foreground attachments draw after its content and children. Set
`target_ = AttachmentTarget::kNode` for a decoration of the owner's entire
content box, independent of character ranges. Box decorations follow the same
zero-character reveal rule as backgrounds and borders.

`GetAttachmentByPoint()` follows the legacy Document text click lookup: map the
point to a character, then find the first text attachment with a nonempty `id_`
whose stored range contains that character. Search the owner's attachments in
insertion order, then the child containing the character. Layer and `clickable_`
do not affect this query; it does not resolve animation/negative indices or test
decoration shapes. Box decorations are excluded from text click lookup.

Use `MarkdownRenderQuote::SetQuoteBorderAttachment()` for a quote border with
attachment styling (gradients, custom dash lengths or calculated insets). It
replaces the simple quote line, uses the quote's content box, and draws before
the quote's content. Its range and layer are ignored. Passing `nullptr` restores
`SetQuoteBorderLineStyle()` rendering. Border layout widths still belong to the
layout tree, so reserve the required inset there.

Pass `RenderParams::canvas_extend` for dashed paths and gradients. Built-in
gradient/background drawables use that extension directly; they can be created
without a `MarkdownContext` on the render thread.
Attachment drawing accepts `MarkdownCanvasExtend` directly. The legacy Drawer
obtains it from its context before calling the same attachment drawing methods.

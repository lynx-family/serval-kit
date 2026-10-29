# Layout and render trees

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
a const region reference; keep shared results and measured resources unchanged
while render trees use them. Nodes do not own their children, and neither tree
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

Nodes expose `SetSign(int)` / `GetSign()` for caller-assigned identity tags,
defaulting to zero. Handoff copies each layout node's sign to its corresponding
render node, preserving identity when other nodes are truncated. Subsequent sign
changes belong to each tree independently.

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
auto render_owner = std::make_unique<MarkdownRenderNodeOwner>();
layout->TakeRenderTree(render_owner.get());
layout_owner.Clear();
// Publish render_owner to the render thread through the host.

// Render thread.
auto* render = render_owner->GetRoot();
render->SetBackground(background);
render->SetPosition(updated_origin);
render->Render({.canvas = canvas, .max_char_count = visible_chars,
                .cursor = cursor, .canvas_extend = canvas_extend});
render_owner->Clear();
```

Textra's shared line records refer to paragraph runs. Keep paragraph content and
styles unchanged while a published render tree uses it. Textra updates paragraph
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

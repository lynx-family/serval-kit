// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_node_owner.h"
#include "markdown/render/markdown_render_node_owner.h"

#include <memory>
#include <thread>
#include <utility>

#include "gtest/gtest.h"

namespace serval::markdown {
namespace {

struct NodeLifetime {
  int destroyed{0};
  std::thread::id thread;
};

class TrackedLayoutNode : public MarkdownLayoutNode {
 public:
  explicit TrackedLayoutNode(NodeLifetime* lifetime)
      : MarkdownLayoutNode(nullptr), lifetime_(lifetime) {}
  ~TrackedLayoutNode() override {
    ++lifetime_->destroyed;
    lifetime_->thread = std::this_thread::get_id();
  }

 private:
  NodeLifetime* lifetime_;
};

class TrackedRenderNode : public MarkdownRenderNode {
 public:
  explicit TrackedRenderNode(NodeLifetime* lifetime) : lifetime_(lifetime) {}
  ~TrackedRenderNode() override {
    ++lifetime_->destroyed;
    lifetime_->thread = std::this_thread::get_id();
  }

 private:
  NodeLifetime* lifetime_;
};

TEST(MarkdownLayoutNodeOwnerTest, HoldsDetachedAndUnlinkedNodesUntilClear) {
  NodeLifetime root_lifetime;
  NodeLifetime child_lifetime;
  NodeLifetime unlinked_lifetime;
  MarkdownLayoutNodeOwner owner;
  auto* root = owner.CreateNode<TrackedLayoutNode>(&root_lifetime);
  auto* child = owner.CreateNode<TrackedLayoutNode>(&child_lifetime);
  owner.CreateNode<TrackedLayoutNode>(&unlinked_lifetime);
  owner.SetRoot(root);
  root->AppendChild(child);
  root->RemoveChild(child);

  EXPECT_EQ(owner.GetRoot(), root);
  EXPECT_EQ(owner.GetNodeCount(), 3u);
  EXPECT_EQ(root->GetChildCount(), 0);
  EXPECT_EQ(child_lifetime.destroyed, 0);
  EXPECT_EQ(unlinked_lifetime.destroyed, 0);
  owner.Clear();
  EXPECT_EQ(owner.GetRoot(), nullptr);
  EXPECT_EQ(owner.GetNodeCount(), 0u);
  EXPECT_EQ(root_lifetime.destroyed, 1);
  EXPECT_EQ(child_lifetime.destroyed, 1);
  EXPECT_EQ(unlinked_lifetime.destroyed, 1);
}

TEST(MarkdownLayoutNodeOwnerTest, DestructorReleasesDerivedNodes) {
  NodeLifetime root_lifetime;
  NodeLifetime child_lifetime;
  {
    MarkdownLayoutNodeOwner owner;
    auto* root = owner.CreateNode<TrackedLayoutNode>(&root_lifetime);
    root->AppendChild(owner.CreateNode<TrackedLayoutNode>(&child_lifetime));
    owner.SetRoot(root);
  }
  EXPECT_EQ(root_lifetime.destroyed, 1);
  EXPECT_EQ(child_lifetime.destroyed, 1);
}

TEST(MarkdownLayoutNodeOwnerTest, CanBuildAnotherTreeAfterClear) {
  NodeLifetime first_lifetime;
  NodeLifetime second_lifetime;
  MarkdownLayoutNodeOwner owner;
  owner.SetRoot(owner.CreateNode<TrackedLayoutNode>(&first_lifetime));
  owner.Clear();
  owner.SetRoot(owner.CreateNode<TrackedLayoutNode>(&second_lifetime));
  EXPECT_EQ(owner.GetNodeCount(), 1u);
  EXPECT_EQ(first_lifetime.destroyed, 1);
  EXPECT_EQ(second_lifetime.destroyed, 0);
  owner.Clear();
  EXPECT_EQ(first_lifetime.destroyed, 1);
  EXPECT_EQ(second_lifetime.destroyed, 1);
}

TEST(MarkdownRenderNodeOwnerTest, ClearsConnectedAndUnlinkedNodesExactlyOnce) {
  NodeLifetime root_lifetime;
  NodeLifetime child_lifetime;
  NodeLifetime unlinked_lifetime;
  MarkdownRenderNodeOwner owner;
  auto* root = owner.CreateNode<TrackedRenderNode>(&root_lifetime);
  auto* child = owner.CreateNode<TrackedRenderNode>(&child_lifetime);
  owner.CreateNode<TrackedRenderNode>(&unlinked_lifetime);
  root->AppendChild(child);
  owner.SetRoot(root);

  EXPECT_EQ(owner.GetRoot(), root);
  EXPECT_EQ(owner.GetNodeCount(), 3u);
  EXPECT_EQ(root->GetFirstChild(), child);
  EXPECT_EQ(child->GetParent(), root);
  owner.Clear();
  EXPECT_EQ(owner.GetRoot(), nullptr);
  EXPECT_EQ(owner.GetNodeCount(), 0u);
  EXPECT_EQ(root_lifetime.destroyed, 1);
  EXPECT_EQ(child_lifetime.destroyed, 1);
  EXPECT_EQ(unlinked_lifetime.destroyed, 1);
}

TEST(MarkdownRenderNodeOwnerTest, ReleasingOneOwnerKeepsAnotherOwnerAlive) {
  NodeLifetime first_lifetime;
  NodeLifetime second_lifetime;
  MarkdownRenderNodeOwner first;
  MarkdownRenderNodeOwner second;
  first.SetRoot(first.CreateNode<TrackedRenderNode>(&first_lifetime));
  auto* second_root = second.CreateNode<TrackedRenderNode>(&second_lifetime);
  second.SetRoot(second_root);

  first.Clear();
  EXPECT_EQ(first_lifetime.destroyed, 1);
  EXPECT_EQ(second_lifetime.destroyed, 0);
  EXPECT_EQ(second.GetRoot(), second_root);
  EXPECT_EQ(second.GetNodeCount(), 1u);
}

TEST(MarkdownRenderNodeOwnerTest, HandoffReleasesAllNodesOnRenderThread) {
  NodeLifetime root_lifetime;
  NodeLifetime child_lifetime;
  auto owner = std::make_unique<MarkdownRenderNodeOwner>();
  auto* root = owner->CreateNode<TrackedRenderNode>(&root_lifetime);
  root->AppendChild(owner->CreateNode<TrackedRenderNode>(&child_lifetime));
  owner->SetRoot(root);

  std::thread render_thread(
      [owner = std::move(owner)]() mutable { owner.reset(); });
  const auto render_thread_id = render_thread.get_id();
  render_thread.join();
  EXPECT_EQ(owner, nullptr);
  EXPECT_EQ(root_lifetime.destroyed, 1);
  EXPECT_EQ(child_lifetime.destroyed, 1);
  EXPECT_EQ(root_lifetime.thread, render_thread_id);
  EXPECT_EQ(child_lifetime.thread, render_thread_id);
}

}  // namespace
}  // namespace serval::markdown

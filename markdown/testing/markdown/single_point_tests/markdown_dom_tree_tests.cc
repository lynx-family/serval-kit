// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/parser/markdown_dom_node.h"

#include "gtest/gtest.h"

namespace serval::markdown::testing {
namespace {

class TrackedNode final : public MarkdownDomNode {
 public:
  explicit TrackedNode(int& destroyed)
      : MarkdownDomNode(MarkdownDomType::kQuote), destroyed_(destroyed) {}
  ~TrackedNode() override { ++destroyed_; }

 private:
  int& destroyed_;
};

TEST(MarkdownDomTreeTest, OwnsAttachedAndDetachedNodesUntilDestruction) {
  int destroyed = 0;
  {
    MarkdownDomTree tree;
    auto* root = tree.GetRoot();
    EXPECT_EQ(root->GetType(), MarkdownDomType::kSource);
    EXPECT_EQ(tree.GetNodeCount(), 1u);

    auto* child = tree.AppendChild<TrackedNode>(root, destroyed);
    auto* removed = tree.AppendChild<TrackedNode>(child, destroyed);
    child->RemoveChild(removed);
    tree.CreateNode<TrackedNode>(destroyed);
    EXPECT_EQ(tree.GetNodeCount(), 4u);
    EXPECT_EQ(destroyed, 0);
  }
  EXPECT_EQ(destroyed, 3);
}

TEST(MarkdownDomTreeTest, PreservesNodeAddressesInDeepTrees) {
  MarkdownDomTree tree;
  auto* root = tree.GetRoot();
  auto* parent = root;
  constexpr size_t kDepth = 10000;
  for (size_t i = 0; i < kDepth; ++i) {
    parent = tree.AppendChild(parent, MarkdownDomType::kQuote);
  }
  const auto& view = tree;
  EXPECT_EQ(view.GetRoot(), root);
  EXPECT_EQ(view.GetNodeCount(), kDepth + 1);
  const MarkdownNode* current = parent;
  for (size_t i = 0; i < kDepth; ++i) {
    current = current->GetParent();
  }
  EXPECT_EQ(current, root);
}

}  // namespace
}  // namespace serval::markdown::testing

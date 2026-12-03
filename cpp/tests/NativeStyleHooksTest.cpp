/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

// The resolver's connection to a UIManager through its hooks, on a UIManager
// without a scheduler: commits, cancellations and surfaces started again,
// which Fantom's tests cannot order

#include <folly/json.h>
#include <gtest/gtest.h>

#include "NativeStyle.h"
#include "NativeStyleRegistry.h"

#include <React/RendererCore.h>
#include <React/View.h>
#include <react/renderer/componentregistry/ComponentDescriptorProviderRegistry.h>
#include <react/renderer/components/root/RootComponentDescriptor.h>
#include <react/renderer/mounting/ShadowTree.h>
#include <react/renderer/uimanager/UIManager.h>
#include <react/renderer/uimanager/UIManagerCommitHook.h>

#include <memory>
#include <vector>

namespace facebook::react {

namespace {

// Cancels every commit of an empty root, as a hook after the resolver's or a
// conflicting revision can
class CancelEmptyCommits : public UIManagerCommitHook {
 public:
  void commitHookWasRegistered(const UIManager& /*uiManager*/) noexcept
      override {}
  void commitHookWasUnregistered(const UIManager& /*uiManager*/) noexcept
      override {}
  RootShadowNode::Unshared shadowTreeWillCommit(
      const ShadowTree& /*shadowTree*/,
      const RootShadowNode::Shared& /*oldRootShadowNode*/,
      const RootShadowNode::Unshared& newRootShadowNode,
      const ShadowTreeCommitOptions& /*commitOptions*/) noexcept override {
    if (newRootShadowNode != nullptr &&
        newRootShadowNode->getChildren().empty()) {
      return nullptr;
    }
    return newRootShadowNode;
  }
};

// A props hook of another library
class OtherPropsHook : public UIManagerPropsHook {
 public:
  Plan willMakeProps(const Request& /*request*/) noexcept override {
    return {};
  }
  bool didMakeNode(const ShadowNode& /*node*/, const State& /*state*/) noexcept
      override {
    return false;
  }
};

} // namespace

class NativeStyleHooksTest : public ::testing::Test {
 protected:
  NativeStyleHooksTest() {
    contextContainer_ = std::make_shared<ContextContainer>();
    ComponentDescriptorProviderRegistry providers{};
    auto registry = providers.createComponentDescriptorRegistry(
        ComponentDescriptorParameters{
            .eventDispatcher = EventDispatcher::Shared{},
            .contextContainer = contextContainer_,
            .flavor = nullptr});
    providers.add(
        concreteComponentDescriptorProvider<RootComponentDescriptor>());
    providers.add(
        concreteComponentDescriptorProvider<ViewComponentDescriptor>());
    RuntimeExecutor runtimeExecutor =
        [](std::function<void(jsi::Runtime&)>&& /*callback*/) {};
    uiManager_ = std::make_shared<UIManager>(runtimeExecutor, contextContainer_);
    uiManager_->setComponentDescriptorRegistry(registry);
    nativeStyle_ = NativeStyle::install(*uiManager_, runtimeExecutor);

    // A namespace of a width and a hovered opacity, as compile.js compiles
    // `{width: 10, opacity: {default: 1, ':hover': 0.5}}`
    nativeStyle_->registry().add(folly::parseJson(R"([[7,
        ["width", "opacity"],
        {"width": {"t": 4000, "f": {"s": {"width": 10}, "r": null, "p": null}, "v": null},
         "opacity": {"t": 3000, "f": {"s": {"opacity": 1}, "r": null, "p": null},
           "v": [[3130, [1, 0], {"s": {"opacity": 0.5}, "r": null, "p": null}]]}}]])"));
    auto combined =
        nativeStyle_->registry().combine(folly::dynamic::array(7));
    handle_ = combined.isObject() ? combined["h"].asInt() : combined.asInt();
  }

  ~NativeStyleHooksTest() override {
    for (auto surfaceId : surfaces_) {
      uiManager_->stopSurface(surfaceId);
    }
  }

  // Starts a surface the registry holds, without React
  ShadowTree& startSurface(SurfaceId surfaceId) {
    auto tree = std::make_unique<ShadowTree>(
        surfaceId,
        LayoutConstraints{},
        LayoutContext{},
        *uiManager_,
        *contextContainer_);
    auto& reference = *tree;
    uiManager_->startEmptySurface(std::move(tree));
    surfaces_.push_back(surfaceId);
    return reference;
  }

  std::shared_ptr<ShadowNode> createStyledView(Tag tag, SurfaceId surfaceId) {
    return uiManager_->createNode(
        tag,
        "View",
        surfaceId,
        RawProps(folly::dynamic::object("nativeStyle", handle_)),
        nullptr);
  }

  static ShadowTree::CommitStatus commitChildren(
      const ShadowTree& tree,
      std::vector<std::shared_ptr<const ShadowNode>> children) {
    return tree.commit(
        [&](const RootShadowNode& oldRoot) {
          return std::make_shared<RootShadowNode>(
              oldRoot,
              ShadowNodeFragment{
                  .props = ShadowNodeFragment::propsPlaceholder(),
                  .children = std::make_shared<
                      std::vector<std::shared_ptr<const ShadowNode>>>(
                      children)});
        },
        {});
  }

  // Whether the resolver holds the payload of the view the tree has as its
  // only child
  bool committedViewIsTracked(const ShadowTree& tree) {
    auto root = tree.getCurrentRevision().rootShadowNode;
    if (root->getChildren().empty()) {
      return false;
    }
    return nativeStyle_->sourceFor(*root->getChildren().front()).input !=
        nullptr;
  }

  std::shared_ptr<ContextContainer> contextContainer_;
  std::shared_ptr<UIManager> uiManager_;
  std::shared_ptr<NativeStyle> nativeStyle_;
  int64_t handle_{0};
  std::vector<SurfaceId> surfaces_;
};

// An empty root that a later hook cancels leaves the views that stay mounted
// with their records
TEST_F(NativeStyleHooksTest, CancelledEmptyCommitKeepsRecords) {
  auto& tree = startSurface(1);
  auto view = createStyledView(11, 1);
  ASSERT_EQ(commitChildren(tree, {view}), ShadowTree::CommitStatus::Succeeded);
  ASSERT_TRUE(committedViewIsTracked(tree));

  CancelEmptyCommits cancel;
  uiManager_->registerCommitHook(cancel);
  EXPECT_EQ(commitChildren(tree, {}), ShadowTree::CommitStatus::Cancelled);
  EXPECT_TRUE(committedViewIsTracked(tree));
  uiManager_->unregisterCommitHook(cancel);
}

// The empty root a stopping surface commits after a surface started again
// under its ID has created views leaves the new surface's records
TEST_F(NativeStyleHooksTest, StoppingSurfaceLeavesItsReplacementsRecords) {
  auto& first = startSurface(2);
  ASSERT_EQ(
      commitChildren(first, {createStyledView(21, 2)}),
      ShadowTree::CommitStatus::Succeeded);
  auto stopped = uiManager_->stopSurface(2);
  surfaces_.clear();

  startSurface(2);
  auto replacement = createStyledView(22, 2);
  ASSERT_TRUE(nativeStyle_->sourceFor(*replacement).input != nullptr);
  stopped->commitEmptyTree();
  EXPECT_TRUE(nativeStyle_->sourceFor(*replacement).input != nullptr);
}

// An empty root that lands forgets the surface's records
TEST_F(NativeStyleHooksTest, LandedEmptyCommitForgetsRecords) {
  auto& tree = startSurface(3);
  auto view = createStyledView(31, 3);
  ASSERT_EQ(commitChildren(tree, {view}), ShadowTree::CommitStatus::Succeeded);
  ASSERT_TRUE(nativeStyle_->sourceFor(*view).input != nullptr);
  ASSERT_EQ(commitChildren(tree, {}), ShadowTree::CommitStatus::Succeeded);
  EXPECT_TRUE(nativeStyle_->sourceFor(*view).input == nullptr);
}

// A UIManager keeps one props hook: a second installation finds the
// resolver, and another library's hook keeps it out
TEST(NativeStyleInstallTest, OnePropsHookPerUIManager) {
  auto contextContainer = std::make_shared<ContextContainer>();
  RuntimeExecutor runtimeExecutor =
      [](std::function<void(jsi::Runtime&)>&& /*callback*/) {};
  auto uiManager = std::make_shared<UIManager>(runtimeExecutor, contextContainer);
  auto first = NativeStyle::install(*uiManager, runtimeExecutor);
  ASSERT_NE(first, nullptr);
  EXPECT_EQ(NativeStyle::install(*uiManager, runtimeExecutor), first);

  auto other = std::make_shared<UIManager>(runtimeExecutor, contextContainer);
  EXPECT_TRUE(other->setPropsHook(std::make_shared<OtherPropsHook>()));
  EXPECT_EQ(NativeStyle::install(*other, runtimeExecutor), nullptr);
}

} // namespace facebook::react

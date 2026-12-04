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
#include <hermes/hermes.h>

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

// Cancels commits after the resolver's hook has seen them, as a later hook or
// a conflicting revision can: every commit of an empty root, or all of them
class CancelCommits : public UIManagerCommitHook {
 public:
  bool all{false};

  void commitHookWasRegistered(
      const UIManager& /*uiManager*/) noexcept override {}
  void commitHookWasUnregistered(
      const UIManager& /*uiManager*/) noexcept override {}
  RootShadowNode::Unshared shadowTreeWillCommit(
      const ShadowTree& /*shadowTree*/,
      const RootShadowNode::Shared& /*oldRootShadowNode*/,
      const RootShadowNode::Unshared& newRootShadowNode,
      const ShadowTreeCommitOptions& /*commitOptions*/) noexcept override {
    if (newRootShadowNode != nullptr &&
        (all || newRootShadowNode->getChildren().empty())) {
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
    uiManager_ =
        std::make_shared<UIManager>(runtimeExecutor, contextContainer_);
    uiManager_->setComponentDescriptorRegistry(registry);
    nativeStyle_ = NativeStyle::install(*uiManager_, runtimeExecutor);

    // A namespace of a width and a hovered opacity, as compile.js compiles
    // `{width: 10, opacity: {default: 1, ':hover': 0.5}}`
    nativeStyle_->registry().add(folly::parseJson(R"([[7,
        ["width", "opacity"],
        {"width": {"t": 4000, "f": {"s": {"width": 10}, "r": null, "p": null}, "v": null},
         "opacity": {"t": 3000, "f": {"s": {"opacity": 1}, "r": null, "p": null},
           "v": [[3130, [1, 0], {"s": {"opacity": 0.5}, "r": null, "p": null}]]}}]])"));
    // `{width: 10, opacity: {default: 1, '@media (prefers-color-scheme:
    // dark)': 0.5}}`
    nativeStyle_->registry().add(folly::parseJson(R"([[8,
        ["width", "opacity"],
        {"width": {"t": 4000, "f": {"s": {"width": 10}, "r": null, "p": null}, "v": null},
         "opacity": {"t": 3000, "f": {"s": {"opacity": 1}, "r": null, "p": null},
           "v": [[3200, [0, 0, null, [["prefers-color-scheme", "=", "dark"]]],
             {"s": {"opacity": 0.5}, "r": null, "p": null}]]}}]])"));
    // `{width: 10, opacity: {default: 1, ':focus-within': 0.5}}`
    nativeStyle_->registry().add(folly::parseJson(R"([[9,
        ["width", "opacity"],
        {"width": {"t": 4000, "f": {"s": {"width": 10}, "r": null, "p": null}, "v": null},
         "opacity": {"t": 3000, "f": {"s": {"opacity": 1}, "r": null, "p": null},
           "v": [[3040, [16, 0], {"s": {"opacity": 0.5}, "r": null, "p": null}]]}}]])"));
    handle_ = handleOf(7);
    darkHandle_ = handleOf(8);
    focusWithinHandle_ = handleOf(9);
    nativeStyle_->setEnvironment(
        folly::dynamic::object("colorScheme", "light"));
  }

  int64_t handleOf(int64_t id) {
    auto combined = nativeStyle_->registry().combine(folly::dynamic::array(id));
    return combined.isObject() ? combined["h"].asInt() : combined.asInt();
  }

  ~NativeStyleHooksTest() override {
    for (auto surfaceId : surfaces_) {
      uiManager_->stopSurface(surfaceId);
    }
  }

  // Starts a surface the registry holds, without React, as `startEmptySurface`
  // does, which reports no start; or as `startSurface` does, whose start the
  // Scheduler reports to the resolver's start callback
  ShadowTree& startSurface(SurfaceId surfaceId, bool reportStart = false) {
    auto tree = std::make_unique<ShadowTree>(
        surfaceId,
        LayoutConstraints{},
        LayoutContext{},
        *uiManager_,
        *contextContainer_);
    auto& reference = *tree;
    uiManager_->startEmptySurface(std::move(tree));
    if (reportStart) {
      nativeStyle_->startSurface(reference);
    }
    surfaces_.push_back(surfaceId);
    return reference;
  }

  // Stops a surface as `SurfaceHandler::stop` does: the registry lets its tree
  // go and the stop listeners hear it, before the tree's last commit
  ShadowTree::Unique stopSurface(SurfaceId surfaceId) {
    auto stopped = uiManager_->stopSurface(surfaceId);
    std::erase(surfaces_, surfaceId);
    if (stopped != nullptr) {
      nativeStyle_->retireSurface(*stopped);
    }
    return stopped;
  }

  std::shared_ptr<ShadowNode>
  createStyledView(Tag tag, SurfaceId surfaceId, int64_t handle = 0) {
    return uiManager_->createNode(
        tag,
        "View",
        surfaceId,
        RawProps(
            folly::dynamic::object(
                "nativeStyle", handle != 0 ? handle : handle_)),
        nullptr);
  }

  // The opacity of the view the tree has as its only child
  static float committedOpacity(const ShadowTree& tree) {
    auto root = tree.getCurrentRevision().rootShadowNode;
    return static_cast<const ViewProps&>(
               *root->getChildren().front()->getProps())
        .opacity;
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
  int64_t darkHandle_{0};
  int64_t focusWithinHandle_{0};
  std::vector<SurfaceId> surfaces_;
};

TEST_F(NativeStyleHooksTest, NullConditionalTokensPreserveApplicableValues) {
  auto& tree = startSurface(15);
  auto payload = folly::parseJson(R"json({
    "r": {"opacity": "var(--fixture-opacity)"},
    "t": {"--fixture-opacity": [
      [null, "0.75"],
      [[0, 0, null, [["prefers-color-scheme", "=", "light"]]], null],
      [[0, 0, null, [["prefers-color-scheme", "=", "dark"]]], "0.5"]
    ]},
    "v": [[[0, 0, null, [["prefers-color-scheme", "=", "light"]]],
      {"--fixture-opacity": null}]]
  })json");
  auto view = uiManager_->createNode(
      151,
      "View",
      15,
      RawProps(folly::dynamic::object("nativeStyle", std::move(payload))),
      nullptr);
  ASSERT_EQ(commitChildren(tree, {view}), ShadowTree::CommitStatus::Succeeded);
  EXPECT_FLOAT_EQ(committedOpacity(tree), 0.75f);

  nativeStyle_->setEnvironment(folly::dynamic::object("colorScheme", "dark"));
  EXPECT_FLOAT_EQ(committedOpacity(tree), 0.5f);
}

TEST_F(NativeStyleHooksTest, HigherLayerOwnsTheOmittedProperty) {
  auto& tree = startSurface(15);
  auto view = uiManager_->createNode(
      151,
      "View",
      15,
      RawProps(
          folly::dynamic::object(
              "nativeStyle",
              folly::dynamic::object("style", darkHandle_)(
                  "omit", folly::dynamic::array("opacity")))("opacity", 0.75)),
      nullptr);
  ASSERT_EQ(commitChildren(tree, {view}), ShadowTree::CommitStatus::Succeeded);
  EXPECT_FLOAT_EQ(committedOpacity(tree), 0.75f);
  const auto& rendered = static_cast<const ViewShadowNode&>(
      *tree.getCurrentRevision().rootShadowNode->getChildren().front());
  EXPECT_FLOAT_EQ(rendered.getLayoutMetrics().frame.size.width, 10.0f);

  nativeStyle_->setEnvironment(folly::dynamic::object("colorScheme", "dark"));
  EXPECT_FLOAT_EQ(committedOpacity(tree), 0.75f);

  auto& registry = nativeStyle_->registry();
  const auto pressed = registry.find(handle_);
  ASSERT_TRUE(pressed->answersPress());
  EXPECT_FALSE(registry.without(pressed, folly::dynamic::array("opacity"))
                   ->answersPress());
}

// An empty root that a later hook cancels leaves the views that stay mounted
// with their records
TEST_F(NativeStyleHooksTest, CancelledEmptyCommitKeepsRecords) {
  auto& tree = startSurface(1);
  auto view = createStyledView(11, 1);
  ASSERT_EQ(commitChildren(tree, {view}), ShadowTree::CommitStatus::Succeeded);
  ASSERT_TRUE(committedViewIsTracked(tree));

  CancelCommits cancel;
  uiManager_->registerCommitHook(cancel);
  EXPECT_EQ(commitChildren(tree, {}), ShadowTree::CommitStatus::Cancelled);
  EXPECT_TRUE(committedViewIsTracked(tree));
  uiManager_->unregisterCommitHook(cancel);
}

// A surface hidden and shown again commits an empty root, then its saved
// root, whose props never pass through the props hook: its views keep their
// styles
TEST_F(NativeStyleHooksTest, HiddenSurfaceKeepsItsViewsStyles) {
  auto& tree = startSurface(2);
  ASSERT_EQ(
      commitChildren(tree, {createStyledView(21, 2, darkHandle_)}),
      ShadowTree::CommitStatus::Succeeded);
  auto saved = tree.getCurrentRevision().rootShadowNode;
  ASSERT_EQ(commitChildren(tree, {}), ShadowTree::CommitStatus::Succeeded);
  ASSERT_EQ(
      tree.commit(
          [&](const RootShadowNode& /*oldRoot*/) {
            return std::make_shared<RootShadowNode>(
                *saved, ShadowNodeFragment{});
          },
          {}),
      ShadowTree::CommitStatus::Succeeded);
  EXPECT_TRUE(committedViewIsTracked(tree));
  nativeStyle_->setEnvironment(folly::dynamic::object("colorScheme", "dark"));
  EXPECT_FLOAT_EQ(committedOpacity(tree), 0.5);
}

// A stopped tree's commits, as its last empty one, leave a surface started
// again under its ID alone: its records, and the readers its walks found
TEST_F(NativeStyleHooksTest, StoppedTreeLeavesItsReplacementAlone) {
  auto& first = startSurface(3);
  ASSERT_EQ(
      commitChildren(first, {createStyledView(31, 3, darkHandle_)}),
      ShadowTree::CommitStatus::Succeeded);
  auto stopped = stopSurface(3);

  auto& replacement = startSurface(3);
  auto view = createStyledView(32, 3, darkHandle_);
  ASSERT_EQ(
      commitChildren(replacement, {view}), ShadowTree::CommitStatus::Succeeded);
  // A commit the resolver walks but a later hook cancels leaves the records
  // unconfirmed, so the next walk would be a full one
  CancelCommits cancel;
  cancel.all = true;
  uiManager_->registerCommitHook(cancel);
  ASSERT_EQ(
      commitChildren(replacement, {view}), ShadowTree::CommitStatus::Cancelled);
  uiManager_->unregisterCommitHook(cancel);

  stopped->commitEmptyTree();
  EXPECT_TRUE(committedViewIsTracked(replacement));
  nativeStyle_->setEnvironment(folly::dynamic::object("colorScheme", "dark"));
  EXPECT_FLOAT_EQ(committedOpacity(replacement), 0.5);
}

// A stopped surface is forgotten when the registry lets its tree go, whether
// or not it ever mounted
TEST_F(NativeStyleHooksTest, StoppedSurfaceIsForgotten) {
  auto& tree = startSurface(4);
  auto view = createStyledView(41, 4);
  ASSERT_EQ(commitChildren(tree, {view}), ShadowTree::CommitStatus::Succeeded);
  ASSERT_TRUE(nativeStyle_->sourceFor(*view).input != nullptr);
  auto stopped = stopSurface(4);
  EXPECT_TRUE(nativeStyle_->sourceFor(*view).input == nullptr);
  stopped->commitEmptyTree();
  EXPECT_TRUE(nativeStyle_->sourceFor(*view).input == nullptr);
}

// The stop of a tree that arrives after a surface started again under its ID
// leaves the new surface's records
TEST_F(NativeStyleHooksTest, LateStopLeavesTheReplacement) {
  auto& first = startSurface(5);
  ASSERT_EQ(
      commitChildren(first, {createStyledView(51, 5)}),
      ShadowTree::CommitStatus::Succeeded);
  auto stopped = stopSurface(5);

  auto& replacement = startSurface(5);
  auto view = createStyledView(52, 5);
  ASSERT_EQ(
      commitChildren(replacement, {view}), ShadowTree::CommitStatus::Succeeded);
  // The first tree's stop, as a listener that ran late would deliver it
  nativeStyle_->retireSurface(*stopped);
  EXPECT_TRUE(committedViewIsTracked(replacement));
  stopped->commitEmptyTree();
  EXPECT_TRUE(committedViewIsTracked(replacement));
}

// A stop told after a surface started again under its ID leaves the new
// surface running, though it has no styled view yet, so the input it records
// stays
TEST_F(NativeStyleHooksTest, LateStopLeavesAnUnstyledReplacementRunning) {
  startSurface(6, true);
  // The registry lets the first tree go; its stop is told late
  auto stopped = uiManager_->stopSurface(6);
  std::erase(surfaces_, 6);
  startSurface(6, true);
  ASSERT_TRUE(nativeStyle_->isRunning(6));
  nativeStyle_->retireSurface(*stopped);
  EXPECT_TRUE(nativeStyle_->isRunning(6));
}

// A surface started again under the ID without a reported start, whose first
// commit has only plain views, is the surface's registration: a stop of the
// earlier tree told late leaves it running
TEST_F(NativeStyleHooksTest, LateStopLeavesAnUnannouncedReplacementRunning) {
  auto& first = startSurface(7);
  ASSERT_EQ(
      commitChildren(first, {createStyledView(71, 7)}),
      ShadowTree::CommitStatus::Succeeded);
  // The registry lets the first tree go; its stop is told late
  auto stopped = uiManager_->stopSurface(7);
  std::erase(surfaces_, 7);
  auto& replacement = startSurface(7);
  auto plain = uiManager_->createNode(
      72, "View", 7, RawProps(folly::dynamic::object()), nullptr);
  ASSERT_EQ(
      commitChildren(replacement, {plain}),
      ShadowTree::CommitStatus::Succeeded);
  ASSERT_TRUE(nativeStyle_->isRunning(7));
  nativeStyle_->retireSurface(*stopped);
  EXPECT_TRUE(nativeStyle_->isRunning(7));
}

// A stopped tree's commit that a commit hook rewrote to hold views is still
// the stopped tree's: it leaves the surface started again under its ID alone
TEST_F(NativeStyleHooksTest, RewrittenTeardownLeavesTheReplacement) {
  auto& first = startSurface(8);
  auto old = createStyledView(81, 8, darkHandle_);
  ASSERT_EQ(commitChildren(first, {old}), ShadowTree::CommitStatus::Succeeded);
  auto stopped = stopSurface(8);
  auto& replacement = startSurface(8, true);
  ASSERT_EQ(
      commitChildren(replacement, {createStyledView(82, 8, darkHandle_)}),
      ShadowTree::CommitStatus::Succeeded);
  // The stopped tree commits views, as a hook that rewrote its last, empty
  // root would make it
  ASSERT_EQ(
      commitChildren(*stopped, {old}), ShadowTree::CommitStatus::Succeeded);
  EXPECT_TRUE(committedViewIsTracked(replacement));
  nativeStyle_->setEnvironment(folly::dynamic::object("colorScheme", "dark"));
  EXPECT_FLOAT_EQ(committedOpacity(replacement), 0.5);
}

TEST_F(NativeStyleHooksTest, LateStopOfARewrittenTeardownLeavesTheReplacement) {
  auto& first = startSurface(10, true);
  auto old = createStyledView(101, 10, darkHandle_);
  ASSERT_EQ(commitChildren(first, {old}), ShadowTree::CommitStatus::Succeeded);
  auto stopped = uiManager_->stopSurface(10);
  std::erase(surfaces_, 10);

  auto& replacement = startSurface(10, true);
  ASSERT_EQ(
      commitChildren(replacement, {createStyledView(102, 10, darkHandle_)}),
      ShadowTree::CommitStatus::Succeeded);
  // Present the nonempty candidate an earlier commit hook could pass to
  // StyleX, both while its stop listener is pending and after it runs
  ASSERT_EQ(
      commitChildren(*stopped, {old}), ShadowTree::CommitStatus::Succeeded);
  EXPECT_TRUE(committedViewIsTracked(replacement));
  nativeStyle_->retireSurface(*stopped);
  ASSERT_EQ(
      commitChildren(*stopped, {old}), ShadowTree::CommitStatus::Succeeded);
  EXPECT_TRUE(committedViewIsTracked(replacement));
  nativeStyle_->setEnvironment(folly::dynamic::object("colorScheme", "dark"));
  EXPECT_FLOAT_EQ(committedOpacity(replacement), 0.5);
}

TEST_F(NativeStyleHooksTest, DelayedTeardownLeavesTheSurfaceAfterNext) {
  auto& first = startSurface(12, true);
  auto old = createStyledView(121, 12, darkHandle_);
  ASSERT_EQ(commitChildren(first, {old}), ShadowTree::CommitStatus::Succeeded);
  auto stopped = uiManager_->stopSurface(12);
  std::erase(surfaces_, 12);

  startSurface(12, true);
  auto secondStopped = stopSurface(12);
  secondStopped->commitEmptyTree();
  auto& third = startSurface(12);
  ASSERT_EQ(
      commitChildren(third, {createStyledView(123, 12, darkHandle_)}),
      ShadowTree::CommitStatus::Succeeded);
  nativeStyle_->retireSurface(*stopped);
  ASSERT_EQ(
      commitChildren(*stopped, {old}), ShadowTree::CommitStatus::Succeeded);
  EXPECT_TRUE(committedViewIsTracked(third));
  nativeStyle_->setEnvironment(folly::dynamic::object("colorScheme", "dark"));
  EXPECT_FLOAT_EQ(committedOpacity(third), 0.5);
}

// Focus a surface started again under an ID records before any of its views
// is styled survives the stopped tree's last, empty commit: a `:focus-within`
// style attached afterwards matches
TEST_F(
    NativeStyleHooksTest,
    ReplacementKeepsFocusThroughTheStoppedTreesLastCommit) {
  auto runtime = hermes::makeHermesRuntime();
  auto& first = startSurface(9);
  ASSERT_EQ(
      commitChildren(first, {createStyledView(91, 9)}),
      ShadowTree::CommitStatus::Succeeded);
  auto stopped = stopSurface(9);

  auto& replacement = startSurface(9);
  auto group = uiManager_->createNode(
      92, "View", 9, RawProps(folly::dynamic::object()), nullptr);
  auto input = uiManager_->createNode(
      93, "View", 9, RawProps(folly::dynamic::object()), nullptr);
  uiManager_->appendChild(group, input);
  ASSERT_EQ(
      commitChildren(replacement, {group}),
      ShadowTree::CommitStatus::Succeeded);
  auto handle =
      std::make_shared<InstanceHandle>(*runtime, jsi::Object(*runtime), 93);
  nativeStyle_->handleEvent(RawEvent(
      "topFocus",
      nullptr,
      std::make_shared<EventTarget>(handle, 9),
      input->getFamilyShared()));

  stopped->commitEmptyTree();
  auto styled = uiManager_->cloneNode(
      *group,
      nullptr,
      RawProps(folly::dynamic::object("nativeStyle", focusWithinHandle_)));
  ASSERT_EQ(
      commitChildren(replacement, {styled}),
      ShadowTree::CommitStatus::Succeeded);
  EXPECT_FLOAT_EQ(committedOpacity(replacement), 0.5);
}

// A UIManager keeps one props hook: a second installation finds the
// resolver, and another library's hook keeps it out
TEST(NativeStyleInstallTest, OnePropsHookPerUIManager) {
  auto contextContainer = std::make_shared<ContextContainer>();
  RuntimeExecutor runtimeExecutor =
      [](std::function<void(jsi::Runtime&)>&& /*callback*/) {};
  auto uiManager =
      std::make_shared<UIManager>(runtimeExecutor, contextContainer);
  auto first = NativeStyle::install(*uiManager, runtimeExecutor);
  ASSERT_NE(first, nullptr);
  EXPECT_EQ(NativeStyle::install(*uiManager, runtimeExecutor), first);

  auto other = std::make_shared<UIManager>(runtimeExecutor, contextContainer);
  EXPECT_TRUE(other->setPropsHook(std::make_shared<OtherPropsHook>()));
  EXPECT_EQ(NativeStyle::install(*other, runtimeExecutor), nullptr);
}

} // namespace facebook::react

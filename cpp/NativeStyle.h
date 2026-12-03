/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <React/RuntimeExecutor.h>
#include <folly/dynamic.h>
#include <jsi/jsi.h>
#include <react/renderer/mounting/ShadowTree.h>
#include <react/renderer/uimanager/UIManagerCommitHook.h>
#include <react/renderer/uimanager/UIManagerPropsHook.h>

#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace facebook::react {

struct RawEvent;
class UIManager;
struct NativeStyleInput;
class NativeStyleRegistry;
struct CompiledStyle;

/*
 * What a node's props carry for the native style primitives: the parsed
 * `nativeStyle` payload, and, for props this class produced, the authored
 * props they were produced from.
 */
struct NativeStyleSource {
  std::shared_ptr<const NativeStyleInput> input;
  Props::Shared authored;
  // The values a prediction merged into the authored props, and the values
  // React gave the props references set, by prop: a prop is there when its
  // value without a prediction is known, as null when React set none.
  // Objects or null.
  folly::dynamic injected;
  folly::dynamic authoredValues;
};

/*
 * The three primitives StyleX's React Native runtime lowers to, resolved in the
 * commit and on native input without a React render:
 *
 * - Variants: patches of props applied while a condition holds. Conditions
 *   test the view's interaction state (hover, press, focus, focus-visible,
 *   focus-within), its accessibility state, its position among its siblings,
 *   the surface's media features, the nearest query container's size, and the
 *   state of a marked relative (`when.*`).
 * - Custom properties: declared on a view for its subtree, with defaults at
 *   the root, and substituted into `var()` in the view's values.
 * - Markers: names on a view that its relatives' variants refer to.
 *
 * A surface takes part from the first view that carries a `nativeStyle` prop.
 * A React commit visits only the paths React changed, plus the paths to views
 * whose inputs changed (a custom property, a media feature); a native event
 * visits only the paths to the views that read the state it changed.
 *
 * It connects to React Native through the UIManager's hooks (`install`): it
 * makes the props of views that carry a `nativeStyle` prop as their props hook,
 * resolves each commit as a commit hook, and listens to events and to
 * Android's native pointer events.
 */
class NativeStyle : public std::enable_shared_from_this<NativeStyle>,
                    public UIManagerPropsHook,
                    public UIManagerCommitHook {
 public:
  // `runtimeExecutor` runs the restyle that follows a layout change of a
  // query container
  NativeStyle(const UIManager& uiManager, RuntimeExecutor runtimeExecutor);
  ~NativeStyle() override;

  /*
   * Creates the native style primitives for `uiManager` and connects them to
   * its hooks, or returns the ones connected before. The UIManager keeps them
   * as long as it lives. Null when the UIManager has another props hook.
   */
  static std::shared_ptr<NativeStyle> install(
      UIManager& uiManager,
      RuntimeExecutor runtimeExecutor);

  /*
   * The functions JavaScript calls: `registerStyles`, `combineStyles`,
   * `registerStyleBase`, `elementStyle`, `styleProps`, `transientStyle`,
   * `styleRegistryStats`, `setRootTokens` and `setEnvironment`.
   */
  static jsi::Object createBinding(
      jsi::Runtime& runtime,
      const std::shared_ptr<NativeStyle>& nativeStyle);

#pragma mark - UIManagerPropsHook

  Plan willMakeProps(const Request& request) noexcept override;
  bool didMakeNode(const ShadowNode& node, const State& state) noexcept
      override;

#pragma mark - UIManagerCommitHook

  void commitHookWasRegistered(const UIManager& uiManager) noexcept override;
  void commitHookWasUnregistered(const UIManager& uiManager) noexcept override;
  RootShadowNode::Unshared shadowTreeWillCommit(
      const ShadowTree& shadowTree,
      const RootShadowNode::Shared& oldRootShadowNode,
      const RootShadowNode::Unshared& newRootShadowNode,
      const ShadowTreeCommitOptions& commitOptions) noexcept override;
  void shadowTreeDidCommit(
      const ShadowTree& shadowTree,
      const RootShadowNode::Shared& rootShadowNode,
      const std::vector<const LayoutableShadowNode*>& affectedLayoutableNodes)
      noexcept override;

  /*
   * The registry let a surface's tree go (`UIManager::addSurfaceStopListener`):
   * the surface's state goes if that tree is the surface's registration, and
   * stays if a surface started again under the ID holds it.
   */
  void retireSurface(const ShadowTree& tree);

  NativeStyle(const NativeStyle&) = delete;
  NativeStyle& operator=(const NativeStyle&) = delete;

  // Parses a `nativeStyle` payload; the result is shared by every revision
  // of the view's props that keeps the payload
  static std::shared_ptr<const NativeStyleInput> parse(
      const folly::dynamic& payload);
  // The props a payload's references set, as `{prop: expression}`, or null
  static const folly::dynamic& references(const NativeStyleInput& input);

  // Records the payload a node's props carry, the resolved values `predict`
  // merged into props React just cloned, and the values React gave the props
  // the payload's references set
  // `tree` is the shadow tree registered under the node's surface ID, when
  // known: a node of another tree than the surface's starts its record anew
  void track(
      const ShadowNode& node,
      std::shared_ptr<const NativeStyleInput> input,
      folly::dynamic injected = nullptr,
      folly::dynamic authoredValues = nullptr,
      const ShadowTree* tree = nullptr);
  // Notes that React removed the payload of a node that carried one
  void untrack(const ShadowNode& node);
  NativeStyleSource sourceFor(const ShadowNode& node);

  /*
   * The values the node's custom property references resolved to last time,
   * for React's next props update of the node to carry: the commit then
   * confirms them instead of parsing the props a second time to apply them.
   * Null when there is nothing to predict.
   */
  folly::dynamic predict(
      const ShadowNode& node,
      const std::shared_ptr<const NativeStyleInput>& input);
  // The lifetime of a surface's registration: from the UIManager's surface
  // start callback, or its first commit; to the empty tree a stopped surface
  // commits
  void startSurface(const ShadowTree& tree);
  void stopSurface(SurfaceId surfaceId);
  // Whether input on the surface is recorded: from its start to its stop
  bool isRunning(SurfaceId surfaceId);

  RootShadowNode::Unshared willCommit(
      const ShadowTree& tree,
      const RootShadowNode::Shared& oldRoot,
      RootShadowNode::Unshared newRoot,
      ShadowTree::CommitSource source);

  /*
   * After a commit lands. Confirms the walk the commit ran, and restyles the
   * readers of a query container whose size changed in a follow-up commit,
   * scheduled on the runtime executor.
   */
  void didCommit(
      const ShadowTree& tree,
      SurfaceId surfaceId,
      const std::vector<const LayoutableShadowNode*>& affected);

  void handleEvent(const RawEvent& event);
  void handleAndroidPointer(
      SurfaceId surfaceId,
      const std::string& type,
      int pointerId,
      bool directTouch,
      std::span<const Tag> path);

  // The compiled styles JavaScript registers, by handle
  NativeStyleRegistry& registry() const;

  // Custom property defaults (`defineVars`), by name
  void setRootTokens(const folly::dynamic& tokens);
  // Media features JavaScript knows: `colorScheme`, `reducedMotion`, `rtl`,
  // `contrast`, `hover`, `pointer`, `touch`
  void setEnvironment(const folly::dynamic& environment);

  struct Surface;
  struct Pass;
  struct Made;
  struct Context;

 private:
  void pointer(
      SurfaceId surfaceId,
      Tag targetTag,
      const ShadowNodeFamily* target,
      const std::string& type,
      int pointerId,
      bool pathBased,
      bool directTouch,
      std::span<const Tag> nativePath = {});

  void restyle(SurfaceId surfaceId, std::unordered_set<Tag> dirty);
  // Whether `root` is the root of the commit `restyle` makes on this thread
  static bool isRestyleCommit(const RootShadowNode* root);
  // Runs `restyle` for work this class deferred, unless the UIManager it
  // belongs to is gone
  static void restyleLater(
      const std::weak_ptr<NativeStyle>& weak,
      SurfaceId surfaceId,
      std::unordered_set<Tag> dirty);
  // One restyle commit; whether the surface's tree was there to commit to
  bool restyleOnce(
      SurfaceId surfaceId,
      std::unordered_set<Tag> dirty,
      bool retry = true);
  void restyleAll(bool tokensChanged);

  const UIManager& uiManager_;
  RuntimeExecutor runtimeExecutor_;
  // Pins the UIManager while work this class deferred runs. A UIManager that
  // no shared pointer owns, as in standalone tests, has nothing to pin: its
  // owner must keep it alive until that work has run, both the restyles of
  // events that arrived inside a registry visit, which run when the visit
  // ends, and the container follow-ups queued on its runtime executor
  std::weak_ptr<const UIManager> owner_;
  bool owned_{false};
  std::unique_ptr<NativeStyleRegistry> registry_;
  std::mutex mutex_;
  std::unordered_map<SurfaceId, std::unique_ptr<Surface>> surfaces_;
  // The surfaces between their start (`startSurface`, or the first commit)
  // and `stopSurface`, the only ones input is recorded for
  std::unordered_set<SurfaceId> running_;
  /*
   * The shadow tree registered under a surface ID, whose records and input the
   * surface's state is: from the start callback, from tracking a node the
   * registry holds, or from the first commit under the ID. A retired tree
   * stays, marked, until a surface starts again under the ID, so its last
   * commits are told apart. Compared, never dereferenced.
   */
  struct Registration {
    const ShadowTree* tree{nullptr};
    bool retired{false};
    // The tree retired before `tree` registered, whose last commits, however
    // a commit hook rewrote them, stay its own; until a reported start or a
    // tracked node shows the registry holds a tree at its address again
    const ShadowTree* retiredBefore{nullptr};
  };
  std::unordered_map<SurfaceId, Registration> registrations_;
  // Makes `tree` the surface's registration, starting its state anew when it
  // was another tree's; whether it was
  bool registerLocked(SurfaceId surfaceId, const ShadowTree& tree);
  // Whether a commit of `tree`, with or without views, is the surface's to
  // resolve
  bool ownsLocked(SurfaceId surfaceId, const ShadowTree& tree, bool views);
};

} // namespace facebook::react

/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "UIManager.h"
#include "UIManagerPropsHook.h"

#include <cxxreact/JSExecutor.h>
#include <cxxreact/TraceSection.h>
#include <react/debug/react_native_assert.h>
#include <react/featureflags/ReactNativeFeatureFlags.h>
#include <react/renderer/components/text/TextNodeShadowNode.h>
#include <react/renderer/consistency/ShadowTreeRevisionConsistencyManager.h>
#include <react/renderer/core/DynamicPropsUtilities.h>
#include <react/renderer/core/PropsParserContext.h>
#include <react/renderer/core/ShadowNodeFragment.h>
#include <react/renderer/leakchecker/LeakChecker.h>
#include <react/renderer/uimanager/AppRegistryBinding.h>
#include <react/renderer/uimanager/UIManagerBinding.h>
#include <react/renderer/uimanager/UIManagerCommitHook.h>
#include <react/renderer/uimanager/UIManagerMountHook.h>
#include <react/renderer/uimanager/consistency/LazyShadowTreeRevisionConsistencyManager.h>
#include <react/renderer/uimanager/consistency/ShadowTreeRevisionProvider.h>

#include <glog/logging.h>

#include <utility>

namespace {
std::unique_ptr<facebook::react::LeakChecker> constructLeakCheckerIfNeeded(
    const facebook::react::RuntimeExecutor& runtimeExecutor) {
#ifdef REACT_NATIVE_DEBUG
  return std::make_unique<facebook::react::LeakChecker>(runtimeExecutor);
#else
  return {};
#endif
}
} // namespace

namespace facebook::react {

// Explicitly define destructors here, as they have to exist in order to act as
// a "key function" for the ShadowNodeWrapper class -- this allows for RTTI to
// work properly across dynamic library boundaries (i.e. dynamic_cast that is
// used by getNativeState method)
ShadowNodeListWrapper::~ShadowNodeListWrapper() = default;

UIManager::UIManager(
    const RuntimeExecutor& runtimeExecutor,
    std::shared_ptr<const ContextContainer> contextContainer)
    : runtimeExecutor_(runtimeExecutor),
      shadowTreeRegistry_(),
      contextContainer_(std::move(contextContainer)),
      leakChecker_(constructLeakCheckerIfNeeded(runtimeExecutor)),
      lazyShadowTreeRevisionConsistencyManager_(
          std::make_unique<LazyShadowTreeRevisionConsistencyManager>(
              shadowTreeRegistry_)) {}

UIManager::~UIManager() {
  LOG(WARNING) << "UIManager::~UIManager() was called (address: " << this
               << ").";
}

std::shared_ptr<ShadowNode> UIManager::createNode(
    Tag tag,
    const std::string& name,
    SurfaceId surfaceId,
    RawProps rawProps,
    InstanceHandle::Shared instanceHandle) const {
  TraceSection s("UIManager::createNode", "componentName", name);

  auto& componentDescriptor = componentDescriptorRegistry_->at(name);
  auto fallbackDescriptor =
      componentDescriptorRegistry_->getFallbackComponentDescriptor();

  PropsParserContext propsParserContext{surfaceId, *contextContainer_};

  auto family = componentDescriptor.createFamily(
      {.tag = tag,
       .surfaceId = surfaceId,
       .instanceHandle = std::move(instanceHandle)});
  auto* propsHook = propsHook_.load(std::memory_order_acquire);
  UIManagerPropsHook::Plan plan;
  if (propsHook != nullptr) {
    static const Props::Shared none;
    plan = propsHook->willMakeProps({
        .operation = UIManagerPropsHook::Operation::Create,
        .source = nullptr,
        .base = none,
        .componentDescriptor = componentDescriptor,
        .context = propsParserContext,
        .rawProps = rawProps,
    });
  }
  auto props = plan.props != nullptr
      ? std::move(plan.props)
      : componentDescriptor.cloneProps(
            propsParserContext, nullptr, std::move(rawProps));
  auto state = componentDescriptor.createInitialState(props, family);

  // Add a "name" prop if this is the fallback component
  if (fallbackDescriptor != nullptr &&
      fallbackDescriptor->getComponentHandle() ==
          componentDescriptor.getComponentHandle()) {
    props = componentDescriptor.cloneProps(
        propsParserContext,
        props,
        RawProps(folly::dynamic::object("name", name)));
  }

  auto shadowNode = componentDescriptor.createShadowNode(
      ShadowNodeFragment{
          .props = props,
          .children = ShadowNodeFragment::childrenPlaceholder(),
          .state = state,
      },
      family);

  if (delegate_ != nullptr) {
    delegate_->uiManagerDidCreateShadowNode(*shadowNode);
  }
  if (propsHook != nullptr &&
      propsHook->didMakeNode(*shadowNode, plan.state)) {
    shadowNode->traits_.set(ShadowNodeTraits::Trait::PropsHook);
  }
  if (leakChecker_) {
    leakChecker_->uiManagerDidCreateShadowNodeFamily(family);
  }

  return shadowNode;
}

std::shared_ptr<ShadowNode> UIManager::createTextNode(
    Tag tag,
    const std::string& text,
    SurfaceId surfaceId,
    InstanceHandle::Shared instanceHandle) const {
  TraceSection s("UIManager::createTextNode");

  auto& componentDescriptor =
      componentDescriptorRegistry_->at(TextNodeComponentName);

  auto family = componentDescriptor.createFamily(
      {.tag = tag,
       .surfaceId = surfaceId,
       .instanceHandle = std::move(instanceHandle)});

  // Set the character data directly rather than parsing it out of RawProps
  auto props = std::make_shared<const TextNodeProps>(text);

  auto shadowNode = componentDescriptor.createShadowNode(
      ShadowNodeFragment{
          .props = props,
          .children = ShadowNodeFragment::childrenPlaceholder(),
      },
      family);

  if (delegate_ != nullptr) {
    delegate_->uiManagerDidCreateShadowNode(*shadowNode);
  }
  if (leakChecker_) {
    leakChecker_->uiManagerDidCreateShadowNodeFamily(family);
  }

  return shadowNode;
}

std::shared_ptr<ShadowNode> UIManager::cloneNode(
    const ShadowNode& shadowNode,
    const std::shared_ptr<const std::vector<std::shared_ptr<const ShadowNode>>>&
        children,
    RawProps rawProps) const {
  TraceSection s(
      "UIManager::cloneNode", "componentName", shadowNode.getComponentName());

  PropsParserContext propsParserContext{
      shadowNode.getFamily().getSurfaceId(), *contextContainer_};

  auto& componentDescriptor = shadowNode.getComponentDescriptor();
  auto& family = shadowNode.getFamily();

  auto props = ShadowNodeFragment::propsPlaceholder();
  auto* propsHook = propsHook_.load(std::memory_order_acquire);
  UIManagerPropsHook::Plan plan;
  const bool hasPropUpdate = !rawProps.isEmpty();
  if (hasPropUpdate) {
    std::optional<folly::dynamic> finalProps;
    if (auto* holder = family.getNativePropsHolder(); holder != nullptr) {
      std::lock_guard<std::mutex> lock(holder->mutex);
      if (holder->nativeProps != nullptr) {
        // 1. update the nativeProps_DEPRECATED props.
        //
        // In this step, we want the most recent value for the props
        // managed by setNativeProps.
        // Values in `rawProps` patch (take precedence over)
        // `nativeProps_DEPRECATED`. For example, if both
        // `nativeProps_DEPRECATED` and `rawProps` contain key 'A'.
        // Value from `rawProps` overrides what was previously in
        // `nativeProps_DEPRECATED`. Notice that the `nativeProps_DEPRECATED`
        // patch will not get more props from `rawProps`: if the key is not
        // present in `nativeProps_DEPRECATED`, it will not be added.
        //
        // The result of this operation is the new `nativeProps_DEPRECATED`.
        holder->nativeProps =
            std::make_unique<ShadowNodeFamily::NativeProps_DEPRECATED>(
                mergeDynamicProps(
                    holder->nativeProps->props, // source
                    (folly::dynamic)rawProps, // patch
                    NullValueStrategy::Ignore));

        // 2. Compute the final set of props.
        //
        // This step takes the new props handled by `setNativeProps` and
        // merges them in the `rawProps` managed by React.
        // The new props handled by `nativeProps` now takes precedence
        // on the props handled by React, as we want to make sure that
        // all the props are applied to the component.
        // We use these finalProps as source of truth for the component.
        finalProps = mergeDynamicProps(
            (folly::dynamic)rawProps, // source
            holder->nativeProps->props, // patch
            NullValueStrategy::Override);
      }
    }

    auto finalRawProps =
        finalProps ? RawProps(std::move(*finalProps)) : std::move(rawProps);
    if (propsHook != nullptr) {
      plan = propsHook->willMakeProps({
          .operation = UIManagerPropsHook::Operation::Clone,
          .source = &shadowNode,
          .base = shadowNode.getProps(),
          .componentDescriptor = componentDescriptor,
          .context = propsParserContext,
          .rawProps = finalRawProps,
      });
    }
    props = plan.props != nullptr
        ? std::move(plan.props)
        : componentDescriptor.cloneProps(
              propsParserContext,
              plan.base != nullptr ? plan.base : shadowNode.getProps(),
              std::move(finalRawProps));
  }

  auto clonedShadowNode = componentDescriptor.cloneShadowNode(
      shadowNode,
      {
          .props = props,
          .children = children,
          .runtimeShadowNodeReference = false,
      });

  if (hasPropUpdate && propsHook != nullptr) {
    if (propsHook->didMakeNode(*clonedShadowNode, plan.state)) {
      clonedShadowNode->traits_.set(ShadowNodeTraits::Trait::PropsHook);
    } else {
      clonedShadowNode->traits_.unset(ShadowNodeTraits::Trait::PropsHook);
    }
  }
  return clonedShadowNode;
}

void UIManager::appendChild(
    const std::shared_ptr<const ShadowNode>& parentShadowNode,
    const std::shared_ptr<const ShadowNode>& childShadowNode) const {
  TraceSection s("UIManager::appendChild");

  auto& componentDescriptor = parentShadowNode->getComponentDescriptor();
  componentDescriptor.appendChild(parentShadowNode, childShadowNode);
}

void UIManager::completeSurface(
    SurfaceId surfaceId,
    const std::shared_ptr<std::vector<std::shared_ptr<const ShadowNode>>>&
        rootChildren,
    ShadowTree::CommitOptions commitOptions) {
  TraceSection s("UIManager::completeSurface", "surfaceId", surfaceId);

  ShadowTree::CommitStatus result;

  shadowTreeRegistry_.visit(surfaceId, [&](const ShadowTree& shadowTree) {
    result = shadowTree.commit(
        [&](const RootShadowNode& oldRootShadowNode) {
          return std::make_shared<RootShadowNode>(
              oldRootShadowNode,
              ShadowNodeFragment{
                  .props = ShadowNodeFragment::propsPlaceholder(),
                  .children = rootChildren,
              });
        },
        commitOptions);
  });

  if (result == ShadowTree::CommitStatus::Succeeded) {
    // It's safe to update the visible revision of the shadow tree immediately
    // after we commit a specific one.
    lazyShadowTreeRevisionConsistencyManager_->updateCurrentRevision(surfaceId);

    if (ReactNativeFeatureFlags::useSharedAnimatedBackend() &&
        animationBackend_) {
      animationBackend_->clearRegistry(surfaceId);
    }
  }
}

void UIManager::setIsJSResponder(
    const std::shared_ptr<const ShadowNode>& shadowNode,
    bool isJSResponder,
    bool blockNativeResponder) const {
  if (delegate_ != nullptr) {
    delegate_->uiManagerDidSetIsJSResponder(
        shadowNode, isJSResponder, blockNativeResponder);
  }
}

void UIManager::startSurface(
    ShadowTree::Unique&& shadowTree,
    std::string moduleName,
    folly::dynamic props,
    DisplayMode displayMode) const noexcept {
  TraceSection s("UIManager::startSurface");

  auto surfaceId = shadowTree->getSurfaceId();
  registerSurface(std::move(shadowTree));

  runtimeExecutor_([surfaceId,
                    moduleName = std::move(moduleName),
                    props = std::move(props),
                    displayMode](jsi::Runtime& runtime) {
    TraceSection s("UIManager::startSurface::onRuntime");
    AppRegistryBinding::startSurface(
        runtime, surfaceId, moduleName, props, displayMode);
  });
}

void UIManager::startEmptySurface(
    ShadowTree::Unique&& shadowTree) const noexcept {
  TraceSection s("UIManager::startEmptySurface");
  registerSurface(std::move(shadowTree));
}

void UIManager::registerSurface(ShadowTree::Unique&& shadowTree) const {
  auto surfaceId = shadowTree->getSurfaceId();
  auto instanceId = shadowTree->getInstanceId();
  shadowTreeRegistry_.add(std::move(shadowTree));
  if (delegate_ != nullptr) {
    shadowTreeRegistry_.visit(
        surfaceId,
        [delegate = delegate_, instanceId](const ShadowTree& registeredTree) {
          if (registeredTree.getInstanceId() == instanceId) {
            delegate->uiManagerDidStartSurface(registeredTree);
          }
        });
  }
}

void UIManager::setSurfaceProps(
    SurfaceId surfaceId,
    std::string moduleName,
    folly::dynamic props,
    DisplayMode displayMode) const noexcept {
  TraceSection s("UIManager::setSurfaceProps");

  runtimeExecutor_([surfaceId,
                    moduleName = std::move(moduleName),
                    props = std::move(props),
                    displayMode](jsi::Runtime& runtime) {
    AppRegistryBinding::setSurfaceProps(
        runtime, surfaceId, moduleName, props, displayMode);
  });
}

ShadowTree::Unique UIManager::stopSurface(SurfaceId surfaceId) const {
  TraceSection s("UIManager::stopSurface");

  // Stop any ongoing layout animations.
  stopSurfaceForAnimationDelegate(surfaceId);

  // Waiting for all concurrent commits to be finished and unregistering the
  // `ShadowTree`.
  auto shadowTree = getShadowTreeRegistry().remove(surfaceId);
  if (shadowTree) {
    // We execute JavaScript/React part of the process at the very end to
    // minimize any visible side-effects of stopping the Surface. Any possible
    // commits from the JavaScript side will not be able to reference a
    // `ShadowTree` and will fail silently.
    runtimeExecutor_([=](jsi::Runtime& runtime) {
      AppRegistryBinding::stopSurface(runtime, surfaceId);
    });

    if (leakChecker_) {
      leakChecker_->stopSurface(surfaceId);
    }
  }

  if (ReactNativeFeatureFlags::useSharedAnimatedBackend()) {
    runtimeExecutor_(
        [surfaceId,
         animationBackendWeak = std::weak_ptr<UIManagerAnimationBackend>(
             animationBackend_)](jsi::Runtime& /*runtime*/) {
          if (auto animationBackend = animationBackendWeak.lock()) {
            animationBackend->clearRegistryOnSurfaceStop(surfaceId);
          }
        });
  }

  return shadowTree;
}

std::shared_ptr<const ShadowNode> UIManager::getNewestCloneOfShadowNode(
    const ShadowNode& shadowNode) const {
  auto ancestorShadowNode = std::shared_ptr<const ShadowNode>{};
  shadowTreeRegistry_.visit(
      shadowNode.getSurfaceId(), [&](const ShadowTree& shadowTree) {
        ancestorShadowNode = shadowTree.getCurrentRevision().rootShadowNode;
      });
  return getShadowNodeInSubtree(shadowNode, ancestorShadowNode);
}

std::shared_ptr<const ShadowNode> UIManager::getShadowNodeInSubtree(
    const ShadowNode& shadowNode,
    const std::shared_ptr<const ShadowNode>& ancestorShadowNode) const {
  if (!ancestorShadowNode) {
    return nullptr;
  }

  // If the given shadow node is of the same family as the root shadow node,
  // return the latest root shadow node
  if (ShadowNode::sameFamily(*ancestorShadowNode, shadowNode)) {
    return ancestorShadowNode;
  }

  auto ancestors = shadowNode.getFamily().getAncestors(*ancestorShadowNode);

  if (ancestors.empty()) {
    return nullptr;
  }

  auto pair = ancestors.rbegin();
  return pair->first.get().getChildren().at(pair->second);
}

ShadowTreeRevisionConsistencyManager*
UIManager::getShadowTreeRevisionConsistencyManager() {
  return lazyShadowTreeRevisionConsistencyManager_.get();
}

ShadowTreeRevisionProvider* UIManager::getShadowTreeRevisionProvider() {
  return lazyShadowTreeRevisionConsistencyManager_.get();
}

std::shared_ptr<const ShadowNode> UIManager::findNodeAtPoint(
    const std::shared_ptr<const ShadowNode>& node,
    Point point) const {
  return LayoutableShadowNode::findNodeAtPoint(
      getNewestCloneOfShadowNode(*node), point);
}

LayoutMetrics UIManager::getRelativeLayoutMetrics(
    const ShadowNode& shadowNode,
    const ShadowNode* ancestorShadowNode,
    LayoutableShadowNode::LayoutInspectingPolicy policy) const {
  TraceSection s("UIManager::getRelativeLayoutMetrics");

  // We might store here an owning pointer to `ancestorShadowNode` to ensure
  // that the node is not deallocated during method execution lifetime.
  auto owningAncestorShadowNode = std::shared_ptr<const ShadowNode>{};

  if (ancestorShadowNode == nullptr) {
    shadowTreeRegistry_.visit(
        shadowNode.getSurfaceId(), [&](const ShadowTree& shadowTree) {
          owningAncestorShadowNode =
              shadowTree.getCurrentRevision().rootShadowNode;
          ancestorShadowNode = owningAncestorShadowNode.get();
        });
  } else {
    // It is possible for JavaScript (or other callers) to have a reference
    // to a previous version of ShadowNodes, but we enforce that
    // metrics are only calculated on most recently committed versions.
    owningAncestorShadowNode = getNewestCloneOfShadowNode(*ancestorShadowNode);
    ancestorShadowNode = owningAncestorShadowNode.get();
  }

  auto layoutableAncestorShadowNode =
      dynamic_cast<const LayoutableShadowNode*>(ancestorShadowNode);

  if (layoutableAncestorShadowNode == nullptr) {
    return EmptyLayoutMetrics;
  }

  return LayoutableShadowNode::computeRelativeLayoutMetrics(
      shadowNode.getFamily(), *layoutableAncestorShadowNode, policy);
}

void UIManager::updateState(const StateUpdate& stateUpdate) const {
  TraceSection s(
      "UIManager::updateState",
      "componentName",
      stateUpdate.family->getComponentName());
  auto& callback = stateUpdate.callback;
  auto& family = stateUpdate.family;
  auto& componentDescriptor = family->getComponentDescriptor();

  shadowTreeRegistry_.visit(
      family->getSurfaceId(), [&](const ShadowTree& shadowTree) {
        shadowTree.commit(
            [&](const RootShadowNode& oldRootShadowNode) {
              auto isValid = true;

              auto rootNode = oldRootShadowNode.cloneTree(
                  *family, [&](const ShadowNode& oldShadowNode) {
                    auto newData =
                        callback(oldShadowNode.getState()->getDataPointer());

                    if (!newData) {
                      isValid = false;
                      // Just return something, we will discard it anyway.
                      return oldShadowNode.clone({});
                    }

                    auto newState =
                        componentDescriptor.createState(*family, newData);

                    return oldShadowNode.clone(
                        {.props = ShadowNodeFragment::propsPlaceholder(),
                         .children = ShadowNodeFragment::childrenPlaceholder(),
                         .state = newState});
                  });

              return isValid
                  ? std::static_pointer_cast<RootShadowNode>(rootNode)
                  : nullptr;
            },
            {/* default commit options */});
      });
}

void UIManager::dispatchCommand(
    const std::shared_ptr<const ShadowNode>& shadowNode,
    const std::string& commandName,
    const folly::dynamic& args) const {
  if (delegate_ != nullptr) {
    delegate_->uiManagerDidDispatchCommand(shadowNode, commandName, args);
  }
}

void UIManager::setNativeProps_DEPRECATED(
    const std::shared_ptr<const ShadowNode>& shadowNode,
    RawProps rawProps) const {
  auto& family = shadowNode->getFamily();
  {
    auto& holder = family.getOrCreateNativePropsHolder();
    std::lock_guard<std::mutex> lock(holder.mutex);
    if (holder.nativeProps) {
      // Values in `rawProps` patch (take precedence over)
      // `nativeProps_DEPRECATED`. For example, if both
      // `nativeProps_DEPRECATED` and `rawProps` contain key 'A'. Value from
      // `rawProps` overrides what was previously in `nativeProps_DEPRECATED`.
      holder.nativeProps =
          std::make_unique<ShadowNodeFamily::NativeProps_DEPRECATED>(
              mergeDynamicProps(
                  holder.nativeProps->props,
                  (folly::dynamic)rawProps,
                  NullValueStrategy::Override));
    } else {
      holder.nativeProps =
          std::make_unique<ShadowNodeFamily::NativeProps_DEPRECATED>(
              (folly::dynamic)rawProps);
    }
  }

  shadowTreeRegistry_.visit(
      family.getSurfaceId(), [&](const ShadowTree& shadowTree) {
        // The lambda passed to `commit` may be executed multiple times.
        // We need to create fresh copy of the `RawProps` object each time.
        auto ancestorShadowNode =
            shadowTree.getCurrentRevision().rootShadowNode;
        shadowTree.commit(
            [&](const RootShadowNode& oldRootShadowNode) {
              auto rootNode = oldRootShadowNode.cloneTree(
                  family, [&](const ShadowNode& oldShadowNode) {
                    auto& componentDescriptor =
                        componentDescriptorRegistry_->at(
                            shadowNode->getComponentHandle());
                    PropsParserContext propsParserContext{
                        family.getSurfaceId(), *contextContainer_};
                    auto baseNode =
                        getShadowNodeInSubtree(*shadowNode, ancestorShadowNode);
                    const auto& base = baseNode->getProps();
                    auto* propsHook =
                        propsHook_.load(std::memory_order_acquire);
                    RawProps written(rawProps);
                    UIManagerPropsHook::Plan plan;
                    if (propsHook != nullptr) {
                      plan = propsHook->willMakeProps({
                          .operation = UIManagerPropsHook::Operation::Write,
                          .source = &oldShadowNode,
                          .base = base,
                          .componentDescriptor = componentDescriptor,
                          .context = propsParserContext,
                          .rawProps = written,
                      });
                    }
                    auto props = plan.props != nullptr
                        ? std::move(plan.props)
                        : componentDescriptor.cloneProps(
                              propsParserContext,
                              plan.base != nullptr ? plan.base : base,
                              std::move(written));

                    auto clone = oldShadowNode.clone({.props = props});
                    if (propsHook != nullptr) {
                      if (propsHook->didMakeNode(*clone, plan.state)) {
                        clone->traits_.set(ShadowNodeTraits::Trait::PropsHook);
                      } else {
                        clone->traits_.unset(
                            ShadowNodeTraits::Trait::PropsHook);
                      }
                    }
                    return clone;
                  });

              return std::static_pointer_cast<RootShadowNode>(rootNode);
            },
            {/* default commit options */});
      });
}

void UIManager::sendAccessibilityEvent(
    const std::shared_ptr<const ShadowNode>& shadowNode,
    const std::string& eventType) {
  if (delegate_ != nullptr) {
    delegate_->uiManagerDidSendAccessibilityEvent(shadowNode, eventType);
  }
}

UIManagerViewTransitionDelegate* UIManager::getViewTransitionDelegate() const {
  return viewTransitionDelegate_;
}

void UIManager::configureNextLayoutAnimation(
    jsi::Runtime& runtime,
    const RawValue& config,
    const jsi::Value& successCallback,
    const jsi::Value& failureCallback) const {
  if (animationDelegate_ != nullptr) {
    animationDelegate_->uiManagerDidConfigureNextLayoutAnimation(
        runtime, config, successCallback, failureCallback);
  }
}

static std::shared_ptr<const ShadowNode> findShadowNodeByTagRecursively(
    const std::shared_ptr<const ShadowNode>& parentShadowNode,
    Tag tag) {
  if (parentShadowNode->getTag() == tag) {
    return parentShadowNode;
  }

  for (const std::shared_ptr<const ShadowNode>& shadowNode :
       parentShadowNode->getChildren()) {
    auto result = findShadowNodeByTagRecursively(shadowNode, tag);
    if (result) {
      return result;
    }
  }

  return nullptr;
}

std::shared_ptr<const ShadowNode> UIManager::findShadowNodeByTag_DEPRECATED(
    Tag tag) const {
  auto shadowNode = std::shared_ptr<const ShadowNode>{};

  shadowTreeRegistry_.enumerate([&](const ShadowTree& shadowTree, bool& stop) {
    auto rootShadowNodeHolder = shadowTree.getCurrentRevision().rootShadowNode;
    const auto* rootShadowNode = rootShadowNodeHolder.get();

    if (rootShadowNode != nullptr) {
      const auto& children = rootShadowNode->getChildren();
      if (!children.empty()) {
        const auto& child = children.front();
        shadowNode = findShadowNodeByTagRecursively(child, tag);
        if (shadowNode) {
          stop = true;
        }
      }
    }
  });

  return shadowNode;
}

void UIManager::setComponentDescriptorRegistry(
    const SharedComponentDescriptorRegistry& componentDescriptorRegistry) {
  componentDescriptorRegistry_ = componentDescriptorRegistry;
}

void UIManager::setDelegate(UIManagerDelegate* delegate) {
  delegate_ = delegate;
}

UIManagerDelegate* UIManager::getDelegate() {
  return delegate_;
}

void UIManager::visitBinding(
    const std::function<void(const UIManagerBinding& uiManagerBinding)>&
        callback,
    jsi::Runtime& runtime) const {
  auto uiManagerBinding = UIManagerBinding::getBinding(runtime);
  if (uiManagerBinding) {
    callback(*uiManagerBinding);
  }
}

const ShadowTreeRegistry& UIManager::getShadowTreeRegistry() const {
  return shadowTreeRegistry_;
}

void UIManager::registerCommitHook(UIManagerCommitHook& commitHook) {
  std::unique_lock lock(commitHookMutex_);
  react_native_assert(
      std::find(commitHooks_.begin(), commitHooks_.end(), &commitHook) ==
      commitHooks_.end());
  commitHook.commitHookWasRegistered(*this);
  commitHooks_.push_back(&commitHook);
}

void UIManager::unregisterCommitHook(UIManagerCommitHook& commitHook) {
  std::unique_lock lock(commitHookMutex_);
  auto iterator =
      std::find(commitHooks_.begin(), commitHooks_.end(), &commitHook);
  react_native_assert(iterator != commitHooks_.end());
  commitHooks_.erase(iterator);
  commitHook.commitHookWasUnregistered(*this);
}

void UIManager::registerMountHook(UIManagerMountHook& mountHook) {
  std::unique_lock lock(mountHookMutex_);
  react_native_assert(
      std::find(mountHooks_.begin(), mountHooks_.end(), &mountHook) ==
      mountHooks_.end());
  mountHooks_.push_back(&mountHook);
}

void UIManager::unregisterMountHook(UIManagerMountHook& mountHook) {
  std::unique_lock lock(mountHookMutex_);
  auto iterator = std::find(mountHooks_.begin(), mountHooks_.end(), &mountHook);
  react_native_assert(iterator != mountHooks_.end());
  mountHooks_.erase(iterator);
}

#pragma mark - ShadowTreeDelegate

RootShadowNode::Unshared UIManager::shadowTreeWillCommit(
    const ShadowTree& shadowTree,
    const RootShadowNode::Shared& oldRootShadowNode,
    const RootShadowNode::Unshared& newRootShadowNode,
    const ShadowTree::CommitOptions& commitOptions) const {
  TraceSection s("UIManager::shadowTreeWillCommit");

  std::shared_lock lock(commitHookMutex_);

  auto resultRootShadowNode = newRootShadowNode;
  for (auto* commitHook : commitHooks_) {
    resultRootShadowNode = commitHook->shadowTreeWillCommit(
        shadowTree, oldRootShadowNode, resultRootShadowNode, commitOptions);
  }

  return resultRootShadowNode;
}

void UIManager::shadowTreeDidFinishTransaction(
    std::shared_ptr<const MountingCoordinator> mountingCoordinator,
    bool mountSynchronously) const {
  TraceSection s("UIManager::shadowTreeDidFinishTransaction");

  if (delegate_ != nullptr) {
    delegate_->uiManagerDidFinishTransaction(
        std::move(mountingCoordinator), mountSynchronously);
  }
}

void UIManager::shadowTreeDidFinishReactCommit(
    const ShadowTree& shadowTree) const {
  if (delegate_ != nullptr) {
    delegate_->uiManagerDidFinishReactCommit(shadowTree);
  }
}

void UIManager::shadowTreeDidCommit(
    const ShadowTree& shadowTree,
    const RootShadowNode::Shared& rootShadowNode,
    const std::vector<const LayoutableShadowNode*>& affectedLayoutableNodes)
    const noexcept {
  TraceSection s("UIManager::shadowTreeDidCommit");

  std::shared_lock lock(commitHookMutex_);

  for (auto* commitHook : commitHooks_) {
    commitHook->shadowTreeDidCommit(
        shadowTree, rootShadowNode, affectedLayoutableNodes);
  }
}

void UIManager::reportMount(SurfaceId surfaceId) const {
  TraceSection s("UIManager::reportMount");

  auto time = HighResTimeStamp::now();

  auto rootShadowNode = RootShadowNode::Shared{};
  shadowTreeRegistry_.visit(surfaceId, [&](const ShadowTree& shadowTree) {
    rootShadowNode =
        shadowTree.getMountingCoordinator()->getBaseRevision().rootShadowNode;
  });

  {
    std::shared_lock lock(mountHookMutex_);

    for (auto* mountHook : mountHooks_) {
      if (rootShadowNode) {
        mountHook->shadowTreeDidMount(rootShadowNode, time);
      } else {
        mountHook->shadowTreeDidUnmount(surfaceId, time);
      }
    }
  }
}

#pragma mark - UIManagerAnimationDelegate

void UIManager::setAnimationDelegate(UIManagerAnimationDelegate* delegate) {
  animationDelegate_ = delegate;
}

void UIManager::stopSurfaceForAnimationDelegate(SurfaceId surfaceId) const {
  if (animationDelegate_ != nullptr) {
    animationDelegate_->stopSurface(surfaceId);
  }
}

void UIManager::setNativeAnimatedDelegate(
    std::weak_ptr<UIManagerNativeAnimatedDelegate> delegate) {
  nativeAnimatedDelegate_ = delegate;
}

void UIManager::setViewTransitionDelegate(
    UIManagerViewTransitionDelegate* delegate) {
  if (ReactNativeFeatureFlags::viewTransitionEnabled()) {
    viewTransitionDelegate_ = delegate;
  }
}

void UIManager::unstable_setAnimationBackend(
    std::shared_ptr<UIManagerAnimationBackend> animationBackend) {
  animationBackend_ = animationBackend;
}

std::weak_ptr<UIManagerAnimationBackend>
UIManager::unstable_getAnimationBackend() {
  return animationBackend_;
}

void UIManager::animationTick() const {
  if (animationDelegate_ != nullptr &&
      animationDelegate_->shouldAnimateFrame()) {
    shadowTreeRegistry_.enumerate([](const ShadowTree& shadowTree, bool&) {
      shadowTree.notifyDelegatesOfUpdates();
    });
  }

  if (!ReactNativeFeatureFlags::useSharedAnimatedBackend()) {
    if (auto nativeAnimatedDelegate = nativeAnimatedDelegate_.lock()) {
      nativeAnimatedDelegate->runAnimationFrame();
    }
  }
}

void UIManager::synchronouslyUpdateViewOnUIThread(
    Tag tag,
    const folly::dynamic& props) {
  if (delegate_ != nullptr) {
    delegate_->uiManagerShouldSynchronouslyUpdateViewOnUIThread(tag, props);
  }
}

void UIManager::synchronouslyUpdateAnimatedProps(
    const std::unordered_map<Tag, AnimatedProps>& updates) {
  if (delegate_ != nullptr) {
    delegate_->uiManagerShouldSynchronouslyUpdateAnimatedProps(updates);
  }
}

#pragma mark ContextContainer

std::shared_ptr<const ContextContainer> UIManager::getContextContainer() const {
  return contextContainer_;
}

#pragma mark - Add & Remove event listener

void UIManager::addEventListener(
    std::shared_ptr<const EventListener> listener) {
  if (delegate_ != nullptr) {
    delegate_->uiManagerShouldAddEventListener(listener);
  }
}

void UIManager::removeEventListener(
    const std::shared_ptr<const EventListener>& listener) {
  if (delegate_ != nullptr) {
    delegate_->uiManagerShouldRemoveEventListener(listener);
  }
}

void UIManager::addOnSurfaceStartCallback(
    UIManagerDelegate::OnSurfaceStartCallback&& callback) {
  if (delegate_ != nullptr) {
    delegate_->uiManagerShouldAddOnSurfaceStartCallback(std::move(callback));
  }
}

void UIManager::addSurfaceStopListener(SurfaceStopListener listener) {
  std::unique_lock lock(surfaceStopListenersMutex_);
  auto listeners = surfaceStopListeners_ != nullptr
      ? std::make_shared<SurfaceStopListeners>(*surfaceStopListeners_)
      : std::make_shared<SurfaceStopListeners>();
  listeners->push_back(
      std::make_shared<const SurfaceStopListener>(std::move(listener)));
  surfaceStopListeners_ = std::move(listeners);
}

void UIManager::notifySurfaceStopListeners(const ShadowTree& shadowTree) const {
  std::shared_ptr<const SurfaceStopListeners> listeners;
  {
    std::shared_lock lock(surfaceStopListenersMutex_);
    listeners = surfaceStopListeners_;
  }
  if (listeners == nullptr) {
    return;
  }
  for (const auto& listener : *listeners) {
    (*listener)(shadowTree);
  }
}

bool UIManager::setPropsHook(std::shared_ptr<UIManagerPropsHook> hook) {
  std::lock_guard lock(propsHookMutex_);
  if (propsHookOwner_ != nullptr || hook == nullptr) {
    return false;
  }
  propsHookOwner_ = std::move(hook);
  propsHook_.store(propsHookOwner_.get(), std::memory_order_release);
  return true;
}

std::shared_ptr<UIManagerPropsHook> UIManager::getPropsHook() const {
  std::lock_guard lock(propsHookMutex_);
  return propsHookOwner_;
}

void UIManager::addNativePointerListener(NativePointerListener listener) {
  std::unique_lock lock(nativePointerListenersMutex_);
  auto listeners = nativePointerListeners_ != nullptr
      ? std::make_shared<NativePointerListeners>(*nativePointerListeners_)
      : std::make_shared<NativePointerListeners>();
  listeners->push_back(
      std::make_shared<const NativePointerListener>(std::move(listener)));
  nativePointerListeners_ = std::move(listeners);
}

void UIManager::dispatchNativePointer(const NativePointerEvent& event) const {
  std::shared_ptr<const NativePointerListeners> listeners;
  {
    std::shared_lock lock(nativePointerListenersMutex_);
    listeners = nativePointerListeners_;
  }
  if (listeners == nullptr) {
    return;
  }
  for (const auto& listener : *listeners) {
    (*listener)(event);
  }
}

} // namespace facebook::react

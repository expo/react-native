/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <react/cxxstableapi/FrameworksGuard.h>

#include <React/RendererCore.h>

#include <memory>

namespace facebook::react {

/*
 * Lets a library take part in turning React's props into a node's props: read
 * a prop React Native does not parse, add values that parse with React's
 * (`RawProps::overlay`, `style`, `underlay`, `defaults`), or give the props
 * outright. `UIManager` consults it when it creates a node, when React clones
 * one with new props, and when `setNativeProps` writes to one; a clone with
 * only new children makes no props and does not consult it.
 */
class UIManagerPropsHook {
 public:
  enum class Operation {
    // `UIManager::createNode`
    Create,
    // `UIManager::cloneNode` with new props from React
    Clone,
    // `UIManager::setNativeProps_DEPRECATED`, inside its commit
    Write,
  };

  struct Request {
    Operation operation;
    // The node the new node clones: null on creation; for a write, the node
    // the commit's transaction clones, on each attempt
    const ShadowNode *source;
    // The props the new props parse over unless the plan gives others: none on
    // creation, the source's on a clone, and for a write the props of the node
    // in the revision `setNativeProps` read
    const Props::Shared &base;
    const ComponentDescriptor &componentDescriptor;
    const PropsParserContext &context;
    RawProps &rawProps;
  };

  // What a call carries from `willMakeProps` to `didMakeNode`
  using State = std::shared_ptr<void>;

  struct Plan {
    // The props to take instead of parsing `rawProps`, made by the request's
    // component descriptor, or null to parse
    Props::Shared props;
    // The props to parse `rawProps` over instead of the request's base, or
    // null for the base
    Props::Shared base;
    State state;
  };

  virtual ~UIManagerPropsHook() noexcept = default;

  // Before the props are made, on the thread that makes the node
  virtual Plan willMakeProps(const Request &request) noexcept = 0;

  /*
   * After: the node made with the props, and the state `willMakeProps`
   * returned. The node has the `ShadowNodeTraits::Trait::PropsHook` trait when
   * this returns true, so a later call can tell the hook's nodes from others
   * without a lookup.
   */
  virtual bool didMakeNode(const ShadowNode &node, const State &state) noexcept = 0;
};

} // namespace facebook::react

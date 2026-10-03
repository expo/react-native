/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <react/cxxstableapi/FrameworksGuard.h>

#include <limits>

#include <React/RendererCore.h>
#include <React/View.h>
#include <react/renderer/components/text/BaseTextShadowNode.h>
#include <react/renderer/components/text/TextProps.h>

namespace facebook::react {

extern const char TextComponentName[];

using TextEventEmitter = TouchEventEmitter;

class TextShadowNode : public ConcreteShadowNode<TextComponentName, ShadowNode, TextProps, TextEventEmitter>,
                       public BaseTextShadowNode {
 public:
  static constexpr ShadowNodeTraits BaseTraits()
  {
    auto traits = ConcreteShadowNode::BaseTraits();
    // Text and all inline text elements (the intrinsics <b>/<i>/<span>/<u>/… and the unknown
    // fallback are TextShadowNode subclasses) flow inline in a View's anonymous IFC.
    traits.set(ShadowNodeTraits::Trait::InlineText);
#ifdef ANDROID
    traits.set(ShadowNodeTraits::Trait::FormsView);
#endif
    return traits;
  }

  using BaseShadowNode = ConcreteShadowNode<TextComponentName, ShadowNode, TextProps, TextEventEmitter>;

  TextShadowNode(const ShadowNodeFragment &fragment, const ShadowNodeFamily::Shared &family, ShadowNodeTraits traits)
      : BaseShadowNode(fragment, family, traits), BaseTextShadowNode()
  {
    updateTextTraits();
#ifdef ANDROID
    orderIndex_ = std::numeric_limits<decltype(orderIndex_)>::max();
#endif
  }

  TextShadowNode(const ShadowNode &sourceShadowNode, const ShadowNodeFragment &fragment)
      : BaseShadowNode(sourceShadowNode, fragment), BaseTextShadowNode()
  {
    updateTextTraits();
  }

 private:
  void updateTextTraits()
  {
    const auto &props = getConcreteProps();
    if (props.isBlockInContainer) {
      traits_.set(ShadowNodeTraits::Trait::BlockifiedText);
    } else {
      traits_.unset(ShadowNodeTraits::Trait::BlockifiedText);
    }
    if (props.isBlockInContainer && props.isDisplayNone) {
      traits_.set(ShadowNodeTraits::Trait::Hidden);
    } else {
      traits_.unset(ShadowNodeTraits::Trait::Hidden);
    }
  }
};

} // namespace facebook::react

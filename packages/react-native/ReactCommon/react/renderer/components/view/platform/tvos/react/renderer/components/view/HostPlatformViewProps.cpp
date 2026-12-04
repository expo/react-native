/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "HostPlatformViewProps.h"

#include <react/renderer/core/propsConversions.h>

namespace facebook::react {

HostPlatformViewProps::HostPlatformViewProps(
    const PropsParserContext& context,
    const HostPlatformViewProps& sourceProps,
    const RawProps& rawProps,
    const std::function<bool(const std::string&)>& filterObjectKeys,
    bool parseInheritedTextProps)
    : BaseViewProps(
          context,
          sourceProps,
          rawProps,
          filterObjectKeys,
          parseInheritedTextProps),
      focusable(convertRawProp(
          context,
          rawProps,
          "focusable",
          sourceProps.focusable,
          false)) {}

void HostPlatformViewProps::setProp(
    const PropsParserContext& context,
    RawPropsPropNameHash hash,
    const char* propName,
    const RawValue& value) {
  setViewProp(context, hash, propName, value, /*parseInheritedTextProps*/ true);
}

void HostPlatformViewProps::setViewProp(
    const PropsParserContext& context,
    RawPropsPropNameHash hash,
    const char* propName,
    const RawValue& value,
    bool parseInheritedTextProps) {
  BaseViewProps::setViewProp(
      context, hash, propName, value, parseInheritedTextProps);

  static auto defaults = HostPlatformViewProps{};

  switch (hash) { RAW_SET_PROP_SWITCH_CASE_BASIC(focusable); }
}

} // namespace facebook::react

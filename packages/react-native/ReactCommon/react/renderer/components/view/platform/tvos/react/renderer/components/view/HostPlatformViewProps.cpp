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
          sourceProps.nativeFocusable_,
          false)),
      nativeFocusable_(focusable),
      tabIndexFocusable_(sourceProps.tabIndexFocusable_) {
  if (rawProps.hasUnparsedKeys()) {
    rawProps.forEachItem([&](std::string_view name, const RawValue& value) {
      if (name == "tabIndex") {
        if (value.hasValue()) {
          int tabIndex = 0;
          fromRawValue(context, value, tabIndex);
          tabIndexFocusable_ = (tabIndex == 0);
        } else {
          tabIndexFocusable_ = std::nullopt;
        }
      }
    });
  }
  if (tabIndexFocusable_.has_value()) {
    focusable = *tabIndexFocusable_;
  }
}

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

  switch (hash) {
    case CONSTEXPR_RAW_PROPS_KEY_HASH("focusable"): {
      fromRawValue(context, value, nativeFocusable_, defaults.focusable);
      focusable = tabIndexFocusable_.value_or(nativeFocusable_);
      return;
    }
    case CONSTEXPR_RAW_PROPS_KEY_HASH("tabIndex"): {
      if (value.hasValue()) {
        int tabIndex = 0;
        fromRawValue(context, value, tabIndex);
        tabIndexFocusable_ = (tabIndex == 0);
      } else {
        tabIndexFocusable_ = std::nullopt;
      }
      focusable = tabIndexFocusable_.value_or(nativeFocusable_);
      return;
    }
  }
}

} // namespace facebook::react

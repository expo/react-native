/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "TextProps.h"

#include <react/renderer/attributedstring/conversions.h>
#include <react/renderer/core/propsConversions.h>

namespace facebook::react {

TextProps::TextProps(
    const PropsParserContext& context,
    const TextProps& sourceProps,
    const RawProps& rawProps)
    : Props(context, sourceProps, rawProps),
      BaseTextProps::BaseTextProps(context, sourceProps, rawProps),
      maximumNumberOfLines(sourceProps.maximumNumberOfLines),
      ellipsizeMode(sourceProps.ellipsizeMode),
      isSelectable(sourceProps.isSelectable),
      onTextLayout(sourceProps.onTextLayout),
      isBlockInContainer(sourceProps.isBlockInContainer),
      isDisplayNone(sourceProps.isDisplayNone) {
  if (rawProps.hasUnparsedKeys()) {
    rawProps.forEachItem([&](std::string_view name, const RawValue& value) {
      if (name == "numberOfLines") {
        fromRawValue(context, value, maximumNumberOfLines, 0);
      } else if (name == "ellipsizeMode") {
        fromRawValue(context, value, ellipsizeMode, EllipsizeMode::Tail);
      } else if (name == "selectable") {
        fromRawValue(context, value, isSelectable, false);
      } else if (name == "onTextLayout") {
        fromRawValue(context, value, onTextLayout, false);
      } else if (name == "isBlockInContainer") {
        fromRawValue(context, value, isBlockInContainer, false);
      } else if (name == "display") {
        isDisplayNone = value.hasType<std::string>() &&
            static_cast<std::string>(value) == "none";
      }
    });
  }
}

void TextProps::setProp(
    const PropsParserContext& context,
    RawPropsPropNameHash hash,
    const char* propName,
    const RawValue& value) {
  BaseTextProps::setProp(context, hash, propName, value);
  Props::setProp(context, hash, propName, value);

  switch (hash) {
    case CONSTEXPR_RAW_PROPS_KEY_HASH("numberOfLines"):
      fromRawValue(context, value, maximumNumberOfLines, 0);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("ellipsizeMode"):
      fromRawValue(context, value, ellipsizeMode, EllipsizeMode::Tail);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("selectable"):
      fromRawValue(context, value, isSelectable, false);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("onTextLayout"):
      fromRawValue(context, value, onTextLayout, false);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("isBlockInContainer"):
      fromRawValue(context, value, isBlockInContainer, false);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("display"):
      isDisplayNone = value.hasType<std::string>() &&
          static_cast<std::string>(value) == "none";
      return;
  }
}

#pragma mark - DebugStringConvertible

#if RN_DEBUG_STRING_CONVERTIBLE
SharedDebugStringConvertibleList TextProps::getDebugProps() const {
  return BaseTextProps::getDebugProps();
}
#endif

#ifdef RN_SERIALIZABLE_STATE

void TextProps::initializeDynamicProps(
    const TextProps& sourceProps,
    const RawProps& rawProps) {
  Props::initializeDynamicProps(sourceProps, rawProps);
  // Virtual Text mounts as a handle. Its enclosing run owns selection.
  if (this->rawProps.isObject()) {
    this->rawProps.erase("selectable");
  }
}

ComponentName TextProps::getDiffPropsImplementationTarget() const {
  return "Text";
}

folly::dynamic TextProps::getDiffProps(const Props* prevProps) const {
  folly::dynamic result = folly::dynamic::object();

  static const auto defaultProps = TextProps();

  const TextProps* oldProps = prevProps == nullptr
      ? &defaultProps
      : static_cast<const TextProps*>(prevProps);

  BaseTextProps::appendTextAttributesProps(result, oldProps);

  return result;
}

#endif
} // namespace facebook::react

/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <react/cxxstableapi/UmbrellaGuard.h>

#include <react/renderer/components/view/BaseViewProps.h>
#include <react/renderer/core/PropsParserContext.h>

#include <optional>

namespace facebook::react {

class HostPlatformViewProps : public BaseViewProps {
 public:
  HostPlatformViewProps() = default;
  HostPlatformViewProps(
      const PropsParserContext &context,
      const HostPlatformViewProps &sourceProps,
      const RawProps &rawProps,
      const std::function<bool(const std::string &)> &filterObjectKeys = nullptr,
      bool parseInheritedTextProps = true);

  void
  setProp(const PropsParserContext &context, RawPropsPropNameHash hash, const char *propName, const RawValue &value);

 protected:
  void setViewProp(
      const PropsParserContext &context,
      RawPropsPropNameHash hash,
      const char *propName,
      const RawValue &value,
      bool parseInheritedTextProps);

 public:
  bool focusable{false};

 private:
  bool nativeFocusable_{false};
  std::optional<bool> tabIndexFocusable_{};
};

} // namespace facebook::react

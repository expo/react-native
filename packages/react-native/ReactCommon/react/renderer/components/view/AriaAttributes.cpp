/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "AriaAttributes.h"

namespace facebook::react {

void applyAriaAttributes(
    const PropsParserContext& /*context*/,
    const RawProps& /*rawProps*/,
    AccessibilityProps& props) {
  // On iOS, `aria-hidden` must also clear user-agent `accessible = true`
  // defaults on elements so the element itself is hidden alongside its subtree.
  if (props.isAriaHidden()) {
    props.accessible = false;
  }
}

} // namespace facebook::react

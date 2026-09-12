/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <react/renderer/components/view/AccessibilityProps.h>
#include <react/renderer/core/PropsParserContext.h>
#include <react/renderer/core/RawProps.h>

namespace facebook::react {

/**
 * Applies element-specific ARIA behavior on top of `AccessibilityProps`.
 * `AccessibilityProps` maps the ARIA attributes themselves; this clears
 * `accessible` when `aria-hidden` is true so elements with user-agent
 * `accessible = true` defaults do not stay accessibility elements on iOS.
 */
void applyAriaAttributes(const PropsParserContext &context, const RawProps &rawProps, AccessibilityProps &props);

} // namespace facebook::react

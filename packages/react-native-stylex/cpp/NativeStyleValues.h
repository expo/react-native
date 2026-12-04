/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <folly/dynamic.h>

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace facebook::react::nativestyle {

/*
 * What a style expression is resolved against: the custom properties in
 * scope, the color scheme, the viewport and the element's font size.
 */
struct ValueContext {
  // The value of a custom property in scope, or nullopt when nothing declares
  // it. Values come back already resolved.
  std::function<std::optional<std::string>(std::string_view name)> lookup;
  bool dark{false};
  float viewportWidth{0};
  float viewportHeight{0};
  float fontSize{14};
  std::function<float(bool blockAxis)> containerSize;
};

/*
 * Substitutes `var()` and `light-dark()` in `expression` (css-variables-1 §3,
 * css-color-5 §3.1). Returns nullopt when a `var()` names nothing and has no
 * fallback, which makes the declaration invalid at computed-value time.
 */
std::optional<std::string> substitute(
    std::string_view expression,
    const ValueContext& context);

/*
 * Substitutes `var()` only, for a custom property's value: `light-dark()`
 * resolves where the value is used, against that element's color scheme.
 */
std::optional<std::string> substituteVariables(
    std::string_view expression,
    const ValueContext& context);

/*
 * Converts a substituted value to what `property`'s React Native prop parser
 * reads: a color as a packed ARGB integer, a length as a number of points or a
 * percentage string, and other values as strings. Folds `color-mix()`,
 * `calc()`, `min()`, `max()`, `clamp()` and the `em`, `rem` and viewport
 * units. Returns null when the value does not convert.
 */
folly::dynamic convert(
    std::string_view property,
    std::string_view value,
    const ValueContext& context);

/*
 * Whether an expression needs `substitute` and `convert` before React Native
 * can read it.
 */
bool needsResolution(std::string_view expression);

} // namespace facebook::react::nativestyle

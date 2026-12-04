/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <folly/dynamic.h>

#include <span>

namespace facebook::react::nativestyle {

/*
 * Merges compiled StyleX namespaces as `stylex.props()` does under StyleX's
 * `property-specificity` resolution (Libraries/StyleX/compile.js
 * `mergeEntries`, which this mirrors): the last namespace wins a key, a
 * conditional value is replaced whole, and a prop's value comes from the
 * highest-priority rule that holds.
 *
 * A namespace is `[keys, entries]` as the compiler emits it. The result is an
 * object with `style` (the props that hold unconditionally), `nativeStyle`
 * (the payload `NativeStyle::parse` reads), and the element keys
 * `placeholderTextColor`, `selectionColor`, `$$before`, `$$after` and
 * `$$content`. Variant patches are finished for the prop parsers.
 */
folly::dynamic mergeNamespaces(std::span<const folly::dynamic *const> namespaces);

/*
 * Props as Fabric's prop parsers read them whatever the CSS parsing flags say:
 * colors as packed ARGB integers, and the colors of keyframe stops likewise.
 * Values that need resolution against the view (`var()`, `em`, ...) stay
 * text for the native style primitives.
 */
folly::dynamic finishProps(const folly::dynamic &props);

} // namespace facebook::react::nativestyle

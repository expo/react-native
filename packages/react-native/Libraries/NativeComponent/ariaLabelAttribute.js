/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @flow strict-local
 * @format
 */

// The payload sends null when an attribute is removed. An authored null
// instead clears the label even when accessibilityLabel supplies a fallback.
export default {
  clearOnUndefined: true,
  process: (value: unknown): unknown => (value === null ? '' : value),
} as const;

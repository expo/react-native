/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @noflow
 * @format
 */

'use strict';

/**
 * The environment a scenario of the corpus sets, with the defaults both
 * runners apply: web/oracle.mjs through Playwright, and
 * StyleXConformance-itest.js through StyleX's environment and the Fantom root.
 * Both also emulate a desktop pointer (`hover: hover`, `pointer: fine`) at a
 * device pixel ratio of 1.
 */
const DEFAULT_VIEWPORT = {width: 400, height: 800};

function environmentOf(scenario) {
  return {
    viewport: scenario.viewport ?? DEFAULT_VIEWPORT,
    colorScheme: scenario.colorScheme ?? 'light',
    reducedMotion: scenario.reducedMotion === true,
    contrast: scenario.contrast ?? 'no-preference',
    direction: scenario.direction ?? 'ltr',
  };
}

module.exports = {DEFAULT_VIEWPORT, environmentOf};

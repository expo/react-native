/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @noflow
 * @format
 */

import * as stylex from '@stylexjs/stylex';

export const colors = stylex.defineVars({
  accent: 'rgb(0, 100, 224)',
  surface: 'rgb(255, 255, 255)',
  scheme: 'light-dark(rgb(250, 250, 250), rgb(20, 20, 20))',
  mixed: 'color-mix(in srgb, rgb(0, 100, 224) 50%, rgb(255, 255, 255))',
});

export const spacing = stylex.defineVars({
  '--gap': '8px',
  '--wide': '120px',
  '--alias': 'var(--gap)',
});

export const sizes = stylex.defineVars({
  box: stylex.types.length('30px'),
  responsive: {
    default: '40px',
    '@media (min-width: 600px)': '60px',
  },
});

export const consts = stylex.defineConsts({
  wideScreen: '@media (min-width: 600px)',
  danger: 'rgb(200, 0, 0)',
  boxWidth: '30px',
  growAuto: '1 0 auto',
  borderMedium: 'medium',
});

export const cardMarker = stylex.defineMarker();
export const rowMarker = stylex.defineMarker();

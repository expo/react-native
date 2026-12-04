/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @flow
 * @format
 */

'use strict';

/**
 * `@stylexjs/stylex` for React Native. Metro resolves the package name here.
 */

import * as StyleX from './StyleX';

export type {
  CompiledNamespace,
  ElementPropsResult,
  PropsResult,
  StaticStyles,
  StyleXStyles,
} from './StyleX';
export {
  __defineConstsAt,
  __defineVars,
  __defineVarsAt,
  __dynamic,
  __dynamicStyle,
  __marker,
  __module,
  __namespace,
  __nativeBinding,
  __ns,
  __props,
  __rawRootToken,
  __styleProperties,
  __static,
  attrs,
  create,
  createTheme,
  defaultMarker,
  defineConsts,
  defineMarker,
  defineVars,
  env,
  firstThatWorks,
  keyframes,
  legacyMerge,
  positionTry,
  props,
  types,
  unstable_conditional,
  unstable_createThemeNested,
  unstable_defineConstsNested,
  unstable_defineVarsNested,
  unstable_setEnvironment,
  unstable_staticStyle,
  viewTransitionClass,
  when,
} from './StyleX';
export {createJSXRuntime} from './createJSXRuntime';
export type {JSXRuntime} from './createJSXRuntime';
export default StyleX;

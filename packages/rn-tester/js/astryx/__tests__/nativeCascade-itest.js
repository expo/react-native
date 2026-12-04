/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @flow
 * @format
 */

import '@react-native/fantom/src/setUpDefaultReactNativeEnvironment';
import '@react-native/expo-intrinsics-poc';
import '../document-shim';

import {jsx} from '../jsx-runtime';
import * as Fantom from '@react-native/fantom';
// $FlowFixMe[cannot-resolve-module] Metro resolves the linked package
import * as stylex from '@stylexjs/stylex';
import * as React from 'react';

const styles = stylex.create({
  padding: {paddingLeft: 24, paddingRight: 18},
});

it('lets a literal or token-based inline shorthand override native StyleX edges', () => {
  const root = Fantom.createRoot();
  const child = React.createRef<{getBoundingClientRect: () => {x: number}}>();
  const render = (padding: number | string | void): void => {
    Fantom.runTask(() => {
      root.render(
        jsx('div', {
          ...stylex.props(styles.padding),
          style: {padding, '--pad': '0px'},
          children: jsx('div', {ref: child, style: {height: 20}}),
        }) as $FlowFixMe,
      );
    });
  };
  render(undefined);
  expect(child.current?.getBoundingClientRect().x).toBe(24);
  render(0);
  expect(child.current?.getBoundingClientRect().x).toBe(0);
  render('var(--pad)');
  expect(child.current?.getBoundingClientRect().x).toBe(0);
});

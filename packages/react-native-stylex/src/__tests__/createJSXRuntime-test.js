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

const {createJSXRuntime} = require('../createJSXRuntime');
const {StyleSheet} = require('react-native');

describe('createJSXRuntime', () => {
  test('initial values and defaults sit beneath the element style', () => {
    const {jsx} = createJSXRuntime({
      defaults: {
        '*': {style: {boxSizing: 'border-box'}},
        p: {style: {marginTop: 0}},
      },
    });
    const style = {width: 10};
    const first = jsx('p', {style});
    expect(StyleSheet.flatten(first.props.style)).toEqual({
      boxSizing: 'border-box',
      position: 'static',
      marginTop: 0,
      width: 10,
    });
    // The same style object gets the same combined style
    expect(jsx('p', {style}).props.style).toBe(first.props.style);
    expect(StyleSheet.flatten(jsx('div', {}).props.style)).toEqual({
      boxSizing: 'border-box',
      position: 'static',
    });
  });

  test('a styled border side with no width is medium', () => {
    const {jsx} = createJSXRuntime();
    const element = jsx('div', {
      style: {borderStyle: 'solid', borderTopWidth: 0},
    });
    expect(StyleSheet.flatten(element.props.style)).toEqual(
      expect.objectContaining({
        borderTopWidth: 0,
        borderBottomWidth: 3,
        borderInlineStartWidth: 3,
        borderInlineEndWidth: 3,
      }),
    );
  });

  test('pseudo-elements and accessibility state', () => {
    const {jsx, jsxs} = createJSXRuntime();
    const element = jsxs('div', {
      'aria-disabled': 'true',
      $$before: {$$content: '*', style: {width: 4}},
      $$after: {$$content: '', style: {width: 5}},
      children: ['a', 'b'],
    });
    expect(element.props.accessibilityState).toEqual({disabled: true});
    const checkbox = jsx('div', {role: 'checkbox', 'aria-checked': 'mixed'});
    expect(checkbox.props.accessibilityState).toEqual({checked: 'mixed'});
    expect(element.props.children).toHaveLength(4);
    // Generated boxes are marked, so selectors do not count them
    expect(element.props.children[0].props).toEqual(
      expect.objectContaining({
        style: {width: 4},
        nativeStyle: {g: true},
        children: '*',
      }),
    );
    expect(element.props.children[3].props.children).toBe(null);
    expect(jsx(function Component() {}, {a: 1}).props).toEqual({a: 1});
  });
});

/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @fantom_flags enableStringChildren:true enableYogaDisplayBlock:true enableNativeCSSParsing:true
 * @flow
 * @format
 */

/**
 * The StyleX JSX runtime on the intrinsic elements, which choose a host
 * component by display.
 */

import '@react-native/fantom/src/setUpDefaultReactNativeEnvironment';
import '@react-native/expo-intrinsics-poc';

import * as stylex from '../../src';
import * as Fantom from '@react-native/fantom';
import * as React from 'react';

const defaults = stylex.create({span: {display: 'inline'}});
const runtime = stylex.createJSXRuntime({
  defaults: {span: stylex.props(defaults.span)},
});

test("an inline display picks the host over the base's", () => {
  const root = Fantom.createRoot();
  Fantom.runTask(() =>
    root.render(
      runtime.jsxs('div', {
        children: [
          runtime.jsx(
            'span',
            {style: {display: 'block', width: 40}, children: 'Block'},
            'block',
          ),
          runtime.jsx('span', {children: 'Inline'}, 'inline'),
        ],
      }),
    ),
  );
  const output = JSON.stringify(
    root.getRenderedOutput({props: ['width']}).toJSON(),
  );
  // The span the inline style makes a block is a box; the other stays text
  expect(output).toContain('"type":"element-box","props":{"width":"40"}');
  expect(output.includes('"Inline"')).toBe(true);
  root.destroy();
});

test('a dynamic style compiled in JavaScript keeps the pseudo-element boxes of the styles it joins', () => {
  const boxed = stylex.create({
    host: {
      display: 'flex',
      flexDirection: 'row',
      '::before': {content: '""', display: 'block', width: 15, height: 5},
    },
  });
  const fallback = stylex.create({
    // Statements: the compiler makes no template of it
    sized: (value: number) => {
      const size = value + 1;
      return {width: size};
    },
  });
  const root = Fantom.createRoot();
  const child = React.createRef<React.ElementRef<'div'>>();
  Fantom.runTask(() =>
    root.render(
      runtime.jsx('div', {
        ...stylex.props(boxed.host, fallback.sized(39)),
        children: runtime.jsx('div', {
          ref: child,
          style: {width: 5, height: 5},
        }),
      }),
    ),
  );
  // The child follows the 15-wide box
  // $FlowFixMe[prop-missing] a host element
  expect(child.current?.getBoundingClientRect().x).toBe(15);
  root.destroy();
});

test("a span's base display picks its host whatever its style's form", () => {
  const blocks = stylex.create({span: {display: 'block'}, sized: {width: 30}});
  const dynamic = stylex.create({
    template: (size: number) => ({width: size}),
    // Statements: the compiler makes no template of it, and it travels whole
    whole: (value: number) => {
      const size = value + 1;
      return {width: size};
    },
  });
  const blockRuntime = stylex.createJSXRuntime({
    defaults: {span: stylex.props(blocks.span)},
  });
  const root = Fantom.createRoot();
  Fantom.runTask(() =>
    root.render(
      blockRuntime.jsxs('div', {
        children: [
          blockRuntime.jsx(
            'span',
            {...stylex.props(blocks.sized), children: 'A'},
            'handle',
          ),
          blockRuntime.jsx(
            'span',
            {...stylex.props(dynamic.template(31)), children: 'B'},
            'values',
          ),
          blockRuntime.jsx(
            'span',
            {...stylex.props(dynamic.whole(31)), children: 'C'},
            'whole',
          ),
        ],
      }),
    ),
  );
  const output = JSON.stringify(
    root.getRenderedOutput({props: ['width']}).toJSON(),
  );
  expect(output).toContain('"type":"element-box","props":{"width":"30"}');
  expect(
    output.split('"type":"element-box","props":{"width":"32"}').length - 1,
  ).toBe(1);
  expect(
    output.split('"type":"element-box","props":{"width":"31"}').length - 1,
  ).toBe(1);
  root.destroy();
});

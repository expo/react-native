/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @flow
 * @format
 * @fantom_flags enableCppPropsIteratorSetter:true
 */

/**
 * The props precedence tests of StyleXNative-itest.js with the prop setter
 * that iterates React's props, which reads them through
 * `RawProps::forEachItem` instead of the parser.
 */

import '@react-native/fantom/src/setUpDefaultReactNativeEnvironment';

import * as stylex from '../../src';
import * as Fantom from '@react-native/fantom';
import * as React from 'react';
import {View} from 'react-native';

type ViewRef = React.ElementRef<typeof View>;

function width(ref: {readonly current: ?ViewRef, ...}): ?number {
  return ref.current?.getBoundingClientRect().width;
}

function renderedProp(root: Fantom.Root, prop: string): Array<unknown> {
  const values: Array<unknown> = [];
  const visit = (node: unknown) => {
    if (node == null || typeof node !== 'object') {
      return;
    }
    if (Array.isArray(node)) {
      node.forEach(visit);
      return;
    }
    // $FlowFixMe[incompatible-type] a node of the rendered output
    const props: ?{[key: string]: unknown} = node.props;
    if (props != null && props[prop] !== undefined) {
      values.push(props[prop]);
    }
    // $FlowFixMe[prop-missing]
    visit(node.children);
  };
  visit(root.getRenderedOutput({props: [prop]}).toJSON());
  return values;
}

describe('static styles, with the iterator prop setter', () => {
  const styles = stylex.create({
    wide: {width: 20, height: 5},
    tall: {height: 7},
  });

  test("a style's props win over React's, whose values return when the style goes", () => {
    const root = Fantom.createRoot();
    const ref = React.createRef<ViewRef>();
    function Box({style, styled}: {style: {width: number}, styled: 'wide' | 'tall'}): React.Node {
      return <View ref={ref} style={style} {...stylex.props(styles[styled])} />;
    }
    const height = () => ref.current?.getBoundingClientRect().height;
    Fantom.runTask(() => root.render(<Box style={{width: 10}} styled="wide" />));
    expect([width(ref), height()]).toEqual([20, 5]);
    // The style no longer sets the width: React's returns
    Fantom.runTask(() => root.render(<Box style={{width: 10}} styled="tall" />));
    expect([width(ref), height()]).toEqual([10, 7]);
    // React's change of a prop the style leaves to it
    Fantom.runTask(() => root.render(<Box style={{width: 12}} styled="tall" />));
    expect(width(ref)).toBe(12);
    // React's change of a prop the style sets: the style's value stands, and
    // React's new one returns when the style goes
    Fantom.runTask(() => root.render(<Box style={{width: 12}} styled="wide" />));
    Fantom.runTask(() => root.render(<Box style={{width: 14}} styled="wide" />));
    expect(width(ref)).toBe(20);
    Fantom.runTask(() => root.render(<Box style={{width: 14}} styled="tall" />));
    expect(width(ref)).toBe(14);
    root.destroy();
  });

});

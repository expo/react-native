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

import * as stylex from '../../src';
import * as Fantom from '@react-native/fantom';
import * as React from 'react';
import {View} from 'react-native';

const mouse = {pointerId: 1, pointerType: 'mouse'};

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

describe('container-relative lengths', () => {
  const styles = stylex.create({
    queryContainer: {containerType: 'inline-size', paddingInline: 10},
    relative: {width: 'calc(50cqi - 5px)', height: 10},
    mixed: {
      '--gutter': '1rem',
      width: 'calc(100% - var(--gutter))',
      height: 10,
    },
    literal: {width: 'calc(50% + 7px)', height: 10},
  });

  test('resolves container units against the ancestor content box after resizing', () => {
    const root = Fantom.createRoot({viewportWidth: 400, viewportHeight: 200});
    const ref = React.createRef<ViewRef>();
    function Fixture({size}: {size: number}): React.Node {
      return (
        <View style={{width: size}} {...stylex.props(styles.queryContainer)}>
          <View ref={ref} {...stylex.props(styles.relative)} />
        </View>
      );
    }
    Fantom.runTask(() => root.render(<Fixture size={200} />));
    expect(width(ref)).toBe(85);
    Fantom.runTask(() => root.render(<Fixture size={300} />));
    expect(width(ref)).toBe(135);
    root.destroy();
  });

  test('passes mixed percentage lengths to Yoga after resolving custom properties', () => {
    const root = Fantom.createRoot();
    const token = React.createRef<ViewRef>();
    const literal = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(
        <View style={{width: 200}}>
          <View ref={token} {...stylex.props(styles.mixed)} />
          <View ref={literal} {...stylex.props(styles.literal)} />
        </View>,
      ),
    );
    expect(width(token)).toBe(184);
    expect(width(literal)).toBe(107);
    root.destroy();
  });
});

describe('static styles', () => {
  const styles = stylex.create({
    wide: {width: 20, height: 5},
    tall: {height: 7},
  });

  test("a style's props win over React's, whose values return when the style goes", () => {
    const root = Fantom.createRoot();
    const ref = React.createRef<ViewRef>();
    function Box({
      style,
      styled,
    }: {
      style: {width: number},
      styled: 'wide' | 'tall',
    }): React.Node {
      return <View ref={ref} style={style} {...stylex.props(styles[styled])} />;
    }
    const height = () => ref.current?.getBoundingClientRect().height;
    Fantom.runTask(() =>
      root.render(<Box style={{width: 10}} styled="wide" />),
    );
    expect([width(ref), height()]).toEqual([20, 5]);
    // The style no longer sets the width: React's returns
    Fantom.runTask(() =>
      root.render(<Box style={{width: 10}} styled="tall" />),
    );
    expect([width(ref), height()]).toEqual([10, 7]);
    // React's change of a prop the style leaves to it
    Fantom.runTask(() =>
      root.render(<Box style={{width: 12}} styled="tall" />),
    );
    expect(width(ref)).toBe(12);
    // React's change of a prop the style sets: the style's value stands, and
    // React's new one returns when the style goes
    Fantom.runTask(() =>
      root.render(<Box style={{width: 12}} styled="wide" />),
    );
    Fantom.runTask(() =>
      root.render(<Box style={{width: 14}} styled="wide" />),
    );
    expect(width(ref)).toBe(20);
    Fantom.runTask(() =>
      root.render(<Box style={{width: 14}} styled="tall" />),
    );
    expect(width(ref)).toBe(14);
    root.destroy();
  });

  test('JavaScript reads the props a style sets, as the components that read them take them', () => {
    const textual = stylex.create({
      text: {
        userSelect: 'none',
        verticalAlign: 'middle',
        color: 'rgb(255, 0, 0)',
      },
      image: {objectFit: 'fill', width: 10},
    });
    expect(stylex.unstable_staticStyle(stylex.props(styles.wide))).toEqual({
      width: 20,
      height: 5,
    });
    // What `Text` and `Image` make of these values in JavaScript
    expect(stylex.unstable_staticStyle(stylex.props(textual.text))).toEqual({
      selectable: false,
      textAlignVertical: 'center',
      // A packed ARGB color, as a signed 32-bit integer
      // eslint-disable-next-line no-bitwise
      color: 0xffff0000 | 0,
    });
    expect(stylex.unstable_staticStyle(stylex.props(textual.image))).toEqual({
      objectFit: 'fill',
      resizeMode: 'stretch',
      width: 10,
    });
  });

  test('a later spread whose branch is empty leaves the earlier handle', () => {
    const root = Fantom.createRoot();
    const ref = React.createRef<ViewRef>();
    function Box({on}: {on: boolean}): React.Node {
      return (
        <View
          ref={ref}
          {...stylex.props(styles.wide)}
          {...stylex.props(on && styles.tall)}
        />
      );
    }
    Fantom.runTask(() => root.render(<Box on={false} />));
    expect(width(ref)).toBe(20);
    root.destroy();
  });

  test("a prediction's cleanup leaves the props a new style sets", () => {
    const vars = stylex.defineVars({'--predicted': '30px'});
    const referencing = stylex.create({
      reference: {width: vars['--predicted'], height: 5},
      fixed: {width: 50, height: 5},
    });
    const root = Fantom.createRoot();
    const ref = React.createRef<ViewRef>();
    function Box({
      label,
      styled,
    }: {
      label: string,
      styled: 'reference' | 'fixed',
    }): React.Node {
      return (
        <View
          ref={ref}
          style={{width: 10}}
          testID={label}
          {...stylex.props(referencing[styled])}
        />
      );
    }
    Fantom.runTask(() => root.render(<Box label="a" styled="reference" />));
    expect(width(ref)).toBe(30);
    // A clone that leaves the style alone carries the predicted width
    Fantom.runTask(() => root.render(<Box label="b" styled="reference" />));
    expect(width(ref)).toBe(30);
    Fantom.runTask(() => root.render(<Box label="b" styled="fixed" />));
    expect(width(ref)).toBe(50);
    root.destroy();
  });

  test('styles compiled in JavaScript do not accumulate in the registry', () => {
    const fallback = stylex.create({
      // Statements: the compiler makes no template of it
      sized: (value: number) => {
        const size = value + 1;
        return {width: size, height: 5};
      },
    });
    const binding = stylex.__nativeBinding();
    if (binding == null) {
      throw new Error('The native module is not installed');
    }
    const stats = () => binding.styleRegistryStats();
    const root = Fantom.createRoot();
    const ref = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(<View ref={ref} {...stylex.props(fallback.sized(0))} />),
    );
    const before = stats();
    for (let value = 1; value <= 600; value++) {
      Fantom.runTask(() =>
        root.render(
          <View ref={ref} {...stylex.props(fallback.sized(value))} />,
        ),
      );
    }
    expect(width(ref)).toBe(601);
    const after = stats();
    expect(after.namespaces).toBe(before.namespaces);
    expect(after.styles).toBe(before.styles);
    expect(after.transient <= 256).toBe(true);
    // Once the view goes, what the registry evicted is gone too: no more
    // compiled styles live than its bounded cache holds
    root.destroy();
    expect(stats().live - before.live <= 256).toBe(true);
  });

  test('a handle change after an imperative write returns the props only the old style set', () => {
    const root = Fantom.createRoot();
    const ref = React.createRef<ViewRef>();
    function Box({styled}: {styled: 'wide' | 'tall'}): React.Node {
      return (
        <View style={{width: 100}}>
          <View ref={ref} {...stylex.props(styles[styled])} />
        </View>
      );
    }
    Fantom.runTask(() => root.render(<Box styled="wide" />));
    expect(width(ref)).toBe(20);
    Fantom.runTask(() => ref.current?.setNativeProps({style: {opacity: 0.8}}));
    Fantom.runTask(() => root.render(<Box styled="tall" />));
    // The width only the wide style set goes: the view stretches
    expect(width(ref)).toBe(100);
    expect(renderedProp(root, 'opacity')).toEqual(['0.8']);
    root.destroy();
  });

  test('a view styled by its handle alone moves between handles', () => {
    const root = Fantom.createRoot();
    const ref = React.createRef<ViewRef>();
    function Box({styled}: {styled: 'wide' | 'tall'}): React.Node {
      return <View ref={ref} {...stylex.props(styles[styled])} />;
    }
    const height = () => ref.current?.getBoundingClientRect().height;
    Fantom.runTask(() => root.render(<Box styled="wide" />));
    expect([width(ref), height()]).toEqual([20, 5]);
    // The width only the previous style set returns to its default
    Fantom.runTask(() => root.render(<Box styled="tall" />));
    expect(height()).toBe(7);
    expect(renderedProp(root, 'width')).toEqual([]);
    Fantom.runTask(() => root.render(<Box styled="wide" />));
    expect([width(ref), height()]).toEqual([20, 5]);
    root.destroy();
  });
});

describe('JSX runtime', () => {
  const defaults = stylex.create({div: {height: 7}});
  const dynamic = stylex.create({sized: (size: number) => ({width: size})});
  const runtime = stylex.createJSXRuntime({
    defaults: {div: stylex.props(defaults.div)},
    elements: {div: {component: View, keepChildren: true}},
  });

  test("an element's inline style wins over its base, and a dynamic style keeps the base", () => {
    const root = Fantom.createRoot();
    const inline = React.createRef<ViewRef>();
    const sized = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(
        runtime.jsxs('div', {
          children: [
            runtime.jsx(
              'div',
              {ref: inline, style: {width: 12, height: 3}},
              'inline',
            ),
            runtime.jsx(
              'div',
              {ref: sized, ...stylex.props(dynamic.sized(30))},
              'sized',
            ),
          ],
        }),
      ),
    );
    expect([
      width(inline),
      inline.current?.getBoundingClientRect().height,
    ]).toEqual([12, 3]);
    expect([
      width(sized),
      sized.current?.getBoundingClientRect().height,
    ]).toEqual([30, 7]);
    root.destroy();
  });
});

describe('dynamic styles', () => {
  const styles = stylex.create({
    sized: (size: number) => ({width: size, height: 5}),
  });

  test('views with one dynamic style keep their own values', () => {
    const root = Fantom.createRoot();
    const first = React.createRef<ViewRef>();
    const second = React.createRef<ViewRef>();
    function Tree({label, size}: {label: string, size: number}): React.Node {
      return (
        <View>
          <View ref={first} {...stylex.props(styles.sized(10))} />
          <View
            ref={second}
            nativeID={label}
            {...stylex.props(styles.sized(size))}
          />
        </View>
      );
    }
    Fantom.runTask(() => root.render(<Tree label="a" size={20} />));
    expect([width(first), width(second)]).toEqual([10, 20]);
    // A clone that leaves the style alone keeps the view's own value
    Fantom.runTask(() => root.render(<Tree label="b" size={20} />));
    expect([width(first), width(second)]).toEqual([10, 20]);
    Fantom.runTask(() => root.render(<Tree label="b" size={30} />));
    expect([width(first), width(second)]).toEqual([10, 30]);
    root.destroy();
  });
});

describe('interaction variants', () => {
  const styles = stylex.create({
    box: {
      width: {default: 10, ':hover': 20, ':active': 30},
      height: 10,
    },
  });

  test('hover and press restyle natively, without a render', () => {
    const root = Fantom.createRoot();
    const ref = React.createRef<ViewRef>();
    let renders = 0;
    function Box(): React.Node {
      renders++;
      return <View ref={ref} {...stylex.props(styles.box)} />;
    }
    Fantom.runTask(() => root.render(<Box />));
    expect(width(ref)).toBe(10);
    Fantom.dispatchNativeEvent(ref, 'pointerEnter', mouse);
    expect(width(ref)).toBe(20);
    Fantom.dispatchNativeEvent(ref, 'pointerDown', mouse);
    expect(width(ref)).toBe(30);
    Fantom.dispatchNativeEvent(ref, 'pointerUp', mouse);
    expect(width(ref)).toBe(20);
    Fantom.dispatchNativeEvent(ref, 'pointerLeave', mouse);
    expect(width(ref)).toBe(10);
    expect(renders).toBe(1);
    root.destroy();
  });

  // An empty tree, which a stopping surface also commits, forgets the
  // surface's views; what it renders next restyles from a fresh record
  test('a surface that renders nothing restyles what it renders next', () => {
    const root = Fantom.createRoot();
    const ref = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(<View ref={ref} {...stylex.props(styles.box)} />),
    );
    Fantom.dispatchNativeEvent(ref, 'pointerEnter', mouse);
    expect(width(ref)).toBe(20);
    Fantom.runTask(() => root.render(<></>));
    Fantom.runTask(() =>
      root.render(<View ref={ref} {...stylex.props(styles.box)} />),
    );
    expect(width(ref)).toBe(10);
    Fantom.dispatchNativeEvent(ref, 'pointerEnter', mouse);
    expect(width(ref)).toBe(20);
    root.destroy();
  });

  test('imperative props keep the variants', () => {
    const root = Fantom.createRoot();
    const ref = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(<View ref={ref} {...stylex.props(styles.box)} />),
    );
    Fantom.dispatchNativeEvent(ref, 'pointerEnter', mouse);
    expect(width(ref)).toBe(20);
    Fantom.runTask(() => ref.current?.setNativeProps({style: {opacity: 0.8}}));
    expect(width(ref)).toBe(20);
    Fantom.dispatchNativeEvent(ref, 'pointerLeave', mouse);
    expect(width(ref)).toBe(10);
    expect(renderedProp(root, 'opacity')).toEqual(['0.8']);
    root.destroy();
  });

  test('a hover style attached while the pointer is over the view', () => {
    const root = Fantom.createRoot();
    const ref = React.createRef<ViewRef>();
    function Tree({styled}: {styled: boolean}): React.Node {
      return styled ? (
        <View ref={ref} {...stylex.props(styles.box)} />
      ) : (
        <View ref={ref} style={{width: 10, height: 10}} />
      );
    }
    Fantom.runTask(() => root.render(<Tree styled={false} />));
    Fantom.dispatchNativeEvent(ref, 'pointerEnter', mouse);
    Fantom.runTask(() => root.render(<Tree styled={true} />));
    expect(width(ref)).toBe(20);
    Fantom.dispatchNativeEvent(ref, 'pointerLeave', mouse);
    expect(width(ref)).toBe(10);
    root.destroy();
  });

  test('a React render keeps the active variant', () => {
    const root = Fantom.createRoot();
    const ref = React.createRef<ViewRef>();
    const sibling = React.createRef<ViewRef>();
    function Tree({siblingWidth}: {siblingWidth: number}): React.Node {
      return (
        <View>
          <View ref={ref} {...stylex.props(styles.box)} />
          <View ref={sibling} style={{width: siblingWidth, height: 1}} />
        </View>
      );
    }
    Fantom.runTask(() => root.render(<Tree siblingWidth={1} />));
    Fantom.dispatchNativeEvent(ref, 'pointerEnter', mouse);
    expect(width(ref)).toBe(20);
    Fantom.runTask(() => root.render(<Tree siblingWidth={2} />));
    expect(width(ref)).toBe(20);
    expect(width(sibling)).toBe(2);
    Fantom.dispatchNativeEvent(ref, 'pointerLeave', mouse);
    expect(width(ref)).toBe(10);
    root.destroy();
  });
});

describe('custom properties', () => {
  const vars = stylex.defineVars({
    '--size': '12px',
    '--color': 'rgb(1, 2, 3)',
  });
  const big = stylex.createTheme(vars, {'--size': '40px'});
  const styles = stylex.create({
    reader: {
      width: vars['--size'],
      height: 4,
      backgroundColor: vars['--color'],
    },
    local: {'--size': '7px'},
    other: {'--other': '1px'},
    declaresMissing: {'--missing': '40px'},
    cyclic: {'--a': 'var(--a, 10px)'},
    cycleReader: {width: 'var(--a, 20px)', height: 1},
    fallback: {width: 'var(--missing, 9px)', height: 1},
    calc: {width: `calc(${vars['--size']} * 2)`, height: 1},
  });

  test('a reader takes the root default, then the nearest provider', () => {
    const root = Fantom.createRoot();
    const plain = React.createRef<ViewRef>();
    const themed = React.createRef<ViewRef>();
    const local = React.createRef<ViewRef>();
    const fallback = React.createRef<ViewRef>();
    const doubled = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(
        <View>
          <View ref={plain} {...stylex.props(styles.reader)} />
          <View {...stylex.props(big)}>
            <View ref={themed} {...stylex.props(styles.reader)} />
            <View {...stylex.props(styles.local)}>
              <View ref={local} {...stylex.props(styles.reader)} />
            </View>
          </View>
          <View ref={fallback} {...stylex.props(styles.fallback)} />
          <View ref={doubled} {...stylex.props(styles.calc)} />
        </View>,
      ),
    );
    expect(width(plain)).toBe(12);
    expect(width(themed)).toBe(40);
    expect(width(local)).toBe(7);
    expect(width(fallback)).toBe(9);
    expect(width(doubled)).toBe(24);
    root.destroy();
  });

  test('a theme switch re-resolves readers without rendering them', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    let readerRenders = 0;
    function Reader(): React.Node {
      readerRenders++;
      return <View ref={reader} {...stylex.props(styles.reader)} />;
    }
    const readerElement = <Reader />;
    function Themed({on}: {on: boolean}): React.Node {
      return <View {...stylex.props(on && big)}>{readerElement}</View>;
    }
    Fantom.runTask(() => root.render(<Themed on={false} />));
    expect(width(reader)).toBe(12);
    Fantom.runTask(() => root.render(<Themed on={true} />));
    expect(width(reader)).toBe(40);
    Fantom.runTask(() => root.render(<Themed on={false} />));
    expect(width(reader)).toBe(12);
    expect(readerRenders).toBe(1);
    root.destroy();
  });

  test('a reader rendered with its provider takes the new value', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    function Themed({on, step}: {on: boolean, step: number}): React.Node {
      return (
        <View {...stylex.props(on && big)}>
          <View
            ref={reader}
            {...stylex.props(styles.reader)}
            style={[
              stylex.props(styles.reader).style,
              {opacity: step % 2 ? 0.5 : 1},
            ]}
          />
        </View>
      );
    }
    Fantom.runTask(() => root.render(<Themed on={false} step={0} />));
    expect(width(reader)).toBe(12);
    Fantom.runTask(() => root.render(<Themed on={false} step={1} />));
    expect(width(reader)).toBe(12);
    // React carries the last resolved width with the reader's update; the
    // commit finds the provider changed and corrects it
    Fantom.runTask(() => root.render(<Themed on={true} step={2} />));
    expect(width(reader)).toBe(40);
    Fantom.runTask(() => root.render(<Themed on={false} step={3} />));
    expect(width(reader)).toBe(12);
    root.destroy();
  });

  test('a provider between a changed one and its reader passes the change on', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    // React renders neither the provider in between nor the reader again
    const inner = (
      <View {...stylex.props(styles.other)}>
        <View ref={reader} {...stylex.props(styles.reader)} />
      </View>
    );
    function Themed({on}: {on: boolean}): React.Node {
      return <View {...stylex.props(on && big)}>{inner}</View>;
    }
    Fantom.runTask(() => root.render(<Themed on={true} />));
    expect(width(reader)).toBe(40);
    Fantom.runTask(() => root.render(<Themed on={false} />));
    expect(width(reader)).toBe(12);
    Fantom.runTask(() => root.render(<Themed on={true} />));
    expect(width(reader)).toBe(40);
    root.destroy();
  });

  test('a fallback gives way to a declaration added above it', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    const child = <View ref={reader} {...stylex.props(styles.fallback)} />;
    function Tree({declare}: {declare: boolean}): React.Node {
      return (
        <View {...stylex.props(declare && styles.declaresMissing)}>
          {child}
        </View>
      );
    }
    Fantom.runTask(() => root.render(<Tree declare={false} />));
    expect(width(reader)).toBe(9);
    Fantom.runTask(() => root.render(<Tree declare={true} />));
    expect(width(reader)).toBe(40);
    Fantom.runTask(() => root.render(<Tree declare={false} />));
    expect(width(reader)).toBe(9);
    root.destroy();
  });

  test('a prop React also sets returns to its value when the reference goes', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    const {nativeStyle} = stylex.props(styles.reader);
    function Tree({step}: {step: number}): React.Node {
      // React's own width under the reference, which wins over it
      return (
        <View
          ref={reader}
          testID={`reader-${step}`}
          style={{width: 10, height: 4}}
          nativeStyle={step < 2 ? nativeStyle : undefined}
        />
      );
    }
    Fantom.runTask(() => root.render(<Tree step={0} />));
    expect(width(reader)).toBe(12);
    Fantom.runTask(() => root.render(<Tree step={1} />));
    expect(width(reader)).toBe(12);
    Fantom.runTask(() => root.render(<Tree step={2} />));
    expect(width(reader)).toBe(10);
    root.destroy();
  });

  test('a prop React set before the reference arrived returns to its value', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    const {nativeStyle} = stylex.props(styles.reader);
    function Tree({step}: {step: number}): React.Node {
      // Plain at first; the reference comes with the second render
      return (
        <View
          ref={reader}
          testID={`reader-${step}`}
          style={{width: 10, height: 4}}
          nativeStyle={step === 1 || step === 2 ? nativeStyle : undefined}
        />
      );
    }
    Fantom.runTask(() => root.render(<Tree step={0} />));
    expect(width(reader)).toBe(10);
    Fantom.runTask(() => root.render(<Tree step={1} />));
    expect(width(reader)).toBe(12);
    Fantom.runTask(() => root.render(<Tree step={2} />));
    expect(width(reader)).toBe(12);
    Fantom.runTask(() => root.render(<Tree step={3} />));
    expect(width(reader)).toBe(10);
    root.destroy();
  });

  test('a reference added to a payload present from creation', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    const marker = stylex.props(styles.local).nativeStyle;
    const referenced = stylex.props(styles.reader).nativeStyle;
    function Tree({step}: {step: number}): React.Node {
      return (
        <View
          ref={reader}
          testID={`reader-${step}`}
          style={{width: 10, height: 4}}
          nativeStyle={step === 1 || step === 2 ? referenced : marker}
        />
      );
    }
    Fantom.runTask(() => root.render(<Tree step={0} />));
    expect(width(reader)).toBe(10);
    Fantom.runTask(() => root.render(<Tree step={1} />));
    expect(width(reader)).toBe(12);
    Fantom.runTask(() => root.render(<Tree step={2} />));
    expect(width(reader)).toBe(12);
    Fantom.runTask(() => root.render(<Tree step={3} />));
    expect(width(reader)).toBe(10);
    root.destroy();
  });

  test("React's later value for a prop while no reference sets it", () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    const marker = stylex.props(styles.local).nativeStyle;
    const referenced = stylex.props(styles.reader).nativeStyle;
    const steps = [
      // [React's width, the payload]
      [10, referenced],
      [10, marker],
      [30, marker],
      [30, referenced],
      [30, referenced],
      [30, marker],
    ];
    function Tree({step}: {step: number}): React.Node {
      const [authored, nativeStyle] = steps[step];
      return (
        <View
          ref={reader}
          testID={`reader-${step}`}
          style={{width: authored, height: 4}}
          nativeStyle={nativeStyle}
        />
      );
    }
    const widths = steps.map((_, step) => {
      Fantom.runTask(() => root.render(<Tree step={step} />));
      return width(reader);
    });
    expect(widths).toEqual([12, 10, 30, 12, 12, 30]);
    root.destroy();
  });

  test('an imperative write to a referenced prop, then the reference', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    function Tree({step}: {step: number}): React.Node {
      return (
        <View
          ref={reader}
          testID={`reader-${step}`}
          {...stylex.props(styles.reader)}
        />
      );
    }
    Fantom.runTask(() => root.render(<Tree step={0} />));
    // A React update predicts the width, then a write sets another
    Fantom.runTask(() => root.render(<Tree step={1} />));
    Fantom.runTask(() => reader.current?.setNativeProps({style: {width: 35}}));
    // The reference wins over the write, with or without a prediction
    expect(width(reader)).toBe(12);
    root.destroy();
  });

  test('a declaration in a reference cycle has no value', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(
        <View {...stylex.props(styles.cyclic)}>
          <View ref={reader} {...stylex.props(styles.cycleReader)} />
        </View>,
      ),
    );
    // As Chrome: the cyclic `--a` is invalid, so the reader's fallback applies
    expect(width(reader)).toBe(20);
    root.destroy();
  });

  test('a resolved value does not outlive the payload that set it', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    function Tree({step}: {step: number}): React.Node {
      const id = `reader-${step}`;
      return (
        <View style={{width: 100}}>
          {step < 2 ? (
            <View ref={reader} testID={id} {...stylex.props(styles.reader)} />
          ) : (
            <View ref={reader} testID={id} style={{height: 4}} />
          )}
        </View>
      );
    }
    Fantom.runTask(() => root.render(<Tree step={0} />));
    expect(width(reader)).toBe(12);
    // An update React makes with the payload unchanged carries the width
    // resolved last time
    Fantom.runTask(() => root.render(<Tree step={1} />));
    expect(width(reader)).toBe(12);
    // Without the payload, nothing sets a width: the view stretches
    Fantom.runTask(() => root.render(<Tree step={2} />));
    expect(width(reader)).toBe(100);
    root.destroy();
  });
});

describe('markers', () => {
  const card = stylex.defineMarker();
  const styles = stylex.create({
    reader: {
      // $FlowFixMe[invalid-computed-prop] a condition key
      width: {default: 10, [stylex.when.ancestor(':hover', card)]: 50},
      height: 1,
    },
    sibling: {
      // $FlowFixMe[invalid-computed-prop] a condition key
      width: {default: 10, [stylex.when.siblingBefore(':hover', card)]: 60},
      height: 1,
    },
    hasHovered: {
      // $FlowFixMe[invalid-computed-prop] a condition key
      width: {default: 10, [stylex.when.descendant(':hover', card)]: 70},
      height: 2,
    },
    afterChecked: {
      // $FlowFixMe[invalid-computed-prop] a condition key
      width: {default: 10, [stylex.when.siblingAfter(':checked', card)]: 80},
      height: 1,
    },
    insideChecked: {
      // $FlowFixMe[invalid-computed-prop] a condition key
      width: {default: 10, [stylex.when.ancestor(':checked', card)]: 90},
      height: 1,
    },
    plain: {height: 5, opacity: {default: 1, ':hover': 0.5}},
    insideFirst: {
      // $FlowFixMe[invalid-computed-prop] a condition key
      width: {default: 10, [stylex.when.ancestor(':first-child', card)]: 95},
      height: 1,
    },
  });

  test('ancestor, sibling and descendant relations follow the marked view', () => {
    const root = Fantom.createRoot();
    const marked = React.createRef<ViewRef>();
    const reader = React.createRef<ViewRef>();
    const sibling = React.createRef<ViewRef>();
    const outside = React.createRef<ViewRef>();
    const container = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(
        <View ref={container} {...stylex.props(styles.hasHovered)}>
          <View ref={marked} {...stylex.props(card)} style={{height: 5}}>
            <View ref={reader} {...stylex.props(styles.reader)} />
          </View>
          <View ref={sibling} {...stylex.props(styles.sibling)} />
          <View ref={outside} {...stylex.props(styles.reader)} />
        </View>,
      ),
    );
    expect([
      width(reader),
      width(sibling),
      width(outside),
      width(container),
    ]).toEqual([10, 10, 10, 10]);
    Fantom.dispatchNativeEvent(marked, 'pointerEnter', mouse);
    expect([
      width(reader),
      width(sibling),
      width(outside),
      width(container),
    ]).toEqual([50, 60, 10, 70]);
    Fantom.dispatchNativeEvent(marked, 'pointerLeave', mouse);
    expect([
      width(reader),
      width(sibling),
      width(outside),
      width(container),
    ]).toEqual([10, 10, 10, 10]);
    root.destroy();
  });

  test('a descendant relation follows a marked view React removes', () => {
    const root = Fantom.createRoot();
    const marked = React.createRef<ViewRef>();
    const container = React.createRef<ViewRef>();
    function Tree({show}: {show: boolean}): React.Node {
      return (
        <View ref={container} {...stylex.props(styles.hasHovered)}>
          {show ? (
            <View ref={marked} {...stylex.props(card)} style={{height: 5}} />
          ) : null}
          <View style={{height: 5}} />
        </View>
      );
    }
    Fantom.runTask(() => root.render(<Tree show={true} />));
    Fantom.dispatchNativeEvent(marked, 'pointerEnter', mouse);
    expect(width(container)).toBe(70);
    // React clones the container for its new children, with the same props
    Fantom.runTask(() => root.render(<Tree show={false} />));
    expect(width(container)).toBe(10);
    root.destroy();
  });

  test('a sibling relation reads a later sibling and follows its changes', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    // The reader comes first and React does not render it again
    const readerElement = (
      <View ref={reader} {...stylex.props(styles.afterChecked)} />
    );
    function Tree({checked}: {checked: boolean}): React.Node {
      return (
        <View>
          {readerElement}
          <View
            {...stylex.props(card)}
            accessibilityState={{checked}}
            style={{height: 1}}
          />
        </View>
      );
    }
    Fantom.runTask(() => root.render(<Tree checked={true} />));
    expect(width(reader)).toBe(80);
    Fantom.runTask(() => root.render(<Tree checked={false} />));
    expect(width(reader)).toBe(10);
    Fantom.runTask(() => root.render(<Tree checked={true} />));
    expect(width(reader)).toBe(80);
    root.destroy();
  });

  test('an ancestor relation follows a marker the ancestor gains and loses', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    const readerElement = (
      <View ref={reader} {...stylex.props(styles.insideChecked)} />
    );
    function Tree({marked}: {marked: boolean}): React.Node {
      // The ancestor keeps a payload and its checked state either way
      return (
        <View
          {...stylex.props(styles.plain, marked && card)}
          accessibilityState={{checked: true}}>
          {readerElement}
        </View>
      );
    }
    Fantom.runTask(() => root.render(<Tree marked={false} />));
    expect(width(reader)).toBe(10);
    Fantom.runTask(() => root.render(<Tree marked={true} />));
    expect(width(reader)).toBe(90);
    Fantom.runTask(() => root.render(<Tree marked={false} />));
    expect(width(reader)).toBe(10);
    root.destroy();
  });

  test("an ancestor's first payload brings the marker its readers look for", () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    const readerElement = (
      <View ref={reader} {...stylex.props(styles.insideChecked)} />
    );
    function Tree({marked}: {marked: boolean}): React.Node {
      // A plain view first, then one with the marker as its only payload
      return (
        <View
          {...(marked ? stylex.props(card) : {style: {height: 5}})}
          accessibilityState={{checked: true}}>
          {readerElement}
        </View>
      );
    }
    Fantom.runTask(() => root.render(<Tree marked={false} />));
    expect(width(reader)).toBe(10);
    Fantom.runTask(() => root.render(<Tree marked={true} />));
    expect(width(reader)).toBe(90);
    root.destroy();
  });

  test('a reader follows its marked ancestor moving among its siblings', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    const marked = (
      <View key="marked" {...stylex.props(card)} style={{height: 5}}>
        <View ref={reader} {...stylex.props(styles.insideFirst)} />
      </View>
    );
    const other = <View key="other" style={{height: 5}} />;
    function Tree({first}: {first: boolean}): React.Node {
      return <View>{first ? [marked, other] : [other, marked]}</View>;
    }
    Fantom.runTask(() => root.render(<Tree first={true} />));
    expect(width(reader)).toBe(95);
    Fantom.runTask(() => root.render(<Tree first={false} />));
    expect(width(reader)).toBe(10);
    root.destroy();
  });

  test('an ancestor relation matches any marked ancestor in the state', () => {
    const root = Fantom.createRoot();
    const outer = React.createRef<ViewRef>();
    const reader = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(
        <View ref={outer} {...stylex.props(card)} style={{height: 5}}>
          <View {...stylex.props(card)} style={{height: 5}}>
            <View ref={reader} {...stylex.props(styles.reader)} />
          </View>
        </View>,
      ),
    );
    expect(width(reader)).toBe(10);
    Fantom.dispatchNativeEvent(outer, 'pointerEnter', mouse);
    expect(width(reader)).toBe(50);
    Fantom.dispatchNativeEvent(outer, 'pointerLeave', mouse);
    expect(width(reader)).toBe(10);
    root.destroy();
  });
});

describe('focus', () => {
  const styles = stylex.create({
    // StyleX ranks `:focus-visible` (40) below `:focus` (150), so each
    // condition sets a property of its own here
    field: {
      width: {default: 10, ':focus-visible': 30},
      height: {default: 1, ':focus': 2},
    },
    group: {
      width: {default: 10, ':focus-within': 40},
      height: 3,
    },
  });

  test('focus, focus-visible and focus-within', () => {
    const root = Fantom.createRoot();
    const field = React.createRef<ViewRef>();
    const group = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(
        <View ref={group} {...stylex.props(styles.group)}>
          <View ref={field} focusable={true} {...stylex.props(styles.field)} />
        </View>,
      ),
    );
    const height = () => field.current?.getBoundingClientRect().height;
    expect([width(field), height(), width(group)]).toEqual([10, 1, 10]);
    Fantom.dispatchNativeEvent(field, 'focus', {});
    expect([width(field), height(), width(group)]).toEqual([30, 2, 40]);
    Fantom.dispatchNativeEvent(field, 'blur', {});
    expect([width(field), height(), width(group)]).toEqual([10, 1, 10]);
    // A focus that comes from a press is not visible
    Fantom.dispatchNativeEvent(field, 'pointerDown', mouse);
    Fantom.dispatchNativeEvent(field, 'focus', {});
    expect([width(field), height(), width(group)]).toEqual([10, 2, 40]);
    Fantom.dispatchNativeEvent(field, 'pointerUp', mouse);
    Fantom.dispatchNativeEvent(field, 'blur', {});
    root.destroy();
  });

  // The restyle a focus starts commits while the focus event dispatches: the
  // layout event that commit emits reaches JavaScript
  test('a focus restyle that resizes a view delivers its layout event', () => {
    const root = Fantom.createRoot();
    const field = React.createRef<ViewRef>();
    const layouts: Array<number> = [];
    Fantom.runTask(() =>
      root.render(
        <View
          {...stylex.props(styles.group)}
          onLayout={event => layouts.push(event.nativeEvent.layout.width)}>
          <View ref={field} focusable={true} {...stylex.props(styles.field)} />
        </View>,
      ),
    );
    Fantom.flushAllNativeEvents();
    expect(layouts).toEqual([10]);
    Fantom.dispatchNativeEvent(field, 'focus', {});
    Fantom.flushAllNativeEvents();
    expect(layouts).toEqual([10, 40]);
    root.destroy();
  });
});

describe('structure', () => {
  const styles = stylex.create({
    item: {
      width: {
        default: 10,
        ':first-child': 1,
        ':last-child': 2,
        ':nth-child(2)': 3,
      },
      height: 1,
    },
  });

  test('a generated box is not a child for selectors', () => {
    const root = Fantom.createRoot();
    const first = React.createRef<ViewRef>();
    const last = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(
        <View>
          <View nativeStyle={{g: true}} style={{height: 1}} />
          <View ref={first} {...stylex.props(styles.item)} />
          <View ref={last} {...stylex.props(styles.item)} />
          <View nativeStyle={{g: true}} style={{height: 1}} />
        </View>,
      ),
    );
    // `:nth-child(2)` outranks `:last-child`
    expect([width(first), width(last)]).toEqual([1, 3]);
    root.destroy();
  });

  test('positions follow keyed children that move', () => {
    const root = Fantom.createRoot();
    const refs = new Map(
      ['a', 'b', 'c'].map(key => [key, React.createRef<ViewRef>()]),
    );
    function List({order}: {order: Array<string>}): React.Node {
      return (
        <View>
          {order.map(key => (
            <View
              key={key}
              ref={refs.get(key)}
              {...stylex.props(styles.item)}
            />
          ))}
        </View>
      );
    }
    const widths = () =>
      ['a', 'b', 'c'].map(key => width(refs.get(key) ?? {current: null}));
    Fantom.runTask(() => root.render(<List order={['a', 'b', 'c']} />));
    expect(widths()).toEqual([1, 3, 2]);
    Fantom.runTask(() => root.render(<List order={['c', 'a', 'b']} />));
    expect(widths()).toEqual([3, 2, 1]);
    root.destroy();
  });

  test('positions update when siblings come and go', () => {
    const root = Fantom.createRoot();
    const refs = [0, 1, 2, 3].map(() => React.createRef<ViewRef>());
    function List({count}: {count: number}): React.Node {
      return (
        <View>
          {refs.slice(0, count).map((ref, index) => (
            <View key={index} ref={ref} {...stylex.props(styles.item)} />
          ))}
        </View>
      );
    }
    Fantom.runTask(() => root.render(<List count={2} />));
    // `:nth-child()` (60) outranks `:last-child` (54) in StyleX
    expect([width(refs[0]), width(refs[1])]).toEqual([1, 3]);
    Fantom.runTask(() => root.render(<List count={4} />));
    expect(refs.map(width)).toEqual([1, 3, 10, 2]);
    root.destroy();
  });
});

describe('inherited values', () => {
  const styles = stylex.create({
    // `em` takes the font size the hover variant sets, as in Chrome
    sized: {fontSize: {default: 10, ':hover': 20}, width: '2em', height: 1},
    hoverFont: {fontSize: {default: 10, ':hover': 20}},
    inheritsEm: {width: '2em', height: 1},
    hoverDark: {colorScheme: {default: 'light', ':hover': 'dark'}, height: 2},
    tinted: {
      color: 'rgb(0, 0, 255)',
      '--tint': 'currentcolor',
      backgroundColor: 'var(--tint)',
      height: 1,
    },
    light: {colorScheme: 'light'},
    dark: {colorScheme: 'dark'},
    painted: {
      backgroundColor: 'light-dark(rgb(255, 0, 0), rgb(0, 0, 255))',
      height: 1,
    },
  });

  test("em lengths below follow a parent's hover font size", () => {
    const root = Fantom.createRoot();
    const parent = React.createRef<ViewRef>();
    const child = React.createRef<ViewRef>();
    const childElement = (
      <View ref={child} {...stylex.props(styles.inheritsEm)} />
    );
    Fantom.runTask(() =>
      root.render(
        <View ref={parent} {...stylex.props(styles.hoverFont)}>
          {childElement}
        </View>,
      ),
    );
    expect(width(child)).toBe(20);
    Fantom.dispatchNativeEvent(parent, 'pointerEnter', mouse);
    expect(width(child)).toBe(40);
    Fantom.dispatchNativeEvent(parent, 'pointerLeave', mouse);
    expect(width(child)).toBe(20);
    root.destroy();
  });

  test('em lengths take the font size a variant sets', () => {
    const root = Fantom.createRoot();
    const ref = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(<View ref={ref} {...stylex.props(styles.sized)} />),
    );
    expect(width(ref)).toBe(20);
    Fantom.dispatchNativeEvent(ref, 'pointerEnter', mouse);
    expect(width(ref)).toBe(40);
    Fantom.dispatchNativeEvent(ref, 'pointerLeave', mouse);
    expect(width(ref)).toBe(20);
    root.destroy();
  });

  test('a color scheme a variant sets', () => {
    const root = Fantom.createRoot();
    const ref = React.createRef<ViewRef>();
    const child = <View {...stylex.props(styles.painted)} />;
    Fantom.runTask(() =>
      root.render(
        <View ref={ref} {...stylex.props(styles.hoverDark)}>
          {child}
        </View>,
      ),
    );
    expect(renderedProp(root, 'backgroundColor')).toEqual([
      'rgba(255, 0, 0, 1)',
    ]);
    Fantom.dispatchNativeEvent(ref, 'pointerEnter', mouse);
    expect(renderedProp(root, 'backgroundColor')).toEqual([
      'rgba(0, 0, 255, 1)',
    ]);
    Fantom.dispatchNativeEvent(ref, 'pointerLeave', mouse);
    expect(renderedProp(root, 'backgroundColor')).toEqual([
      'rgba(255, 0, 0, 1)',
    ]);
    root.destroy();
  });

  test('currentcolor through a custom property', () => {
    const root = Fantom.createRoot();
    Fantom.runTask(() =>
      root.render(<View {...stylex.props(styles.tinted)} />),
    );
    expect(renderedProp(root, 'backgroundColor')).toEqual([
      'rgba(0, 0, 255, 1)',
    ]);
    root.destroy();
  });

  test("light-dark() follows a change of an ancestor's color scheme", () => {
    const root = Fantom.createRoot();
    const child = <View {...stylex.props(styles.painted)} />;
    function Tree({dark}: {dark: boolean}): React.Node {
      return (
        <View {...stylex.props(dark ? styles.dark : styles.light)}>
          {child}
        </View>
      );
    }
    Fantom.runTask(() => root.render(<Tree dark={false} />));
    expect(renderedProp(root, 'backgroundColor')).toEqual([
      'rgba(255, 0, 0, 1)',
    ]);
    Fantom.runTask(() => root.render(<Tree dark={true} />));
    expect(renderedProp(root, 'backgroundColor')).toEqual([
      'rgba(0, 0, 255, 1)',
    ]);
    root.destroy();
  });
});

describe('container queries', () => {
  const styles = stylex.create({
    old: {container: 'old / inline-size', width: 200},
    card: {container: 'card / inline-size', width: 200},
    // A plain View sizes its border box: 90 and 100 inside the padding
    padded: {container: 'card / inline-size', width: 110, paddingInline: 10},
    paddedWide: {
      container: 'card / inline-size',
      width: 120,
      paddingInline: 10,
    },
    reader: {
      width: {default: 10, '@container card (min-width: 100px)': 50},
      height: 1,
    },
    outerSize: {container: 'card / size', width: 200, height: 150},
    innerInline: {container: 'card / inline-size', width: 200, height: 30},
    tallReader: {
      width: {default: 10, '@container card (min-height: 100px)': 50},
      height: 1,
    },
    narrowInline: {container: 'card / inline-size', width: 60, height: 30},
    nestedReader: {
      width: {
        default: 20,
        '@container card (min-width: 100px)': {
          default: 20,
          '@container card (min-height: 100px)': 40,
        },
      },
      height: 1,
    },
    renamedOnHover: {
      containerType: 'inline-size',
      containerName: {default: 'old', ':hover': 'card'},
      width: 200,
    },
    containerOnHover: {
      containerName: 'card',
      containerType: {default: 'normal', ':hover': 'inline-size'},
      width: 200,
    },
    autoSized: {container: 'card / size', width: 100},
    flipping: {height: {default: 20, '@container card (min-height: 15px)': 10}},
  });

  test('a container that takes the queried name', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    const child = <View ref={reader} {...stylex.props(styles.reader)} />;
    function Tree({named}: {named: boolean}): React.Node {
      return (
        <View {...stylex.props(named ? styles.card : styles.old)}>{child}</View>
      );
    }
    Fantom.runTask(() => root.render(<Tree named={false} />));
    expect(width(reader)).toBe(10);
    Fantom.runTask(() => root.render(<Tree named={true} />));
    expect(width(reader)).toBe(50);
    root.destroy();
  });

  test('a container a payload names directly', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(
        <View
          style={{width: 200}}
          nativeStyle={{c: {t: 'inline-size', n: ['card']}}}>
          <View ref={reader} {...stylex.props(styles.reader)} />
        </View>,
      ),
    );
    expect(width(reader)).toBe(50);
    root.destroy();
  });

  test('a query reads the nearest container that can answer it', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(
        <View {...stylex.props(styles.outerSize)}>
          <View {...stylex.props(styles.innerInline)}>
            <View ref={reader} {...stylex.props(styles.tallReader)} />
          </View>
        </View>,
      ),
    );
    // The inner container has no block axis to answer `min-height` from
    expect(width(reader)).toBe(50);
    root.destroy();
  });

  test('nested @container rules each read their own container', () => {
    const root = Fantom.createRoot();
    const reader = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(
        <View {...stylex.props(styles.outerSize)}>
          <View {...stylex.props(styles.narrowInline)}>
            <View ref={reader} {...stylex.props(styles.nestedReader)} />
          </View>
        </View>,
      ),
    );
    // The width rule reads the 60-wide inner container and fails
    expect(width(reader)).toBe(20);
    root.destroy();
  });

  test('a container name a variant sets', () => {
    const root = Fantom.createRoot();
    const container = React.createRef<ViewRef>();
    const reader = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(
        <View ref={container} {...stylex.props(styles.renamedOnHover)}>
          <View ref={reader} {...stylex.props(styles.reader)} />
        </View>,
      ),
    );
    expect(width(reader)).toBe(10);
    Fantom.dispatchNativeEvent(container, 'pointerEnter', mouse);
    expect(width(reader)).toBe(50);
    Fantom.dispatchNativeEvent(container, 'pointerLeave', mouse);
    expect(width(reader)).toBe(10);
    root.destroy();
  });

  test('a container a variant makes one keeps its name', () => {
    const root = Fantom.createRoot();
    const container = React.createRef<ViewRef>();
    const reader = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(
        <View ref={container} {...stylex.props(styles.containerOnHover)}>
          <View ref={reader} {...stylex.props(styles.reader)} />
        </View>,
      ),
    );
    expect(width(reader)).toBe(10);
    Fantom.dispatchNativeEvent(container, 'pointerEnter', mouse);
    expect(width(reader)).toBe(50);
    root.destroy();
  });

  test('a container sized by the result of its own query settles', () => {
    const root = Fantom.createRoot();
    const child = React.createRef<ViewRef>();
    // Without size containment the container's height follows the child's,
    // which follows the query: the follow-ups stop after a bounded number
    Fantom.runTask(() =>
      root.render(
        <View {...stylex.props(styles.autoSized)}>
          <View ref={child} {...stylex.props(styles.flipping)} />
        </View>,
      ),
    );
    Fantom.runWorkLoop();
    expect([10, 20]).toContain(child.current?.getBoundingClientRect().height);
    root.destroy();
  });

  test('a condition of an unknown shape never holds', () => {
    const root = Fantom.createRoot({viewportWidth: 200, viewportHeight: 400});
    const payloads = [
      // A container test in an older, four-part encoding
      {
        v: [
          [[0, 0, null, null, null, [['card', 'width', '>=', 0]]], {width: 50}],
        ],
      },
      // A part that is neither null nor a list
      {v: [[[0, 0, null, null, null, {}], {width: 50}]]},
      // A media test whose operand is neither a number nor a keyword
      {v: [[[0, 0, null, [['width', '>=', {}]]], {width: 50}]]},
      // A size compared with a keyword, and an unknown operator
      {v: [[[0, 0, null, [['width', '>=', 'red']]], {width: 50}]]},
      // equality, its old fallback, would hold on the 200-wide viewport
      {v: [[[0, 0, null, [['width', '=>', 200]]], {width: 50}]]},
    ];
    const refs = payloads.map(() => React.createRef<ViewRef>());
    Fantom.runTask(() =>
      root.render(
        <View>
          {payloads.map((payload, i) => (
            <View
              key={i}
              ref={refs[i]}
              nativeStyle={payload}
              style={{width: 10, height: 1}}
            />
          ))}
        </View>,
      ),
    );
    expect(refs.map(width)).toEqual([10, 10, 10, 10, 10]);
    root.destroy();
  });

  test('a chain of containers that each size the next settles', () => {
    const root = Fantom.createRoot();
    const depth = 11;
    const levels = Array.from(
      {length: depth},
      (_, i) =>
        stylex.create({
          level: {
            container: `level${i} / inline-size`,
            height: 1,
            width:
              i === 0
                ? 150
                : {
                    default: 50,
                    [`@container level${i - 1} (min-width: 100px)`]: 150,
                  },
          },
        }).level,
    );
    const refs = levels.map(() => React.createRef<ViewRef>());
    let tree: React.MixedElement = (
      <View ref={refs[depth - 1]} {...stylex.props(levels[depth - 1])} />
    );
    for (let i = depth - 2; i >= 0; i--) {
      tree = (
        <View ref={refs[i]} {...stylex.props(levels[i])}>
          {tree}
        </View>
      );
    }
    Fantom.runTask(() => root.render(tree));
    Fantom.runWorkLoop();
    // Each width depends only on the container above: every follow-up
    // reaches a new reader, so the chain runs until all are 150
    expect(refs.map(width)).toEqual(Array.from({length: depth}, () => 150));
    root.destroy();
  });

  test("the query reads the container's content box", () => {
    const root = Fantom.createRoot();
    const narrow = React.createRef<ViewRef>();
    const wide = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(
        <View>
          <View {...stylex.props(styles.padded)}>
            <View ref={narrow} {...stylex.props(styles.reader)} />
          </View>
          <View {...stylex.props(styles.paddedWide)}>
            <View ref={wide} {...stylex.props(styles.reader)} />
          </View>
        </View>,
      ),
    );
    expect([width(narrow), width(wide)]).toEqual([10, 50]);
    root.destroy();
  });
});

describe('media and the environment', () => {
  const styles = stylex.create({
    scheme: {
      width: {default: 10, '@media (prefers-color-scheme: dark)': 20},
      // `light-dark()` follows the element's color scheme, which allows dark
      // only where a `color-scheme` declaration says so
      colorScheme: 'light dark',
      backgroundColor: 'light-dark(rgb(255, 255, 255), rgb(0, 0, 0))',
      height: 1,
    },
    viewport: {
      width: {default: 10, '@media (min-width: 600px)': 25},
      height: '10vh',
    },
  });

  test('the color scheme restyles natively', () => {
    const root = Fantom.createRoot();
    const ref = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(<View ref={ref} {...stylex.props(styles.scheme)} />),
    );
    expect(width(ref)).toBe(10);
    expect(renderedProp(root, 'backgroundColor')).toEqual([
      'rgba(255, 255, 255, 1)',
    ]);
    Fantom.runTask(() => stylex.unstable_setEnvironment({colorScheme: 'dark'}));
    expect(width(ref)).toBe(20);
    expect(renderedProp(root, 'backgroundColor')).toEqual(['rgba(0, 0, 0, 1)']);
    Fantom.runTask(() =>
      stylex.unstable_setEnvironment({colorScheme: 'light'}),
    );
    expect(width(ref)).toBe(10);
    root.destroy();
  });

  test('the viewport size', () => {
    const root = Fantom.createRoot({viewportWidth: 800, viewportHeight: 500});
    const ref = React.createRef<ViewRef>();
    Fantom.runTask(() =>
      root.render(<View ref={ref} {...stylex.props(styles.viewport)} />),
    );
    expect(width(ref)).toBe(25);
    expect(ref.current?.getBoundingClientRect().height).toBe(50);
    root.destroy();
  });
});

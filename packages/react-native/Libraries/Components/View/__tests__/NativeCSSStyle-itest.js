/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @flow strict-local
 * @format
 */

import '@react-native/fantom/src/setUpDefaultReactNativeEnvironment';

import * as Fantom from '@react-native/fantom';
import * as React from 'react';
import {getNativeElementReference} from '../../../../src/private/webapis/dom/nodes/internals/NodeInternals';
import {View} from 'react-native';

const CSSView: $FlowFixMe = View;

test('resolves inline styles before any stylesheet is registered', () => {
  for (const viewportWidth of [200, 600]) {
    const root = Fantom.createRoot({viewportWidth});
    const child = React.createRef<React.ElementRef<typeof View>>();
    try {
      Fantom.runTask(() => {
        root.render(
          <CSSView
            ref={child}
            collapsable={false}
            cssEngine={true}
            cssInline={[['width', '10vw']]}
            style={{width: 10}}
          />,
        );
      });
      expect(child.current?.getBoundingClientRect().width).toBe(viewportWidth / 10);
    } finally {
      root.destroy();
    }
  }
});

test('updates Fabric layout when an authored selector starts matching', () => {
  const engine = (globalThis as $FlowFixMe).__cssEngine;
  const sheet = engine.addStyleSheet(`
    .item { width: 10px; height: 20px; }
    section > .item[data-expanded] { --item-width: 30px; width: var(--item-width); }
  `);
  const root = Fantom.createRoot();
  const child = React.createRef<React.ElementRef<typeof View>>();

  function render(expanded: boolean): void {
    Fantom.runTask(() => {
      root.render(
        <CSSView collapsable={false} cssEngine={true} cssTag="section">
          <CSSView
            ref={child}
            collapsable={false}
            cssEngine={true}
            cssClass="item"
            cssAttributes={{'data-expanded': expanded}}
          />
        </CSSView>,
      );
    });
  }

  try {
    render(false);
    expect(child.current?.getBoundingClientRect().width).toBe(10);
    render(true);
    expect(child.current?.getBoundingClientRect().width).toBe(30);
  } finally {
    root.destroy();
    engine.removeStyleSheet(sheet);
  }
});

test('answers media conditions on the synthetic root per surface', () => {
  const engine = (globalThis as $FlowFixMe).__cssEngine;
  const sheet = engine.addStyleSheet(`
    :root { --test-width: 10px; }
    @media (min-width: 500px) { :root { --test-width: 40px; } }
  `);
  try {
    for (const [viewportWidth, expected] of [[200, 10], [600, 40]]) {
      const root = Fantom.createRoot({viewportWidth});
      const child = React.createRef<React.ElementRef<typeof View>>();
      try {
        Fantom.runTask(() => {
          root.render(
            <CSSView
              ref={child}
              collapsable={false}
              cssEngine={true}
              cssInline={[['width', 'var(--test-width)']]}
            />,
          );
        });
        expect(child.current?.getBoundingClientRect().width).toBe(expected);
      } finally {
        root.destroy();
      }
    }
  } finally {
    engine.removeStyleSheet(sheet);
  }
});

test('applies and clears an app-owned safe area on the mounted surface', () => {
  const root = Fantom.createRoot();
  const child = React.createRef<React.ElementRef<typeof View>>();
  const engine = (globalThis as $FlowFixMe).__cssEngine;
  try {
    Fantom.runTask(() => {
      root.render(
        <CSSView
          ref={child}
          collapsable={false}
          cssEngine={true}
          cssInline={[['width', 'env(safe-area-inset-left, 9px)']]}
        />,
      );
    });
    expect(child.current?.getBoundingClientRect().width).toBe(9);
    const node = getNativeElementReference(child.current as $FlowFixMe);
    Fantom.runTask(() => {
      engine.setSafeAreaInsets(node, {left: 27});
      engine.flush();
    });
    expect(child.current?.getBoundingClientRect().width).toBe(27);
    Fantom.runTask(() => {
      engine.setSafeAreaInsets(node, null);
      engine.flush();
    });
    expect(child.current?.getBoundingClientRect().width).toBe(9);
  } finally {
    root.destroy();
  }
});

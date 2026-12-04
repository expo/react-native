/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @fantom_flags enableStringChildren:true enableYogaDisplayBlock:true enableResizeObserverByDefault:false
 * @flow strict-local
 * @format
 */

import '@react-native/fantom/src/setUpDefaultReactNativeEnvironment';
import '@react-native/expo-intrinsics-poc';
import '../document-shim';
import '../dom-compat';

import {jsx} from '../jsx-runtime';
// $FlowFixMe[cannot-resolve-module] Metro compiles this TypeScript template.
import KanbanBoard from '../../../../astryx-demo/templates/kanban-board/page';
// $FlowFixMe[cannot-resolve-module] Metro compiles this TypeScript module.
import OrderDetail from '../../../../astryx-demo/templates/detail-page/page';
// $FlowFixMe[cannot-resolve-module] Metro compiles this TypeScript template.
import CheckoutForm from '../../../../astryx-demo/templates/payment-form/page';
// $FlowFixMe[cannot-resolve-module] Metro compiles this TypeScript module.
import {Breadcrumbs, BreadcrumbItem} from '../vendor/Breadcrumbs';
// $FlowFixMe[cannot-resolve-module] Metro compiles this TypeScript module.
import {InternationalizationContext} from '../vendor/i18n/InternationalizationContext';
import * as Fantom from '@react-native/fantom';
import * as React from 'react';

const translations = {
  locale: 'en',
  direction: 'ltr',
  messages: {},
  translate: (key: string): string => key,
};

test('the Kanban task lanes have space below the toolbar', () => {
  const root = Fantom.createRoot({viewportWidth: 402, viewportHeight: 758});
  const screen = React.createRef<$FlowFixMe>();
  try {
    Fantom.runTask(() =>
      root.render(
        jsx('div', {
          ref: screen,
          style: {
            display: 'flex',
            flexDirection: 'column',
            minHeight: 758,
            width: 402,
          },
          children: jsx(InternationalizationContext.Provider, {
            value: translations,
            children: jsx(KanbanBoard, {}),
          }),
        }) as $FlowFixMe,
      ),
    );
    Fantom.flushAllNativeEvents();

    const body = screen.current?.querySelector('.astryx-layout-content');
    const lane = body?.querySelector('.astryx-card');
    expect(body?.getBoundingClientRect().height).toBeGreaterThan(200);
    expect(lane?.getBoundingClientRect().top).toBeLessThan(250);
    expect(lane?.getBoundingClientRect().height).toBeGreaterThan(200);
    expect(lane?.textContent).toContain('Draft project kickoff brief');
  } finally {
    root.destroy();
  }
});

test('the order actions fit on the heading row at 402 points', () => {
  const root = Fantom.createRoot({viewportWidth: 402, viewportHeight: 758});
  const screen = React.createRef<$FlowFixMe>();
  try {
    Fantom.runTask(() =>
      root.render(
        jsx('div', {
          ref: screen,
          style: {display: 'flex', flexDirection: 'column', width: 402},
          children: jsx(InternationalizationContext.Provider, {
            value: translations,
            children: jsx(OrderDetail, {}),
          }),
        }) as $FlowFixMe,
      ),
    );
    Fantom.flushAllNativeEvents();
    const heading = screen.current?.querySelector('h2');
    const buttons = Array.from(
      screen.current?.querySelectorAll('button') ?? [],
    );
    const fulfill = buttons.find(
      button => button.textContent === 'Fulfill item',
    );
    expect(fulfill?.getBoundingClientRect().top).toBeLessThan(
      heading?.getBoundingClientRect().bottom ?? 0,
    );
  } finally {
    root.destroy();
  }
});

test('the checkout item price fits on one line at 402 points', () => {
  const root = Fantom.createRoot({viewportWidth: 402, viewportHeight: 758});
  const screen = React.createRef<$FlowFixMe>();
  try {
    Fantom.runTask(() =>
      root.render(
        jsx('div', {
          ref: screen,
          style: {display: 'flex', flexDirection: 'column', width: 402},
          children: jsx(InternationalizationContext.Provider, {
            value: translations,
            children: jsx(CheckoutForm, {}),
          }),
        }) as $FlowFixMe,
      ),
    );
    Fantom.flushAllNativeEvents();
    const spans = Array.from(screen.current?.querySelectorAll('span') ?? []);
    const price = spans.find(span => span.textContent === '$78.00');
    const height = price?.getBoundingClientRect().height;
    expect(height).toBeGreaterThan(0);
    expect(height).toBeLessThanOrEqual(24);
  } finally {
    root.destroy();
  }
});

test('only the breadcrumb after the first shows a separator', () => {
  const root = Fantom.createRoot({viewportWidth: 402, viewportHeight: 758});
  const screen = React.createRef<$FlowFixMe>();
  try {
    Fantom.runTask(() =>
      root.render(
        jsx('div', {
          ref: screen,
          children: jsx(InternationalizationContext.Provider, {
            value: translations,
            children: jsx(Breadcrumbs, {
              children: [
                jsx(BreadcrumbItem, {children: 'Home'}, 'home'),
                jsx(
                  BreadcrumbItem,
                  {children: 'Packages', isCurrent: true},
                  'packages',
                ),
              ],
            }),
          }),
        }) as $FlowFixMe,
      ),
    );
    Fantom.flushAllNativeEvents();
    const [home, packages] = screen.current?.querySelectorAll('li') ?? [];
    expect(home?.textContent).toContain('Home');
    expect(packages?.textContent).toContain('Packages');
    const homeSeparator = home?.firstElementChild;
    const packagesSeparator = packages?.firstElementChild;
    expect(homeSeparator?.textContent).toBe('/');
    expect(packagesSeparator?.textContent).toBe('/');
    expect(homeSeparator?.getBoundingClientRect().width ?? 0).toBe(0);
    expect(packagesSeparator?.getBoundingClientRect().width).toBeGreaterThan(0);
  } finally {
    root.destroy();
  }
});

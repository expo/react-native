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
// $FlowFixMe[cannot-resolve-module] Metro compiles this TypeScript module.
import {AspectRatio} from '../vendor/AspectRatio';
// $FlowFixMe[cannot-resolve-module] Metro compiles this TypeScript module.
import {Badge} from '../vendor/Badge';
// $FlowFixMe[cannot-resolve-module] Metro compiles this TypeScript module.
import {Button} from '../vendor/Button';
// $FlowFixMe[cannot-resolve-module] Metro compiles this TypeScript module.
import {InternationalizationContext} from '../vendor/i18n/InternationalizationContext';
// $FlowFixMe[cannot-resolve-module] Metro compiles this TypeScript module.
import {HStack, VStack} from '../vendor/Layout';
// $FlowFixMe[cannot-resolve-module] Metro compiles this TypeScript module.
import {SelectableCard} from '../vendor/SelectableCard';
// $FlowFixMe[cannot-resolve-module] Metro compiles this TypeScript module.
import {Step, Stepper} from '../vendor/Stepper';
// $FlowFixMe[cannot-resolve-module] Metro compiles this TypeScript module.
import {Table, pixel, proportional} from '../vendor/Table';
// $FlowFixMe[cannot-resolve-module] Metro compiles this TypeScript module.
import {Tab, TabList} from '../vendor/TabList';
import * as Fantom from '@react-native/fantom';
import * as stylex from '@stylexjs/stylex';
import invariant from 'invariant';
import * as React from 'react';

const translations = {
  locale: 'en',
  direction: 'ltr',
  messages: {},
  translate: (key: string): string => key,
};

test('a stack with a fixed width wraps to the next line in a narrow row', () => {
  const root = Fantom.createRoot({viewportWidth: 402, viewportHeight: 800});
  const first = React.createRef<$FlowFixMe>();
  const second = React.createRef<$FlowFixMe>();
  Fantom.runTask(() =>
    root.render(
      jsx(HStack, {
        wrap: 'wrap',
        children: [
          jsx(
            VStack,
            {ref: first, width: 165, height: 30, children: 'first'},
            'first',
          ),
          jsx(
            VStack,
            {ref: second, width: 300, height: '1.875rem', children: 'second'},
            'second',
          ),
        ],
      }) as $FlowFixMe,
    ),
  );
  const firstRect = first.current?.getBoundingClientRect();
  const secondRect = second.current?.getBoundingClientRect();
  expect(firstRect?.width).toBe(165);
  expect(secondRect?.width).toBe(300);
  expect(secondRect?.height).toBe(30);
  expect(secondRect?.top).toBe(firstRect?.bottom);
  root.destroy();
});

test('a stepper collapses when its native layout becomes narrower', () => {
  const root = Fantom.createRoot({viewportWidth: 700, viewportHeight: 800});
  const list = React.createRef<$FlowFixMe>();
  const labels = [
    'Author profile',
    'Book details',
    'Distribution',
    'Payout',
    'Review',
  ];

  function render(width: number, activeStep: number = 1): void {
    Fantom.runTask(() =>
      root.render(
        jsx('div', {
          style: {width},
          children: jsx(InternationalizationContext.Provider, {
            value: translations,
            children: jsx(Stepper, {
              ref: list,
              activeStep,
              label: 'Publishing progress',
              onStepClick() {},
              children: labels.map((label, step) =>
                jsx(Step, {step, label}, label),
              ),
            }),
          }),
        }) as $FlowFixMe,
      ),
    );
    Fantom.flushAllNativeEvents();
  }

  function output(): string {
    return JSON.stringify(
      root.getRenderedOutput({props: ['accessibilityLabel']}).toJSON(),
    );
  }

  render(700);
  expect(list.current?.clientWidth).toBe(700);
  expect(output()).not.toContain('@astryx.stepper.nextStep');

  render(402);
  expect(list.current?.clientWidth).toBe(402);
  expect(output()).toContain('@astryx.stepper.nextStep');
  const summary = list.current?.nextElementSibling;
  expect(summary?.textContent).toContain('Book details');
  expect(summary?.textContent).not.toContain('Distribution');
  const hiddenLabel = list.current?.firstElementChild?.querySelector('span');
  expect(hiddenLabel?.getBoundingClientRect().width).toBe(1);
  expect(hiddenLabel?.textContent).toBe('Author profile');

  render(402, 2);
  expect(list.current?.nextElementSibling?.textContent).toContain(
    'Distribution',
  );
  expect(list.current?.nextElementSibling?.textContent).not.toContain(
    'Book details',
  );
  render(700);
  expect(list.current?.nextElementSibling).toBeNull();
  root.destroy();
});

test('a three-step dialog uses the full ordered-list width for its progress track', () => {
  const root = Fantom.createRoot({viewportWidth: 338, viewportHeight: 800});
  const list = React.createRef<$FlowFixMe>();
  Fantom.runTask(() =>
    root.render(
      jsx(InternationalizationContext.Provider, {
        value: translations,
        children: jsx(Stepper, {
          ref: list,
          activeStep: 0,
          density: 'compact',
          label: 'Report setup progress',
          children: ['Report', 'Schedule', 'Delivery'].map((label, step) =>
            jsx(Step, {step, label}, label),
          ),
        }),
      }) as $FlowFixMe,
    ),
  );
  Fantom.flushAllNativeEvents();
  const orderedList = list.current;
  const firstStep = orderedList?.firstElementChild;
  const progress = firstStep?.firstElementChild;
  const fill = progress?.firstElementChild;
  expect(firstStep?.getBoundingClientRect().left).toBe(
    orderedList?.getBoundingClientRect().left,
  );
  expect(fill?.getBoundingClientRect().width).toBe(
    progress?.getBoundingClientRect().width,
  );
  root.destroy();
});

test('the selected tab has a two-point underline below its label', () => {
  const root = Fantom.createRoot({viewportWidth: 402, viewportHeight: 800});
  const tab = React.createRef<$FlowFixMe>();
  Fantom.runTask(() =>
    root.render(
      jsx(InternationalizationContext.Provider, {
        value: translations,
        children: jsx(TabList, {
          value: 'all',
          onChange() {},
          children: jsx(Tab, {ref: tab, value: 'all', label: 'All'}),
        }),
      }) as $FlowFixMe,
    ),
  );
  const indicator = tab.current?.lastElementChild?.getBoundingClientRect();
  expect(indicator?.width).toBeGreaterThan(0);
  expect(indicator?.height).toBe(2);
  root.destroy();
});

test('checkbox and radio inputs use native checkable controls', () => {
  const root = Fantom.createRoot();
  Fantom.runTask(() =>
    root.render(
      jsx('div', {
        children: [
          jsx('input', {type: 'checkbox', defaultChecked: true}, 'checkbox'),
          jsx('input', {type: 'radio', defaultChecked: true}, 'radio'),
        ],
      }) as $FlowFixMe,
    ),
  );
  const output = JSON.stringify(root.getRenderedOutput().toJSON());
  expect(output).toContain('element-checkbox');
  expect(output).toContain('element-radio');
  root.destroy();
});

test('a horizontally scrolling table distributes widths across its authored minimum', () => {
  const root = Fantom.createRoot({viewportWidth: 402, viewportHeight: 800});
  const table = React.createRef<$FlowFixMe>();
  Fantom.runTask(() =>
    root.render(
      jsx('div', {
        style: {width: 402, overflowX: 'auto'},
        children: jsx(Table, {
          ref: table,
          data: [
            {
              id: '1',
              job: 'Walk-in freezer overshooting setpoint',
              customer: 'Beacon St',
            },
          ],
          columns: [
            {key: 'id', width: pixel(48)},
            {key: 'job', width: proportional(2, {minWidth: 240})},
            {key: 'customer', width: proportional(1, {minWidth: 200})},
          ],
        }),
      }) as $FlowFixMe,
    ),
  );
  const row = table.current?.querySelector('tr');
  expect(table.current?.getBoundingClientRect().width).toBe(648);
  expect(row?.children[1]?.getBoundingClientRect().width).toBe(400);
  root.destroy();
});

test('an SVG uses its StyleX dimensions before scaling the view box', () => {
  const styles = stylex.create({icon: {width: 12, height: 12}});
  const root = Fantom.createRoot();
  const parent = React.createRef<$FlowFixMe>();
  Fantom.runTask(() =>
    root.render(
      jsx('div', {
        ref: parent,
        style: {marginLeft: 30, marginTop: 40},
        children: jsx('svg', {
          viewBox: '0 0 24 24',
          width: 24,
          height: 24,
          ...stylex.props(styles.icon),
          children: jsx('path', {d: 'M 0 0 L 12 0 L 12 12 Z'}),
        }),
      }) as $FlowFixMe,
    ),
  );
  const icon = parent.current?.firstElementChild;
  const box = icon?.getBoundingClientRect();
  const path = icon?.firstElementChild?.getBoundingClientRect();
  expect([box?.width, box?.height]).toEqual([12, 12]);
  expect([path?.x, path?.y, path?.width, path?.height]).toEqual([
    box?.x,
    box?.y,
    12,
    12,
  ]);
  root.destroy();
});

test('an Astryx button leaves a gap between its label and trailing content', () => {
  const root = Fantom.createRoot();
  const button = React.createRef<$FlowFixMe>();
  const trailing = React.createRef<$FlowFixMe>();
  Fantom.runTask(() =>
    root.render(
      jsx(InternationalizationContext.Provider, {
        value: translations,
        children: jsx(Button, {
          ref: button,
          label: 'Continue',
          endContent: jsx('div', {
            ref: trailing,
            style: {width: 16, height: 16},
          }),
        }),
      }) as $FlowFixMe,
    ),
  );
  const label = button.current?.firstElementChild?.firstElementChild;
  expect(label?.textContent).toBe('Continue');
  const gap =
    (trailing.current?.getBoundingClientRect().left ?? 0) -
    (label?.getBoundingClientRect().right ?? 0);
  expect(Math.abs(gap - 8)).toBeLessThan(1);
  root.destroy();
});

test('a narrow button keeps its label within the button bounds', () => {
  const root = Fantom.createRoot();
  const button = React.createRef<$FlowFixMe>();
  Fantom.runTask(() =>
    root.render(
      jsx(InternationalizationContext.Provider, {
        value: translations,
        children: jsx(Button, {
          ref: button,
          width: 96,
          label: 'Continue shopping',
        }),
      }) as $FlowFixMe,
    ),
  );
  const label = button.current?.firstElementChild?.firstElementChild;
  expect(label?.getBoundingClientRect().right).toBeLessThan(
    button.current?.getBoundingClientRect().right ?? 0,
  );
  root.destroy();
});

test('a narrow badge keeps its label inside the colored background', () => {
  const root = Fantom.createRoot();
  const badge = React.createRef<$FlowFixMe>();
  try {
    Fantom.runTask(() =>
      root.render(
        jsx(InternationalizationContext.Provider, {
          value: translations,
          children: jsx(Badge, {
            ref: badge,
            label: 'LIMITED EDITION',
            style: {width: 90},
            variant: 'green',
          }),
        }) as $FlowFixMe,
      ),
    );
    const label = badge.current?.firstElementChild;
    expect(label?.getBoundingClientRect().right).toBeLessThan(
      badge.current?.getBoundingClientRect().right ?? 0,
    );
  } finally {
    root.destroy();
  }
});

test('computed padding respects the native reserve and an inline override', () => {
  const styles = stylex.create({
    slot: {backgroundColor: 'white', paddingInlineEnd: 180},
  });
  const root = Fantom.createRoot();
  const slot = React.createRef<$FlowFixMe>();
  Fantom.runTask(() =>
    root.render(
      jsx('div', {
        ref: slot,
        ...stylex.props(styles.slot),
      }) as $FlowFixMe,
    ),
  );
  const element = slot.current;
  invariant(element != null, 'The overflow measurement slot did not mount.');
  expect(getComputedStyle(element).paddingRight).toBe('180px');
  expect(getComputedStyle(element).backgroundColor).toBeUndefined();
  Fantom.runTask(() =>
    root.render(
      jsx('div', {
        ref: slot,
        ...stylex.props(styles.slot),
        style: {padding: 8},
      }) as $FlowFixMe,
    ),
  );
  expect(getComputedStyle(element).paddingRight).toBe('8px');
  root.destroy();
});

test('a product thumbnail fills its square frame', () => {
  const root = Fantom.createRoot();
  const frame = React.createRef<$FlowFixMe>();
  Fantom.runTask(() =>
    root.render(
      jsx('div', {
        style: {width: 124},
        children: jsx(AspectRatio, {
          ref: frame,
          ratio: 1,
          children: jsx(SelectableCard, {
            label: 'Front view',
            onChange() {},
            padding: 0,
            variant: 'transparent',
            width: '100%',
            height: '100%',
            children: jsx('img', {
              src: '/template-assets/light-product-1.png',
              style: {
                width: '100%',
                height: '100%',
                objectFit: 'cover',
                display: 'block',
              },
            }),
          }),
        }),
      }) as $FlowFixMe,
    ),
  );
  const image = frame.current?.querySelector('img')?.getBoundingClientRect();
  expect([image?.width, image?.height]).toEqual([124, 124]);
  expect(image?.y).toBe(frame.current?.getBoundingClientRect().y);
  root.destroy();
});

test('an image receives the fit declared by native StyleX', () => {
  const styles = stylex.create({image: {objectFit: 'cover'}});
  const root = Fantom.createRoot();
  const image = React.createRef<$FlowFixMe>();
  Fantom.runTask(() =>
    root.render(
      jsx('img', {
        ref: image,
        src: '/template-assets/light-product-1.png',
        width: 64,
        height: 64,
        ...stylex.props(styles.image),
      }) as $FlowFixMe,
    ),
  );
  const element = image.current;
  invariant(element != null, 'The image did not mount.');
  expect(getComputedStyle(element).getPropertyValue('object-fit')).toBe(
    'cover',
  );
  root.destroy();
});

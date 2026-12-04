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

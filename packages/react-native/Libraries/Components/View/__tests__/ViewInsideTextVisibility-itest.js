/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @fantom_flags enableStringChildren:true
 * @fantom_flags shouldUseNativeViewComponent:true
 * @flow strict-local
 * @format
 */

import '@react-native/fantom/src/setUpDefaultReactNativeEnvironment';

import type {HostInstance} from 'react-native';

import TextAncestorContext from '../../../Text/TextAncestorContext';
import ViewNativeComponent from '../ViewNativeComponent';
import * as Fantom from '@react-native/fantom';
import nullthrows from 'nullthrows';
import * as React from 'react';
import {createRef} from 'react';
import {Text} from 'react-native';

for (const display of ['flex', 'block'] as const) {
  it(`hides and restores nested Text in a display:${display} View`, () => {
    const root = Fantom.createRoot();
    const textRef = createRef<HostInstance>();

    for (const hidden of [true, false, true]) {
      Fantom.runTask(() => {
        root.render(
          <TextAncestorContext value={true}>
            <ViewNativeComponent collapsable={false} style={{display}}>
              <Text>Visible sibling</Text>
              <Text ref={textRef} style={hidden ? {display: 'none'} : null}>
                Text to hide
                <ViewNativeComponent
                  testID="nested-attachment"
                  style={{width: 5, height: 5}}
                />
              </Text>
            </ViewNativeComponent>
          </TextAncestorContext>,
        );
      });

      const output = JSON.stringify(
        root.getRenderedOutput({props: ['testID']}).toJSX(),
      );
      expect(output).toContain('Visible sibling');
      const bounds = nullthrows(textRef.current).getBoundingClientRect();
      if (hidden) {
        expect(output).not.toContain('Text to hide');
        expect(output).not.toContain('nested-attachment');
        expect(bounds.width).toBe(0);
      } else {
        expect(output).toContain('Text to hide');
        expect(output).toContain('nested-attachment');
        expect(bounds.width).toBeGreaterThan(0);
      }
    }

    root.destroy();
  });

  it(`clears the last text run after an imperative display change in a display:${display} View`, () => {
    const root = Fantom.createRoot();
    const textRef = createRef<HostInstance>();

    Fantom.runTask(() => {
      root.render(
        <TextAncestorContext value={true}>
          <ViewNativeComponent collapsable={false} style={{display}}>
            <Text ref={textRef}>Only text run</Text>
          </ViewNativeComponent>
        </TextAncestorContext>,
      );
    });

    const output = () => JSON.stringify(root.getRenderedOutput().toJSX());
    expect(output()).toContain('Only text run');
    Fantom.runTask(() => {
      nullthrows(textRef.current).setNativeProps({style: {display: 'none'}});
    });
    expect(output()).not.toContain('Only text run');
    Fantom.runTask(() => {
      nullthrows(textRef.current).setNativeProps({style: {display: 'flex'}});
    });
    expect(output()).toContain('Only text run');
    root.destroy();
  });
}

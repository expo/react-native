/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @fantom_flags enableStringChildren:*
 * @fantom_flags shouldUseNativeViewComponent:*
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
import {createRef, useContext} from 'react';
import {Text, View} from 'react-native';
import * as ReactNativeFeatureFlags from 'react-native/src/private/featureflags/ReactNativeFeatureFlags';

if (ReactNativeFeatureFlags.enableStringChildren()) {
  describe('ViewNativeComponent inside Text (string children)', () => {
    it('measures and stamps a Text inside ViewNativeComponent inside Text', () => {
      const viewRef = createRef<HostInstance>();
      const innerTextRef = createRef<HostInstance>();
      const wrapperViewRef = createRef<HostInstance>();
      const root = Fantom.createRoot({viewportWidth: 300, viewportHeight: 300});

      Fantom.runTask(() => {
        root.render(
          <View>
            <Text>
              Outer{' '}
              <ViewNativeComponent ref={viewRef} collapsable={false}>
                <Text ref={innerTextRef}>Inner</Text>
              </ViewNativeComponent>
            </Text>
            <Text>
              Outer{' '}
              <View ref={wrapperViewRef} collapsable={false}>
                <Text>Inner</Text>
              </View>
            </Text>
          </View>,
        );
      });

      const viewBounds = nullthrows(viewRef.current).getBoundingClientRect();
      const wrapperBounds = nullthrows(
        wrapperViewRef.current,
      ).getBoundingClientRect();
      expect(viewBounds.width).toBeCloseTo(wrapperBounds.width, 1);
      expect(viewBounds.height).toBeCloseTo(wrapperBounds.height, 1);

      const textBounds = nullthrows(
        innerTextRef.current,
      ).getBoundingClientRect();
      expect(textBounds.width).toBeGreaterThan(0);
      expect(textBounds.height).toBeGreaterThan(0);

      root.destroy();
    });

    it('publishes text runs for virtual Text children under ViewNativeComponent', () => {
      const viewRef = createRef<HostInstance>();
      const root = Fantom.createRoot({viewportWidth: 300, viewportHeight: 300});

      Fantom.runTask(() => {
        root.render(
          <TextAncestorContext value={true}>
            <ViewNativeComponent ref={viewRef} collapsable={false}>
              <Text>
                Hello <Text style={{fontWeight: 'bold'}}>World</Text>
              </Text>
            </ViewNativeComponent>
          </TextAncestorContext>,
        );
      });

      const rendered = JSON.stringify(root.getRenderedOutput().toJSX()) ?? '';
      expect(rendered).toContain('Hello ');
      expect(rendered).toContain('World');

      // Removing the virtual Text clears the View's text runs and collapses its width.
      Fantom.runTask(() => {
        root.render(
          <TextAncestorContext value={true}>
            <ViewNativeComponent ref={viewRef} collapsable={false} />
          </TextAncestorContext>,
        );
      });

      const cleared = JSON.stringify(root.getRenderedOutput().toJSX()) ?? '';
      expect(cleared).not.toContain('Hello');
      expect(cleared).not.toContain('World');
      expect(nullthrows(viewRef.current).getBoundingClientRect().height).toBe(
        0,
      );

      root.destroy();
    });

    it('does not leak outer Text fontSize to inner Text under ViewNativeComponent', () => {
      const nativeViewRef = createRef<HostInstance>();
      const wrapperViewRef = createRef<HostInstance>();
      const root = Fantom.createRoot({viewportWidth: 400, viewportHeight: 400});

      Fantom.runTask(() => {
        root.render(
          <View>
            <Text style={{fontSize: 40}}>
              Outer{' '}
              <ViewNativeComponent ref={nativeViewRef} collapsable={false}>
                <Text>Inner</Text>
              </ViewNativeComponent>
            </Text>
            <Text style={{fontSize: 40}}>
              Outer{' '}
              <View ref={wrapperViewRef} collapsable={false}>
                <Text>Inner</Text>
              </View>
            </Text>
          </View>,
        );
      });

      const nativeBounds = nullthrows(
        nativeViewRef.current,
      ).getBoundingClientRect();
      const wrapperBounds = nullthrows(
        wrapperViewRef.current,
      ).getBoundingClientRect();

      expect(nativeBounds.width).toBeCloseTo(wrapperBounds.width, 1);
      expect(nativeBounds.height).toBeCloseTo(wrapperBounds.height, 1);

      root.destroy();
    });

    it('preserves newlines verbatim in inner Text under ViewNativeComponent', () => {
      const singleLineRef = createRef<HostInstance>();
      const multiLineRef = createRef<HostInstance>();
      const root = Fantom.createRoot({viewportWidth: 300, viewportHeight: 300});

      Fantom.runTask(() => {
        root.render(
          <View>
            <Text>
              Outer{' '}
              <ViewNativeComponent ref={singleLineRef} collapsable={false}>
                <Text>Line 1</Text>
              </ViewNativeComponent>
            </Text>
            <Text>
              Outer{' '}
              <ViewNativeComponent ref={multiLineRef} collapsable={false}>
                <Text>{'Line 1\nLine 2'}</Text>
              </ViewNativeComponent>
            </Text>
          </View>,
        );
      });

      const singleHeight = nullthrows(
        singleLineRef.current,
      ).getBoundingClientRect().height;
      const multiHeight = nullthrows(
        multiLineRef.current,
      ).getBoundingClientRect().height;

      expect(multiHeight).toBeGreaterThan(singleHeight * 1.5);

      root.destroy();
    });

    it('lays out sibling Texts in column and row flex inside ViewNativeComponent', () => {
      const colFirstRef = createRef<HostInstance>();
      const colSecondRef = createRef<HostInstance>();
      const rowFirstRef = createRef<HostInstance>();
      const rowSecondRef = createRef<HostInstance>();
      const root = Fantom.createRoot({viewportWidth: 400, viewportHeight: 400});

      Fantom.runTask(() => {
        root.render(
          <View>
            <Text>
              Outer{' '}
              <ViewNativeComponent collapsable={false}>
                <Text ref={colFirstRef}>First</Text>
                <Text ref={colSecondRef}>Second</Text>
              </ViewNativeComponent>
            </Text>
            <Text>
              Outer{' '}
              <ViewNativeComponent
                collapsable={false}
                style={{flexDirection: 'row'}}>
                <Text ref={rowFirstRef}>First</Text>
                <Text ref={rowSecondRef}>Second</Text>
              </ViewNativeComponent>
            </Text>
          </View>,
        );
      });

      const colFirst = nullthrows(colFirstRef.current).getBoundingClientRect();
      const colSecond = nullthrows(
        colSecondRef.current,
      ).getBoundingClientRect();
      expect(colFirst.width).toBeGreaterThan(0);
      expect(colSecond.width).toBeGreaterThan(0);
      expect(colSecond.top).toBeGreaterThan(colFirst.top);
      expect(colSecond.top).toBeGreaterThanOrEqual(colFirst.bottom - 0.5);

      const rowFirst = nullthrows(rowFirstRef.current).getBoundingClientRect();
      const rowSecond = nullthrows(
        rowSecondRef.current,
      ).getBoundingClientRect();
      expect(rowFirst.width).toBeGreaterThan(0);
      expect(rowSecond.width).toBeGreaterThan(0);
      expect(rowSecond.left).toBeGreaterThan(rowFirst.left);
      expect(rowSecond.left).toBeGreaterThanOrEqual(rowFirst.right - 0.5);

      root.destroy();
    });

    it('updates and removes inner Text under ViewNativeComponent inside Text', () => {
      const viewRef = createRef<HostInstance>();
      const emptyWrapperRef = createRef<HostInstance>();
      const root = Fantom.createRoot({viewportWidth: 300, viewportHeight: 300});

      Fantom.runTask(() => {
        root.render(
          <View>
            <Text>
              Outer{' '}
              <ViewNativeComponent ref={viewRef} collapsable={false}>
                <Text>Short</Text>
              </ViewNativeComponent>
            </Text>
            <Text>
              Outer <View ref={emptyWrapperRef} collapsable={false} />
            </Text>
          </View>,
        );
      });

      const shortWidth = nullthrows(viewRef.current).getBoundingClientRect()
        .width;
      const emptyWidth = nullthrows(
        emptyWrapperRef.current,
      ).getBoundingClientRect().width;
      expect(shortWidth).toBeGreaterThan(emptyWidth);

      Fantom.runTask(() => {
        root.render(
          <View>
            <Text>
              Outer{' '}
              <ViewNativeComponent ref={viewRef} collapsable={false}>
                <Text>Much longer text content</Text>
              </ViewNativeComponent>
            </Text>
            <Text>
              Outer <View ref={emptyWrapperRef} collapsable={false} />
            </Text>
          </View>,
        );
      });

      const longWidth = nullthrows(viewRef.current).getBoundingClientRect()
        .width;
      expect(longWidth).toBeGreaterThan(shortWidth);

      Fantom.runTask(() => {
        root.render(
          <View>
            <Text>
              Outer <ViewNativeComponent ref={viewRef} collapsable={false} />
            </Text>
            <Text>
              Outer <View ref={emptyWrapperRef} collapsable={false} />
            </Text>
          </View>,
        );
      });

      expect(nullthrows(viewRef.current).getBoundingClientRect().width).toBe(
        emptyWidth,
      );

      root.destroy();
    });

    it('handles deeply nested Views and inline Views inside inner Text', () => {
      const deepRef = createRef<HostInstance>();
      const nestedAttachmentRef = createRef<HostInstance>();
      const root = Fantom.createRoot({viewportWidth: 300, viewportHeight: 300});

      Fantom.runTask(() => {
        root.render(
          <Text>
            Outer{' '}
            <ViewNativeComponent collapsable={false}>
              <ViewNativeComponent ref={deepRef} collapsable={false}>
                <Text>
                  Hello{' '}
                  <ViewNativeComponent
                    ref={nestedAttachmentRef}
                    collapsable={false}
                    style={{width: 24, height: 16}}
                  />{' '}
                  <Text style={{fontWeight: 'bold'}}>World</Text>
                </Text>
              </ViewNativeComponent>
            </ViewNativeComponent>
          </Text>,
        );
      });

      const bounds = nullthrows(deepRef.current).getBoundingClientRect();
      expect(bounds.width).toBeGreaterThan(24);
      expect(bounds.height).toBeGreaterThanOrEqual(16);

      const attachmentBounds = nullthrows(
        nestedAttachmentRef.current,
      ).getBoundingClientRect();
      expect(attachmentBounds.width).toBeCloseTo(24, 1);
      expect(attachmentBounds.height).toBeCloseTo(16, 1);

      root.destroy();
    });

    it('clamps nested Text with numberOfLines and ellipsizeMode', () => {
      const clampedRef = createRef<HostInstance>();
      const unclampedRef = createRef<HostInstance>();
      const wrapperClampedRef = createRef<HostInstance>();
      const root = Fantom.createRoot({viewportWidth: 300, viewportHeight: 300});

      Fantom.runTask(() => {
        root.render(
          <View>
            <Text>
              Outer{' '}
              <ViewNativeComponent
                ref={clampedRef}
                collapsable={false}
                style={{width: 60}}>
                <Text numberOfLines={1} ellipsizeMode="tail">
                  one two three four five six seven eight
                </Text>
              </ViewNativeComponent>
            </Text>
            <Text>
              Outer{' '}
              <ViewNativeComponent
                ref={unclampedRef}
                collapsable={false}
                style={{width: 60}}>
                <Text>one two three four five six seven eight</Text>
              </ViewNativeComponent>
            </Text>
            <Text>
              Outer{' '}
              <View
                ref={wrapperClampedRef}
                collapsable={false}
                style={{width: 60}}>
                <Text numberOfLines={1} ellipsizeMode="tail">
                  one two three four five six seven eight
                </Text>
              </View>
            </Text>
          </View>,
        );
      });

      const clampedHeight = nullthrows(
        clampedRef.current,
      ).getBoundingClientRect().height;
      const unclampedHeight = nullthrows(
        unclampedRef.current,
      ).getBoundingClientRect().height;
      const wrapperHeight = nullthrows(
        wrapperClampedRef.current,
      ).getBoundingClientRect().height;

      expect(clampedHeight).toBeGreaterThan(0);
      expect(clampedHeight).toBeLessThan(unclampedHeight);
      expect(clampedHeight).toBeCloseTo(wrapperHeight, 1);

      root.destroy();
    });

    it('forwards onTextLayout for Text inside ViewNativeComponent inside Text', () => {
      const events: Array<ReadonlyArray<{readonly text: string, ...}>> = [];
      const root = Fantom.createRoot({viewportWidth: 300, viewportHeight: 300});

      const renderWithWidth = (width: number, numberOfLines?: number) => {
        Fantom.runTask(() => {
          root.render(
            <Text>
              Outer{' '}
              <ViewNativeComponent collapsable={false} style={{width}}>
                <Text
                  numberOfLines={numberOfLines}
                  onTextLayout={event => {
                    events.push(event.nativeEvent.lines);
                  }}>
                  one two three four five six seven eight nine ten
                </Text>
              </ViewNativeComponent>
            </Text>,
          );
        });
        Fantom.flushAllNativeEvents();
      };

      renderWithWidth(80);
      expect(events.length).toBe(1);
      const wrappedLines = events[0];
      expect(wrappedLines.length).toBeGreaterThan(2);
      expect(wrappedLines.map(line => line.text).join('')).toContain('one');

      // Re-rendering with unchanged layout does not re-dispatch onTextLayout.
      renderWithWidth(80);
      expect(events.length).toBe(1);

      // Clamping via numberOfLines updates onTextLayout with clamped lines.
      renderWithWidth(80, 2);
      expect(events.length).toBe(2);
      expect(events[1].length).toBe(2);

      // Widening re-wraps and dispatches updated line measurements.
      renderWithWidth(260);
      expect(events.length).toBe(3);
      expect(events[2].length).toBeLessThan(wrappedLines.length);

      root.destroy();
    });

    it('does not clamp or fire onTextLayout for a plain Text nested directly inside Text', () => {
      const outerRef = createRef<HostInstance>();
      const singleLineRef = createRef<HostInstance>();
      const onInnerTextLayout = jest.fn();
      const root = Fantom.createRoot({viewportWidth: 300, viewportHeight: 300});

      Fantom.runTask(() => {
        root.render(
          <View>
            <Text ref={singleLineRef}>a b</Text>
            <Text ref={outerRef}>
              a
              <Text numberOfLines={1} onTextLayout={onInnerTextLayout}>
                {'b\nc\nd'}
              </Text>
            </Text>
          </View>,
        );
      });
      Fantom.flushAllNativeEvents();

      const singleHeight = nullthrows(
        singleLineRef.current,
      ).getBoundingClientRect().height;
      const outerHeight = nullthrows(outerRef.current).getBoundingClientRect()
        .height;
      expect(outerHeight).toBeGreaterThan(singleHeight * 2);
      expect(onInnerTextLayout).not.toHaveBeenCalled();

      root.destroy();
    });
  });
}

describe('View inside Text', () => {
  it('uses the native View export only when both shouldUseNativeViewComponent and enableStringChildren are enabled', () => {
    const expectNativeView =
      ReactNativeFeatureFlags.shouldUseNativeViewComponent() &&
      ReactNativeFeatureFlags.enableStringChildren();

    expect(typeof View).toBe(expectNativeView ? 'string' : 'function');

    let seenAncestor: ?boolean = null;
    function ContextProbe() {
      seenAncestor = useContext(TextAncestorContext);
      return null;
    }

    const root = Fantom.createRoot({viewportWidth: 300, viewportHeight: 300});
    Fantom.runTask(() => {
      root.render(
        <Text>
          Outer{' '}
          <View collapsable={false}>
            <ContextProbe />
          </View>
        </Text>,
      );
    });

    // When the JS wrapper is active (including when enableStringChildren is off
    // while shouldUseNativeViewComponent is on), TextAncestorContext is reset
    // to false; when the native export is active, it stays true.
    expect(seenAncestor).toBe(expectNativeView);

    root.destroy();
  });

  it('measures and renders View inside Text identically with and without the JS wrapper', () => {
    const viewRef = createRef<HostInstance>();
    const innerTextRef = createRef<HostInstance>();
    const root = Fantom.createRoot({viewportWidth: 300, viewportHeight: 300});

    Fantom.runTask(() => {
      root.render(
        <Text style={{fontSize: 32}}>
          Outer{' '}
          <View ref={viewRef} collapsable={false}>
            <Text ref={innerTextRef}>Inner</Text>
          </View>
        </Text>,
      );
    });

    const viewBounds = nullthrows(viewRef.current).getBoundingClientRect();
    expect(viewBounds.width).toBeGreaterThan(0);
    expect(viewBounds.height).toBeGreaterThan(0);
    expect(viewBounds.height).toBeLessThan(32);

    const textBounds = nullthrows(innerTextRef.current).getBoundingClientRect();
    expect(textBounds.width).toBeGreaterThan(0);
    expect(textBounds.height).toBeGreaterThan(0);

    root.destroy();
  });

  it('honors numberOfLines on Text inside View inside Text', () => {
    const clampedRef = createRef<HostInstance>();
    const unclampedRef = createRef<HostInstance>();
    const singleLineRef = createRef<HostInstance>();
    const root = Fantom.createRoot({viewportWidth: 300, viewportHeight: 300});

    Fantom.runTask(() => {
      root.render(
        <View>
          <Text>
            Outer{' '}
            <View ref={singleLineRef} collapsable={false}>
              <Text>Line 1</Text>
            </View>
          </Text>
          <Text>
            Outer{' '}
            <View ref={clampedRef} collapsable={false}>
              <Text numberOfLines={1} ellipsizeMode="tail">
                {'Line 1\nLine 2\nLine 3'}
              </Text>
            </View>
          </Text>
          <Text>
            Outer{' '}
            <View ref={unclampedRef} collapsable={false}>
              <Text>{'Line 1\nLine 2\nLine 3'}</Text>
            </View>
          </Text>
        </View>,
      );
    });

    const singleHeight = nullthrows(
      singleLineRef.current,
    ).getBoundingClientRect().height;
    const clampedHeight = nullthrows(clampedRef.current).getBoundingClientRect()
      .height;
    const unclampedHeight = nullthrows(
      unclampedRef.current,
    ).getBoundingClientRect().height;

    expect(clampedHeight).toBeCloseTo(singleHeight, 1);
    expect(unclampedHeight).toBeGreaterThan(clampedHeight * 2);

    root.destroy();
  });

  it('forwards onTextLayout on Text inside View inside Text', () => {
    const events: Array<ReadonlyArray<{readonly text: string, ...}>> = [];
    const root = Fantom.createRoot({viewportWidth: 300, viewportHeight: 300});

    Fantom.runTask(() => {
      root.render(
        <Text>
          Outer{' '}
          <View collapsable={false} style={{width: 80}}>
            <Text
              numberOfLines={2}
              onTextLayout={event => {
                events.push(event.nativeEvent.lines);
              }}>
              one two three four five six seven eight nine ten
            </Text>
          </View>
        </Text>,
      );
    });
    Fantom.flushAllNativeEvents();

    expect(events.length).toBe(1);
    expect(events[0].length).toBe(2);

    root.destroy();
  });

  it('keeps sibling Texts on separate lines in a display:block View inside Text', () => {
    const singleLineRef = createRef<HostInstance>();
    const blockRef = createRef<HostInstance>();
    const root = Fantom.createRoot({viewportWidth: 300, viewportHeight: 300});

    Fantom.runTask(() => {
      root.render(
        <View>
          <Text>
            Outer{' '}
            <View
              ref={singleLineRef}
              collapsable={false}
              style={{display: 'block', width: 200}}>
              <Text>First</Text>
            </View>
          </Text>
          <Text>
            Outer{' '}
            <View
              ref={blockRef}
              collapsable={false}
              style={{display: 'block', width: 200}}>
              <Text>First</Text>
              <Text>Second</Text>
            </View>
          </Text>
        </View>,
      );
    });

    const singleBounds = nullthrows(
      singleLineRef.current,
    ).getBoundingClientRect();
    const blockBounds = nullthrows(blockRef.current).getBoundingClientRect();
    expect(blockBounds.height).toBeGreaterThan(singleBounds.height * 1.5);

    root.destroy();
  });
});

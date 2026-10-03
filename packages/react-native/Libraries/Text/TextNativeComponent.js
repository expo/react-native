/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @flow strict-local
 * @format
 */

import type {HostComponent} from '../../src/private/types/HostComponent';
import type {ProcessedColorValue} from '../StyleSheet/processColor';
import type {GestureResponderEvent} from '../Types/CoreEventTypes';
import type {TextProps} from './TextProps';

import {enablePreparedTextLayout} from '../../src/private/featureflags/ReactNativeFeatureFlags';
import {createViewConfig} from '../NativeComponent/ViewConfig';
import UIManager from '../ReactNative/UIManager';
import createReactNativeComponentClass from '../Renderer/shims/createReactNativeComponentClass';

export type NativeTextProps = Readonly<{
  ...TextProps,
  isHighlighted?: ?boolean,
  selectionColor?: ?ProcessedColorValue,
  onClick?: ?(event: GestureResponderEvent) => unknown,
  // This is only needed for platforms that optimize text hit testing, e.g.,
  // react-native-windows. It can be used to only hit test virtual text spans
  // that have pressable events attached to them.
  isPressable?: ?boolean,
  // Marks virtual <Text> rendered by Text.js so a display:block View container
  // keeps it in its own anonymous block box (matching ParagraphShadowNode)
  // while raw NativeVirtualText stays inline.
  isBlockInContainer?: ?boolean,
}>;

const textViewConfig = {
  // <Text> is an inheritance boundary by default — old React Native's
  // isolation semantics, expressed in the web's own vocabulary as a
  // user-agent `all: initial` declaration, carried natively by
  // ParagraphShadowNode's UACascadeBoundary trait (css-cascade-4 §3.2).
  // Authors opt into web-style inheritance from ancestor elements with
  // `style={{all: 'unset'}}`; see text-inheritance-boundaries.md.
  validAttributes: {
    isHighlighted: true,
    isPressable: true,
    numberOfLines: true,
    ellipsizeMode: true,
    allowFontScaling: true,
    dynamicTypeRamp: true,
    maxFontSizeMultiplier: true,
    disabled: true,
    selectable: true,
    selectionColor: true,
    adjustsFontSizeToFit: true,
    minimumFontScale: true,
    textBreakStrategy: true,
    onTextLayout: true,
    dataDetectorType: true,
    android_hyphenationFrequency: true,
    lineBreak: true,
    wordBreak: true,
    lineBreakStrategyIOS: true,
  },
  directEventTypes: {
    topTextLayout: {
      registrationName: 'onTextLayout',
    },
  },
  uiViewClassName: 'RCTText',
} as const;

const virtualTextViewConfig = {
  validAttributes: {
    ellipsizeMode: true,
    isBlockInContainer: true,
    isHighlighted: true,
    isPressable: true,
    maxFontSizeMultiplier: true,
    numberOfLines: true,
    onTextLayout: true,
    selectable: true,
  },
  directEventTypes: {
    topTextLayout: {
      registrationName: 'onTextLayout',
    },
  },
  uiViewClassName: 'RCTVirtualText',
} as const;

/**
 * `NativeText` is an internal React Native host component, and is exported to
 * provide lower-level access for libraries.
 *
 * @warning `<unstable_NativeText>` provides no semver guarantees and is not
 *   intended to be used in app code. Please use
 *   [`<Text>`](https://reactnative.dev/docs/text) instead.
 */
// Additional note: Our long term plan is to reduce the overhead of the <Text>
// and <View> wrappers so that we no longer have any reason to export these APIs.
export const NativeText: HostComponent<NativeTextProps> =
  createReactNativeComponentClass(
    'RCTText',
    () => createViewConfig(textViewConfig),
    // $FlowFixMe[unclear-type]
  ) as any;

export const NativeVirtualText: HostComponent<NativeTextProps> =
  global.RN$Bridgeless !== true &&
  !UIManager.hasViewManagerConfig('RCTVirtualText')
    ? NativeText
    : (createReactNativeComponentClass(
        'RCTVirtualText',
        () => createViewConfig(virtualTextViewConfig),
        // $FlowFixMe[unclear-type]
      ) as any);

export const NativeSelectableText: HostComponent<NativeTextProps> =
  enablePreparedTextLayout()
    ? (createReactNativeComponentClass(
        'RCTSelectableText',
        () =>
          createViewConfig({
            ...textViewConfig,
            uiViewClassName: 'RCTSelectableText',
          }),
        // $FlowFixMe[unclear-type]
      ) as any)
    : NativeText;

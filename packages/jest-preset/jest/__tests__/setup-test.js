/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @flow strict
 * @format
 */

const NativeExceptionsManager = jest.requireMock(
  'react-native/Libraries/Core/NativeExceptionsManager',
).default;

test('NativeAnimatedHelper is a mock', () => {
  const consoleWarn = jest.spyOn(console, 'warn').mockImplementation(() => {});

  try {
    const NativeAnimatedHelper: {
      assertNativeAnimatedModule: () => void,
      nativeEventEmitter: {addListener: () => void},
      shouldUseNativeDriver: () => boolean,
    } = jest.requireMock(
      'react-native/src/private/animated/NativeAnimatedHelper',
    ).default;

    expect(
      jest.isMockFunction(NativeAnimatedHelper.assertNativeAnimatedModule),
    ).toBe(true);
    expect(NativeAnimatedHelper.nativeEventEmitter).toBeDefined();
    expect(
      jest.isMockFunction(NativeAnimatedHelper.shouldUseNativeDriver),
    ).toBe(false);
    expect(consoleWarn).not.toHaveBeenCalled();
  } finally {
    consoleWarn.mockRestore();
  }
});

test('NativeExceptionsManager is a mock', () => {
  expect(jest.isMockFunction(NativeExceptionsManager.reportException)).toBe(
    true,
  );
});

test('native component mocks work with a partial react-native mock', () => {
  jest.isolateModules(() => {
    jest.doMock('react-native', () => ({}));

    expect(() => {
      jest.requireActual<unknown>('../RefreshControlMock');
      jest.requireActual<unknown>('../mocks/RefreshControl');
      jest.requireActual<unknown>('../mocks/ScrollView');
    }).not.toThrow();
  });
});

test.each([
  [false, true],
  [true, true],
  [true, false],
])(
  'View mock preserves View name and MockNativeMethods when shouldUseNativeViewComponent=%s and enableStringChildren=%s',
  (shouldUseNativeViewComponent, enableStringChildren) => {
    jest.isolateModules(() => {
      const ReactNativeFeatureFlags = jest.requireActual<{
        override: (overrides: {
          enableStringChildren: () => boolean,
          shouldUseNativeViewComponent: () => boolean,
        }) => void,
      }>('react-native/src/private/featureflags/ReactNativeFeatureFlags');
      ReactNativeFeatureFlags.override({
        enableStringChildren: () => enableStringChildren,
        shouldUseNativeViewComponent: () => shouldUseNativeViewComponent,
      });

      const MockedView = jest.requireActual<{
        default: {
          displayName?: ?string,
          name: string,
          prototype: {measure?: unknown},
          [key: string]: unknown,
        },
      }>('../mocks/View').default;

      expect(MockedView.displayName).toBe('View');
      expect(MockedView.name).toBe('View');
      expect(typeof MockedView.prototype.measure).toBe('function');
      expect(MockedView['0']).toBeUndefined();
    });
  },
);

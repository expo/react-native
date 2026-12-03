# @expo/react-native-stylex

StyleX for React Native's New Architecture. A Babel plugin compiles `stylex.create()`, `defineVars()`, `createTheme()` and `keyframes()` into per-module tables; the runtime registers each module's table natively in one call; `stylex.props()` returns one integer handle that Fabric parses into the view's props; and interaction states, custom properties, media and container queries and markers resolve natively in the commit and on native input, without a React render.

## Install

The package needs a React Native build with the generic hooks it installs through (see `PACKAGING.md` in the work that produced it): `UIManager::setPropsHook`, the `nativeStyle` attribute every host component passes to native code, and parse-time layers in `RawProps`.

```js
// babel.config.js
module.exports = {
  presets: ['module:@react-native/babel-preset'],
  plugins: ['@expo/react-native-stylex/babel'],
};
```

```js
// metro.config.js
const {withStyleX} = require('@expo/react-native-stylex/metro');
const {getDefaultConfig} = require('@react-native/metro-config');

module.exports = withStyleX(getDefaultConfig(__dirname));
```

Code imports `@stylexjs/stylex`, which Metro resolves to this package's runtime. On iOS, CocoaPods links `ExpoReactNativeStyleX` and codegen registers the `StyleX` module (`codegenConfig.ios.modulesProvider`). On Android, `react-native.config.js` declares the C++ module for autolinking (`cpp/CMakeLists.txt`, `StyleXModule.h`); that path has not been built yet.

## Layout

- `src/`: the runtime (`StyleX.js`), the compiler (`compile.js`, `babel-plugin.js`), the JSX runtime for intrinsic elements, and the module spec (`NativeStyleX.js`).
- `cpp/`: the native resolver (`NativeStyle*`), its registry of compiled styles, and the C++ TurboModule (`StyleXModule`) whose `install()` connects them to the UIManager.
- `ios/`: the module provider codegen lists.
- `conformance/`: the corpus compared against Chrome, and the Chrome oracle.
- `fantom/__tests__/`: integration tests, run with React Native's Fantom.

/**
 * The package's C++ TurboModule (`cpp/StyleXModule.cpp`).
 *
 * @flow strict-local
 * @format
 */

import type {TurboModule} from 'react-native';

import {TurboModuleRegistry} from 'react-native';

export interface Spec extends TurboModule {
  // Connects the native style primitives to the runtime's UIManager, once per
  // runtime, and returns the functions this runtime calls; null without Fabric
  readonly install: () => ?Object;
}

export default TurboModuleRegistry.get<Spec>('StyleX') as ?Spec;

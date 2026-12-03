/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#import <Foundation/Foundation.h>
#import <ReactCommon/RCTTurboModule.h>

#import "StyleXModule.h"

/*
 * Gives React Native's TurboModule manager the package's C++ module. Codegen
 * lists it in the app's module providers from `codegenConfig.ios.modulesProvider`.
 */
@interface RNStyleXModuleProvider : NSObject <RCTModuleProvider>
@end

@implementation RNStyleXModuleProvider

- (std::shared_ptr<facebook::react::TurboModule>)getTurboModule:
    (const facebook::react::ObjCTurboModule::InitParams &)params
{
  return std::make_shared<facebook::react::StyleXModule>(params.jsInvoker);
}

@end

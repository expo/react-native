/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#import "SceneDelegate.h"

#import "NativeExampleViews/FlexibleSizeExampleView.h"
#import "NativeExampleViews/UpdatePropertiesExampleView.h"

#import <React/RCTBundleURLProvider.h>
#import <React/RCTConstants.h>
#import <React/RCTDefines.h>
#import <React/RCTLinkingManager.h>
#import <React/RCTSurfaceHostingProxyRootView.h>
#import <ReactCommon/RCTSampleTurboModule.h>
#import <ReactCommon/RCTTurboModuleManager.h>

#import <NativeCxxModuleExample/NativeCxxModuleExample.h>
#ifndef RN_DISABLE_OSS_PLUGIN_HEADER
#import <RNTMyNativeViewComponentView.h>
#endif

#if __has_include(<ReactAppDependencyProvider/RCTAppDependencyProvider.h>)
#import <ReactAppDependencyProvider/RCTAppDependencyProvider.h>
#endif

#if RCT_DEV_MENU
#import <React/RCTDevMenu.h>
#endif

// Expo modules, for the DOM element catalog's SDK-backed elements (<img> is
// expo-image). The tester bootstraps the module runtime itself in
// host:didInitializeRuntime: below — the lines Expo's own ExpoReactNativeFactory
// would run — so it needs none of Expo's AppDelegate machinery.
#if __has_include("ExpoModulesCore-Swift.h") || __has_include(<ExpoModulesCore/ExpoModulesCore-Swift.h>)
#define RNTESTER_USE_EXPO_MODULES 1
#import <ExpoModulesCore/EXHostWrapper.h>
#import <ExpoModulesCore/EXAppDefines.h>
#import <ExpoModulesCore/EXReactSchedulerDispatch.h>
#import <react/renderer/runtimescheduler/RuntimeSchedulerBinding.h>
#if __has_include(<ExpoModulesCore/ExpoModulesCore-Swift.h>)
#import <ExpoModulesCore/ExpoModulesCore-Swift.h>
#else
#import "ExpoModulesCore-Swift.h"
#endif
#else
#define RNTESTER_USE_EXPO_MODULES 0
#warning "RNTester: ExpoModulesCore headers not found — expo-backed elements will use fallbacks"
#endif

#import <RNTesterFeatureFlags/RNTesterFeatureFlags.h>

#import <memory>

static NSString *const kBundlePath = @"js/RNTesterApp.ios";

#if RNTESTER_USE_EXPO_MODULES
// Expo's EXAppDefinesLoader, which is in the `expo` pod this app leaves out: the
// build's defines, loaded when the binary loads, before an Expo module reads them.
// An Expo SwiftUI view reads APP_RCT_DEV when it is created.
@interface RNTesterExpoAppDefinesLoader : NSObject
@end

@implementation RNTesterExpoAppDefinesLoader

+ (void)load
{
  [EXAppDefines load:@{
#if DEBUG
    @"APP_DEBUG" : @(YES),
#else
    @"APP_DEBUG" : @(NO),
#endif
    @"APP_RCT_DEBUG" : @(RCT_DEBUG),
    @"APP_RCT_DEV" : @(RCT_DEV),
#if RCT_NEW_ARCH_ENABLED
    @"APP_NEW_ARCH_ENABLED" : @(YES),
#else
    @"APP_NEW_ARCH_ENABLED" : @(NO),
#endif
  }];
}

@end
#endif

#import <React/EXPKeyboardTrace.h>

/*
 * The touch trace's own menu, on a two-finger double-tap.
 *
 * A gesture rather than the dev menu because the build that matters is the one
 * on a phone: `RCTDevMenu` is compiled out of Release, and an intermittent
 * scroll failure is reported from ordinary use, not from a debug session.
 *
 * CLEAR is the whole design. The first version of this was going to decide for
 * itself which touch sequences were interesting — keep the ones where a finger
 * moved and the list did not — and throw the rest away. The reporter asked for
 * a button instead: "there's no chance that inferring ends up dropping data we
 * care about." A ring buffer bounds VOLUME, which is a fact about memory; only
 * a person can bound RELEVANCE, and they do it by clearing right before making
 * the bug happen.
 */
@implementation SceneDelegate

- (NSDictionary *)prepareInitialProps
{
  NSMutableDictionary *initProps = [NSMutableDictionary dictionary];
  NSString *routeUri = [[NSUserDefaults standardUserDefaults] stringForKey:@"route"];
  if (routeUri != nil) {
    // `-route Grid` opens the module; `-route Grid/autofill` opens one example
    // within it. The "Example" suffix belongs to the MODULE key only, so it is
    // appended to the first path segment rather than to the whole string —
    // otherwise an example key would come out as "…/autofillExample" and fail
    // to resolve. This is what makes a single example addressable for
    // screenshots without driving the UI.
    NSRange separator = [routeUri rangeOfString:@"/"];
    if (separator.location == NSNotFound) {
      initProps[@"exampleFromAppetizeParams"] = [NSString stringWithFormat:@"rntester://example/%@Example", routeUri];
    } else {
      NSString *moduleKey = [routeUri substringToIndex:separator.location];
      NSString *exampleKey = [routeUri substringFromIndex:separator.location + 1];
      initProps[@"exampleFromAppetizeParams"] =
          [NSString stringWithFormat:@"rntester://example/%@Example/%@", moduleKey, exampleKey];
    }
  }
  return [initProps copy];
}

- (void)scene:(UIScene *)scene
    willConnectToSession:(UISceneSession *)session
                 options:(UISceneConnectionOptions *)connectionOptions
{
  if (![scene isKindOfClass:[UIWindowScene class]]) {
    return;
  }

#if __has_include(<ReactAppDependencyProvider/RCTAppDependencyProvider.h>)
  self.dependencyProvider = [[RCTAppDependencyProvider alloc] init];
#endif

  // Enable W3C Pointer Events so DOM-style pointer/click events (and the DOM
  // event/target APIs) dispatch — required for text children's inline elements
  // to handle click events like the web (text-children demo).
  RCTSetDispatchW3CPointerEvents(YES);

  self.reactNativeFactory = [[RCTReactNativeFactory alloc] initWithDelegate:self releaseLevel:[self releaseLevel]];

  // The factory just installed the OSS-Stable feature-flag provider (a plain
  // `override` here — before or after — would throw on double-override), so
  // replace it via the sanctioned escape hatch with our subclass that also
  // enables the native Yoga block formatting context for the demo. Runs
  // before startReactNative below, which is what starts reading flags.
  RNTesterOverrideFeatureFlags();

  auto *windowScene = (UIWindowScene *)scene;
  self.window = [[UIWindow alloc] initWithWindowScene:windowScene];

  NSMutableDictionary *initialProps = [[self prepareInitialProps] mutableCopy];
  NSURL *initialURL = connectionOptions.URLContexts.anyObject.URL;
  if (initialURL != nil) {
    initialProps[@"exampleFromAppetizeParams"] = initialURL.absoluteString;
  }

  [self.reactNativeFactory startReactNativeWithModuleName:@"RNTesterApp"
                                                 inWindow:self.window
                                        initialProperties:initialProps
                                        connectionOptions:connectionOptions];

#if RCT_DEV_MENU
  RCTDevMenuConfiguration *devMenuConfiguration = [[RCTDevMenuConfiguration alloc] initWithDevMenuEnabled:true
                                                                                      shakeGestureEnabled:true
                                                                                 keyboardShortcutsEnabled:true];
  [self.reactNativeFactory setDevMenuConfiguration:devMenuConfiguration];
#endif

  [EXPKeyboardTrace start];
  EXPKeyboardTrace.touchTracing = YES;

  UITapGestureRecognizer *dump = [[UITapGestureRecognizer alloc] initWithTarget:self
                                                                         action:@selector(_showTouchTraceMenu:)];
  dump.numberOfTouchesRequired = 2;
  dump.numberOfTapsRequired = 2;
  // Takes nothing: the app under test is the thing being diagnosed, and a
  // diagnostic that swallows touches changes the behaviour it is watching.
  dump.cancelsTouchesInView = NO;
  dump.delaysTouchesBegan = NO;
  dump.delaysTouchesEnded = NO;
  [self.window addGestureRecognizer:dump];
}

- (void)_showTouchTraceMenu:(UIGestureRecognizer *)recognizer
{
  NSString *trace = [EXPKeyboardTrace dump];
  const NSUInteger lines = [trace componentsSeparatedByString:@"\n"].count;
  UIAlertController *menu =
      [UIAlertController alertControllerWithTitle:@"Touch trace"
                                          message:[NSString stringWithFormat:@"%lu lines", (unsigned long)lines]
                                   preferredStyle:UIAlertControllerStyleAlert];
  [menu addAction:[UIAlertAction actionWithTitle:@"Copy"
                                           style:UIAlertActionStyleDefault
                                         handler:^(UIAlertAction *_Nonnull action) {
                                           UIPasteboard.generalPasteboard.string = trace;
                                         }]];
  // Clear, then go and make it happen: everything after this is the report.
  [menu addAction:[UIAlertAction actionWithTitle:@"Clear"
                                           style:UIAlertActionStyleDestructive
                                         handler:^(UIAlertAction *_Nonnull action) {
                                           [EXPKeyboardTrace start];
                                           EXPKeyboardTrace.touchTracing = YES;
                                         }]];
  [menu addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
  [self.window.rootViewController presentViewController:menu animated:YES completion:nil];
}

- (RCTReleaseLevel)releaseLevel
{
  return RCTReleaseLevel::Stable;
}

- (void)scene:(UIScene *)scene continueUserActivity:(NSUserActivity *)userActivity
{
  [RCTLinkingManager scene:scene continueUserActivity:userActivity];
}

- (void)scene:(UIScene *)scene openURLContexts:(NSSet<UIOpenURLContext *> *)URLContexts
{
  [RCTLinkingManager scene:scene openURLContexts:URLContexts];

  // A scene can receive its URL while JavaScript is still starting, before
  // Linking has an observer. Retain the route in the root props as well.
  NSURL *URL = URLContexts.anyObject.URL;
  UIView *rootView = self.window.rootViewController.view;
  if (URL != nil && [rootView isKindOfClass:[RCTSurfaceHostingProxyRootView class]]) {
    auto *hostingView = (RCTSurfaceHostingProxyRootView *)rootView;
    NSMutableDictionary *properties = [hostingView.appProperties mutableCopy] ?: [NSMutableDictionary dictionary];
    properties[@"exampleFromAppetizeParams"] = URL.absoluteString;
    hostingView.appProperties = properties;
  }
}

- (NSURL *)bundleURL
{
#if DEBUG
  return [[RCTBundleURLProvider sharedSettings] jsBundleURLForBundleRoot:kBundlePath fallbackExtension:nil];
#else
  // Release: load the embedded bundle; RNTester's default always points at
  // Metro, which does not exist for a release benchmark build.
  return [[NSBundle mainBundle] URLForResource:@"main" withExtension:@"jsbundle"];
#endif
}

#if RNTESTER_USE_EXPO_MODULES
// [JS thread] Forwarded by RCTReactNativeFactory from the RCTHost. Creates the
// Expo AppContext, injects `global.expo`, and registers the modules the
// generated ExpoModulesProvider lists — after this, an element whose view
// config names an Expo view (the catalog's <img> → expo-image) resolves like
// any other component.
- (void)host:(RCTHost *)host didInitializeRuntime:(facebook::jsi::Runtime &)runtime
{
  static EXAppContext *appContext;
  appContext = [EXAppContext new];
  // Expo modules dispatch onto the JS thread through React's runtime scheduler,
  // which the handle references weakly, so a task sent after a reload is dropped.
  auto binding = facebook::react::RuntimeSchedulerBinding::getBinding(runtime);
  auto scheduler = binding ? binding->getRuntimeScheduler() : nullptr;
  void *schedulerHandle = expo::createReactSchedulerHandle(scheduler);
  [appContext setRuntime:&runtime
               scheduler:schedulerHandle
                dispatch:schedulerHandle ? reinterpret_cast<const void *>(&expo::dispatchOnReactScheduler) : nullptr];
  [appContext setHostWrapper:[[EXHostWrapper alloc] initWithHost:host]];
  [appContext registerNativeModules];
}
#endif

- (std::shared_ptr<facebook::react::TurboModule>)getTurboModule:(const std::string &)name
                                                      jsInvoker:(std::shared_ptr<facebook::react::CallInvoker>)jsInvoker
{
  if (name == facebook::react::NativeCxxModuleExample::kModuleName) {
    return std::make_shared<facebook::react::NativeCxxModuleExample>(jsInvoker);
  }

  return [super getTurboModule:name jsInvoker:jsInvoker];
}

- (NSArray<id<RCTBridgeModule>> *)extraModulesForBridge:(__unused RCTBridge *)bridge
{
  return @[
    [[FlexibleSizeExampleViewManager alloc] initWithRootViewFactory:self.reactNativeFactory.rootViewFactory],
    [[UpdatePropertiesExampleViewManager alloc] initWithRootViewFactory:self.reactNativeFactory.rootViewFactory],
  ];
}

#ifndef RN_DISABLE_OSS_PLUGIN_HEADER
- (nonnull NSDictionary<NSString *, Class<RCTComponentViewProtocol>> *)thirdPartyFabricComponents
{
  NSMutableDictionary *dict = [super thirdPartyFabricComponents].mutableCopy;
  if (!dict[@"RNTMyNativeView"]) {
    dict[@"RNTMyNativeView"] = NSClassFromString(@"RNTMyNativeViewComponentView");
  }
  if (!dict[@"RNTesterTabsIOS"]) {
    dict[@"RNTesterTabsIOS"] = NSClassFromString(@"RNTesterTabsIOSComponentView");
  }
  if (!dict[@"SampleNativeComponent"]) {
    dict[@"SampleNativeComponent"] = NSClassFromString(@"RCTSampleNativeComponentComponentView");
  }
  return dict;
}
#endif

@end

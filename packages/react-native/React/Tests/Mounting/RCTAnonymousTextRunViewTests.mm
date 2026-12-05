/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#import <React/RCTAnonymousTextRunView.h>
#import <XCTest/XCTest.h>

@interface RCTAnonymousTextRunViewTests : XCTestCase
@end

@implementation RCTAnonymousTextRunViewTests

- (void)testAutoresizingInvalidatesDisplayWithoutNewRunState
{
  UIView *container = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 100, 40)];
  RCTAnonymousTextRunView *view = [[RCTAnonymousTextRunView alloc] initWithFrame:container.bounds];
  [container addSubview:view];
  [view.layer displayIfNeeded];

  container.center = CGPointMake(200, 200);
  XCTAssertFalse(view.layer.needsDisplay);

  container.bounds = CGRectMake(0, 0, 160, 60);
  XCTAssertTrue(CGSizeEqualToSize(view.bounds.size, container.bounds.size));
  XCTAssertTrue(view.layer.needsDisplay);
}

@end

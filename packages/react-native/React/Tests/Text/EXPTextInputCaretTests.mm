/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#import <React/EXPTextInputCaret.h>
#import <XCTest/XCTest.h>

@interface EXPRecordingTextView : UITextView
@property (nonatomic) BOOL simulatesFirstResponder;
@property (nonatomic) NSUInteger inputViewReloads;
@end

@implementation EXPRecordingTextView

- (BOOL)isFirstResponder
{
  return self.simulatesFirstResponder;
}

- (void)reloadInputViews
{
  self.inputViewReloads++;
}

@end

@interface EXPTextInputCaretTests : XCTestCase
@end

@implementation EXPTextInputCaretTests

- (void)testClearingAControlledDocumentDoesNotReloadTheKeyboard
{
  for (NSNumber *quiet in @[ @NO, @YES ]) {
    EXPRecordingTextView *field = [EXPRecordingTextView new];
    field.autocorrectionType = UITextAutocorrectionTypeYes;
    field.text = @"Draft";
    field.simulatesFirstResponder = YES;

    const BOOL owesCorrectionDrop = EXPWriteTextPreservingCaret(field, @"", quiet.boolValue);

    XCTAssertEqualObjects(field.text, @"");
    XCTAssertFalse(owesCorrectionDrop);
    XCTAssertEqual(field.inputViewReloads, 0u);
  }
}

@end

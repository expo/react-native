/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#import <UIKit/UIKit.h>

NS_ASSUME_NONNULL_BEGIN

/**
 * A text input this rule can write to: `UITextInput` for the document, plus the
 * `text` property both `UITextField` and `UITextView` declare and the protocol
 * does not, so `<input>` and `<textarea>` share the write.
 */
@protocol EXPCaretPreservingTextInput <UITextInput>
@property (nonatomic, copy, nullable) NSString *text;
@end

/*
 * Both classes already implement every member; these declare the conformance
 * without adding behaviour.
 */
@interface UITextField (EXPCaretPreservingTextInput) <EXPCaretPreservingTextInput>
@end

@interface UITextView (EXPCaretPreservingTextInput) <EXPCaretPreservingTextInput>
@end

/**
 * Writes `next` into `field`, replacing only the span that differs so the
 * insertion point stays where the user left it. An empty value replaces the
 * whole document.
 *
 * When `quiet` is set, a range edit defers dropping the queued correction.
 * Returns YES when the caller owes that drop after the animation.
 */
BOOL EXPWriteTextPreservingCaret(UIView<EXPCaretPreservingTextInput> *field, NSString *next, BOOL quiet);

/**
 * Drop the autocorrection UIKit has queued against the field's current text.
 *
 * Reloads the input views twice. A whole-document replacement already
 * discards queued corrections, so only range edits need to call this.
 */
void EXPDropPendingCorrection(UIView<UITextInput> *field);

/*
 * THE SEND'S CLEAR IS AN ORDINARY WRITE, and the news is given inline.
 *
 * There used to be an `EXPClearTextQuietly`/`EXPTellInputSystem` pair here that
 * emptied the field with `inputDelegate` detached and handed the news over when
 * the flight finished, to keep ~19ms off the balloon's first frame. Sampling
 * retired it. That cost is `UIKeyboardTaskQueue
 * performTaskOnMainThread:waitUntilDone:` running a KEYPLANE CHANGE — emptying
 * the document puts the caret at a sentence start, the keyboard flips from
 * lowercase to shifted, and that relayouts the input window through Auto
 * Layout. It is not prediction, and none of it is our code.
 *
 * Which means the cost and the autocapitalisation are the SAME EVENT. Deferring
 * the one defers the other, and the bug it produced was visible: "the automatic
 * uppercasing of the keyboard doesn't reset until the bubble reaches its end
 * state", where Messages resets at once.
 *
 * So it is paid where every other app pays it — inline, at the write.
 */

NS_ASSUME_NONNULL_END

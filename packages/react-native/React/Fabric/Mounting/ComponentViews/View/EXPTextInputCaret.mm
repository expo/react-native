/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#import "EXPTextInputCaret.h"

#import "EXPKeyboardTrace.h"

/*
 * Writes `next` into the field while leaving the insertion point where the user
 * would expect it. The caret is change-anchored: only the span that differs is
 * replaced, so a caret outside it does not move. A caret kept at the same index
 * is wrong when text before it changes length, and one kept at a distance from
 * the end (what `RCTTextInputComponentView` does) is wrong for a clamp that
 * truncates the tail. `replaceRange:withText:` rather than assigning `.text`,
 * which replaces the whole document, drops the selection to the end and
 * invalidates every `UITextPosition`; the range edit is the primitive typing
 * uses, so selection, undo and scroll-to-caret stay UIKit's.
 */
/*
 * Drop the autocorrection UIKit has queued, if any.
 *
 * UIKit can apply a queued correction after a range edit, against the range it
 * remembers: type "hi teh", empty the field with a range edit, and "Hitch"
 * appears in it. Replacing the whole document discards the correction without
 * reloading the keyboard, so clearing the field does not call this.
 *
 * Telling the input delegate about a range edit leaves the correction queued.
 * Toggle the autocorrection trait and reload the input views to discard it.
 */
void EXPDropPendingCorrection(UIView<UITextInput> *field)
{
  if (!field.isFirstResponder) {
    return;
  }
  const UITextAutocorrectionType correction = field.autocorrectionType;
  if (correction == UITextAutocorrectionTypeNo) {
    return;
  }
  const CFTimeInterval began = CACurrentMediaTime();
  field.autocorrectionType = UITextAutocorrectionTypeNo;
  [field reloadInputViews];
  field.autocorrectionType = correction;
  [field reloadInputViews];
  [EXPKeyboardTrace record:@"correction dropped %.0fms", (CACurrentMediaTime() - began) * 1000.0];
}

BOOL EXPWriteTextPreservingCaret(UIView<EXPCaretPreservingTextInput> *field, NSString *next, BOOL quiet)
{
  NSString *current = field.text ?: @"";
  if ([current isEqualToString:next]) {
    return NO;
  }

  /*
   * Text being composed is the input method's. Between the first key of a
   * Japanese or Pinyin word and its commit, the field holds MARKED text;
   * replacing it cancels the candidate session and the user loses what they
   * were half way through spelling. So a controlled value that merely differs
   * waits for the commit, which arrives as an ordinary edit a moment later.
   *
   * EMPTY is the exception, because it cannot be an echo of anything being
   * typed: it is the app saying the field is now empty — a composer clearing
   * itself after a send. Dropped, that write never happens again, because the
   * prop does not change; the field keeps the message it just sent, and the
   * next edit reports that text back and puts it in the app's own state. iOS
   * marks text for its inline predictions as well as for an IME, so this is
   * reachable while typing plain English: send while a prediction is showing
   * and the composer will not clear. `unmarkText` finalises the composition the
   * way the platform does, and the write proceeds.
   */
  if (field.markedTextRange != nil) {
    if (next.length > 0) {
      return NO;
    }
    [field unmarkText];
  }

  if (next.length == 0) {
    // Replacing the document clears corrections for its old text. A range edit
    // leaves them queued, where UIKit can apply them to the empty field.
    field.text = next;
    return NO;
  }

  // Not being edited: no insertion point to preserve. `isFirstResponder`, which
  // both backing classes answer, rather than a class's own `isEditing`
  if (!field.isFirstResponder) {
    field.text = next;
    return NO;
  }

  /*
   * The span that differs: common prefix, common suffix, whatever is left
   * between. Boundaries snap to composed character sequences so a surrogate
   * pair or combining mark is never split. A snap may only shrink a common run:
   * two code points can end in the same low surrogate (U+1D44D and U+1F44D), so
   * a one-unit "common suffix" may be half a character the strings do not
   * share, and growing it would swallow the differing high surrogate and
   * discard the controlled value.
   */
  const NSUInteger currentLength = current.length;
  const NSUInteger nextLength = next.length;
  const NSUInteger shorter = MIN(currentLength, nextLength);

  NSUInteger prefix = 0;
  while (prefix < shorter && [current characterAtIndex:prefix] == [next characterAtIndex:prefix]) {
    prefix++;
  }
  if (prefix > 0 && prefix < currentLength) {
    const NSRange composed = [current rangeOfComposedCharacterSequenceAtIndex:prefix];
    if (composed.location < prefix) {
      prefix = composed.location;
    }
  }

  NSUInteger suffix = 0;
  while (suffix < shorter - prefix &&
         [current characterAtIndex:currentLength - 1 - suffix] == [next characterAtIndex:nextLength - 1 - suffix]) {
    suffix++;
  }
  if (suffix > 0 && suffix < currentLength) {
    const NSUInteger boundary = currentLength - suffix;
    const NSRange composed = [current rangeOfComposedCharacterSequenceAtIndex:boundary];
    if (composed.location != boundary) {
      // The suffix starts inside a sequence; move the boundary past it so the
      // whole character falls inside the replaced span
      suffix = currentLength - (composed.location + composed.length);
    }
  }

  /*
   * Both snaps only shrink, so `prefix + suffix` stays within the loops' bound;
   * asserted because these lengths are unsigned and an overlap would wrap.
   */
  if (prefix + suffix > shorter) {
    suffix = shorter - prefix;
  }

  const NSUInteger replacedLength = currentLength - prefix - suffix;
  const NSUInteger insertedLength = nextLength - prefix - suffix;

  UITextPosition *start = [field positionFromPosition:field.beginningOfDocument offset:(NSInteger)prefix];
  UITextPosition *end = start != nil ? [field positionFromPosition:start offset:(NSInteger)replacedLength] : nil;
  UITextRange *range = (start != nil && end != nil) ? [field textRangeFromPosition:start toPosition:end] : nil;
  if (range == nil) {
    // The offsets did not resolve — fall back rather than leave the field
    // showing text the state has already rejected. A whole-document assignment
    // takes the queued correction with it, so nothing is owed.
    field.text = next;
    return NO;
  }

  /*
   * `replaceRange:withText:` leaves the caret at the end of what it wrote,
   * which is wrong for a write the user did not perform, and UIKit offers no
   * "replace but leave the selection alone", so the selection is read before
   * the edit and placed after it. A position before the changed span does not
   * move, one after it shifts by the length difference, and one inside it goes
   * to the end of the replacement. Both ends of a range map the same way, so a
   * selection stays a selection.
   */
  const NSInteger delta = (NSInteger)insertedLength - (NSInteger)replacedLength;
  const NSInteger spanStart = (NSInteger)prefix;
  const NSInteger spanEnd = spanStart + (NSInteger)replacedLength;
  UITextRange *selection = field.selectedTextRange;
  NSInteger selStart = -1;
  NSInteger selEnd = -1;
  if (selection != nil) {
    selStart = [field offsetFromPosition:field.beginningOfDocument toPosition:selection.start];
    selEnd = [field offsetFromPosition:field.beginningOfDocument toPosition:selection.end];
  }

  /*
   * Tell the input delegate about the programmatic change. UIKit can still
   * apply a correction queued against the original range.
   */
  [field.inputDelegate textWillChange:field];
  [field replaceRange:range withText:[next substringWithRange:NSMakeRange(prefix, insertedLength)]];
  [field.inputDelegate textDidChange:field];

  // And whatever correction was queued against the words this write replaced —
  // unless the host is mid-animation, in which case the drop is OWED rather
  // than skipped: it rebuilds the keyboard, and there is no frame of a send
  // that can afford it.
  BOOL owesDrop = NO;
  if (replacedLength > 0) {
    if (quiet) {
      owesDrop = YES;
    } else {
      EXPDropPendingCorrection(field);
    }
  }

  if (selStart < 0) {
    return owesDrop;
  }
  const auto mapOffset = [&](NSInteger offset) -> NSInteger {
    if (offset <= spanStart) {
      return offset;
    }
    if (offset >= spanEnd) {
      return offset + delta;
    }
    return spanStart + (NSInteger)insertedLength;
  };
  const NSInteger length = (NSInteger)(field.text ?: @"").length;
  const NSInteger mappedStart = MAX(0, MIN(length, mapOffset(selStart)));
  const NSInteger mappedEnd = MAX(mappedStart, MIN(length, mapOffset(selEnd)));
  UITextPosition *mappedStartPosition = [field positionFromPosition:field.beginningOfDocument offset:mappedStart];
  UITextPosition *mappedEndPosition = [field positionFromPosition:field.beginningOfDocument offset:mappedEnd];
  if (mappedStartPosition != nil && mappedEndPosition != nil) {
    /*
     * The input delegate is TOLD, and the keyboard's shift key is why.
     *
     * `-replaceRange:withText:` is a `UITextInput` mutation and announces
     * itself, but assigning `selectedTextRange` is a plain property write and
     * does not. UIKit decides autocapitalization from the document around the
     * insertion point, and it only re-reads that document when the delegate
     * says the selection moved — so a caret placed this way is invisible to it
     * and the keyboard keeps whatever shift state it had.
     *
     * Sending a message is where that shows. The field goes from "hello" to
     * empty, the caret is mapped to offset 0 of an empty document, and the
     * keyboard is never told: it still believes it is mid-sentence and the next
     * letter is typed in lower case. Reported from a device: "after sending a
     * message and clearing the text field, the text field's autocapitalization
     * isn't re-triggered."
     *
     * React Native's own text input has the same pairing —
     * `-setSelectedTextRange:notifyDelegate:` exists for exactly this — and
     * this is that call spelled out, because the protocol this writes through
     * has no such method.
     */
    [field.inputDelegate selectionWillChange:field];
    field.selectedTextRange = [field textRangeFromPosition:mappedStartPosition toPosition:mappedEndPosition];
    [field.inputDelegate selectionDidChange:field];
  }
  return owesDrop;
}

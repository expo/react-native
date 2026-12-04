/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#import <XCTest/XCTest.h>

#import <react/renderer/attributedstring/AttributedString.h>
#import <react/renderer/attributedstring/ParagraphAttributes.h>
#import <react/renderer/attributedstring/TextAttributes.h>
#import <react/renderer/core/LayoutConstraints.h>
#import <react/renderer/textlayoutmanager/RCTTextLayoutManager.h>
#import <react/renderer/textlayoutmanager/TextLayoutContext.h>

#include <limits>
#include <string>

using namespace facebook::react;

@interface RCTRunStorageCacheTests : XCTestCase
@end

@implementation RCTRunStorageCacheTests

static AttributedString MakeAttributedString(
    std::string text,
    const std::function<void(TextAttributes &)> &configure = nullptr)
{
  auto textAttributes = TextAttributes::defaultTextAttributes();
  textAttributes.fontSize = 16;
  if (configure) {
    configure(textAttributes);
  }

  auto fragment = AttributedString::Fragment{};
  fragment.string = std::move(text);
  fragment.textAttributes = textAttributes;

  auto attributedString = AttributedString{};
  attributedString.appendFragment(std::move(fragment));
  attributedString.setBaseTextAttributes(textAttributes);
  return attributedString;
}

static TextMeasurement MeasureRun(
    RCTTextLayoutManager *manager,
    const AttributedString &attributedString,
    CGFloat maxWidth,
    ParagraphAttributes paragraphAttributes = {})
{
  auto layoutContext = TextLayoutContext{};
  layoutContext.pointScaleFactor = 3.0;
  layoutContext.runTag = 42;

  auto layoutConstraints = LayoutConstraints{};
  layoutConstraints.maximumSize = {static_cast<Float>(maxWidth), std::numeric_limits<Float>::infinity()};

  return [manager measureAttributedString:attributedString
                      paragraphAttributes:paragraphAttributes
                            layoutContext:layoutContext
                        layoutConstraints:layoutConstraints];
}

- (void)testShrinkToFitUnwrappedRunReusesCachedStorage
{
  RCTTextLayoutManager *manager = [RCTTextLayoutManager new];
  auto string = MakeAttributedString("shrink-to-fit-line-0\nshrink-to-fit-line-1", [](TextAttributes &attrs) {
    attrs.layoutDirection = LayoutDirection::LeftToRight;
    attrs.whiteSpace = WhiteSpace::PreLine;
  });

  auto measurement = MeasureRun(manager, string, 400);
  XCTAssertLessThan(measurement.size.width, 400, @"instrument check: run must not wrap at 400pt");

  NSTextStorage *exact = [manager cachedRunTextStorageForAttributedString:string width:400];
  NSTextStorage *shrunk = [manager cachedRunTextStorageForAttributedString:string width:measurement.size.width];
  XCTAssertNotNil(exact);
  XCTAssertEqual(shrunk, exact, @"an unwrapped LTR run measured at 400pt should reuse its storage at its shrunk width");

  NSTextStorage *narrower = [manager cachedRunTextStorageForAttributedString:string width:measurement.size.width / 2.0];
  XCTAssertNil(narrower, @"an unwrapped run must not reuse its storage at a width narrower than its longest line");
}

- (void)testWrappedRunOnlyMatchesExactWidth
{
  RCTTextLayoutManager *manager = [RCTTextLayoutManager new];
  auto string = MakeAttributedString(
      "wrapped-cache-word wrapped-cache-word wrapped-cache-word",
      [](TextAttributes &attrs) { attrs.layoutDirection = LayoutDirection::LeftToRight; });

  auto measurement = MeasureRun(manager, string, 120);
  XCTAssertGreaterThan(measurement.size.height, 30, @"instrument check: run must wrap into multiple lines at 120pt");

  XCTAssertNotNil([manager cachedRunTextStorageForAttributedString:string width:120]);
  XCTAssertNil([manager cachedRunTextStorageForAttributedString:string width:100]);
  XCTAssertNil([manager cachedRunTextStorageForAttributedString:string width:240]);
}

- (void)testAlignedAndRTLRunsDoNotReuseAcrossWidths
{
  RCTTextLayoutManager *manager = [RCTTextLayoutManager new];

  auto centered = MakeAttributedString("centered-cache-run", [](TextAttributes &attrs) {
    attrs.layoutDirection = LayoutDirection::LeftToRight;
    attrs.alignment = TextAlignment::Center;
  });
  auto centeredMeasure = MeasureRun(manager, centered, 400);
  XCTAssertNotNil([manager cachedRunTextStorageForAttributedString:centered width:400]);
  XCTAssertNil([manager cachedRunTextStorageForAttributedString:centered width:centeredMeasure.size.width]);

  auto rightAligned = MakeAttributedString("right-aligned-cache-run", [](TextAttributes &attrs) {
    attrs.layoutDirection = LayoutDirection::LeftToRight;
    attrs.alignment = TextAlignment::Right;
  });
  auto rightMeasure = MeasureRun(manager, rightAligned, 400);
  XCTAssertNotNil([manager cachedRunTextStorageForAttributedString:rightAligned width:400]);
  XCTAssertNil([manager cachedRunTextStorageForAttributedString:rightAligned width:rightMeasure.size.width]);

  auto rtlDirection = MakeAttributedString(
      "rtl-direction-cache-run", [](TextAttributes &attrs) { attrs.layoutDirection = LayoutDirection::RightToLeft; });
  auto rtlMeasure = MeasureRun(manager, rtlDirection, 400);
  XCTAssertNotNil([manager cachedRunTextStorageForAttributedString:rtlDirection width:400]);
  XCTAssertNil([manager cachedRunTextStorageForAttributedString:rtlDirection width:rtlMeasure.size.width]);

  auto rtlWritingDirection = MakeAttributedString(
      "\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7 \xD8\xA8\xD8\xA7\xD9\x84\xD8\xB9\xD8\xA7\xD9\x84\xD9\x85",
      [](TextAttributes &attrs) { attrs.baseWritingDirection = WritingDirection::RightToLeft; });
  auto arabicMeasure = MeasureRun(manager, rtlWritingDirection, 400);
  XCTAssertNotNil([manager cachedRunTextStorageForAttributedString:rtlWritingDirection width:400]);
  XCTAssertNil([manager cachedRunTextStorageForAttributedString:rtlWritingDirection width:arabicMeasure.size.width]);
}

- (void)testUnboundedWidthCanonicalizesInfinityAndCGFloatMax
{
  RCTTextLayoutManager *manager = [RCTTextLayoutManager new];
  auto string = MakeAttributedString("unbounded-pre-line-0\nunbounded-pre-line-1", [](TextAttributes &attrs) {
    attrs.layoutDirection = LayoutDirection::LeftToRight;
    attrs.whiteSpace = WhiteSpace::Pre;
  });

  MeasureRun(manager, string, std::numeric_limits<Float>::infinity());

  NSTextStorage *fromCGFloatMax = [manager cachedRunTextStorageForAttributedString:string width:CGFLOAT_MAX];
  NSTextStorage *fromInfinity = [manager cachedRunTextStorageForAttributedString:string width:INFINITY];
  XCTAssertNotNil(fromCGFloatMax);
  XCTAssertEqual(fromCGFloatMax, fromInfinity);
}

- (void)testClampedRunIsNotCached
{
  RCTTextLayoutManager *manager = [RCTTextLayoutManager new];
  auto string = MakeAttributedString(
      "clamped-cache-line-0\nclamped-cache-line-1\nclamped-cache-line-2", [](TextAttributes &attrs) {
        attrs.layoutDirection = LayoutDirection::LeftToRight;
        attrs.whiteSpace = WhiteSpace::PreLine;
      });

  ParagraphAttributes clamped;
  clamped.maximumNumberOfLines = 1;
  MeasureRun(manager, string, 400, clamped);

  XCTAssertNil([manager cachedRunTextStorageForAttributedString:string width:400]);
}

@end

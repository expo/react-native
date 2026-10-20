/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <react/cxxstableapi/FrameworksGuard.h>

#include <React/Debug.h>
#include <React/RendererCore.h>
// The accessibility conversions, not the `<React/View.h>` umbrella: the view
// module includes this header for its text runs, and the umbrella would include
// the view module back before it is complete
#include <react/featureflags/ReactNativeFeatureFlags.h>
#include <react/featureflags/ReactNativePublicFeatureFlags.h>
#include <react/renderer/attributedstring/AttributedString.h>
#include <react/renderer/attributedstring/ParagraphAttributes.h>
#include <react/renderer/attributedstring/TextAttributes.h>
#include <react/renderer/attributedstring/primitives.h>
#include <react/renderer/components/view/accessibilityPropsConversions.h>
#include <react/renderer/css/CSSFontVariant.h>
#include <react/renderer/css/CSSValueParser.h>
#include <unordered_map>

#ifdef RN_SERIALIZABLE_STATE
#include <React/MapBuffer.h>
#include <folly/json.h>
#endif

#include <glog/logging.h>

namespace facebook::react {

inline std::string toString(const DynamicTypeRamp &dynamicTypeRamp)
{
  switch (dynamicTypeRamp) {
    case DynamicTypeRamp::Caption2:
      return "caption2";
    case DynamicTypeRamp::Caption1:
      return "caption1";
    case DynamicTypeRamp::Footnote:
      return "footnote";
    case DynamicTypeRamp::Subheadline:
      return "subheadline";
    case DynamicTypeRamp::Callout:
      return "callout";
    case DynamicTypeRamp::Body:
      return "body";
    case DynamicTypeRamp::Headline:
      return "headline";
    case DynamicTypeRamp::Title3:
      return "title3";
    case DynamicTypeRamp::Title2:
      return "title2";
    case DynamicTypeRamp::Title1:
      return "title1";
    case DynamicTypeRamp::LargeTitle:
      return "largeTitle";
  }

  LOG(ERROR) << "Unsupported DynamicTypeRamp value";
  react_native_expect(false);

  // Sane default in case of parsing errors
  return "body";
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, DynamicTypeRamp &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "caption2") {
      result = DynamicTypeRamp::Caption2;
    } else if (string == "caption1") {
      result = DynamicTypeRamp::Caption1;
    } else if (string == "footnote") {
      result = DynamicTypeRamp::Footnote;
    } else if (string == "subheadline") {
      result = DynamicTypeRamp::Subheadline;
    } else if (string == "callout") {
      result = DynamicTypeRamp::Callout;
    } else if (string == "body") {
      result = DynamicTypeRamp::Body;
    } else if (string == "headline") {
      result = DynamicTypeRamp::Headline;
    } else if (string == "title3") {
      result = DynamicTypeRamp::Title3;
    } else if (string == "title2") {
      result = DynamicTypeRamp::Title2;
    } else if (string == "title1") {
      result = DynamicTypeRamp::Title1;
    } else if (string == "largeTitle") {
      result = DynamicTypeRamp::LargeTitle;
    } else {
      // sane default
      LOG(ERROR) << "Unsupported DynamicTypeRamp value: " << string;
      react_native_expect(false);
      result = DynamicTypeRamp::Body;
    }
    return;
  }

  LOG(ERROR) << "Unsupported DynamicTypeRamp type";
  react_native_expect(false);

  // Sane default in case of parsing errors
  result = DynamicTypeRamp::Body;
}

inline std::string toString(const EllipsizeMode &ellipsisMode)
{
  switch (ellipsisMode) {
    case EllipsizeMode::Clip:
      return "clip";
    case EllipsizeMode::Head:
      return "head";
    case EllipsizeMode::Tail:
      return "tail";
    case EllipsizeMode::Middle:
      return "middle";
  }

  LOG(ERROR) << "Unsupported EllipsizeMode value";
  react_native_expect(false);

  // Sane default in case of parsing errors
  return "tail";
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, EllipsizeMode &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "clip") {
      result = EllipsizeMode::Clip;
    } else if (string == "head") {
      result = EllipsizeMode::Head;
    } else if (string == "tail") {
      result = EllipsizeMode::Tail;
    } else if (string == "middle") {
      result = EllipsizeMode::Middle;
    } else {
      // sane default
      LOG(ERROR) << "Unsupported EllipsizeMode value: " << string;
      react_native_expect(false);
      result = EllipsizeMode::Tail;
    }
    return;
  }

  LOG(ERROR) << "Unsupported EllipsizeMode type";
  react_native_expect(false);

  // Sane default in case of parsing errors
  result = EllipsizeMode::Tail;
}

inline std::string toString(const TextBreakStrategy &textBreakStrategy)
{
  switch (textBreakStrategy) {
    case TextBreakStrategy::Simple:
      return "simple";
    case TextBreakStrategy::HighQuality:
      return "highQuality";
    case TextBreakStrategy::Balanced:
      return "balanced";
  }

  LOG(ERROR) << "Unsupported TextBreakStrategy value";
  react_native_expect(false);
  return "highQuality";
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, TextBreakStrategy &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "simple") {
      result = TextBreakStrategy::Simple;
    } else if (string == "highQuality") {
      result = TextBreakStrategy::HighQuality;
    } else if (string == "balanced") {
      result = TextBreakStrategy::Balanced;
    } else {
      // sane default
      LOG(ERROR) << "Unsupported TextBreakStrategy value: " << string;
      react_native_expect(false);
      result = TextBreakStrategy::HighQuality;
    }
    return;
  }

  LOG(ERROR) << "Unsupported TextBreakStrategy type";
  react_native_expect(false);
  result = TextBreakStrategy::HighQuality;
}

inline std::string toString(const TextWidthMode &textWidthMode)
{
  switch (textWidthMode) {
    case TextWidthMode::Auto:
      return "auto";
    case TextWidthMode::LongestLine:
      return "longest-line";
  }

  LOG(ERROR) << "Unsupported TextWidthMode value";
  react_native_expect(false);
  return "auto";
}

inline void fromRawValue(const PropsParserContext & /*context*/, const RawValue &value, TextWidthMode &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "auto") {
      result = TextWidthMode::Auto;
    } else if (string == "longest-line") {
      result = TextWidthMode::LongestLine;
    } else {
      LOG(ERROR) << "Unsupported TextWidthMode value: " << string;
      react_native_expect(false);
      result = TextWidthMode::Auto;
    }
    return;
  }

  LOG(ERROR) << "Unsupported TextWidthMode type";
  react_native_expect(false);
  result = TextWidthMode::Auto;
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, FontWeight &result)
{
  react_native_expect(value.hasType<std::string>() || value.hasType<int>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "normal") {
      result = FontWeight::Regular;
    } else if (string == "regular") {
      result = FontWeight::Regular;
    } else if (string == "bold") {
      result = FontWeight::Bold;
    } else if (string == "100") {
      result = FontWeight::Weight100;
    } else if (string == "200") {
      result = FontWeight::Weight200;
    } else if (string == "300") {
      result = FontWeight::Weight300;
    } else if (string == "400") {
      result = FontWeight::Weight400;
    } else if (string == "500") {
      result = FontWeight::Weight500;
    } else if (string == "600") {
      result = FontWeight::Weight600;
    } else if (string == "700") {
      result = FontWeight::Weight700;
    } else if (string == "800") {
      result = FontWeight::Weight800;
    } else if (string == "900") {
      result = FontWeight::Weight900;
    } else {
      LOG(ERROR) << "Unsupported FontWeight value: " << string;
      // sane default for prod
      result = FontWeight::Regular;
    }
    return;
  }

  if (value.hasType<int>()) {
    auto numeric = (int)value;
    if (numeric == 100) {
      result = FontWeight::Weight100;
    } else if (numeric == 200) {
      result = FontWeight::Weight200;
    } else if (numeric == 300) {
      result = FontWeight::Weight300;
    } else if (numeric == 400) {
      result = FontWeight::Weight400;
    } else if (numeric == 500) {
      result = FontWeight::Weight500;
    } else if (numeric == 600) {
      result = FontWeight::Weight600;
    } else if (numeric == 700) {
      result = FontWeight::Weight700;
    } else if (numeric == 800) {
      result = FontWeight::Weight800;
    } else if (numeric == 900) {
      result = FontWeight::Weight900;
    } else {
      LOG(ERROR) << "Unsupported FontWeight value: " << numeric;
      // sane default for prod
      result = FontWeight::Regular;
    }
    return;
  }

  LOG(ERROR) << "Unsupported FontWeight type";
  react_native_expect(false);
  result = FontWeight::Regular;
}

inline std::string toString(const FontWeight &fontWeight)
{
  return std::to_string((int)fontWeight);
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, FontStyle &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "normal") {
      result = FontStyle::Normal;
    } else if (string == "italic") {
      result = FontStyle::Italic;
    } else if (string == "oblique") {
      result = FontStyle::Oblique;
    } else {
      LOG(ERROR) << "Unsupported FontStyle value: " << string;
      react_native_expect(false);
      // sane default for prod
      result = FontStyle::Normal;
    }
    return;
  }

  LOG(ERROR) << "Unsupported FontStyle type";
  react_native_expect(false);
  // sane default for prod
  result = FontStyle::Normal;
}

inline std::string toString(const FontStyle &fontStyle)
{
  switch (fontStyle) {
    case FontStyle::Normal:
      return "normal";
    case FontStyle::Italic:
      return "italic";
    case FontStyle::Oblique:
      return "oblique";
  }

  LOG(ERROR) << "Unsupported FontStyle value";
  react_native_expect(false);
  // sane default for prod
  return "normal";
}

inline std::optional<FontVariant> fontVariantFromCSSFontVariant(CSSFontVariant cssVariant)
{
  switch (cssVariant) {
    case CSSFontVariant::SmallCaps:
      return FontVariant::SmallCaps;
    case CSSFontVariant::OldstyleNums:
      return FontVariant::OldstyleNums;
    case CSSFontVariant::LiningNums:
      return FontVariant::LiningNums;
    case CSSFontVariant::TabularNums:
      return FontVariant::TabularNums;
    case CSSFontVariant::ProportionalNums:
      return FontVariant::ProportionalNums;
    case CSSFontVariant::StylisticOne:
      return FontVariant::StylisticOne;
    case CSSFontVariant::StylisticTwo:
      return FontVariant::StylisticTwo;
    case CSSFontVariant::StylisticThree:
      return FontVariant::StylisticThree;
    case CSSFontVariant::StylisticFour:
      return FontVariant::StylisticFour;
    case CSSFontVariant::StylisticFive:
      return FontVariant::StylisticFive;
    case CSSFontVariant::StylisticSix:
      return FontVariant::StylisticSix;
    case CSSFontVariant::StylisticSeven:
      return FontVariant::StylisticSeven;
    case CSSFontVariant::StylisticEight:
      return FontVariant::StylisticEight;
    case CSSFontVariant::StylisticNine:
      return FontVariant::StylisticNine;
    case CSSFontVariant::StylisticTen:
      return FontVariant::StylisticTen;
    case CSSFontVariant::StylisticEleven:
      return FontVariant::StylisticEleven;
    case CSSFontVariant::StylisticTwelve:
      return FontVariant::StylisticTwelve;
    case CSSFontVariant::StylisticThirteen:
      return FontVariant::StylisticThirteen;
    case CSSFontVariant::StylisticFourteen:
      return FontVariant::StylisticFourteen;
    case CSSFontVariant::StylisticFifteen:
      return FontVariant::StylisticFifteen;
    case CSSFontVariant::StylisticSixteen:
      return FontVariant::StylisticSixteen;
    case CSSFontVariant::StylisticSeventeen:
      return FontVariant::StylisticSeventeen;
    case CSSFontVariant::StylisticEighteen:
      return FontVariant::StylisticEighteen;
    case CSSFontVariant::StylisticNineteen:
      return FontVariant::StylisticNineteen;
    case CSSFontVariant::StylisticTwenty:
      return FontVariant::StylisticTwenty;
    case CSSFontVariant::CommonLigatures:
    case CSSFontVariant::NoCommonLigatures:
    case CSSFontVariant::DiscretionaryLigatures:
    case CSSFontVariant::NoDiscretionaryLigatures:
    case CSSFontVariant::HistoricalLigatures:
    case CSSFontVariant::NoHistoricalLigatures:
    case CSSFontVariant::Contextual:
    case CSSFontVariant::NoContextual:
      return std::nullopt;
  }
}

inline void
parseProcessedFontVariant(const PropsParserContext & /*context*/, const RawValue &value, FontVariant &result)
{
  result = FontVariant::Default;
  react_native_expect(value.hasType<std::vector<std::string>>());
  if (value.hasType<std::vector<std::string>>()) {
    auto items = std::vector<std::string>{value};
    for (const auto &item : items) {
      if (item == "small-caps") {
        result = (FontVariant)((int)result | (int)FontVariant::SmallCaps);
      } else if (item == "oldstyle-nums") {
        result = (FontVariant)((int)result | (int)FontVariant::OldstyleNums);
      } else if (item == "lining-nums") {
        result = (FontVariant)((int)result | (int)FontVariant::LiningNums);
      } else if (item == "tabular-nums") {
        result = (FontVariant)((int)result | (int)FontVariant::TabularNums);
      } else if (item == "proportional-nums") {
        result = (FontVariant)((int)result | (int)FontVariant::ProportionalNums);
      } else if (item == "stylistic-one") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticOne);
      } else if (item == "stylistic-two") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticTwo);
      } else if (item == "stylistic-three") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticThree);
      } else if (item == "stylistic-four") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticFour);
      } else if (item == "stylistic-five") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticFive);
      } else if (item == "stylistic-six") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticSix);
      } else if (item == "stylistic-seven") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticSeven);
      } else if (item == "stylistic-eight") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticEight);
      } else if (item == "stylistic-nine") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticNine);
      } else if (item == "stylistic-ten") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticTen);
      } else if (item == "stylistic-eleven") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticEleven);
      } else if (item == "stylistic-twelve") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticTwelve);
      } else if (item == "stylistic-thirteen") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticThirteen);
      } else if (item == "stylistic-fourteen") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticFourteen);
      } else if (item == "stylistic-fifteen") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticFifteen);
      } else if (item == "stylistic-sixteen") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticSixteen);
      } else if (item == "stylistic-seventeen") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticSeventeen);
      } else if (item == "stylistic-eighteen") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticEighteen);
      } else if (item == "stylistic-nineteen") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticNineteen);
      } else if (item == "stylistic-twenty") {
        result = (FontVariant)((int)result | (int)FontVariant::StylisticTwenty);
      } else {
        LOG(ERROR) << "Unsupported FontVariant value: " << item;
      }
    }
  } else {
    LOG(ERROR) << "Unsupported FontVariant type";
  }
}

inline void parseUnprocessedFontVariantString(const std::string &value, FontVariant &result)
{
  auto fontVariantList = parseCSSProperty<CSSFontVariantList>(value);
  if (!std::holds_alternative<CSSFontVariantList>(fontVariantList)) {
    result = FontVariant::Default;
    return;
  }

  result = FontVariant::Default;
  for (const auto &cssVariant : std::get<CSSFontVariantList>(fontVariantList)) {
    if (auto fv = fontVariantFromCSSFontVariant(cssVariant)) {
      result = (FontVariant)((int)result | (int)*fv);
    }
  }
}

inline void parseUnprocessedFontVariant(const PropsParserContext &context, const RawValue &value, FontVariant &result)
{
  if (value.hasType<std::string>()) {
    parseUnprocessedFontVariantString((std::string)value, result);
  } else {
    parseProcessedFontVariant(context, value, result);
  }
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, FontVariant &result)
{
  if (ReactNativeFeatureFlags_DO_NOT_USE::enableNativeCSSParsing()) {
    parseUnprocessedFontVariant(context, value, result);
  } else {
    parseProcessedFontVariant(context, value, result);
  }
}

inline std::string toString(const FontVariant &fontVariant)
{
  auto result = std::string{};
  auto separator = std::string{", "};
  if (((int)fontVariant & (int)FontVariant::SmallCaps) != 0) {
    result += "small-caps" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::OldstyleNums) != 0) {
    result += "oldstyle-nums" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::LiningNums) != 0) {
    result += "lining-nums" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::TabularNums) != 0) {
    result += "tabular-nums" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::ProportionalNums) != 0) {
    result += "proportional-nums" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticOne) != 0) {
    result += "stylistic-one" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticTwo) != 0) {
    result += "stylistic-two" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticThree) != 0) {
    result += "stylistic-three" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticFour) != 0) {
    result += "stylistic-four" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticFive) != 0) {
    result += "stylistic-five" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticSix) != 0) {
    result += "stylistic-six" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticSeven) != 0) {
    result += "stylistic-seven" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticEight) != 0) {
    result += "stylistic-eight" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticNine) != 0) {
    result += "stylistic-nine" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticTen) != 0) {
    result += "stylistic-ten" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticEleven) != 0) {
    result += "stylistic-eleven" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticTwelve) != 0) {
    result += "stylistic-twelve" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticThirteen) != 0) {
    result += "stylistic-thirteen" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticFourteen) != 0) {
    result += "stylistic-fourteen" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticFifteen) != 0) {
    result += "stylistic-fifteen" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticSixteen) != 0) {
    result += "stylistic-sixteen" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticSeventeen) != 0) {
    result += "stylistic-seventeen" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticEighteen) != 0) {
    result += "stylistic-eighteen" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticNineteen) != 0) {
    result += "stylistic-nineteen" + separator;
  }
  if (((int)fontVariant & (int)FontVariant::StylisticTwenty) != 0) {
    result += "stylistic-twenty" + separator;
  }

  if (!result.empty()) {
    result.erase(result.length() - separator.length());
  }

  return result;
}

inline void fromRawValue(const PropsParserContext & /*context*/, const RawValue &value, WhiteSpace &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "normal") {
      result = WhiteSpace::Normal;
      return;
    }
    if (string == "pre") {
      result = WhiteSpace::Pre;
      return;
    }
    if (string == "nowrap") {
      result = WhiteSpace::NoWrap;
      return;
    }
    if (string == "pre-wrap") {
      result = WhiteSpace::PreWrap;
      return;
    }
    if (string == "pre-line") {
      result = WhiteSpace::PreLine;
      return;
    }
    // `break-spaces` differs from `pre-wrap` only in what happens to a run of
    // preserved spaces sitting at a wrap point: `pre-wrap` lets it hang past
    // the edge, `break-spaces` measures it so it wraps like any other
    // character. Hanging is what both platform text engines do and neither
    // exposes a knob for it, so this behaves as `pre-wrap` — identical unless
    // a space run is long enough to outrun the line. Closing the gap means
    // breaking lines ourselves rather than asking the platform.
    // DOM-CSS-LIMITATION(white-space-break-spaces-hangs)
    if (string == "break-spaces") {
      result = WhiteSpace::BreakSpaces;
      return;
    }
  }
  LOG(ERROR) << "Could not parse WhiteSpace: " << (std::string)value;
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, TextTransform &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "none") {
      result = TextTransform::None;
    } else if (string == "uppercase") {
      result = TextTransform::Uppercase;
    } else if (string == "lowercase") {
      result = TextTransform::Lowercase;
    } else if (string == "capitalize") {
      result = TextTransform::Capitalize;
    } else if (string == "unset") {
      result = TextTransform::Unset;
    } else {
      LOG(ERROR) << "Unsupported TextTransform value: " << string;
      react_native_expect(false);
      // sane default for prod
      result = TextTransform::None;
    }
    return;
  }

  LOG(ERROR) << "Unsupported TextTransform type";
  react_native_expect(false);
  // sane default for prod
  result = TextTransform::None;
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, TextVerticalAlign &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    // Only the two that mean "shift the glyphs". `top`/`bottom`/`middle` are
    // box placement and are read by the Yoga side of the same property; they
    // must not become a baseline shift here.
    if (string == "super") {
      result = TextVerticalAlign::Super;
      return;
    }
    if (string == "sub") {
      result = TextVerticalAlign::Sub;
      return;
    }
    result = TextVerticalAlign::Baseline;
    return;
  }
  result = TextVerticalAlign::Baseline;
}

inline std::string toString(const TextVerticalAlign &value)
{
  switch (value) {
    case TextVerticalAlign::Baseline:
      return "baseline";
    case TextVerticalAlign::Super:
      return "super";
    case TextVerticalAlign::Sub:
      return "sub";
  }
}

inline std::string toString(const TextTransform &textTransform)
{
  switch (textTransform) {
    case TextTransform::None:
      return "none";
    case TextTransform::Uppercase:
      return "uppercase";
    case TextTransform::Lowercase:
      return "lowercase";
    case TextTransform::Capitalize:
      return "capitalize";
    case TextTransform::Unset:
      return "unset";
  }

  LOG(ERROR) << "Unsupported TextTransform value";
  react_native_expect(false);
  // sane default for prod
  return "none";
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, TextAlignment &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "auto") {
      result = TextAlignment::Natural;
    } else if (string == "start") {
      result = TextAlignment::Start;
    } else if (string == "end") {
      result = TextAlignment::End;
    } else if (string == "left") {
      result = TextAlignment::Left;
    } else if (string == "center") {
      result = TextAlignment::Center;
    } else if (string == "right") {
      result = TextAlignment::Right;
    } else if (string == "justify") {
      result = TextAlignment::Justified;
    } else {
      LOG(ERROR) << "Unsupported TextAlignment value: " << string;
      // sane default for prod
      result = TextAlignment::Natural;
    }
    return;
  }

  LOG(ERROR) << "Unsupported TextAlignment type";
  // sane default for prod
  result = TextAlignment::Natural;
}

inline std::string toString(const TextAlignment &textAlignment)
{
  switch (textAlignment) {
    case TextAlignment::Natural:
      return "auto";
    case TextAlignment::Left:
      return "left";
    case TextAlignment::Center:
      return "center";
    case TextAlignment::Right:
      return "right";
    case TextAlignment::Justified:
      return "justified";
    case TextAlignment::Start:
      return "start";
    case TextAlignment::End:
      return "end";
  }

  LOG(ERROR) << "Unsupported TextAlignment value";
  // sane default for prod
  return "auto";
}

inline void fromRawValue(const PropsParserContext & /*context*/, const RawValue &value, TextAlignmentVertical &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "auto") {
      result = TextAlignmentVertical::Auto;
    } else if (string == "top") {
      result = TextAlignmentVertical::Top;
    } else if (string == "bottom") {
      result = TextAlignmentVertical::Bottom;
    } else if (string == "center") {
      result = TextAlignmentVertical::Center;
    } else {
      LOG(ERROR) << "Unsupported TextAlignment value: " << string;
      react_native_expect(false);
      // sane default for prod
      result = TextAlignmentVertical::Auto;
    }
    return;
  }

  LOG(ERROR) << "Unsupported TextAlignmentVertical type";
  // sane default for prod
  result = TextAlignmentVertical::Auto;
}

inline std::string toString(const TextAlignmentVertical &textAlignment)
{
  switch (textAlignment) {
    case TextAlignmentVertical::Auto:
      return "auto";
    case TextAlignmentVertical::Top:
      return "top";
    case TextAlignmentVertical::Bottom:
      return "bottom";
    case TextAlignmentVertical::Center:
      return "center";
  }

  LOG(ERROR) << "Unsupported TextAlignmentVertical value";
  // sane default for prod
  return "auto";
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, WritingDirection &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "natural" || string == "auto") {
      result = WritingDirection::Natural;
    } else if (string == "ltr") {
      result = WritingDirection::LeftToRight;
    } else if (string == "rtl") {
      result = WritingDirection::RightToLeft;
    } else {
      LOG(ERROR) << "Unsupported WritingDirection value: " << string;
      react_native_expect(false);
      // sane default for prod
      result = WritingDirection::Natural;
    }
    return;
  }

  LOG(ERROR) << "Unsupported WritingDirection type";
  // sane default for prod
  result = WritingDirection::Natural;
}

inline std::string toString(const WritingDirection &writingDirection)
{
  switch (writingDirection) {
    case WritingDirection::Natural:
      return "auto";
    case WritingDirection::LeftToRight:
      return "ltr";
    case WritingDirection::RightToLeft:
      return "rtl";
  }

  LOG(ERROR) << "Unsupported WritingDirection value";
  // sane default for prod
  return "auto";
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, LineBreakStrategy &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "none") {
      result = LineBreakStrategy::None;
    } else if (string == "push-out") {
      result = LineBreakStrategy::PushOut;
    } else if (string == "hangul-word") {
      result = LineBreakStrategy::HangulWordPriority;
    } else if (string == "standard") {
      result = LineBreakStrategy::Standard;
    } else {
      LOG(ERROR) << "Unsupported LineBreakStrategy value: " << string;
      react_native_expect(false);
      // sane default for prod
      result = LineBreakStrategy::None;
    }
    return;
  }

  LOG(ERROR) << "Unsupported LineBreakStrategy type";
  // sane default for prod
  result = LineBreakStrategy::None;
}

inline void fromRawValue(const PropsParserContext & /*context*/, const RawValue &value, OverflowWrap &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "normal") {
      result = OverflowWrap::Normal;
      return;
    }
    if (string == "break-word") {
      result = OverflowWrap::BreakWord;
      return;
    }
    if (string == "anywhere") {
      result = OverflowWrap::Anywhere;
      return;
    }
  }
  LOG(ERROR) << "Could not parse OverflowWrap: " << (std::string)value;
  react_native_expect(false);
  result = OverflowWrap::Normal;
}

inline std::string toString(const OverflowWrap &overflowWrap)
{
  switch (overflowWrap) {
    case OverflowWrap::Normal:
      return "normal";
    case OverflowWrap::BreakWord:
      return "break-word";
    case OverflowWrap::Anywhere:
      return "anywhere";
  }
  return "normal";
}

inline void fromRawValue(const PropsParserContext & /*context*/, const RawValue &value, TextOverflow &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "clip") {
      result = TextOverflow::Clip;
      return;
    }
    if (string == "ellipsis") {
      result = TextOverflow::Ellipsis;
      return;
    }
  }
  LOG(ERROR) << "Could not parse TextOverflow: " << (std::string)value;
  react_native_expect(false);
  result = TextOverflow::Clip;
}

inline std::string toString(const TextOverflow &textOverflow)
{
  switch (textOverflow) {
    case TextOverflow::Clip:
      return "clip";
    case TextOverflow::Ellipsis:
      return "ellipsis";
  }
  return "clip";
}

inline std::string toString(const WhiteSpace &whiteSpace)
{
  switch (whiteSpace) {
    case WhiteSpace::Normal:
      return "normal";
    case WhiteSpace::Pre:
      return "pre";
    case WhiteSpace::NoWrap:
      return "nowrap";
    case WhiteSpace::PreWrap:
      return "pre-wrap";
    case WhiteSpace::PreLine:
      return "pre-line";
    case WhiteSpace::BreakSpaces:
      return "break-spaces";
  }

  LOG(ERROR) << "Unsupported WhiteSpace value";
  // sane default for prod
  return "normal";
}

inline std::string toString(const LineBreakStrategy &lineBreakStrategy)
{
  switch (lineBreakStrategy) {
    case LineBreakStrategy::None:
      return "none";
    case LineBreakStrategy::PushOut:
      return "push-out";
    case LineBreakStrategy::HangulWordPriority:
      return "hangul-word";
    case LineBreakStrategy::Standard:
      return "standard";
  }

  LOG(ERROR) << "Unsupported LineBreakStrategy value";
  // sane default for prod
  return "none";
}

inline void fromRawValue(const PropsParserContext & /*context*/, const RawValue &value, LineBreakMode &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "wordWrapping") {
      result = LineBreakMode::Word;
    } else if (string == "char") {
      result = LineBreakMode::Char;
    } else if (string == "clip") {
      result = LineBreakMode::Clip;
    } else if (string == "head") {
      result = LineBreakMode::Head;
    } else if (string == "middle") {
      result = LineBreakMode::Middle;
    } else if (string == "tail") {
      result = LineBreakMode::Tail;
    } else {
      LOG(ERROR) << "Unsupported LineBreakStrategy value: " << string;
      react_native_expect(false);
      // sane default for prod
      result = LineBreakMode::Word;
    }
    return;
  }

  LOG(ERROR) << "Unsupported LineBreakStrategy type";
  // sane default for prod
  result = LineBreakMode::Word;
}

inline std::string toString(const LineBreakMode &lineBreakMode)
{
  switch (lineBreakMode) {
    case LineBreakMode::Word:
      return "wordWrapping";
    case LineBreakMode::Char:
      return "char";
    case LineBreakMode::Clip:
      return "clip";
    case LineBreakMode::Head:
      return "head";
    case LineBreakMode::Middle:
      return "middle";
    case LineBreakMode::Tail:
      return "tail";
  }

  LOG(ERROR) << "Unsupported LineBreakStrategy value";
  // sane default for prod
  return "wordWrapping";
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, TextDecorationLineType &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "none") {
      result = TextDecorationLineType::None;
    } else if (string == "underline") {
      result = TextDecorationLineType::Underline;
    } else if (string == "strikethrough" || string == "line-through") {
      // TODO: remove "line-through" after deprecation
      result = TextDecorationLineType::Strikethrough;
    } else if (string == "underline-strikethrough" || string == "underline line-through") {
      // TODO: remove "underline line-through" after "line-through" deprecation
      result = TextDecorationLineType::UnderlineStrikethrough;
    } else {
      LOG(ERROR) << "Unsupported TextDecorationLineType value: " << string;
      react_native_expect(false);
      // sane default for prod
      result = TextDecorationLineType::None;
    }
    return;
  }

  LOG(ERROR) << "Unsupported TextDecorationLineType type";
  // sane default for prod
  result = TextDecorationLineType::None;
}

inline std::string toString(const TextDecorationLineType &textDecorationLineType)
{
  switch (textDecorationLineType) {
    case TextDecorationLineType::None:
      return "none";
    case TextDecorationLineType::Underline:
      return "underline";
    case TextDecorationLineType::Strikethrough:
      return "strikethrough";
    case TextDecorationLineType::UnderlineStrikethrough:
      return "underline-strikethrough";
  }

  LOG(ERROR) << "Unsupported TextDecorationLineType value";
  react_native_expect(false);
  // sane default for prod
  return "none";
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, TextDecorationStyle &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "solid") {
      result = TextDecorationStyle::Solid;
    } else if (string == "double") {
      result = TextDecorationStyle::Double;
    } else if (string == "dotted") {
      result = TextDecorationStyle::Dotted;
    } else if (string == "dashed") {
      result = TextDecorationStyle::Dashed;
    } else if (string == "wavy") {
      result = TextDecorationStyle::Wavy;
    } else {
      LOG(ERROR) << "Unsupported TextDecorationStyle value: " << string;
      react_native_expect(false);
      // sane default for prod
      result = TextDecorationStyle::Solid;
    }
    return;
  }

  LOG(ERROR) << "Unsupported TextDecorationStyle type";
  // sane default for prod
  result = TextDecorationStyle::Solid;
}

inline std::string toString(const TextDecorationStyle &textDecorationStyle)
{
  switch (textDecorationStyle) {
    case TextDecorationStyle::Solid:
      return "solid";
    case TextDecorationStyle::Double:
      return "double";
    case TextDecorationStyle::Dotted:
      return "dotted";
    case TextDecorationStyle::Dashed:
      return "dashed";
    case TextDecorationStyle::Wavy:
      return "wavy";
  }

  LOG(ERROR) << "Unsupported TextDecorationStyle value";
  react_native_expect(false);
  // sane default for prod
  return "solid";
}

inline std::string toString(const HyphenationFrequency &hyphenationFrequency)
{
  switch (hyphenationFrequency) {
    case HyphenationFrequency::None:
      return "none";
    case HyphenationFrequency::Normal:
      return "normal";
    case HyphenationFrequency::Full:
      return "full";
  }

  LOG(ERROR) << "Unsupported HyphenationFrequency value";
  react_native_expect(false);
  return "none";
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, HyphenationFrequency &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "none") {
      result = HyphenationFrequency::None;
    } else if (string == "normal") {
      result = HyphenationFrequency::Normal;
    } else if (string == "full") {
      result = HyphenationFrequency::Full;
    } else {
      // sane default
      LOG(ERROR) << "Unsupported HyphenationFrequency value: " << string;
      react_native_expect(false);
      result = HyphenationFrequency::None;
    }
    return;
  }

  LOG(ERROR) << "Unsupported HyphenationFrequency type";
  react_native_expect(false);
  result = HyphenationFrequency::None;
}

inline std::string toString(const LineBreak &lineBreak)
{
  switch (lineBreak) {
    case LineBreak::Auto:
      return "auto";
    case LineBreak::Loose:
      return "loose";
    case LineBreak::Normal:
      return "normal";
    case LineBreak::Strict:
      return "strict";
  }

  LOG(ERROR) << "Unsupported LineBreak value";
  react_native_expect(false);
  return "auto";
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, LineBreak &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "auto") {
      result = LineBreak::Auto;
    } else if (string == "loose") {
      result = LineBreak::Loose;
    } else if (string == "normal") {
      result = LineBreak::Normal;
    } else if (string == "strict") {
      result = LineBreak::Strict;
    } else {
      // sane default
      LOG(ERROR) << "Unsupported LineBreak value: " << string;
      react_native_expect(false);
      result = LineBreak::Auto;
    }
    return;
  }

  LOG(ERROR) << "Unsupported LineBreak type";
  react_native_expect(false);
  result = LineBreak::Auto;
}

inline std::string toString(const WordBreak &wordBreak)
{
  switch (wordBreak) {
    case WordBreak::Normal:
      return "normal";
    case WordBreak::AutoPhrase:
      return "auto-phrase";
  }

  LOG(ERROR) << "Unsupported WordBreak value";
  react_native_expect(false);
  return "normal";
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, WordBreak &result)
{
  react_native_expect(value.hasType<std::string>());
  if (value.hasType<std::string>()) {
    auto string = (std::string)value;
    if (string == "normal") {
      result = WordBreak::Normal;
    } else if (string == "auto-phrase") {
      result = WordBreak::AutoPhrase;
    } else {
      // sane default
      LOG(ERROR) << "Unsupported WordBreak value: " << string;
      react_native_expect(false);
      result = WordBreak::Normal;
    }
    return;
  }

  LOG(ERROR) << "Unsupported WordBreak type";
  react_native_expect(false);
  result = WordBreak::Normal;
}

inline ParagraphAttributes convertRawProp(
    const PropsParserContext &context,
    const RawProps &rawProps,
    const ParagraphAttributes &sourceParagraphAttributes,
    const ParagraphAttributes &defaultParagraphAttributes)
{
  auto paragraphAttributes = ParagraphAttributes{};

  paragraphAttributes.maximumNumberOfLines = convertRawProp(
      context,
      rawProps,
      "numberOfLines",
      sourceParagraphAttributes.maximumNumberOfLines,
      defaultParagraphAttributes.maximumNumberOfLines);
  paragraphAttributes.ellipsizeMode = convertRawProp(
      context,
      rawProps,
      "ellipsizeMode",
      sourceParagraphAttributes.ellipsizeMode,
      defaultParagraphAttributes.ellipsizeMode);
  paragraphAttributes.textBreakStrategy = convertRawProp(
      context,
      rawProps,
      "textBreakStrategy",
      sourceParagraphAttributes.textBreakStrategy,
      defaultParagraphAttributes.textBreakStrategy);
  paragraphAttributes.textWidthMode = convertRawProp(
      context,
      rawProps,
      "experimental_textWidthMode",
      sourceParagraphAttributes.textWidthMode,
      defaultParagraphAttributes.textWidthMode);
  paragraphAttributes.adjustsFontSizeToFit = convertRawProp(
      context,
      rawProps,
      "adjustsFontSizeToFit",
      sourceParagraphAttributes.adjustsFontSizeToFit,
      defaultParagraphAttributes.adjustsFontSizeToFit);
  paragraphAttributes.minimumFontScale = convertRawProp(
      context,
      rawProps,
      "minimumFontScale",
      sourceParagraphAttributes.minimumFontScale,
      defaultParagraphAttributes.minimumFontScale);
  paragraphAttributes.minimumFontSize = convertRawProp(
      context,
      rawProps,
      "minimumFontSize",
      sourceParagraphAttributes.minimumFontSize,
      defaultParagraphAttributes.minimumFontSize);
  paragraphAttributes.includeFontPadding = convertRawProp(
      context,
      rawProps,
      "includeFontPadding",
      sourceParagraphAttributes.includeFontPadding,
      defaultParagraphAttributes.includeFontPadding);
  paragraphAttributes.android_hyphenationFrequency = convertRawProp(
      context,
      rawProps,
      "android_hyphenationFrequency",
      sourceParagraphAttributes.android_hyphenationFrequency,
      defaultParagraphAttributes.android_hyphenationFrequency);
  paragraphAttributes.lineBreak = convertRawProp(
      context, rawProps, "lineBreak", sourceParagraphAttributes.lineBreak, defaultParagraphAttributes.lineBreak);
  paragraphAttributes.wordBreak = convertRawProp(
      context, rawProps, "wordBreak", sourceParagraphAttributes.wordBreak, defaultParagraphAttributes.wordBreak);
  paragraphAttributes.textAlignVertical = convertRawProp(
      context,
      rawProps,
      "textAlignVertical",
      sourceParagraphAttributes.textAlignVertical,
      defaultParagraphAttributes.textAlignVertical);

  return paragraphAttributes;
}

inline void fromRawValue(const PropsParserContext &context, const RawValue &value, AttributedString::Range &result)
{
  auto map = (std::unordered_map<std::string, int>)value;

  auto start = map.find("start");
  if (start != map.end()) {
    result.location = start->second;
  }
  auto end = map.find("end");
  if (end != map.end()) {
    result.length = start->second - result.location;
  }
}

inline std::string toString(const AttributedString::Range &range)
{
  return "{location: " + std::to_string(range.location) + ", length: " + std::to_string(range.length) + "}";
}

#ifdef RN_SERIALIZABLE_STATE

// constants for AttributedString serialization
constexpr static MapBuffer::Key AS_KEY_HASH = 0;
constexpr static MapBuffer::Key AS_KEY_STRING = 1;
constexpr static MapBuffer::Key AS_KEY_FRAGMENTS = 2;
constexpr static MapBuffer::Key AS_KEY_CACHE_ID = 3;
constexpr static MapBuffer::Key AS_KEY_BASE_ATTRIBUTES = 4;
// The owning anonymous run box's tag, present only on text-run content. It keys
// the measure->mount layout handoff.
constexpr static MapBuffer::Key AS_KEY_RUN_TAG = 5;

// constants for Fragment serialization
constexpr static MapBuffer::Key FR_KEY_STRING = 0;
constexpr static MapBuffer::Key FR_KEY_REACT_TAG = 1;
constexpr static MapBuffer::Key FR_KEY_IS_ATTACHMENT = 2;
constexpr static MapBuffer::Key FR_KEY_WIDTH = 3;
constexpr static MapBuffer::Key FR_KEY_HEIGHT = 4;
constexpr static MapBuffer::Key FR_KEY_TEXT_ATTRIBUTES = 5;
// An attachment's own baseline, measured from the box's top (CSS2 §10.8.1), so
// the platform can sit that baseline on the line's instead of dropping the
// box's bottom onto it.
constexpr static MapBuffer::Key FR_KEY_ATOMIC_INLINE_BASELINE = 6;
// Inline box decorations. Only present on fragments of a decorated inline
// element, so undecorated text costs nothing.
constexpr static MapBuffer::Key FR_KEY_INLINE_BOX = 7;
constexpr static MapBuffer::Key FR_KEY_IS_INLINE_BOX_START = 8;
constexpr static MapBuffer::Key FR_KEY_IS_INLINE_BOX_END = 9;
// CSS `vertical-align` for an atomic inline: 0 baseline, 1 top, 2 bottom,
// 3 middle. Where the box sits on the line is resolved on the Android side,
// which is the only place the line box is known.
constexpr static MapBuffer::Key FR_KEY_ATOMIC_INLINE_VERTICAL_ALIGN = 11;
// An inline element that contributed no text of its own. Its fragment is empty
// on purpose, and the platform has to build its zero-width box from the line it
// sits on rather than from glyphs it does not have.
constexpr static MapBuffer::Key FR_KEY_IS_EMPTY_ELEMENT = 10;

constexpr static MapBuffer::Key IB_KEY_MARGIN_LEFT = 0;
constexpr static MapBuffer::Key IB_KEY_MARGIN_RIGHT = 1;
constexpr static MapBuffer::Key IB_KEY_PADDING_LEFT = 2;
constexpr static MapBuffer::Key IB_KEY_PADDING_TOP = 3;
constexpr static MapBuffer::Key IB_KEY_PADDING_RIGHT = 4;
constexpr static MapBuffer::Key IB_KEY_PADDING_BOTTOM = 5;
constexpr static MapBuffer::Key IB_KEY_BORDER_LEFT_WIDTH = 6;
constexpr static MapBuffer::Key IB_KEY_BORDER_TOP_WIDTH = 7;
constexpr static MapBuffer::Key IB_KEY_BORDER_RIGHT_WIDTH = 8;
constexpr static MapBuffer::Key IB_KEY_BORDER_BOTTOM_WIDTH = 9;
constexpr static MapBuffer::Key IB_KEY_BORDER_LEFT_COLOR = 10;
constexpr static MapBuffer::Key IB_KEY_BORDER_TOP_COLOR = 11;
constexpr static MapBuffer::Key IB_KEY_BORDER_RIGHT_COLOR = 12;
constexpr static MapBuffer::Key IB_KEY_BORDER_BOTTOM_COLOR = 13;
constexpr static MapBuffer::Key IB_KEY_BORDER_RADIUS = 14;
constexpr static MapBuffer::Key IB_KEY_OUTLINE_COLOR = 15;
constexpr static MapBuffer::Key IB_KEY_OUTLINE_WIDTH = 16;
constexpr static MapBuffer::Key IB_KEY_OUTLINE_OFFSET = 17;

// constants for Text Attributes serialization
constexpr static MapBuffer::Key TA_KEY_FOREGROUND_COLOR = 0;
constexpr static MapBuffer::Key TA_KEY_BACKGROUND_COLOR = 1;
constexpr static MapBuffer::Key TA_KEY_OPACITY = 2;
constexpr static MapBuffer::Key TA_KEY_FONT_FAMILY = 3;
constexpr static MapBuffer::Key TA_KEY_FONT_SIZE = 4;
constexpr static MapBuffer::Key TA_KEY_FONT_SIZE_MULTIPLIER = 5;
constexpr static MapBuffer::Key TA_KEY_FONT_WEIGHT = 6;
constexpr static MapBuffer::Key TA_KEY_FONT_STYLE = 7;
constexpr static MapBuffer::Key TA_KEY_FONT_VARIANT = 8;
constexpr static MapBuffer::Key TA_KEY_ALLOW_FONT_SCALING = 9;
constexpr static MapBuffer::Key TA_KEY_LETTER_SPACING = 10;
// `<sup>`/`<sub>`: the platform text engine computes the shift from the font.
constexpr static MapBuffer::Key TA_KEY_VERTICAL_ALIGN = 32;
// The numeric baseline shift (points; positive raises) — symbolic list
// markers centre their ink with it. Must match TextAttributeProps.kt.
constexpr static MapBuffer::Key TA_KEY_BASELINE_SHIFT = 33;
/*
 * The text ROLE an element names — `title1`, `headline`.
 *
 * One vocabulary for both platforms, mapped to each platform's own scale where
 * it is resolved: iOS asks `preferredFontForTextStyle:`, Android asks the theme
 * for a Material text appearance (see MaterialTypeScale.kt). A second, Material
 * -named property was tried first and is the reason this is one: adding it made
 * every launch abort inside `RawPropsParser::prepare`, in props priming, before
 * any text existed.
 *
 * Must match `TA_KEY_TEXT_ROLE` in TextAttributeProps.kt.
 */
constexpr static MapBuffer::Key TA_KEY_TEXT_ROLE = 34;
// The foreground color in its own space (a map of CS_KEY_* entries), beside
// its sRGB approximation; must match TextAttributeProps.kt
constexpr static MapBuffer::Key TA_KEY_FOREGROUND_COLOR_SPACE = 36;
// The effective `dynamic-range-limit`, in the enum's order; must match
// TextAttributeProps.kt
constexpr static MapBuffer::Key TA_KEY_DYNAMIC_RANGE_LIMIT = 37;
constexpr static MapBuffer::Key CS_KEY_SPACE = 0;
constexpr static MapBuffer::Key CS_KEY_CHANNEL_0 = 1;
constexpr static MapBuffer::Key CS_KEY_CHANNEL_1 = 2;
constexpr static MapBuffer::Key CS_KEY_CHANNEL_2 = 3;
constexpr static MapBuffer::Key CS_KEY_ALPHA = 4;
constexpr static MapBuffer::Key TA_KEY_LINE_HEIGHT = 11;
constexpr static MapBuffer::Key TA_KEY_ALIGNMENT = 12;
constexpr static MapBuffer::Key TA_KEY_BEST_WRITING_DIRECTION = 13;
constexpr static MapBuffer::Key TA_KEY_TEXT_DECORATION_COLOR = 14;
constexpr static MapBuffer::Key TA_KEY_TEXT_DECORATION_LINE = 15;
constexpr static MapBuffer::Key TA_KEY_TEXT_DECORATION_STYLE = 16;
constexpr static MapBuffer::Key TA_KEY_TEXT_SHADOW_RADIUS = 18;
constexpr static MapBuffer::Key TA_KEY_TEXT_SHADOW_COLOR = 19;
constexpr static MapBuffer::Key TA_KEY_TEXT_SHADOW_OFFSET_DX = 20;
constexpr static MapBuffer::Key TA_KEY_TEXT_SHADOW_OFFSET_DY = 21;
constexpr static MapBuffer::Key TA_KEY_IS_HIGHLIGHTED = 22;
constexpr static MapBuffer::Key TA_KEY_LAYOUT_DIRECTION = 23;
constexpr static MapBuffer::Key TA_KEY_ACCESSIBILITY_ROLE = 24;
constexpr static MapBuffer::Key TA_KEY_LINE_BREAK_STRATEGY = 25;
constexpr static MapBuffer::Key TA_KEY_ROLE = 26;
constexpr static MapBuffer::Key TA_KEY_TEXT_TRANSFORM = 27;
constexpr static MapBuffer::Key TA_KEY_ALIGNMENT_VERTICAL = 28;
constexpr static MapBuffer::Key TA_KEY_MAX_FONT_SIZE_MULTIPLIER = 29;
constexpr static MapBuffer::Key TA_KEY_TEXT_EFFECTS = 30;
constexpr static MapBuffer::Key TA_KEY_FONT_VARIATION_SETTINGS = 31;
// `white-space`, so Android's text layout sees the same value the C++
// collapsing pass used.
constexpr static MapBuffer::Key TA_KEY_WHITE_SPACE = 32;

// Keys within each text effect entry MapBuffer
constexpr static MapBuffer::Key TE_KEY_NAME = 0;
constexpr static MapBuffer::Key TE_KEY_PROPS = 1;

// constants for ParagraphAttributes serialization
constexpr static MapBuffer::Key PA_KEY_MAX_NUMBER_OF_LINES = 0;
constexpr static MapBuffer::Key PA_KEY_ELLIPSIZE_MODE = 1;
constexpr static MapBuffer::Key PA_KEY_TEXT_BREAK_STRATEGY = 2;
constexpr static MapBuffer::Key PA_KEY_ADJUST_FONT_SIZE_TO_FIT = 3;
constexpr static MapBuffer::Key PA_KEY_INCLUDE_FONT_PADDING = 4;
constexpr static MapBuffer::Key PA_KEY_HYPHENATION_FREQUENCY = 5;
constexpr static MapBuffer::Key PA_KEY_MINIMUM_FONT_SIZE = 6;
constexpr static MapBuffer::Key PA_KEY_TEXT_ALIGN_VERTICAL = 8;
constexpr static MapBuffer::Key PA_KEY_TEXT_WIDTH_MODE = 9;
constexpr static MapBuffer::Key PA_KEY_MINIMUM_FONT_SCALE = 10;
constexpr static MapBuffer::Key PA_KEY_LINE_BREAK = 11;
constexpr static MapBuffer::Key PA_KEY_WORD_BREAK = 12;

inline MapBuffer toMapBuffer(const ParagraphAttributes &paragraphAttributes)
{
  auto builder = MapBufferBuilder();
  builder.putInt(PA_KEY_MAX_NUMBER_OF_LINES, paragraphAttributes.maximumNumberOfLines);
  builder.putString(PA_KEY_ELLIPSIZE_MODE, toString(paragraphAttributes.ellipsizeMode));
  builder.putString(PA_KEY_TEXT_BREAK_STRATEGY, toString(paragraphAttributes.textBreakStrategy));
  builder.putString(PA_KEY_TEXT_WIDTH_MODE, toString(paragraphAttributes.textWidthMode));
  builder.putBool(PA_KEY_ADJUST_FONT_SIZE_TO_FIT, paragraphAttributes.adjustsFontSizeToFit);
  builder.putBool(PA_KEY_INCLUDE_FONT_PADDING, paragraphAttributes.includeFontPadding);
  builder.putString(PA_KEY_HYPHENATION_FREQUENCY, toString(paragraphAttributes.android_hyphenationFrequency));
  builder.putString(PA_KEY_LINE_BREAK, toString(paragraphAttributes.lineBreak));
  builder.putString(PA_KEY_WORD_BREAK, toString(paragraphAttributes.wordBreak));
  if (paragraphAttributes.textAlignVertical.has_value()) {
    builder.putString(PA_KEY_TEXT_ALIGN_VERTICAL, toString(*paragraphAttributes.textAlignVertical));
  }
  builder.putDouble(PA_KEY_MINIMUM_FONT_SIZE, paragraphAttributes.minimumFontSize);
  builder.putDouble(PA_KEY_MINIMUM_FONT_SCALE, paragraphAttributes.minimumFontScale);

  return builder.build();
}

inline MapBuffer toMapBuffer(const FontVariant &fontVariant)
{
  auto builder = MapBufferBuilder();
  int index = 0;
  if ((int)fontVariant & (int)FontVariant::SmallCaps) {
    builder.putString(index++, "small-caps");
  }
  if ((int)fontVariant & (int)FontVariant::OldstyleNums) {
    builder.putString(index++, "oldstyle-nums");
  }
  if ((int)fontVariant & (int)FontVariant::LiningNums) {
    builder.putString(index++, "lining-nums");
  }
  if ((int)fontVariant & (int)FontVariant::TabularNums) {
    builder.putString(index++, "tabular-nums");
  }
  if ((int)fontVariant & (int)FontVariant::ProportionalNums) {
    builder.putString(index++, "proportional-nums");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticOne) {
    builder.putString(index++, "stylistic-one");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticTwo) {
    builder.putString(index++, "stylistic-two");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticThree) {
    builder.putString(index++, "stylistic-three");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticFour) {
    builder.putString(index++, "stylistic-four");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticFive) {
    builder.putString(index++, "stylistic-five");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticSix) {
    builder.putString(index++, "stylistic-six");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticSeven) {
    builder.putString(index++, "stylistic-seven");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticEight) {
    builder.putString(index++, "stylistic-eight");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticNine) {
    builder.putString(index++, "stylistic-nine");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticTen) {
    builder.putString(index++, "stylistic-ten");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticEleven) {
    builder.putString(index++, "stylistic-eleven");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticTwelve) {
    builder.putString(index++, "stylistic-twelve");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticThirteen) {
    builder.putString(index++, "stylistic-thirteen");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticFourteen) {
    builder.putString(index++, "stylistic-fourteen");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticFifteen) {
    builder.putString(index++, "stylistic-fifteen");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticSixteen) {
    builder.putString(index++, "stylistic-sixteen");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticSeventeen) {
    builder.putString(index++, "stylistic-seventeen");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticEighteen) {
    builder.putString(index++, "stylistic-eighteen");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticNineteen) {
    builder.putString(index++, "stylistic-nineteen");
  }
  if ((int)fontVariant & (int)FontVariant::StylisticTwenty) {
    builder.putString(index++, "stylistic-twenty");
  }

  return builder.build();
}

inline MapBuffer toMapBuffer(const TextAttributes &textAttributes)
{
  auto builder = MapBufferBuilder();
  if (textAttributes.foregroundColor) {
    builder.putInt(TA_KEY_FOREGROUND_COLOR, toAndroidRepr(textAttributes.foregroundColor));
    if (auto colorSpaceValue = colorSpaceValueOf(textAttributes.foregroundColor)) {
      const auto *description = describeColorSpace(colorSpaceValue->space);
      if (description != nullptr) {
        auto colorBuilder = MapBufferBuilder();
        colorBuilder.putString(CS_KEY_SPACE, std::string(description->name));
        colorBuilder.putDouble(CS_KEY_CHANNEL_0, colorSpaceValue->channels[0]);
        colorBuilder.putDouble(CS_KEY_CHANNEL_1, colorSpaceValue->channels[1]);
        colorBuilder.putDouble(CS_KEY_CHANNEL_2, colorSpaceValue->channels[2]);
        colorBuilder.putDouble(CS_KEY_ALPHA, colorSpaceValue->alpha);
        builder.putMapBuffer(TA_KEY_FOREGROUND_COLOR_SPACE, colorBuilder.build());
      }
    }
  }
  if (ReactNativeFeatureFlags::enableColorSpaces()) {
    builder.putInt(
        TA_KEY_DYNAMIC_RANGE_LIMIT,
        static_cast<int32_t>(textAttributes.dynamicRangeLimit.value_or(DynamicRangeLimit::NoLimit)));
  }
  if (textAttributes.backgroundColor) {
    builder.putInt(TA_KEY_BACKGROUND_COLOR, toAndroidRepr(textAttributes.backgroundColor));
  }
  if (!std::isnan(textAttributes.opacity)) {
    builder.putDouble(TA_KEY_OPACITY, textAttributes.opacity);
  }
  if (!textAttributes.fontFamily.empty()) {
    builder.putString(TA_KEY_FONT_FAMILY, textAttributes.fontFamily);
  }
  if (!std::isnan(textAttributes.fontSize)) {
    builder.putDouble(TA_KEY_FONT_SIZE, textAttributes.fontSize);
  }
  if (!std::isnan(textAttributes.fontSizeMultiplier)) {
    builder.putDouble(TA_KEY_FONT_SIZE_MULTIPLIER, textAttributes.fontSizeMultiplier);
  }
  if (textAttributes.fontWeight.has_value()) {
    builder.putString(TA_KEY_FONT_WEIGHT, toString(*textAttributes.fontWeight));
  }
  if (textAttributes.fontStyle.has_value()) {
    builder.putString(TA_KEY_FONT_STYLE, toString(*textAttributes.fontStyle));
  }
  if (textAttributes.fontVariant.has_value()) {
    auto fontVariantMap = toMapBuffer(*textAttributes.fontVariant);
    builder.putMapBuffer(TA_KEY_FONT_VARIANT, fontVariantMap);
  }
  if (textAttributes.fontVariationSettings.has_value()) {
    builder.putString(TA_KEY_FONT_VARIATION_SETTINGS, *textAttributes.fontVariationSettings);
  }
  if (textAttributes.allowFontScaling.has_value()) {
    builder.putBool(TA_KEY_ALLOW_FONT_SCALING, *textAttributes.allowFontScaling);
  }
  if (!std::isnan(textAttributes.maxFontSizeMultiplier)) {
    builder.putDouble(TA_KEY_MAX_FONT_SIZE_MULTIPLIER, textAttributes.maxFontSizeMultiplier);
  }
  if (textAttributes.verticalAlign.has_value()) {
    builder.putString(TA_KEY_VERTICAL_ALIGN, toString(*textAttributes.verticalAlign));
  }
  if (!std::isnan(textAttributes.letterSpacing)) {
    builder.putDouble(TA_KEY_LETTER_SPACING, textAttributes.letterSpacing);
  }
  if (!std::isnan(textAttributes.baselineShift)) {
    builder.putDouble(TA_KEY_BASELINE_SHIFT, textAttributes.baselineShift);
  }
  if (!std::isnan(textAttributes.lineHeight)) {
    builder.putDouble(TA_KEY_LINE_HEIGHT, textAttributes.lineHeight);
  }
  if (textAttributes.alignment.has_value()) {
    builder.putString(TA_KEY_ALIGNMENT, toString(*textAttributes.alignment));
  }
  if (textAttributes.baseWritingDirection.has_value()) {
    builder.putString(TA_KEY_BEST_WRITING_DIRECTION, toString(*textAttributes.baseWritingDirection));
  }
  if (textAttributes.lineBreakStrategy.has_value()) {
    builder.putString(TA_KEY_LINE_BREAK_STRATEGY, toString(*textAttributes.lineBreakStrategy));
  }
  if (textAttributes.whiteSpace.has_value()) {
    builder.putString(TA_KEY_WHITE_SPACE, toString(*textAttributes.whiteSpace));
  }
  if (textAttributes.textTransform.has_value()) {
    builder.putString(TA_KEY_TEXT_TRANSFORM, toString(*textAttributes.textTransform));
  }

  // Decoration
  if (textAttributes.textDecorationColor) {
    // Decoration, shadow and background colors cross as integers.
    // DOM-CSS-LIMITATION(android-text-and-outline-colors-are-srgb)
    builder.putInt(TA_KEY_TEXT_DECORATION_COLOR, toAndroidRepr(textAttributes.textDecorationColor));
  }
  if (textAttributes.textDecorationLineType.has_value()) {
    builder.putString(TA_KEY_TEXT_DECORATION_LINE, toString(*textAttributes.textDecorationLineType));
  }
  if (textAttributes.textDecorationStyle.has_value()) {
    builder.putString(TA_KEY_TEXT_DECORATION_STYLE, toString(*textAttributes.textDecorationStyle));
  }

  // Shadow
  if (!std::isnan(textAttributes.textShadowRadius)) {
    builder.putDouble(TA_KEY_TEXT_SHADOW_RADIUS, textAttributes.textShadowRadius);
  }
  if (textAttributes.textShadowColor) {
    builder.putInt(TA_KEY_TEXT_SHADOW_COLOR, toAndroidRepr(textAttributes.textShadowColor));
  }
  if (textAttributes.textShadowOffset) {
    builder.putDouble(TA_KEY_TEXT_SHADOW_OFFSET_DX, textAttributes.textShadowOffset->width);
    builder.putDouble(TA_KEY_TEXT_SHADOW_OFFSET_DY, textAttributes.textShadowOffset->height);
  }
  // Special
  if (textAttributes.isHighlighted.has_value()) {
    builder.putBool(TA_KEY_IS_HIGHLIGHTED, *textAttributes.isHighlighted);
  }
  if (textAttributes.layoutDirection.has_value()) {
    builder.putString(TA_KEY_LAYOUT_DIRECTION, toString(*textAttributes.layoutDirection));
  }
  if (textAttributes.accessibilityRole.has_value()) {
    builder.putString(TA_KEY_ACCESSIBILITY_ROLE, toString(*textAttributes.accessibilityRole));
  }
  if (textAttributes.role.has_value()) {
    builder.putInt(TA_KEY_ROLE, static_cast<int32_t>(*textAttributes.role));
  }
  if (!textAttributes.textEffects.empty()) {
    auto effectsBuilder = MapBufferBuilder();
    for (size_t i = 0; i < textAttributes.textEffects.size(); i++) {
      auto effectBuilder = MapBufferBuilder();
      effectBuilder.putString(TE_KEY_NAME, textAttributes.textEffects[i].name);
      effectBuilder.putString(TE_KEY_PROPS, folly::toJson(textAttributes.textEffects[i].props));
      effectsBuilder.putMapBuffer(i, effectBuilder.build());
    }
    builder.putMapBuffer(TA_KEY_TEXT_EFFECTS, effectsBuilder.build());
  }
  if (textAttributes.dynamicTypeRamp.has_value()) {
    // The role, for hosts that resolve it from the platform. iOS reads the
    // enum directly; Android reads this string and maps it to a Material text
    // appearance.
    builder.putString(TA_KEY_TEXT_ROLE, toString(*textAttributes.dynamicTypeRamp));
  }
  return builder.build();
}

inline MapBuffer toMapBuffer(const InlineBoxDecorations &inlineBox)
{
  auto builder = MapBufferBuilder();

  builder.putDouble(IB_KEY_MARGIN_LEFT, inlineBox.margin.left);
  builder.putDouble(IB_KEY_MARGIN_RIGHT, inlineBox.margin.right);
  builder.putDouble(IB_KEY_PADDING_LEFT, inlineBox.padding.left);
  builder.putDouble(IB_KEY_PADDING_TOP, inlineBox.padding.top);
  builder.putDouble(IB_KEY_PADDING_RIGHT, inlineBox.padding.right);
  builder.putDouble(IB_KEY_PADDING_BOTTOM, inlineBox.padding.bottom);
  builder.putDouble(IB_KEY_BORDER_LEFT_WIDTH, inlineBox.borderWidth.left);
  builder.putDouble(IB_KEY_BORDER_TOP_WIDTH, inlineBox.borderWidth.top);
  builder.putDouble(IB_KEY_BORDER_RIGHT_WIDTH, inlineBox.borderWidth.right);
  builder.putDouble(IB_KEY_BORDER_BOTTOM_WIDTH, inlineBox.borderWidth.bottom);
  if (inlineBox.borderColor.left) {
    builder.putInt(IB_KEY_BORDER_LEFT_COLOR, toAndroidRepr(inlineBox.borderColor.left));
  }
  if (inlineBox.borderColor.top) {
    builder.putInt(IB_KEY_BORDER_TOP_COLOR, toAndroidRepr(inlineBox.borderColor.top));
  }
  if (inlineBox.borderColor.right) {
    builder.putInt(IB_KEY_BORDER_RIGHT_COLOR, toAndroidRepr(inlineBox.borderColor.right));
  }
  if (inlineBox.borderColor.bottom) {
    builder.putInt(IB_KEY_BORDER_BOTTOM_COLOR, toAndroidRepr(inlineBox.borderColor.bottom));
  }
  builder.putDouble(IB_KEY_BORDER_RADIUS, inlineBox.borderRadius);
  if (inlineBox.outlineColor) {
    builder.putInt(IB_KEY_OUTLINE_COLOR, toAndroidRepr(inlineBox.outlineColor));
  }
  builder.putDouble(IB_KEY_OUTLINE_WIDTH, inlineBox.outlineWidth);
  builder.putDouble(IB_KEY_OUTLINE_OFFSET, inlineBox.outlineOffset);

  return builder.build();
}

inline MapBuffer toMapBuffer(const AttributedString::Fragment &fragment)
{
  auto builder = MapBufferBuilder();

  builder.putString(FR_KEY_STRING, fragment.string);
  if (fragment.parentShadowView.componentHandle) {
    builder.putInt(FR_KEY_REACT_TAG, fragment.parentShadowView.tag);
  }
  if (fragment.isAttachment()) {
    builder.putBool(FR_KEY_IS_ATTACHMENT, true);
    builder.putDouble(FR_KEY_WIDTH, fragment.parentShadowView.layoutMetrics.frame.size.width);
    builder.putDouble(FR_KEY_HEIGHT, fragment.parentShadowView.layoutMetrics.frame.size.height);
  }
  auto textAttributesMap = toMapBuffer(fragment.textAttributes);
  builder.putMapBuffer(FR_KEY_TEXT_ATTRIBUTES, textAttributesMap);
  if (!fragment.inlineBox.isEmpty()) {
    auto inlineBoxMap = toMapBuffer(fragment.inlineBox);
    builder.putMapBuffer(FR_KEY_INLINE_BOX, inlineBoxMap);
    builder.putBool(FR_KEY_IS_INLINE_BOX_START, fragment.isInlineBoxStart);
    builder.putBool(FR_KEY_IS_INLINE_BOX_END, fragment.isInlineBoxEnd);
  }
  if (fragment.isAttachment()) {
    builder.putDouble(FR_KEY_ATOMIC_INLINE_BASELINE, fragment.atomicInlineBaseline);
    builder.putInt(FR_KEY_ATOMIC_INLINE_VERTICAL_ALIGN, fragment.atomicInlineVerticalAlign);
  }
  if (fragment.isEmptyElement) {
    builder.putBool(FR_KEY_IS_EMPTY_ELEMENT, true);
  }

  return builder.build();
}

/*
 * `runTag`: when the string is the content of an anonymous text-run box, the
 * box's tag, written as AS_KEY_RUN_TAG. It keys the measure->mount layout
 * handoff; both the measurement path and the ViewState run serialization must
 * pass it so the two buffers stay byte-comparable for the mount-side content
 * check.
 */
inline MapBuffer toMapBuffer(const AttributedString &attributedString, Tag runTag = 0)
{
  auto fragmentsBuilder = MapBufferBuilder();

  int index = 0;
  for (const auto &fragment : attributedString.getFragments()) {
    fragmentsBuilder.putMapBuffer(index++, toMapBuffer(fragment));
  }

  auto builder = MapBufferBuilder();
  size_t hash = std::hash<facebook::react::AttributedString>{}(attributedString);
  // TODO: This truncates half the hash
  builder.putInt(AS_KEY_HASH, static_cast<int>(hash));
  builder.putString(AS_KEY_STRING, attributedString.getString());
  builder.putMapBuffer(AS_KEY_BASE_ATTRIBUTES, toMapBuffer(attributedString.getBaseTextAttributes()));
  auto fragmentsMap = fragmentsBuilder.build();
  builder.putMapBuffer(AS_KEY_FRAGMENTS, fragmentsMap);
  if (runTag != 0) {
    builder.putInt(AS_KEY_RUN_TAG, runTag);
  }
  return builder.build();
}

#endif

} // namespace facebook::react

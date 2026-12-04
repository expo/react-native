/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <react/cxxstableapi/FrameworksGuard.h>

#include <bit>
#include <cstdint>
#include <functional>
#include <limits>
#include <type_traits>

#include <React/RendererCore.h>
#include <React/Utils.h>
#include <react/renderer/attributedstring/AttributedString.h>
#include <react/renderer/attributedstring/ParagraphAttributes.h>
#include <react/utils/FloatComparison.h>
#include <react/utils/SimpleThreadSafeCache.h>

namespace facebook::react {

struct LineMeasurement {
  std::string text;
  Rect frame;
  Float descender;
  Float capHeight;
  Float ascender;
  Float xHeight;

  LineMeasurement(std::string text, Rect frame, Float descender, Float capHeight, Float ascender, Float xHeight);

  LineMeasurement(const folly::dynamic &data);

  bool operator==(const LineMeasurement &rhs) const;

  static inline Float baseline(const std::vector<LineMeasurement> &lines)
  {
    if (!lines.empty()) {
      return lines[0].ascender;
    }
    return 0;
  }
};

using LinesMeasurements = std::vector<LineMeasurement>;

/*
 * Describes a result of text measuring.
 */
class TextMeasurement final {
 public:
  class Attachment final {
   public:
    Rect frame;
    bool isClipped;
  };

  using Attachments = std::vector<Attachment>;

  Size size;
  Attachments attachments;

  /*
   * The laid-out rect of each fragment of the measured `AttributedString`,
   * parallel to its fragment list and relative to the text frame's origin.
   *
   * This is what gives an *inline element* (`<b>`, `<span>`, a nested
   * `<Text>`) a box to report from `getBoundingClientRect()`: fragments carry
   * their owning element in `parentShadowView`, so the rects of the fragments
   * belonging to one element union into that element's border box, which the
   * containing Paragraph/View then stamps onto it (text-children-plan.md
   * §3.G "Geometry APIs").
   *
   * Empty when the platform text engine has not implemented it — consumers
   * must treat it as "unknown" and leave the element without metrics, which
   * is the pre-existing behavior.
   */
  std::vector<Rect> fragmentRects;
};

// The Key type that is used for Text Measure Cache.
// The equivalence and hashing operations of this are defined to respect the
// nature of text measuring.
class TextMeasureCacheKey final {
 public:
  AttributedString attributedString{};
  ParagraphAttributes paragraphAttributes{};
  LayoutConstraints layoutConstraints{};
  // The measured size depends on the pixel scale factor because layout metrics
  // are rounded to the pixel grid. Two otherwise-identical measures at different
  // densities are not interchangeable, so the scale factor is part of the key.
  Float pointScaleFactor{};
  // Whether the entry carries `fragmentRects`. Two measures of the same string
  // at the same size are the same SIZE, but not the same ENTRY: one of them
  // has the per-fragment geometry and the other does not, and handing the
  // rect-less one to a caller that asked for rects loses every inline
  // element's box silently. Cheap to carry — only a string that is measured
  // both ways ever occupies two entries, which is a paragraph with an inline
  // element in it.
  bool needsFragmentRects{false};
  // Whether the entry's width is the run's longest line or the width it was
  // given (`experimental_hugsWrappedLines`): the same layout, a different size
  bool hugsWrappedLines{false};
};

// The Key type that is used for Line Measure Cache.
// The equivalence and hashing operations of this are defined to respect the
// nature of text measuring.
class LineMeasureCacheKey final {
 public:
  AttributedString attributedString{};
  ParagraphAttributes paragraphAttributes{};
  Size size{};
};

/**
 * Cache key, mapping an AttributedString under given constraints, to a prepared
 * (laid out and drawable) representation of the text.
 */
class PreparedTextCacheKey final {
 public:
  AttributedString attributedString{};
  ParagraphAttributes paragraphAttributes{};
  LayoutConstraints layoutConstraints{};
  // A prepared layout is rounded to the pixel grid, so it is only reusable at
  // the pixel scale factor it was laid out at.
  Float pointScaleFactor{};
  // Whether the layout carries per-fragment rects. A layout prepared without
  // them must not be handed to a caller that needs them: the entry is a
  // complete answer to a different question, and reusing it silently loses
  // every inline element's box. Same reason it is in TextMeasureCacheKey.
  bool needsFragmentRects{false};
};

/*
 * Maximum size of the Cache.
 * The number was empirically chosen based on approximation of an average amount
 * of meaningful measures per surface.
 */
constexpr auto kSimpleThreadSafeCacheSizeCap = size_t{1024};

/*
 * Thread-safe, evicting hash table designed to store text measurement
 * information.
 */
using TextMeasureCache = SimpleThreadSafeCache<TextMeasureCacheKey, TextMeasurement, kSimpleThreadSafeCacheSizeCap>;

/*
 * Thread-safe, evicting hash table designed to store line measurement
 * information.
 */
using LineMeasureCache = SimpleThreadSafeCache<LineMeasureCacheKey, LinesMeasurements, kSimpleThreadSafeCacheSizeCap>;

inline bool areTextAttributesEquivalentLayoutWise(const TextAttributes &lhs, const TextAttributes &rhs)
{
  // Here we check all attributes that affect layout metrics and don't check any
  // attributes that affect only a decorative aspect of displayed text (like
  // colors).
  return std::tie(
             lhs.fontFamily,
             lhs.fontWeight,
             lhs.fontStyle,
             lhs.fontVariant,
             lhs.fontVariationSettings,
             lhs.allowFontScaling,
             lhs.dynamicTypeRamp,
             lhs.textTransform,
             lhs.baseWritingDirection,
             lhs.lineBreakStrategy,
             lhs.lineBreakMode,
             lhs.layoutDirection,
             lhs.alignment,
             lhs.verticalAlign) ==
      std::tie(
             rhs.fontFamily,
             rhs.fontWeight,
             rhs.fontStyle,
             rhs.fontVariant,
             rhs.fontVariationSettings,
             rhs.allowFontScaling,
             rhs.dynamicTypeRamp,
             rhs.textTransform,
             rhs.baseWritingDirection,
             rhs.lineBreakStrategy,
             rhs.lineBreakMode,
             rhs.layoutDirection,
             rhs.alignment,
             rhs.verticalAlign) &&
      exactFloatEquality(lhs.fontSize, rhs.fontSize) &&
      exactFloatEquality(lhs.fontSizeMultiplier, rhs.fontSizeMultiplier) &&
      exactFloatEquality(lhs.letterSpacing, rhs.letterSpacing) && exactFloatEquality(lhs.lineHeight, rhs.lineHeight) &&
      exactFloatEquality(lhs.baselineShift, rhs.baselineShift) &&
      exactFloatEquality(lhs.maxFontSizeMultiplier, rhs.maxFontSizeMultiplier) && lhs.textEffects == rhs.textEffects;
}

namespace detail {

// Give every NaN one encoding and collapse the signed zeros
inline constexpr auto textCacheFloatBits = []<typename T>(T value) {
  using Bits = std::conditional_t<sizeof(T) == sizeof(uint32_t), uint32_t, uint64_t>;
  static_assert(std::numeric_limits<T>::is_iec559 && (sizeof(T) == sizeof(uint32_t) || sizeof(T) == sizeof(uint64_t)));
  constexpr auto infinity = std::bit_cast<Bits>(std::numeric_limits<T>::infinity());
  constexpr auto canonicalNaN = std::bit_cast<Bits>(std::numeric_limits<T>::quiet_NaN());
  const auto bits = std::bit_cast<Bits>(value);
  const auto magnitude = bits << 1;
  return magnitude > (infinity << 1) ? canonicalNaN : (magnitude == 0 ? Bits{0} : bits);
};

inline void combineTextCacheFloatPair(size_t &seed, Float first, Float second)
{
  const auto firstBits = textCacheFloatBits(first);
  const auto secondBits = textCacheFloatBits(second);
  if constexpr (sizeof(Float) == sizeof(uint32_t) && sizeof(size_t) == sizeof(uint64_t)) {
    const auto pair = (static_cast<uint64_t>(firstBits) << 32) | secondBits;
    // Fold high bits down at different offsets so power-of-two bucket indexes see both floats
    facebook::react::hash_combine(seed, pair ^ (pair >> 16) ^ (pair >> 47));
  } else {
    facebook::react::hash_combine(seed, firstBits, secondBits);
  }
}

template <typename... DisplayOptionals>
void combineTextCacheOptionals(size_t &seed, const TextAttributes &attributes, const DisplayOptionals &...display)
{
  facebook::react::hash_combine_optionals(
      seed,
      attributes.fontWeight,
      attributes.fontStyle,
      attributes.fontVariant,
      attributes.fontVariationSettings,
      attributes.allowFontScaling,
      attributes.dynamicTypeRamp,
      attributes.alignment,
      attributes.verticalAlign,
      display...);
}

template <bool IncludeDisplayAttributes>
size_t hashCacheTextAttributes(const TextAttributes &attributes)
{
  auto seed = std::hash<std::string>{}(attributes.fontFamily);
  facebook::react::hash_combine(seed, textCacheFloatBits(attributes.maxFontSizeMultiplier));
  combineTextCacheFloatPair(seed, attributes.fontSize, attributes.fontSizeMultiplier);
  combineTextCacheFloatPair(seed, attributes.letterSpacing, attributes.lineHeight);
  facebook::react::hash_combine(seed, textCacheFloatBits(attributes.baselineShift));
  if constexpr (IncludeDisplayAttributes) {
    size_t textEffectsHash = 0;
    for (const auto &effect : attributes.textEffects) {
      facebook::react::hash_combine(textEffectsHash, effect);
    }
    facebook::react::hash_combine(
        seed,
        attributes.foregroundColor,
        attributes.backgroundColor,
        attributes.textDecorationColor,
        attributes.textShadowColor,
        textEffectsHash);
    combineTextCacheFloatPair(seed, attributes.opacity, attributes.textShadowRadius);
    if (attributes.textShadowOffset) {
      combineTextCacheFloatPair(seed, attributes.textShadowOffset->width, attributes.textShadowOffset->height);
    }
    combineTextCacheOptionals(
        seed,
        attributes,
        attributes.textTransform,
        attributes.baseWritingDirection,
        attributes.lineBreakStrategy,
        attributes.lineBreakMode,
        attributes.textDecorationLineType,
        attributes.textDecorationStyle,
        attributes.isHighlighted,
        attributes.isPressable,
        attributes.layoutDirection,
        attributes.accessibilityRole,
        attributes.role);
  } else {
    combineTextCacheOptionals(seed, attributes);
  }
  return seed;
}

} // namespace detail

// Hash a subset of the attributes compared by areTextAttributesEquivalentLayoutWise
inline size_t textAttributesHashLayoutWise(const TextAttributes &attributes)
{
  return detail::hashCacheTextAttributes<false>(attributes);
}

inline bool areAttributedStringFragmentsEquivalentLayoutWise(
    const AttributedString::Fragment &lhs,
    const AttributedString::Fragment &rhs)
{
  return lhs.string == rhs.string && areTextAttributesEquivalentLayoutWise(lhs.textAttributes, rhs.textAttributes) &&
      // An inline element's inline-axis margin/border/padding is reserved as
      // real advance (box-model-scope.md G3), so it changes the measured size
      // and two runs differing only by it are NOT interchangeable. Only the
      // inline axis is compared: block-axis padding and border overflow the
      // line box rather than growing it (CSS2 §10.6.1), so they genuinely do
      // not affect layout — comparing them would only cost cache misses.
      lhs.leadingInlineSpace() == rhs.leadingInlineSpace() && lhs.trailingInlineSpace() == rhs.trailingInlineSpace() &&
      lhs.atomicInlineVerticalAlign == rhs.atomicInlineVerticalAlign &&
      // LayoutMetrics of an attachment fragment affects the size of a measured
      // attributed string.
      (!lhs.isAttachment() || (lhs.parentShadowView.layoutMetrics == rhs.parentShadowView.layoutMetrics));
}

inline bool areAttributedStringFragmentsEquivalentDisplayWise(
    const AttributedString::Fragment &lhs,
    const AttributedString::Fragment &rhs)
{
  return lhs.string == rhs.string && lhs.textAttributes.equalsForTextCache(rhs.textAttributes) &&
      std::tie(lhs.inlineBox, lhs.isInlineBoxStart, lhs.isInlineBoxEnd, lhs.atomicInlineVerticalAlign) ==
      std::tie(rhs.inlineBox, rhs.isInlineBoxStart, rhs.isInlineBoxEnd, rhs.atomicInlineVerticalAlign) &&
      exactFloatEquality(lhs.atomicInlineBaseline, rhs.atomicInlineBaseline) &&
      // LayoutMetrics of an attachment fragment affects the size of a measured
      // attributed string.
      (!lhs.isAttachment() || (lhs.parentShadowView.layoutMetrics == rhs.parentShadowView.layoutMetrics));
}

inline size_t attributedStringFragmentHashLayoutWise(const AttributedString::Fragment &fragment)
{
  // Here we are not taking `isAttachment` and `layoutMetrics` into account
  // because they are logically interdependent and this can break an invariant
  // between hash and equivalence functions (and cause cache misses).
  auto seed = std::hash<std::string>{}(fragment.string);
  facebook::react::hash_combine(seed, textAttributesHashLayoutWise(fragment.textAttributes));
  detail::combineTextCacheFloatPair(seed, fragment.leadingInlineSpace(), fragment.trailingInlineSpace());
  facebook::react::hash_combine(seed, fragment.atomicInlineVerticalAlign);
  return seed;
}

inline size_t attributedStringFragmentHashDisplayWise(const AttributedString::Fragment &fragment)
{
  // Here we are not taking `isAttachment` and `layoutMetrics` into account
  // because they are logically interdependent and this can break an invariant
  // between hash and equivalence functions (and cause cache misses).
  auto seed = std::hash<std::string>{}(fragment.string);
  facebook::react::hash_combine(seed, detail::hashCacheTextAttributes<true>(fragment.textAttributes));
  return seed;
}

inline bool areAttributedStringsEquivalentLayoutWise(const AttributedString &lhs, const AttributedString &rhs)
{
  auto &lhsFragment = lhs.getFragments();
  auto &rhsFragment = rhs.getFragments();

  if (lhsFragment.size() != rhsFragment.size()) {
    return false;
  }

  auto size = lhsFragment.size();
  for (auto i = size_t{0}; i < size; i++) {
    if (!areAttributedStringFragmentsEquivalentLayoutWise(lhsFragment.at(i), rhsFragment.at(i))) {
      return false;
    }
  }

  return true;
}

inline bool areAttributedStringsEquivalentDisplayWise(const AttributedString &lhs, const AttributedString &rhs)
{
  auto &lhsFragment = lhs.getFragments();
  auto &rhsFragment = rhs.getFragments();

  if (lhsFragment.size() != rhsFragment.size()) {
    return false;
  }

  auto size = lhsFragment.size();
  for (size_t i = 0; i < size; i++) {
    if (!areAttributedStringFragmentsEquivalentDisplayWise(lhsFragment.at(i), rhsFragment.at(i))) {
      return false;
    }
  }

  return true;
}

inline size_t attributedStringHashLayoutWise(const AttributedString &attributedString)
{
  auto seed = size_t{0};

  for (const auto &fragment : attributedString.getFragments()) {
    facebook::react::hash_combine(seed, attributedStringFragmentHashLayoutWise(fragment));
  }

  return seed;
}

inline size_t attributedStringHashDisplayWise(const AttributedString &attributedString)
{
  size_t seed = 0;

  for (const auto &fragment : attributedString.getFragments()) {
    facebook::react::hash_combine(seed, attributedStringFragmentHashDisplayWise(fragment));
  }

  return seed;
}

inline bool operator==(const TextMeasureCacheKey &lhs, const TextMeasureCacheKey &rhs)
{
  return areAttributedStringsEquivalentLayoutWise(lhs.attributedString, rhs.attributedString) &&
      lhs.paragraphAttributes.equalsForTextCache(rhs.paragraphAttributes) &&
      lhs.layoutConstraints == rhs.layoutConstraints &&
      exactFloatEquality(lhs.pointScaleFactor, rhs.pointScaleFactor) &&
      lhs.needsFragmentRects == rhs.needsFragmentRects && lhs.hugsWrappedLines == rhs.hugsWrappedLines;
}

inline bool operator==(const LineMeasureCacheKey &lhs, const LineMeasureCacheKey &rhs)
{
  return areAttributedStringsEquivalentLayoutWise(lhs.attributedString, rhs.attributedString) &&
      lhs.paragraphAttributes.equalsForTextCache(rhs.paragraphAttributes) && lhs.size == rhs.size;
}

inline bool operator==(const PreparedTextCacheKey &lhs, const PreparedTextCacheKey &rhs)
{
  return areAttributedStringsEquivalentDisplayWise(lhs.attributedString, rhs.attributedString) &&
      lhs.paragraphAttributes.equalsForTextCache(rhs.paragraphAttributes) &&
      lhs.layoutConstraints == rhs.layoutConstraints &&
      exactFloatEquality(lhs.pointScaleFactor, rhs.pointScaleFactor) &&
      lhs.needsFragmentRects == rhs.needsFragmentRects;
}

namespace detail {

inline size_t hashConstrainedTextCacheKey(
    size_t seed,
    const ParagraphAttributes &paragraphAttributes,
    const LayoutConstraints &constraints,
    Float pointScaleFactor,
    bool needsFragmentRects)
{
  facebook::react::hash_combine(
      seed,
      hashParagraphAttributes(paragraphAttributes, textCacheFloatBits),
      constraints,
      textCacheFloatBits(pointScaleFactor),
      needsFragmentRects);
  return seed;
}

} // namespace detail

} // namespace facebook::react

namespace std {

template <>
struct hash<facebook::react::TextMeasureCacheKey> {
  size_t operator()(const facebook::react::TextMeasureCacheKey &key) const
  {
    auto seed = facebook::react::detail::hashConstrainedTextCacheKey(
        attributedStringHashLayoutWise(key.attributedString),
        key.paragraphAttributes,
        key.layoutConstraints,
        key.pointScaleFactor,
        key.needsFragmentRects);
    facebook::react::hash_combine(seed, key.hugsWrappedLines);
    return seed;
  }
};

template <>
struct hash<facebook::react::LineMeasureCacheKey> {
  size_t operator()(const facebook::react::LineMeasureCacheKey &key) const
  {
    return facebook::react::hash_combine(
        attributedStringHashLayoutWise(key.attributedString),
        facebook::react::detail::hashParagraphAttributes(
            key.paragraphAttributes, facebook::react::detail::textCacheFloatBits),
        key.size);
  }
};

template <>
struct hash<facebook::react::PreparedTextCacheKey> {
  size_t operator()(const facebook::react::PreparedTextCacheKey &key) const
  {
    return facebook::react::detail::hashConstrainedTextCacheKey(
        attributedStringHashDisplayWise(key.attributedString),
        key.paragraphAttributes,
        key.layoutConstraints,
        key.pointScaleFactor,
        key.needsFragmentRects);
  }
};

} // namespace std

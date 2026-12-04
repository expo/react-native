/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>

#include <folly/dynamic.h>
#include <react/featureflags/ReactNativeFeatureFlags.h>
#include <react/featureflags/ReactNativeFeatureFlagsDefaults.h>
#include <react/renderer/components/image/ImageProps.h>
#include <react/renderer/components/scrollview/BaseScrollViewProps.h>
#include <react/renderer/components/text/BaseParagraphProps.h>
#include <react/renderer/components/text/InlineTextTagShadowNodes.h>
#include <react/renderer/components/text/TextProps.h>
#include <react/renderer/components/textinput/BaseTextInputProps.h>
#include <react/renderer/components/view/AccessibilityProps.h>
#include <react/renderer/components/view/BaseViewProps.h>
#include <react/renderer/components/view/YogaStylableProps.h>
#include <react/renderer/core/Props.h>
#include <react/renderer/core/PropsMacros.h>
#include <react/renderer/core/PropsParserContext.h>
#include <react/renderer/core/RawProps.h>
#include <react/renderer/core/RawPropsParser.h>
#include <react/utils/FloatComparison.h>

#include <memory>

namespace facebook::react {

namespace {

class StringChildrenFlagProvider : public ReactNativeFeatureFlagsDefaults {
 public:
  explicit StringChildrenFlagProvider(
      bool stringChildren,
      bool colorSpaces = false)
      : stringChildren_(stringChildren), colorSpaces_(colorSpaces) {}

  bool enableStringChildren() override {
    return stringChildren_;
  }

  bool enableColorSpaces() override {
    return colorSpaces_;
  }

 private:
  bool stringChildren_;
  bool colorSpaces_;
};

class ScopedFeatureFlags {
 public:
  explicit ScopedFeatureFlags(bool stringChildren, bool colorSpaces = false) {
    ReactNativeFeatureFlags::dangerouslyReset();
    ReactNativeFeatureFlags::override(
        std::make_unique<StringChildrenFlagProvider>(
            stringChildren, colorSpaces));
  }

  ~ScopedFeatureFlags() {
    ReactNativeFeatureFlags::dangerouslyReset();
  }
};

template <typename PropsT>
std::pair<PropsT, PropsT> buildBothWays(
    const folly::dynamic& rawPropsValue,
    const PropsT& sourceProps = PropsT{}) {
  ContextContainer contextContainer{};
  PropsParserContext context{-1, contextContainer};

  RawProps classicRaw{rawPropsValue};
  RawPropsParser parser{};
  parser.prepare<PropsT>();
  classicRaw.parse(parser);
  PropsT classic{context, sourceProps, classicRaw};

  RawProps pushRaw{rawPropsValue};
  PropsT pushed{sourceProps};
  pushRaw.forEachItem([&](std::string_view name, const RawValue& value) {
    pushed.setProp(context, RAW_PROPS_KEY_HASH(name), name.data(), value);
  });

  return {std::move(classic), std::move(pushed)};
}

void expectPropsEqual(const Props& a, const Props& b) {
  EXPECT_EQ(a.nativeId, b.nativeId);
}

void expectAccessibilityPropsEqual(
    const AccessibilityProps& a,
    const AccessibilityProps& b) {
  EXPECT_EQ(a.accessible, b.accessible);
  EXPECT_EQ(a.accessibilityState, b.accessibilityState);
  EXPECT_EQ(a.accessibilityLabel, b.accessibilityLabel);
  EXPECT_EQ(a.accessibilityOrder, b.accessibilityOrder);
  EXPECT_EQ(a.accessibilityLabelledBy, b.accessibilityLabelledBy);
  EXPECT_EQ(a.accessibilityLiveRegion, b.accessibilityLiveRegion);
  EXPECT_EQ(a.accessibilityHint, b.accessibilityHint);
  EXPECT_EQ(a.accessibilityLanguage, b.accessibilityLanguage);
  EXPECT_EQ(a.accessibilityLargeContentTitle, b.accessibilityLargeContentTitle);
  EXPECT_EQ(a.accessibilityValue, b.accessibilityValue);
  EXPECT_EQ(a.accessibilityActions, b.accessibilityActions);
  EXPECT_EQ(
      a.accessibilityShowsLargeContentViewer,
      b.accessibilityShowsLargeContentViewer);
  EXPECT_EQ(a.accessibilityViewIsModal, b.accessibilityViewIsModal);
  EXPECT_EQ(a.accessibilityElementsHidden, b.accessibilityElementsHidden);
  EXPECT_EQ(
      a.accessibilityIgnoresInvertColors, b.accessibilityIgnoresInvertColors);
  EXPECT_EQ(
      a.accessibilityRespondsToUserInteraction,
      b.accessibilityRespondsToUserInteraction);
  EXPECT_EQ(a.onAccessibilityTap, b.onAccessibilityTap);
  EXPECT_EQ(a.onAccessibilityMagicTap, b.onAccessibilityMagicTap);
  EXPECT_EQ(a.onAccessibilityEscape, b.onAccessibilityEscape);
  EXPECT_EQ(a.onAccessibilityAction, b.onAccessibilityAction);
  EXPECT_EQ(a.importantForAccessibility, b.importantForAccessibility);
  EXPECT_EQ(a.testId, b.testId);
  EXPECT_EQ(a.accessibilityRole, b.accessibilityRole);
  EXPECT_EQ(a.role, b.role);
  EXPECT_EQ(a.accessibilityTraits, b.accessibilityTraits);
}

void expectYogaStylablePropsEqual(
    const YogaStylableProps& a,
    const YogaStylableProps& b) {
  expectPropsEqual(a, b);
  EXPECT_EQ(a.yogaStyle, b.yogaStyle);
  EXPECT_EQ(a.yogaStyle.overflowClip(), b.yogaStyle.overflowClip());
  EXPECT_EQ(a.environmentDependencies.size(), b.environmentDependencies.size());
  for (size_t i = 0; i <
       std::min(a.environmentDependencies.size(),
                b.environmentDependencies.size());
       ++i) {
    EXPECT_EQ(
        a.environmentDependencies[i].variable,
        b.environmentDependencies[i].variable);
    EXPECT_EQ(
        a.environmentDependencies[i].target,
        b.environmentDependencies[i].target);
    EXPECT_EQ(
        a.environmentDependencies[i].slot, b.environmentDependencies[i].slot);
    EXPECT_TRUE(floatEquality(
        a.environmentDependencies[i].fallback,
        b.environmentDependencies[i].fallback));
    EXPECT_TRUE(floatEquality(
        a.environmentDependencies[i].offset,
        b.environmentDependencies[i].offset));
    EXPECT_EQ(
        a.environmentDependencies[i].expression,
        b.environmentDependencies[i].expression);
  }
  EXPECT_EQ(a.insetInlineStart, b.insetInlineStart);
  EXPECT_EQ(a.insetInlineEnd, b.insetInlineEnd);
  EXPECT_EQ(a.marginInline, b.marginInline);
  EXPECT_EQ(a.marginInlineStart, b.marginInlineStart);
  EXPECT_EQ(a.marginInlineEnd, b.marginInlineEnd);
  EXPECT_EQ(a.marginBlock, b.marginBlock);
  EXPECT_EQ(a.paddingInline, b.paddingInline);
  EXPECT_EQ(a.paddingInlineStart, b.paddingInlineStart);
  EXPECT_EQ(a.paddingInlineEnd, b.paddingInlineEnd);
  EXPECT_EQ(a.paddingBlock, b.paddingBlock);
  EXPECT_EQ(a.borderBlockWidth, b.borderBlockWidth);
  EXPECT_EQ(a.borderInlineWidth, b.borderInlineWidth);
  EXPECT_EQ(a.borderInlineStartWidth, b.borderInlineStartWidth);
  EXPECT_EQ(a.borderInlineEndWidth, b.borderInlineEndWidth);
  EXPECT_EQ(a.insetBlockStart, b.insetBlockStart);
  EXPECT_EQ(a.insetBlockEnd, b.insetBlockEnd);
  EXPECT_EQ(a.marginBlockStart, b.marginBlockStart);
  EXPECT_EQ(a.marginBlockEnd, b.marginBlockEnd);
  EXPECT_EQ(a.paddingBlockStart, b.paddingBlockStart);
  EXPECT_EQ(a.paddingBlockEnd, b.paddingBlockEnd);
  EXPECT_EQ(a.borderBlockStartWidth, b.borderBlockStartWidth);
  EXPECT_EQ(a.borderBlockEndWidth, b.borderBlockEndWidth);
  EXPECT_EQ(a.displayBlock, b.displayBlock);
  EXPECT_EQ(a.displayFlowRoot, b.displayFlowRoot);
  EXPECT_EQ(a.displayInline, b.displayInline);
  EXPECT_EQ(a.displayInlineAtomic, b.displayInlineAtomic);
  EXPECT_EQ(a.verticalAlign, b.verticalAlign);
  EXPECT_EQ(a.hasExplicitJustifyContent, b.hasExplicitJustifyContent);
  EXPECT_EQ(a.hasExplicitAlignContent, b.hasExplicitAlignContent);
}

void expectBaseViewPropsEqual(const BaseViewProps& a, const BaseViewProps& b) {
  expectYogaStylablePropsEqual(a, b);
  expectAccessibilityPropsEqual(a, b);

  EXPECT_TRUE(floatEquality(a.opacity, b.opacity));
  EXPECT_EQ(a.backgroundColor, b.backgroundColor);
  EXPECT_EQ(a.inheritedColor, b.inheritedColor);
  EXPECT_TRUE(floatEquality(a.inheritedFontSize, b.inheritedFontSize));
  EXPECT_TRUE(floatEquality(a.inheritedFontSizeEm, b.inheritedFontSizeEm));
  EXPECT_TRUE(floatEquality(a.inheritedFontSizeRem, b.inheritedFontSizeRem));
  EXPECT_EQ(a.inheritedFontFamily, b.inheritedFontFamily);
  EXPECT_EQ(a.inheritedFontWeight, b.inheritedFontWeight);
  EXPECT_EQ(a.inheritedFontStyle, b.inheritedFontStyle);
  EXPECT_EQ(a.inheritedFontVariant, b.inheritedFontVariant);
  EXPECT_TRUE(
      floatEquality(a.inheritedLetterSpacing, b.inheritedLetterSpacing));
  EXPECT_TRUE(floatEquality(a.inheritedLineHeight, b.inheritedLineHeight));
  EXPECT_EQ(a.inheritedTextAlign, b.inheritedTextAlign);
  EXPECT_EQ(a.inheritedTextTransform, b.inheritedTextTransform);
  EXPECT_EQ(a.inheritedDynamicTypeRamp, b.inheritedDynamicTypeRamp);
  EXPECT_EQ(a.inheritedWhiteSpace, b.inheritedWhiteSpace);
  EXPECT_EQ(a.inheritedOverflowWrap, b.inheritedOverflowWrap);
  EXPECT_EQ(a.inheritedHugsWrappedLines, b.inheritedHugsWrappedLines);
  EXPECT_EQ(a.inheritedDynamicRangeLimit, b.inheritedDynamicRangeLimit);
  EXPECT_TRUE(floatEquality(a.uaMarginBlockEm, b.uaMarginBlockEm));
  EXPECT_TRUE(floatEquality(a.uaMarginBlockRem, b.uaMarginBlockRem));
  EXPECT_TRUE(floatEquality(a.uaFontSizeEm, b.uaFontSizeEm));
  EXPECT_EQ(a.uaFontWeight, b.uaFontWeight);
  EXPECT_EQ(a.hasInheritedTextProps, b.hasInheritedTextProps);
  EXPECT_EQ(a.cascadeReset, b.cascadeReset);

  EXPECT_EQ(a.cssExtras == nullptr, b.cssExtras == nullptr);
  if (a.cssExtras != nullptr && b.cssExtras != nullptr) {
    EXPECT_TRUE(a.cssExtras->rawsEqual(*b.cssExtras));
    EXPECT_EQ(a.cssExtras->transitions.size(), b.cssExtras->transitions.size());
    for (size_t i = 0; i <
         std::min(a.cssExtras->transitions.size(),
                  b.cssExtras->transitions.size());
         ++i) {
      EXPECT_EQ(
          a.cssExtras->transitions[i].property,
          b.cssExtras->transitions[i].property);
      EXPECT_TRUE(floatEquality(
          a.cssExtras->transitions[i].duration,
          b.cssExtras->transitions[i].duration));
      EXPECT_TRUE(floatEquality(
          a.cssExtras->transitions[i].delay,
          b.cssExtras->transitions[i].delay));
      EXPECT_EQ(
          a.cssExtras->transitions[i].timingFunction,
          b.cssExtras->transitions[i].timingFunction);
    }
    EXPECT_EQ(
        a.cssExtras->animation.has_value(), b.cssExtras->animation.has_value());
    if (a.cssExtras->animation && b.cssExtras->animation) {
      EXPECT_EQ(
          a.cssExtras->animation->keyframes.size(),
          b.cssExtras->animation->keyframes.size());
      EXPECT_TRUE(floatEquality(
          a.cssExtras->animation->duration, b.cssExtras->animation->duration));
      EXPECT_TRUE(floatEquality(
          a.cssExtras->animation->delay, b.cssExtras->animation->delay));
      EXPECT_EQ(
          a.cssExtras->animation->timingFunction,
          b.cssExtras->animation->timingFunction);
      EXPECT_TRUE(floatEquality(
          a.cssExtras->animation->iterations,
          b.cssExtras->animation->iterations));
      EXPECT_EQ(
          a.cssExtras->animation->direction, b.cssExtras->animation->direction);
      EXPECT_EQ(
          a.cssExtras->animation->fillMode, b.cssExtras->animation->fillMode);
    }
  }

  EXPECT_EQ(a.borderRadii, b.borderRadii);
  EXPECT_EQ(a.borderColors, b.borderColors);
  EXPECT_EQ(a.borderCurves, b.borderCurves);
  EXPECT_EQ(a.cornerShapes, b.cornerShapes);
  EXPECT_EQ(a.borderStyles, b.borderStyles);
  EXPECT_EQ(a.outlineColor, b.outlineColor);
  EXPECT_TRUE(floatEquality(a.outlineOffset, b.outlineOffset));
  EXPECT_EQ(a.outlineStyle, b.outlineStyle);
  EXPECT_TRUE(floatEquality(a.outlineWidth, b.outlineWidth));
  EXPECT_EQ(a.shadowColor, b.shadowColor);
  EXPECT_EQ(a.shadowOffset, b.shadowOffset);
  EXPECT_TRUE(floatEquality(a.shadowOpacity, b.shadowOpacity));
  EXPECT_TRUE(floatEquality(a.shadowRadius, b.shadowRadius));
  EXPECT_EQ(a.cursor, b.cursor);
  EXPECT_EQ(a.userSelect, b.userSelect);
  EXPECT_EQ(a.textOverflow, b.textOverflow);
  EXPECT_EQ(a.lineClamp, b.lineClamp);
  EXPECT_EQ(a.boxShadow, b.boxShadow);
  EXPECT_EQ(a.filter, b.filter);
  EXPECT_EQ(a.backgroundImage, b.backgroundImage);
  EXPECT_EQ(a.backgroundSize, b.backgroundSize);
  EXPECT_EQ(a.backgroundPosition, b.backgroundPosition);
  EXPECT_EQ(a.backgroundRepeat, b.backgroundRepeat);
  EXPECT_EQ(a.backgroundAttachmentFixed, b.backgroundAttachmentFixed);
  EXPECT_EQ(a.mixBlendMode, b.mixBlendMode);
  EXPECT_EQ(a.isolation, b.isolation);
  EXPECT_EQ(a.transform, b.transform);
  EXPECT_EQ(a.transformOrigin, b.transformOrigin);
  EXPECT_EQ(a.backfaceVisibility, b.backfaceVisibility);
  EXPECT_EQ(a.shouldRasterize, b.shouldRasterize);
  EXPECT_EQ(a.zIndex, b.zIndex);
  EXPECT_EQ(a.pointerEvents, b.pointerEvents);
  EXPECT_EQ(a.hitSlop, b.hitSlop);
  EXPECT_EQ(a.onLayout, b.onLayout);
  EXPECT_EQ(a.onSafeAreaInsetsChange, b.onSafeAreaInsetsChange);
  EXPECT_EQ(a.events, b.events);
  EXPECT_EQ(a.collapsable, b.collapsable);
  EXPECT_EQ(a.collapsableChildren, b.collapsableChildren);
  EXPECT_EQ(a.removeClippedSubviews, b.removeClippedSubviews);
}

void expectBaseTextPropsEqual(const BaseTextProps& a, const BaseTextProps& b) {
  EXPECT_EQ(a.textAttributes, b.textAttributes);
  EXPECT_EQ(a.inlineBox, b.inlineBox);
  EXPECT_EQ(a.cascadeResetAll, b.cascadeResetAll);
}

} // namespace

TEST(PropsIteratorSetterParityTest, PropsMatchesClassic) {
  folly::dynamic raw = folly::dynamic::object("nativeID", "root-node");
  auto [classic, pushed] = buildBothWays<Props>(raw);
  expectPropsEqual(classic, pushed);
  EXPECT_EQ(pushed.nativeId, "root-node");

  folly::dynamic reset = folly::dynamic::object("nativeID", nullptr);
  auto [classicReset, pushedReset] = buildBothWays<Props>(reset, classic);
  expectPropsEqual(classicReset, pushedReset);
  EXPECT_EQ(pushedReset.nativeId, "");
}

TEST(PropsIteratorSetterParityTest, YogaStylablePropsMatchesClassic) {
  folly::dynamic raw = folly::dynamic::object("nativeID", "grid-container")(
      "direction", "rtl")("flexDirection", "row-reverse")(
      "alignItems", "center")("alignSelf", "flex-end")("flexWrap", "wrap")(
      "overflow", "clip")("display", "grid")("verticalAlign", "middle")(
      "gridTemplateColumns", "100px 1fr repeat(auto-fill, 50px)")(
      "gridTemplateRows", "auto 2fr")("gridAutoColumns", "40px")(
      "gridAutoRows", "20px")("gridColumnStart", "2")(
      "gridColumnEnd", "span 2")("gridRowStart", "1")("gridRowEnd", "3")(
      "order", 3)("gridAutoFlow", "dense")("flowTolerance", 12)(
      "gridTemplateAreas", "\"a b\" \"a c\"")("gridArea", "a")(
      "justifyItems", "center")("justifySelf", "flex-end")("float", "left")(
      "clear", "both")("flex", 2)("flexGrow", 1.5)("flexShrink", 0.5)(
      "flexBasis", 64)("position", "absolute")("rowGap", 4)("columnGap", 8)(
      "gap", 6)("aspectRatio", 1.5)("boxSizing", "content-box")("width", 200)(
      "height", "50%")("minWidth", 50)("minHeight", 40)("maxWidth", 400)(
      "maxHeight", 300)("left", 1)("top", 2)("right", 3)("bottom", 4)(
      "marginLeft", 5)("marginTop", "env(safe-area-inset-top, 10px)")(
      "paddingHorizontal", 12)("borderWidth", 2)("marginInlineStart", 7)(
      "paddingBlockEnd", 9)("borderInlineWidth", 3);

  auto [classic, pushed] = buildBothWays<YogaStylableProps>(raw);
  expectYogaStylablePropsEqual(classic, pushed);
  // Grid display defaults omitted justifyContent/alignContent to Stretch.
  EXPECT_EQ(pushed.yogaStyle.justifyContent(), yoga::Justify::Stretch);
  EXPECT_EQ(pushed.yogaStyle.alignContent(), yoga::Align::Stretch);
  EXPECT_TRUE(pushed.yogaStyle.overflowClip());
  EXPECT_EQ(pushed.verticalAlign, AtomicInlineVerticalAlign::Middle);
  EXPECT_EQ(pushed.yogaStyle.order(), 3);
  ASSERT_EQ(pushed.environmentDependencies.size(), 1u);

  // Explicit justifyContent before display:'grid' must survive display:'grid'.
  folly::dynamic explicitBeforeDisplay =
      folly::dynamic::object("justifyContent", "flex-start")(
          "alignContent", "center")("display", "grid");
  auto [classicExp, pushedExp] =
      buildBothWays<YogaStylableProps>(explicitBeforeDisplay);
  expectYogaStylablePropsEqual(classicExp, pushedExp);
  EXPECT_EQ(pushedExp.yogaStyle.justifyContent(), yoga::Justify::FlexStart);
  EXPECT_EQ(pushedExp.yogaStyle.alignContent(), yoga::Align::Center);

  // Incremental update changing display back to flex and clearing env().
  folly::dynamic update = folly::dynamic::object("display", "flex")(
      "overflow", "visible")("marginTop", 15);
  auto [classicUpd, pushedUpd] =
      buildBothWays<YogaStylableProps>(update, classic);
  expectYogaStylablePropsEqual(classicUpd, pushedUpd);
  EXPECT_EQ(pushedUpd.yogaStyle.justifyContent(), yoga::Justify::FlexStart);
  EXPECT_FALSE(pushedUpd.yogaStyle.overflowClip());
  EXPECT_TRUE(pushedUpd.environmentDependencies.empty());
}

TEST(PropsIteratorSetterParityTest, BaseViewPropsMatchesClassic) {
  for (bool stringChildren : {false, true}) {
    ScopedFeatureFlags flags{stringChildren, /*colorSpaces*/ true};

    folly::dynamic raw = folly::dynamic::object("nativeID", "view-1")(
        "testID", "view-test")("accessible", true)(
        "accessibilityLabel", "card")("accessibilityHint", "opens detail")(
        "accessibilityRole", "button")("role", "link")(
        "accessibilityState",
        folly::dynamic::object("disabled", true)("selected", true))(
        "accessibilityLiveRegion", "polite")(
        "importantForAccessibility", "no-hide-descendants")("opacity", 0.75)(
        "backgroundColor", 0xFF112233)("color", 0xFF445566)("fontSize", 24)(
        "fontSizeEm", 1.25)("fontSizeRem", 1.5)("fontFamily", "System")(
        "fontWeight", "700")("fontStyle", "italic")("letterSpacing", 0.5)(
        "lineHeight", 28)("textAlign", "center")("textTransform", "uppercase")(
        "dynamicTypeRamp", "headline")("whiteSpace", "nowrap")(
        "overflowWrap", "anywhere")("experimental_hugsWrappedLines", true)(
        "dynamicRangeLimit", "standard")("uaMarginBlockEm", 0.67)(
        "uaFontSizeEm", 2.0)("uaFontWeight", "bold")("all", "initial")(
        "display", "grid-lanes")("flowTolerance", "normal")("borderRadius", 8)(
        "borderTopLeftRadius", 4)("borderColor", 0xFF00FF00)(
        "borderLeftColor", 0xFF0000FF)("borderStyle", "dashed")(
        "outlineColor", 0xFFFF0000)("outlineOffset", 2)(
        "outlineStyle", "dotted")("outlineWidth", 1)("shadowColor", 0xFF000000)(
        "shadowOffset", folly::dynamic::object("width", 1)("height", 2))(
        "shadowOpacity", 0.5)("shadowRadius", 6)("cursor", "pointer")(
        "userSelect", "text")("textOverflow", "ellipsis")("lineClamp", 2)(
        "mixBlendMode", "multiply")("isolation", "isolate")(
        "backfaceVisibility", "hidden")("shouldRasterizeIOS", true)(
        "zIndex", 10)("pointerEvents", "box-none")(
        "hitSlop",
        folly::dynamic::object("top", 4)("bottom", 4)("left", 4)("right", 4))(
        "onLayout", true)("experimental_onSafeAreaInsetsChange", true)(
        "onClick", true)("onPointerDown", true)("collapsable", false)(
        "collapsableChildren", false)("removeClippedSubviews", true)(
        "experimental_environmentSafeAreaInsets",
        folly::dynamic::object("top", 44)("bottom", 34)("left", 0)("right", 0))(
        "transitionProperty", "opacity, height")(
        "transitionDuration", "200ms, 0.4s")("transitionDelay", "50ms")(
        "transitionTimingFunction", "ease-in, steps(4, jump-start)")(
        "animationKeyframes",
        "[{\"offset\":0,\"opacity\":0},{\"offset\":1,\"opacity\":1}]")(
        "animationDuration", "300ms")("animationDelay", "10ms")(
        "animationTimingFunction", "linear")("animationIterationCount", 2)(
        "animationDirection", "alternate")("animationFillMode", "forwards");

    auto [classic, pushed] = buildBothWays<BaseViewProps>(raw);
    expectBaseViewPropsEqual(classic, pushed);
    EXPECT_TRUE(pushed.shouldRasterize);
    ASSERT_NE(pushed.cssExtras, nullptr);
    EXPECT_EQ(pushed.cssExtras->transitions.size(), 2u);
    EXPECT_TRUE(pushed.cssExtras->animation.has_value());
    if (stringChildren) {
      EXPECT_EQ(pushed.cascadeReset, BaseViewProps::CascadeReset::Initial);
      EXPECT_FLOAT_EQ(pushed.yogaStyle.flowTolerance().emSize, 24.0f);
    }

    // Incremental update clearing transitions, animation and all
    folly::dynamic update =
        folly::dynamic::object("shouldRasterizeIOS", nullptr)("all", "unset")(
            "transitionProperty", nullptr)("transitionDuration", nullptr)(
            "transitionDelay", nullptr)("transitionTimingFunction", nullptr)(
            "animationKeyframes", nullptr)("animationDuration", nullptr)(
            "animationDelay", nullptr)("animationTimingFunction", nullptr)(
            "animationDirection", nullptr)("animationFillMode", nullptr);
    auto [classicUpd, pushedUpd] =
        buildBothWays<BaseViewProps>(update, classic);
    expectBaseViewPropsEqual(classicUpd, pushedUpd);
  }
}

TEST(PropsIteratorSetterParityTest, ImagePropsMatchesClassic) {
  folly::dynamic raw = folly::dynamic::object(
      "source",
      folly::dynamic::array(
          folly::dynamic::object("uri", "https://example.com/a.png")(
              "width", 100)("height", 50)))(
      "defaultSource",
      folly::dynamic::object("uri", "https://example.com/default.png"))(
      "loadingIndicatorSrc",
      folly::dynamic::object("uri", "https://example.com/load.png"))(
      "resizeMode", "contain")("blurRadius", 4.5)(
      "capInsets",
      folly::dynamic::object("top", 1)("left", 2)("bottom", 3)("right", 4))(
      "tintColor", 0xFF123456)("internal_analyticTag", "hero")(
      "resizeMethod", "scale")("resizeMultiplier", 2.0)(
      "shouldNotifyLoadEvents", true)("overlayColor", 0xFF654321)(
      "fadeDuration", 150)("progressiveRenderingEnabled", true)(
      "dynamicRangeLimit", "constrained")("verticalAlign", "top");

  auto [classic, pushed] = buildBothWays<ImageProps>(raw);
  expectBaseViewPropsEqual(classic, pushed);
  EXPECT_EQ(classic.sources, pushed.sources);
  EXPECT_EQ(classic.defaultSource, pushed.defaultSource);
  EXPECT_EQ(classic.loadingIndicatorSource, pushed.loadingIndicatorSource);
  EXPECT_EQ(classic.resizeMode, pushed.resizeMode);
  EXPECT_TRUE(floatEquality(classic.blurRadius, pushed.blurRadius));
  EXPECT_EQ(classic.capInsets, pushed.capInsets);
  EXPECT_EQ(classic.tintColor, pushed.tintColor);
  EXPECT_EQ(classic.internal_analyticTag, pushed.internal_analyticTag);
  EXPECT_EQ(classic.resizeMethod, pushed.resizeMethod);
  EXPECT_TRUE(floatEquality(classic.resizeMultiplier, pushed.resizeMultiplier));
  EXPECT_EQ(classic.shouldNotifyLoadEvents, pushed.shouldNotifyLoadEvents);
  EXPECT_EQ(classic.overlayColor, pushed.overlayColor);
  EXPECT_EQ(classic.fadeDuration, pushed.fadeDuration);
  EXPECT_EQ(
      classic.progressiveRenderingEnabled, pushed.progressiveRenderingEnabled);
  EXPECT_EQ(classic.dynamicRangeLimit, pushed.dynamicRangeLimit);
}

TEST(PropsIteratorSetterParityTest, BaseScrollViewPropsMatchesClassic) {
  folly::dynamic raw = folly::dynamic::object("alwaysBounceHorizontal", true)(
      "alwaysBounceVertical", true)("bounces", false)("bouncesZoom", false)(
      "canCancelContentTouches", false)("centerContent", true)(
      "automaticallyAdjustContentInsets", true)(
      "automaticallyAdjustsScrollIndicatorInsets", false)(
      "automaticallyAdjustKeyboardInsets", true)("decelerationRate", 0.99)(
      "endDraggingSensitivityMultiplier", 1.5)("directionalLockEnabled", true)(
      "indicatorStyle", "white")("keyboardDismissMode", "on-drag")(
      "maintainVisibleContentPosition",
      folly::dynamic::object("minIndexForVisible", 1)(
          "autoscrollToTopThreshold", 10))("maximumZoomScale", 3.0)(
      "minimumZoomScale", 0.5)("scrollEnabled", false)("pagingEnabled", true)(
      "pinchGestureEnabled", false)("scrollsToTop", false)(
      "showsHorizontalScrollIndicator", false)(
      "showsVerticalScrollIndicator", false)("persistentScrollbar", true)(
      "horizontal", false)("contentSizeIncludesOverflow", true)(
      "expandCrossAxisToContent", true)("scrollEventThrottle", 16.0)(
      "zoomScale", 1.25)(
      "contentInset",
      folly::dynamic::object("top", 1)("left", 2)("bottom", 3)("right", 4))(
      "contentOffset", folly::dynamic::object("x", 10)("y", 20))(
      "scrollIndicatorInsets",
      folly::dynamic::object("top", 5)("left", 6)("bottom", 7)("right", 8))(
      "snapToInterval", 50.0)("snapToAlignment", "center")(
      "disableIntervalMomentum", true)(
      "snapToOffsets", folly::dynamic::array(0.0, 100.0, 200.0))(
      "snapToStart", false)("snapToEnd", false)(
      "contentInsetAdjustmentBehavior", "automatic")(
      "scrollToOverflowEnabled", true)("isInvertedVirtualizedList", true);

  auto [classic, pushed] = buildBothWays<BaseScrollViewProps>(raw);
  expectBaseViewPropsEqual(classic, pushed);
  EXPECT_EQ(classic.alwaysBounceHorizontal, pushed.alwaysBounceHorizontal);
  EXPECT_EQ(classic.alwaysBounceVertical, pushed.alwaysBounceVertical);
  EXPECT_EQ(classic.bounces, pushed.bounces);
  EXPECT_EQ(classic.bouncesZoom, pushed.bouncesZoom);
  EXPECT_EQ(classic.canCancelContentTouches, pushed.canCancelContentTouches);
  EXPECT_EQ(classic.centerContent, pushed.centerContent);
  EXPECT_EQ(
      classic.automaticallyAdjustContentInsets,
      pushed.automaticallyAdjustContentInsets);
  EXPECT_EQ(
      classic.automaticallyAdjustsScrollIndicatorInsets,
      pushed.automaticallyAdjustsScrollIndicatorInsets);
  EXPECT_EQ(
      classic.automaticallyAdjustKeyboardInsets,
      pushed.automaticallyAdjustKeyboardInsets);
  EXPECT_TRUE(floatEquality(classic.decelerationRate, pushed.decelerationRate));
  EXPECT_TRUE(floatEquality(
      classic.endDraggingSensitivityMultiplier,
      pushed.endDraggingSensitivityMultiplier));
  EXPECT_EQ(classic.directionalLockEnabled, pushed.directionalLockEnabled);
  EXPECT_EQ(classic.indicatorStyle, pushed.indicatorStyle);
  EXPECT_EQ(classic.keyboardDismissMode, pushed.keyboardDismissMode);
  EXPECT_EQ(
      classic.maintainVisibleContentPosition,
      pushed.maintainVisibleContentPosition);
  EXPECT_TRUE(floatEquality(classic.maximumZoomScale, pushed.maximumZoomScale));
  EXPECT_TRUE(floatEquality(classic.minimumZoomScale, pushed.minimumZoomScale));
  EXPECT_EQ(classic.scrollEnabled, pushed.scrollEnabled);
  EXPECT_EQ(classic.pagingEnabled, pushed.pagingEnabled);
  EXPECT_EQ(classic.pinchGestureEnabled, pushed.pinchGestureEnabled);
  EXPECT_EQ(classic.scrollsToTop, pushed.scrollsToTop);
  EXPECT_EQ(
      classic.showsHorizontalScrollIndicator,
      pushed.showsHorizontalScrollIndicator);
  EXPECT_EQ(
      classic.showsVerticalScrollIndicator,
      pushed.showsVerticalScrollIndicator);
  EXPECT_EQ(classic.persistentScrollbar, pushed.persistentScrollbar);
  EXPECT_EQ(classic.horizontal, pushed.horizontal);
  EXPECT_EQ(
      classic.contentSizeIncludesOverflow, pushed.contentSizeIncludesOverflow);
  EXPECT_EQ(classic.expandCrossAxisToContent, pushed.expandCrossAxisToContent);
  EXPECT_TRUE(
      floatEquality(classic.scrollEventThrottle, pushed.scrollEventThrottle));
  EXPECT_TRUE(floatEquality(classic.zoomScale, pushed.zoomScale));
  EXPECT_EQ(classic.contentInset, pushed.contentInset);
  EXPECT_EQ(classic.contentOffset, pushed.contentOffset);
  EXPECT_EQ(classic.scrollIndicatorInsets, pushed.scrollIndicatorInsets);
  EXPECT_TRUE(floatEquality(classic.snapToInterval, pushed.snapToInterval));
  EXPECT_EQ(classic.snapToAlignment, pushed.snapToAlignment);
  EXPECT_EQ(classic.disableIntervalMomentum, pushed.disableIntervalMomentum);
  EXPECT_EQ(classic.snapToOffsets, pushed.snapToOffsets);
  EXPECT_EQ(classic.snapToStart, pushed.snapToStart);
  EXPECT_EQ(classic.snapToEnd, pushed.snapToEnd);
  EXPECT_EQ(
      classic.contentInsetAdjustmentBehavior,
      pushed.contentInsetAdjustmentBehavior);
  EXPECT_EQ(classic.scrollToOverflowEnabled, pushed.scrollToOverflowEnabled);
  EXPECT_EQ(
      classic.isInvertedVirtualizedList, pushed.isInvertedVirtualizedList);
}

TEST(PropsIteratorSetterParityTest, TextPropsMatchesClassic) {
  ScopedFeatureFlags flags{/*stringChildren*/ true};

  // Deliberately include specific edges before broader shorthands to verify
  // inlineBox precedence is independent of property iteration order.
  folly::dynamic raw = folly::dynamic::object("nativeID", "inline-text")(
      "color", 0xFFAA0000)("fontFamily", "Menlo")("fontSize", 16)(
      "fontSizeEm", 0.85)("fontSizeRem", 1.1)("uaFontSizeEm", 0.8125)(
      "fontSizeMultiplier", 1.2)("fontWeight", "600")("fontStyle", "italic")(
      "allowFontScaling", false)("maxFontSizeMultiplier", 2.0)(
      "dynamicTypeRamp", "body")("letterSpacing", 0.25)(
      "verticalAlign", "super")("textTransform", "capitalize")(
      "lineHeight", 22)("textAlign", "right")("writingDirection", "rtl")(
      "textDecorationColor", 0xFF00AA00)("textDecorationLine", "underline")(
      "textDecorationStyle", "dotted")(
      "textShadowOffset", folly::dynamic::object("width", 1)("height", 2))(
      "textShadowRadius", 3)("textShadowColor", 0xFF0000AA)(
      "isHighlighted", true)("isPressable", true)("accessibilityRole", "link")(
      "role", "link")("href", "https://example.com")("opacity", 0.8)(
      "backgroundColor", 0xFFEEEEEE)("all", "initial")("paddingLeft", 12)(
      "paddingInlineStart", 14)("padding", 4)("marginRight", 6)(
      "marginHorizontal", 2)("borderLeftWidth", 3)("borderWidth", 1)(
      "borderLeftColor", 0xFF111111)("borderColor", 0xFF222222)(
      "borderRadius", 4)("outlineColor", 0xFF333333)("outlineWidth", 2)(
      "outlineOffset", 1);

  auto [classic, pushed] = buildBothWays<TextProps>(raw);
  expectPropsEqual(classic, pushed);
  expectBaseTextPropsEqual(classic, pushed);
  EXPECT_EQ(pushed.textAttributes.href, "https://example.com");
  EXPECT_TRUE(pushed.cascadeResetAll);
  EXPECT_FALSE(pushed.inlineBox.isEmpty());
  EXPECT_FLOAT_EQ(pushed.inlineBox.ltr.padding.left, 14.0f);
  EXPECT_FLOAT_EQ(pushed.inlineBox.ltr.padding.right, 4.0f);
}

TEST(PropsIteratorSetterParityTest, BaseParagraphPropsMatchesClassic) {
  for (bool stringChildren : {false, true}) {
    ScopedFeatureFlags flags{stringChildren};

    folly::dynamic raw = folly::dynamic::object("color", 0xFF112233)(
        "fontSize", 18)("fontFamily", "Georgia")("fontWeight", "bold")(
        "fontStyle", "italic")("letterSpacing", 0.5)("lineHeight", 24)(
        "textAlign", "center")("textTransform", "lowercase")(
        "whiteSpace", "pre")("opacity", 0.5)("backgroundColor", 0xFFABCDEF)(
        "padding", 10)("all", "unset")("numberOfLines", 3)(
        "ellipsizeMode", "middle")("textBreakStrategy", "balanced")(
        "experimental_textWidthMode", "longest-line")(
        "adjustsFontSizeToFit", true)("minimumFontScale", 0.7)(
        "minimumFontSize", 10)("includeFontPadding", false)(
        "android_hyphenationFrequency", "full")("lineBreak", "strict")(
        "wordBreak", "auto-phrase")("textAlignVertical", "center")(
        "selectable", true)("onTextLayout", true);

    auto [classic, pushed] = buildBothWays<BaseParagraphProps>(raw);
    expectBaseViewPropsEqual(classic, pushed);
    expectBaseTextPropsEqual(classic, pushed);
    EXPECT_EQ(classic.paragraphAttributes, pushed.paragraphAttributes);
    EXPECT_EQ(classic.isSelectable, pushed.isSelectable);
    EXPECT_EQ(classic.onTextLayout, pushed.onTextLayout);
    // Paragraph must not parse inlineBox decorations from padding/border.
    EXPECT_TRUE(pushed.inlineBox.isEmpty());
    // opacity and backgroundColor belong to View, not BaseTextProps.
    EXPECT_TRUE(std::isnan(pushed.textAttributes.opacity));
    EXPECT_FALSE(pushed.textAttributes.backgroundColor);
  }
}

TEST(PropsIteratorSetterParityTest, BaseTextInputPropsMatchesClassic) {
  folly::dynamic raw = folly::dynamic::object("defaultValue", "hello")(
      "placeholder", "type here")("placeholderTextColor", 0xFF888888)(
      "cursorColor", 0xFF0000FF)("selectionColor", 0xFF00FF00)(
      "selectionHandleColor", 0xFFFF0000)("underlineColorAndroid", 0xFF123456)(
      "maxLength", 120)("text", "world")("mostRecentEventCount", 5)(
      "autoFocus", true)("autoCapitalize", "words")("editable", false)(
      "readOnly", true)("submitBehavior", "newline")("multiline", true)(
      "disableKeyboardShortcuts", true)("numberOfLines", 4)(
      "ellipsizeMode", "head")("textBreakStrategy", "simple")(
      "experimental_textWidthMode", "longest-line")(
      "adjustsFontSizeToFit", true)("minimumFontScale", 0.6)(
      "minimumFontSize", 9)("includeFontPadding", false)(
      "android_hyphenationFrequency", "normal")("lineBreak", "loose")(
      "wordBreak", "auto-phrase")("textAlignVertical", "bottom");

  auto [classic, pushed] = buildBothWays<BaseTextInputProps>(raw);
  expectBaseViewPropsEqual(classic, pushed);
  expectBaseTextPropsEqual(classic, pushed);
  EXPECT_EQ(classic.paragraphAttributes, pushed.paragraphAttributes);
  EXPECT_EQ(classic.defaultValue, pushed.defaultValue);
  EXPECT_EQ(classic.placeholder, pushed.placeholder);
  EXPECT_EQ(classic.placeholderTextColor, pushed.placeholderTextColor);
  EXPECT_EQ(classic.cursorColor, pushed.cursorColor);
  EXPECT_EQ(classic.selectionColor, pushed.selectionColor);
  EXPECT_EQ(classic.selectionHandleColor, pushed.selectionHandleColor);
  EXPECT_EQ(classic.underlineColorAndroid, pushed.underlineColorAndroid);
  EXPECT_EQ(classic.maxLength, pushed.maxLength);
  EXPECT_EQ(classic.text, pushed.text);
  EXPECT_EQ(classic.mostRecentEventCount, pushed.mostRecentEventCount);
  EXPECT_EQ(classic.autoFocus, pushed.autoFocus);
  EXPECT_EQ(classic.autoCapitalize, pushed.autoCapitalize);
  EXPECT_EQ(classic.editable, pushed.editable);
  EXPECT_EQ(classic.readOnly, pushed.readOnly);
  EXPECT_EQ(classic.submitBehavior, pushed.submitBehavior);
  EXPECT_EQ(classic.multiline, pushed.multiline);
  EXPECT_EQ(classic.disableKeyboardShortcuts, pushed.disableKeyboardShortcuts);
  EXPECT_EQ(classic.acceptDragAndDropTypes, pushed.acceptDragAndDropTypes);
}

TEST(PropsIteratorSetterParityTest, InlineTagPropsMatchesClassic) {
  ScopedFeatureFlags flags{/*stringChildren*/ true};

  folly::dynamic raw = folly::dynamic::object("nodeName", "STRONG")(
      "color", 0xFF224466)("href", "https://expo.dev")("accessible", true)(
      "accessibilityLabel", "important");

  auto [classic, pushed] = buildBothWays<InlineTagProps>(raw);
  expectPropsEqual(classic, pushed);
  expectBaseTextPropsEqual(classic, pushed);
  expectAccessibilityPropsEqual(classic, pushed);
  EXPECT_EQ(classic.nodeName, pushed.nodeName);
  EXPECT_EQ(pushed.nodeName, "STRONG");
}

} // namespace facebook::react

/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "BaseViewProps.h"

#include <react/renderer/attributedstring/TextRoleMetrics.h>

#include <cmath>

#include <react/renderer/components/view/TransitionConversions.h>

#include <algorithm>

#include <react/featureflags/ReactNativeFeatureFlags.h>
#include <react/renderer/attributedstring/conversions.h>
#include <react/renderer/components/view/BackgroundImagePropsConversions.h>
#include <react/renderer/components/view/BoxShadowPropsConversions.h>
#include <react/renderer/components/view/FilterPropsConversions.h>
#include <react/renderer/components/view/conversions.h>
#include <react/renderer/components/view/primitives.h>
#include <react/renderer/components/view/propsConversions.h>
#include <react/renderer/core/graphicsConversions.h>
#include <react/renderer/core/propsConversions.h>
#include <react/renderer/debug/debugStringConvertibleUtils.h>
#include <react/renderer/graphics/ValueUnit.h>

namespace facebook::react {

namespace {

std::array<float, 3> getTranslateForTransformOrigin(
    float viewWidth,
    float viewHeight,
    TransformOrigin transformOrigin) {
  float viewCenterX = viewWidth / 2;
  float viewCenterY = viewHeight / 2;

  std::array<float, 3> origin = {viewCenterX, viewCenterY, transformOrigin.z};

  for (size_t i = 0; i < transformOrigin.xy.size(); ++i) {
    auto& currentOrigin = transformOrigin.xy[i];
    if (currentOrigin.unit == UnitType::Point) {
      origin[i] = currentOrigin.value;
    } else if (currentOrigin.unit == UnitType::Percent) {
      origin[i] =
          ((i == 0) ? viewWidth : viewHeight) * currentOrigin.value / 100.0f;
    }
  }

  float newTranslateX = -viewCenterX + origin[0];
  float newTranslateY = -viewCenterY + origin[1];
  float newTranslateZ = origin[2];

  return std::array{newTranslateX, newTranslateY, newTranslateZ};
}

} // namespace

// The public constructor exists only to read `enableStringChildren` once and
// hand the answer to the real one. See the note on ResolvedFlag in the header:
// the flag getter is a cross-module call ending in a sequentially-consistent
// atomic load, which this keeps out of the per-prop probes it gates.
BaseViewProps::BaseViewProps(
    const PropsParserContext& context,
    const BaseViewProps& sourceProps,
    const RawProps& rawProps,
    const std::function<bool(const std::string&)>& filterObjectKeys,
    bool parseInheritedTextProps)
    : BaseViewProps(
          context,
          sourceProps,
          rawProps,
          filterObjectKeys,
          parseInheritedTextProps,
          ReactNativeFeatureFlags::enableStringChildren(),
          ResolvedFlag{}) {}

BaseViewProps::BaseViewProps(
    const PropsParserContext& context,
    const BaseViewProps& sourceProps,
    const RawProps& rawProps,
    const std::function<bool(const std::string&)>& filterObjectKeys,
    bool parseInheritedTextProps,
    bool stringChildrenEnabled,
    ResolvedFlag)
    : YogaStylableProps(context, sourceProps, rawProps, filterObjectKeys),
      AccessibilityProps(context, sourceProps, rawProps, DeferWebPropsTag{}),
      opacity(convertRawProp(
          context,
          rawProps,
          "opacity",
          sourceProps.opacity,
          (Float)1.0)),
      backgroundColor(convertRawProp(
          context,
          rawProps,
          "backgroundColor",
          sourceProps.backgroundColor,
          {})),
      // The inheritable text props are read here, in declaration order, and
      // only when the feature is on — so a View in an app that does not use it
      // reads none of them.
      //
      // They have to be read in declaration order. `RawPropsParser` finds a
      // key by advancing a cursor through its key list, so a key read in that
      // order costs one step, while a key read out of order makes the cursor
      // wrap the whole list.
      inheritedColor(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "color",
                    sourceProps.inheritedColor,
                    {})
              : sourceProps.inheritedColor),
      inheritedFontSize(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "fontSize",
                    sourceProps.inheritedFontSize,
                    std::numeric_limits<Float>::quiet_NaN())
              : sourceProps.inheritedFontSize),
      inheritedFontSizeEm(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "fontSizeEm",
                    sourceProps.inheritedFontSizeEm,
                    std::numeric_limits<Float>::quiet_NaN())
              : sourceProps.inheritedFontSizeEm),
      inheritedFontSizeRem(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "fontSizeRem",
                    sourceProps.inheritedFontSizeRem,
                    std::numeric_limits<Float>::quiet_NaN())
              : sourceProps.inheritedFontSizeRem),
      inheritedFontFamily(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "fontFamily",
                    sourceProps.inheritedFontFamily,
                    {})
              : sourceProps.inheritedFontFamily),
      inheritedFontWeight(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "fontWeight",
                    sourceProps.inheritedFontWeight,
                    {})
              : sourceProps.inheritedFontWeight),
      inheritedFontStyle(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "fontStyle",
                    sourceProps.inheritedFontStyle,
                    {})
              : sourceProps.inheritedFontStyle),
      inheritedFontVariant(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "fontVariant",
                    sourceProps.inheritedFontVariant,
                    {})
              : sourceProps.inheritedFontVariant),
      inheritedLetterSpacing(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "letterSpacing",
                    sourceProps.inheritedLetterSpacing,
                    std::numeric_limits<Float>::quiet_NaN())
              : sourceProps.inheritedLetterSpacing),
      inheritedLineHeight(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "lineHeight",
                    sourceProps.inheritedLineHeight,
                    std::numeric_limits<Float>::quiet_NaN())
              : sourceProps.inheritedLineHeight),
      inheritedTextAlign(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "textAlign",
                    sourceProps.inheritedTextAlign,
                    {})
              : sourceProps.inheritedTextAlign),
      inheritedTextTransform(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "textTransform",
                    sourceProps.inheritedTextTransform,
                    {})
              : sourceProps.inheritedTextTransform),
      inheritedDynamicTypeRamp(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "dynamicTypeRamp",
                    sourceProps.inheritedDynamicTypeRamp,
                    {})
              : sourceProps.inheritedDynamicTypeRamp),
      inheritedWhiteSpace(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "whiteSpace",
                    sourceProps.inheritedWhiteSpace,
                    {})
              : sourceProps.inheritedWhiteSpace),
      inheritedOverflowWrap(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "overflowWrap",
                    convertRawProp(
                        context,
                        rawProps,
                        "wordWrap",
                        sourceProps.inheritedOverflowWrap,
                        {}),
                    {})
              : sourceProps.inheritedOverflowWrap),
      inheritedHugsWrappedLines(
          parseInheritedTextProps && stringChildrenEnabled
              ? convertRawProp(
                    context,
                    rawProps,
                    "experimental_hugsWrappedLines",
                    sourceProps.inheritedHugsWrappedLines,
                    {})
              : sourceProps.inheritedHugsWrappedLines),
      // Under the color spaces flag too, and for a paragraph, which skips the
      // inherited text props: a view's own limit bounds its HDR colors
      inheritedDynamicRangeLimit(
          (parseInheritedTextProps && stringChildrenEnabled) ||
                  ReactNativeFeatureFlags::enableColorSpaces()
              ? convertRawProp(
                    context,
                    rawProps,
                    "dynamicRangeLimit",
                    sourceProps.inheritedDynamicRangeLimit,
                    {})
              : sourceProps.inheritedDynamicRangeLimit),
      uaMarginBlockEm(convertRawProp(
          context,
          rawProps,
          "uaMarginBlockEm",
          sourceProps.uaMarginBlockEm,
          std::numeric_limits<Float>::quiet_NaN())),
      uaMarginBlockRem(convertRawProp(
          context,
          rawProps,
          "uaMarginBlockRem",
          sourceProps.uaMarginBlockRem,
          std::numeric_limits<Float>::quiet_NaN())),
      uaFontSizeEm(convertRawProp(
          context,
          rawProps,
          "uaFontSizeEm",
          sourceProps.uaFontSizeEm,
          std::numeric_limits<Float>::quiet_NaN())),
      uaFontWeight(convertRawProp(
          context,
          rawProps,
          "uaFontWeight",
          sourceProps.uaFontWeight,
          {})),
      borderRadii(convertRawProp(
          context,
          rawProps,
          CascadedRectangleCornersNames{
              .topLeft = "borderTopLeftRadius",
              .topRight = "borderTopRightRadius",
              .bottomLeft = "borderBottomLeftRadius",
              .bottomRight = "borderBottomRightRadius",
              .topStart = "borderTopStartRadius",
              .topEnd = "borderTopEndRadius",
              .bottomStart = "borderBottomStartRadius",
              .bottomEnd = "borderBottomEndRadius",
              .endEnd = "borderEndEndRadius",
              .endStart = "borderEndStartRadius",
              .startEnd = "borderStartEndRadius",
              .startStart = "borderStartStartRadius",
              .all = "borderRadius"},
          sourceProps.borderRadii,
          {})),
      borderColors(convertRawProp(
          context,
          rawProps,
          CascadedRectangleEdgesNames{
              .left = "borderLeftColor",
              .right = "borderRightColor",
              .top = "borderTopColor",
              .bottom = "borderBottomColor",
              .start = "borderStartColor",
              .end = "borderEndColor",
              .horizontal = "borderHorizontalColor",
              .vertical = "borderVerticalColor",
              .block = "borderBlockColor",
              .blockEnd = "borderBlockEndColor",
              .blockStart = "borderBlockStartColor",
              .inline_ = "borderInlineColor",
              .inlineEnd = "borderInlineEndColor",
              .inlineStart = "borderInlineStartColor",
              .all = "borderColor"},
          sourceProps.borderColors,
          {})),
      borderCurves(convertRawProp(
          context,
          rawProps,
          CascadedRectangleCornersNames{
              .topLeft = "borderTopLeftCurve",
              .topRight = "borderTopRightCurve",
              .bottomLeft = "borderBottomLeftCurve",
              .bottomRight = "borderBottomRightCurve",
              .topStart = "borderTopStartCurve",
              .topEnd = "borderTopEndCurve",
              .bottomStart = "borderBottomStartCurve",
              .bottomEnd = "borderBottomEndCurve",
              .endEnd = "borderEndEndCurve",
              .endStart = "borderEndStartCurve",
              .startEnd = "borderStartEndCurve",
              .startStart = "borderStartStartCurve",
              .all = "borderCurve"},
          sourceProps.borderCurves,
          {})),
      cornerShapes(convertRawProp(
          context,
          rawProps,
          CascadedRectangleCornersNames{
              .topLeft = "cornerTopLeftShape",
              .topRight = "cornerTopRightShape",
              .bottomLeft = "cornerBottomLeftShape",
              .bottomRight = "cornerBottomRightShape",
              .topStart = "cornerTopStartShape",
              .topEnd = "cornerTopEndShape",
              .bottomStart = "cornerBottomStartShape",
              .bottomEnd = "cornerBottomEndShape",
              .endEnd = "cornerEndEndShape",
              .endStart = "cornerEndStartShape",
              .startEnd = "cornerStartEndShape",
              .startStart = "cornerStartStartShape",
              .all = "cornerShape"},
          sourceProps.cornerShapes,
          {})),
      borderStyles(convertRawProp(
          context,
          rawProps,
          CascadedRectangleEdgesNames{
              .left = "borderLeftStyle",
              .right = "borderRightStyle",
              .top = "borderTopStyle",
              .bottom = "borderBottomStyle",
              .start = "borderStartStyle",
              .end = "borderEndStyle",
              .horizontal = "borderHorizontalStyle",
              .vertical = "borderVerticalStyle",
              .block = "borderBlockStyle",
              .blockEnd = "borderBlockEndStyle",
              .blockStart = "borderBlockStartStyle",
              .inline_ = "borderInlineStyle",
              .inlineEnd = "borderInlineEndStyle",
              .inlineStart = "borderInlineStartStyle",
              .all = "borderStyle"},
          sourceProps.borderStyles,
          {})),
      outlineColor(convertRawProp(
          context,
          rawProps,
          "outlineColor",
          sourceProps.outlineColor,
          {})),
      outlineOffset(convertRawProp(
          context,
          rawProps,
          "outlineOffset",
          sourceProps.outlineOffset,
          {})),
      outlineStyle(convertRawProp(
          context,
          rawProps,
          "outlineStyle",
          sourceProps.outlineStyle,
          {})),
      outlineWidth(convertRawProp(
          context,
          rawProps,
          "outlineWidth",
          sourceProps.outlineWidth,
          {})),
      shadowColor(convertRawProp(
          context,
          rawProps,
          "shadowColor",
          sourceProps.shadowColor,
          {})),
      shadowOffset(convertRawProp(
          context,
          rawProps,
          "shadowOffset",
          sourceProps.shadowOffset,
          Size{0, -3})),
      shadowOpacity(convertRawProp(
          context,
          rawProps,
          "shadowOpacity",
          sourceProps.shadowOpacity,
          {})),
      shadowRadius(convertRawProp(
          context,
          rawProps,
          "shadowRadius",
          sourceProps.shadowRadius,
          (Float)3)),
      cursor(
          convertRawProp(context, rawProps, "cursor", sourceProps.cursor, {})),
      // Only meaningful when a View paints its own text, so it costs nothing
      // to parse when that cannot happen.
      userSelect(
          stringChildrenEnabled ? convertRawProp(
                                      context,
                                      rawProps,
                                      "userSelect",
                                      sourceProps.userSelect,
                                      {})
                                : sourceProps.userSelect),
      textOverflow(convertRawProp(
          context,
          rawProps,
          "textOverflow",
          sourceProps.textOverflow,
          {})),
      lineClamp(convertRawProp(
          context,
          rawProps,
          "lineClamp",
          sourceProps.lineClamp,
          {})),
      boxShadow(convertRawProp(
          context,
          rawProps,
          "boxShadow",
          sourceProps.boxShadow,
          {})),
      filter(
          convertRawProp(context, rawProps, "filter", sourceProps.filter, {})),
      backgroundImage(convertRawProp(
          context,
          rawProps,
          "backgroundImage",
          convertRawProp(
              context,
              rawProps,
              "experimental_backgroundImage",
              sourceProps.backgroundImage,
              {}),
          {})),
      backgroundSize(convertRawProp(
          context,
          rawProps,
          "backgroundSize",
          convertRawProp(
              context,
              rawProps,
              "experimental_backgroundSize",
              sourceProps.backgroundSize,
              {}),
          {})),
      backgroundPosition(convertRawProp(
          context,
          rawProps,
          "backgroundPosition",
          convertRawProp(
              context,
              rawProps,
              "experimental_backgroundPosition",
              sourceProps.backgroundPosition,
              {}),
          {})),
      backgroundRepeat(convertRawProp(
          context,
          rawProps,
          "backgroundRepeat",
          convertRawProp(
              context,
              rawProps,
              "experimental_backgroundRepeat",
              sourceProps.backgroundRepeat,
              {}),
          {})),
      backgroundAttachmentFixed(convertRawProp(
          context,
          rawProps,
          "experimental_backgroundAttachmentFixed",
          sourceProps.backgroundAttachmentFixed,
          false)),
      mixBlendMode(convertRawProp(
          context,
          rawProps,
          "mixBlendMode",
          sourceProps.mixBlendMode,
          {})),
      isolation(convertRawProp(
          context,
          rawProps,
          "isolation",
          sourceProps.isolation,
          {})),
      transform(convertRawProp(
          context,
          rawProps,
          "transform",
          sourceProps.transform,
          {})),
      transformOrigin(convertRawProp(
          context,
          rawProps,
          "transformOrigin",
          sourceProps.transformOrigin,
          {})),
      backfaceVisibility(convertRawProp(
          context,
          rawProps,
          "backfaceVisibility",
          sourceProps.backfaceVisibility,
          {})),
      shouldRasterize(convertRawProp(
          context,
          rawProps,
          "shouldRasterizeIOS",
          sourceProps.shouldRasterize,
          {})),
      zIndex(
          convertRawProp(context, rawProps, "zIndex", sourceProps.zIndex, {})),
      pointerEvents(convertRawProp(
          context,
          rawProps,
          "pointerEvents",
          sourceProps.pointerEvents,
          {})),
      hitSlop(convertRawProp(
          context,
          rawProps,
          "hitSlop",
          sourceProps.hitSlop,
          {})),
      onLayout(convertRawProp(
          context,
          rawProps,
          "onLayout",
          sourceProps.onLayout,
          {})),
      onSafeAreaInsetsChange(convertRawProp(
          context,
          rawProps,
          "experimental_onSafeAreaInsetsChange",
          sourceProps.onSafeAreaInsetsChange,
          {})),
      events(convertRawProp(context, rawProps, sourceProps.events, {})),
      collapsable(convertRawProp(
          context,
          rawProps,
          "collapsable",
          sourceProps.collapsable,
          true)),
      collapsableChildren(convertRawProp(
          context,
          rawProps,
          "collapsableChildren",
          sourceProps.collapsableChildren,
          true)),
      removeClippedSubviews(convertRawProp(
          context,
          rawProps,
          "removeClippedSubviews",
          sourceProps.removeClippedSubviews,
          false)) {
  hasInheritedTextProps = computeHasInheritedTextProps();

  // `transition` and `animation`: nothing declared and none inherited keeps
  // the pointer null; the same longhands as the source share its allocation;
  // anything else is parsed once here, not while a frame is interpolated
  {
    const auto* inherited = sourceProps.cssExtras.get();
    auto motion = CssExtras{};
    motion.environmentSafeAreaInsets = convertRawProp(
        context,
        rawProps,
        "experimental_environmentSafeAreaInsets",
        sourceProps.environmentSafeAreaInsets(),
        std::optional<EdgeInsets>{});
    const auto raw = [&](RawPropName name, const std::string& fallback) {
      return convertRawProp(context, rawProps, name, fallback, std::string{});
    };
    static const std::string kEmpty{};
    motion.transitionPropertyRaw =
        raw("transitionProperty",
            inherited ? inherited->transitionPropertyRaw : kEmpty);
    motion.transitionDurationRaw =
        raw("transitionDuration",
            inherited ? inherited->transitionDurationRaw : kEmpty);
    motion.transitionDelayRaw = raw(
        "transitionDelay", inherited ? inherited->transitionDelayRaw : kEmpty);
    motion.transitionTimingFunctionRaw =
        raw("transitionTimingFunction",
            inherited ? inherited->transitionTimingFunctionRaw : kEmpty);
    motion.animationKeyframesRaw =
        raw("animationKeyframes",
            inherited ? inherited->animationKeyframesRaw : kEmpty);
    motion.animationDurationRaw =
        raw("animationDuration",
            inherited ? inherited->animationDurationRaw : kEmpty);
    motion.animationDelayRaw = raw(
        "animationDelay", inherited ? inherited->animationDelayRaw : kEmpty);
    motion.animationTimingFunctionRaw =
        raw("animationTimingFunction",
            inherited ? inherited->animationTimingFunctionRaw : kEmpty);
    // `animation-iteration-count` is a number or `infinite`; read either
    motion.animationIterationCountRaw = [&]() -> std::string {
      const auto& fallback =
          inherited ? inherited->animationIterationCountRaw : kEmpty;
      const auto* value =
          rawProps.at("animationIterationCount", nullptr, nullptr);
      if (value == nullptr || !value->hasValue()) {
        return fallback;
      }
      if (value->hasType<std::string>()) {
        return (std::string)*value;
      }
      if (value->hasType<Float>()) {
        return std::to_string((Float)*value);
      }
      return fallback;
    }();
    motion.animationDirectionRaw =
        raw("animationDirection",
            inherited ? inherited->animationDirectionRaw : kEmpty);
    motion.animationFillModeRaw =
        raw("animationFillMode",
            inherited ? inherited->animationFillModeRaw : kEmpty);

    if (inherited != nullptr && motion.rawsEqual(*inherited)) {
      cssExtras = sourceProps.cssExtras;
    } else if (!motion.isEmpty()) {
      motion.transitions = buildTransitions(
          motion.transitionPropertyRaw,
          motion.transitionDurationRaw,
          motion.transitionDelayRaw,
          motion.transitionTimingFunctionRaw);
      motion.animation = buildAnimation(
          motion.animationKeyframesRaw,
          motion.animationDurationRaw,
          motion.animationDelayRaw,
          motion.animationTimingFunctionRaw,
          motion.animationIterationCountRaw,
          motion.animationDirectionRaw,
          motion.animationFillModeRaw);
      cssExtras = std::make_shared<const CssExtras>(std::move(motion));
    }
  }

  // `flow-tolerance: normal` is 1em (css-grid-3 §4.2). Yoga has no font model,
  // so the em size is supplied here, where the element's own font-size has
  // just been parsed. Without this, `normal` would always mean 16 and a lanes
  // container with a larger font would tie lanes too tightly.
  if (yogaStyle.display() == yoga::Display::GridLanes &&
      yogaStyle.flowTolerance().kind == yoga::FlowToleranceKind::Normal &&
      !std::isnan(inheritedFontSize) && inheritedFontSize > 0) {
    auto tolerance = yogaStyle.flowTolerance();
    tolerance.emSize = inheritedFontSize;
    yogaStyle.setFlowTolerance(tolerance);
  }

  // `all` — parsed by hand: its value space here is tiny and a boundary is
  // structural enough that a malformed value should mean "no declaration".
  // The keyword is stored as a `CascadeReset` and resolved against the
  // element's user-agent origin in isInheritanceBoundary(): `unset` erases the
  // cascaded value from every origin — for inherited properties that means
  // inherit — so it is the author's switch for turning OFF a user-agent
  // boundary (<Text style={{all: 'unset'}}>), while `revert` only rolls back
  // to it.
  if (const auto* rawValue = stringChildrenEnabled
          ? rawProps.at("all", nullptr, nullptr)
          : nullptr) {
    if (rawValue->hasType<std::string>()) {
      const auto stringValue = (std::string)*rawValue;
      // `inherit` explicitly inherits every property; since this `all` is
      // scoped to inherited properties only, that is the same resolved value
      // as `unset` (css-cascade-4 §7.3) — and like `unset` it overrides a
      // user-agent boundary.
      cascadeReset = stringValue == "initial" ? CascadeReset::Initial
          : stringValue == "revert"           ? CascadeReset::Revert
          : stringValue == "unset"            ? CascadeReset::Unset
          : stringValue == "inherit"          ? CascadeReset::Unset
                                              : CascadeReset::None;
    } else {
      cascadeReset = CascadeReset::None;
    }
  } else {
    cascadeReset = sourceProps.cascadeReset;
  }

  if (rawProps.hasUnparsedKeys() || sourceProps.hasWebPropOverrides()) {
    applyWebPropsFromRawProps(context, rawProps, &nativeId);
  }
}

bool BaseViewProps::computeHasInheritedTextProps() const {
  return inheritedColor || !std::isnan(inheritedFontSize) ||
      !std::isnan(inheritedFontSizeEm) || !std::isnan(inheritedFontSizeRem) ||
      !inheritedFontFamily.empty() || inheritedFontWeight.has_value() ||
      inheritedFontStyle.has_value() || inheritedFontVariant.has_value() ||
      !std::isnan(inheritedLetterSpacing) || !std::isnan(inheritedLineHeight) ||
      inheritedTextAlign.has_value() || inheritedTextTransform.has_value() ||
      inheritedWhiteSpace.has_value() || inheritedOverflowWrap.has_value() ||
      inheritedDynamicTypeRamp.has_value() ||
      inheritedHugsWrappedLines.has_value() ||
      inheritedDynamicRangeLimit.has_value();
}

// Sets an inheritable text prop, as the constructor does only when
// `parseInheritedTextProps && enableStringChildren` is on, and keeps
// `hasInheritedTextProps` in step
#define INHERITED_TEXT_PROP_SET_CASE(field, jsPropName)       \
  case CONSTEXPR_RAW_PROPS_KEY_HASH(jsPropName):              \
    if (parseInheritedTextProps &&                            \
        ReactNativeFeatureFlags::enableStringChildren()) {    \
      fromRawValue(context, value, field, defaults.field);    \
      hasInheritedTextProps = computeHasInheritedTextProps(); \
    }                                                         \
    return;

#define VIEW_EVENT_CASE(eventType)                      \
  case CONSTEXPR_RAW_PROPS_KEY_HASH("on" #eventType): { \
    const auto offset = ViewEvents::Offset::eventType;  \
    ViewEvents defaultViewEvents{};                     \
    bool res = defaultViewEvents[offset];               \
    if (value.hasValue()) {                             \
      fromRawValue(context, value, res);                \
    }                                                   \
    events[offset] = res;                               \
    return;                                             \
  }

void BaseViewProps::setProp(
    const PropsParserContext& context,
    RawPropsPropNameHash hash,
    const char* propName,
    const RawValue& value) {
  setViewProp(context, hash, propName, value, /*parseInheritedTextProps*/ true);
}

void BaseViewProps::setViewProp(
    const PropsParserContext& context,
    RawPropsPropNameHash hash,
    const char* propName,
    const RawValue& value,
    bool parseInheritedTextProps) {
  // All Props structs setProp methods must always, unconditionally,
  // call all super::setProp methods, since multiple structs may
  // reuse the same values.
  YogaStylableProps::setProp(context, hash, propName, value);
  AccessibilityProps::setProp(context, hash, propName, value);

  static auto defaults = BaseViewProps{};

  auto updateFlowToleranceEmSize = [&]() {
    if (yogaStyle.display() == yoga::Display::GridLanes &&
        yogaStyle.flowTolerance().kind == yoga::FlowToleranceKind::Normal) {
      auto tolerance = yogaStyle.flowTolerance();
      const float targetEmSize =
          (!std::isnan(inheritedFontSize) && inheritedFontSize > 0)
          ? inheritedFontSize
          : yoga::FlowTolerance{}.emSize;
      if (tolerance.emSize != targetEmSize) {
        tolerance.emSize = targetEmSize;
        yogaStyle.setFlowTolerance(tolerance);
      }
    }
  };

  auto updateCssExtras = [&](auto&& updater) {
    auto motion = cssExtras ? CssExtras{*cssExtras} : CssExtras{};
    updater(motion);
    if (cssExtras != nullptr && motion.rawsEqual(*cssExtras)) {
      return;
    }
    if (motion.isEmpty()) {
      cssExtras = nullptr;
    } else {
      cssExtras = std::make_shared<const CssExtras>(std::move(motion));
    }
  };

  switch (hash) {
    case CONSTEXPR_RAW_PROPS_KEY_HASH("display"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("flowTolerance"):
      updateFlowToleranceEmSize();
      return;
      RAW_SET_PROP_SWITCH_CASE_BASIC(opacity);
      RAW_SET_PROP_SWITCH_CASE_BASIC(backgroundColor);
      INHERITED_TEXT_PROP_SET_CASE(inheritedColor, "color");
    case CONSTEXPR_RAW_PROPS_KEY_HASH("fontSize"):
      if (parseInheritedTextProps &&
          ReactNativeFeatureFlags::enableStringChildren()) {
        fromRawValue(
            context, value, inheritedFontSize, defaults.inheritedFontSize);
        hasInheritedTextProps = computeHasInheritedTextProps();
        updateFlowToleranceEmSize();
      }
      return;
      INHERITED_TEXT_PROP_SET_CASE(inheritedFontSizeEm, "fontSizeEm");
      INHERITED_TEXT_PROP_SET_CASE(inheritedFontSizeRem, "fontSizeRem");
      INHERITED_TEXT_PROP_SET_CASE(inheritedFontFamily, "fontFamily");
      INHERITED_TEXT_PROP_SET_CASE(inheritedFontWeight, "fontWeight");
      INHERITED_TEXT_PROP_SET_CASE(inheritedFontStyle, "fontStyle");
      INHERITED_TEXT_PROP_SET_CASE(inheritedFontVariant, "fontVariant");
      INHERITED_TEXT_PROP_SET_CASE(inheritedLetterSpacing, "letterSpacing");
      INHERITED_TEXT_PROP_SET_CASE(inheritedLineHeight, "lineHeight");
      INHERITED_TEXT_PROP_SET_CASE(inheritedTextAlign, "textAlign");
      INHERITED_TEXT_PROP_SET_CASE(inheritedTextTransform, "textTransform");
      INHERITED_TEXT_PROP_SET_CASE(inheritedWhiteSpace, "whiteSpace");
      INHERITED_TEXT_PROP_SET_CASE(inheritedOverflowWrap, "overflowWrap");
      INHERITED_TEXT_PROP_SET_CASE(inheritedOverflowWrap, "wordWrap");
      INHERITED_TEXT_PROP_SET_CASE(
          inheritedHugsWrappedLines, "experimental_hugsWrappedLines");
      INHERITED_TEXT_PROP_SET_CASE(inheritedDynamicTypeRamp, "dynamicTypeRamp");
    case CONSTEXPR_RAW_PROPS_KEY_HASH("dynamicRangeLimit"):
      if ((parseInheritedTextProps &&
           ReactNativeFeatureFlags::enableStringChildren()) ||
          ReactNativeFeatureFlags::enableColorSpaces()) {
        fromRawValue(
            context,
            value,
            inheritedDynamicRangeLimit,
            defaults.inheritedDynamicRangeLimit);
        hasInheritedTextProps = computeHasInheritedTextProps();
      }
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("all"):
      if (ReactNativeFeatureFlags::enableStringChildren()) {
        if (value.hasValue() && value.hasType<std::string>()) {
          const auto stringValue = (std::string)value;
          cascadeReset = stringValue == "initial" ? CascadeReset::Initial
              : stringValue == "revert"           ? CascadeReset::Revert
              : stringValue == "unset"            ? CascadeReset::Unset
              : stringValue == "inherit"          ? CascadeReset::Unset
                                                  : CascadeReset::None;
        } else {
          cascadeReset = CascadeReset::None;
        }
      }
      return;
      RAW_SET_PROP_SWITCH_CASE_BASIC(uaMarginBlockEm);
      RAW_SET_PROP_SWITCH_CASE_BASIC(uaMarginBlockRem);
      RAW_SET_PROP_SWITCH_CASE_BASIC(uaFontSizeEm);
      RAW_SET_PROP_SWITCH_CASE_BASIC(uaFontWeight);
      RAW_SET_PROP_SWITCH_CASE_BASIC(backgroundImage);
      RAW_SET_PROP_SWITCH_CASE(backgroundImage, "experimental_backgroundImage");
      RAW_SET_PROP_SWITCH_CASE_BASIC(backgroundSize);
      RAW_SET_PROP_SWITCH_CASE(backgroundSize, "experimental_backgroundSize");
      RAW_SET_PROP_SWITCH_CASE_BASIC(backgroundPosition);
      RAW_SET_PROP_SWITCH_CASE(
          backgroundPosition, "experimental_backgroundPosition");
      RAW_SET_PROP_SWITCH_CASE_BASIC(backgroundRepeat);
      RAW_SET_PROP_SWITCH_CASE(
          backgroundRepeat, "experimental_backgroundRepeat");
      RAW_SET_PROP_SWITCH_CASE(
          backgroundAttachmentFixed, "experimental_backgroundAttachmentFixed");
      RAW_SET_PROP_SWITCH_CASE_BASIC(shadowColor);
      RAW_SET_PROP_SWITCH_CASE_BASIC(shadowOffset);
      RAW_SET_PROP_SWITCH_CASE_BASIC(shadowOpacity);
      RAW_SET_PROP_SWITCH_CASE_BASIC(shadowRadius);
      RAW_SET_PROP_SWITCH_CASE_BASIC(transform);
      RAW_SET_PROP_SWITCH_CASE_BASIC(transformOrigin);
      RAW_SET_PROP_SWITCH_CASE_BASIC(backfaceVisibility);
      RAW_SET_PROP_SWITCH_CASE(shouldRasterize, "shouldRasterizeIOS");
      RAW_SET_PROP_SWITCH_CASE_BASIC(zIndex);
      RAW_SET_PROP_SWITCH_CASE_BASIC(pointerEvents);
      RAW_SET_PROP_SWITCH_CASE_BASIC(textOverflow);
      RAW_SET_PROP_SWITCH_CASE_BASIC(lineClamp);
      RAW_SET_PROP_SWITCH_CASE_BASIC(isolation);
      RAW_SET_PROP_SWITCH_CASE_BASIC(hitSlop);
      RAW_SET_PROP_SWITCH_CASE_BASIC(onLayout);
      RAW_SET_PROP_SWITCH_CASE(
          onSafeAreaInsetsChange, "experimental_onSafeAreaInsetsChange");
    case CONSTEXPR_RAW_PROPS_KEY_HASH(
        "experimental_environmentSafeAreaInsets"): {
      std::optional<EdgeInsets> declared;
      if (value.hasValue()) {
        fromRawValue(context, value, declared, std::optional<EdgeInsets>{});
      }
      updateCssExtras([&](CssExtras& motion) {
        motion.environmentSafeAreaInsets = declared;
      });
      return;
    }
    case CONSTEXPR_RAW_PROPS_KEY_HASH("transitionProperty"):
      updateCssExtras([&](CssExtras& motion) {
        fromRawValue(context, value, motion.transitionPropertyRaw, {});
        motion.transitions = buildTransitions(
            motion.transitionPropertyRaw,
            motion.transitionDurationRaw,
            motion.transitionDelayRaw,
            motion.transitionTimingFunctionRaw);
      });
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("transitionDuration"):
      updateCssExtras([&](CssExtras& motion) {
        fromRawValue(context, value, motion.transitionDurationRaw, {});
        motion.transitions = buildTransitions(
            motion.transitionPropertyRaw,
            motion.transitionDurationRaw,
            motion.transitionDelayRaw,
            motion.transitionTimingFunctionRaw);
      });
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("transitionDelay"):
      updateCssExtras([&](CssExtras& motion) {
        fromRawValue(context, value, motion.transitionDelayRaw, {});
        motion.transitions = buildTransitions(
            motion.transitionPropertyRaw,
            motion.transitionDurationRaw,
            motion.transitionDelayRaw,
            motion.transitionTimingFunctionRaw);
      });
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("transitionTimingFunction"):
      updateCssExtras([&](CssExtras& motion) {
        fromRawValue(context, value, motion.transitionTimingFunctionRaw, {});
        motion.transitions = buildTransitions(
            motion.transitionPropertyRaw,
            motion.transitionDurationRaw,
            motion.transitionDelayRaw,
            motion.transitionTimingFunctionRaw);
      });
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("animationKeyframes"):
      updateCssExtras([&](CssExtras& motion) {
        fromRawValue(context, value, motion.animationKeyframesRaw, {});
        motion.animation = buildAnimation(
            motion.animationKeyframesRaw,
            motion.animationDurationRaw,
            motion.animationDelayRaw,
            motion.animationTimingFunctionRaw,
            motion.animationIterationCountRaw,
            motion.animationDirectionRaw,
            motion.animationFillModeRaw);
      });
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("animationDuration"):
      updateCssExtras([&](CssExtras& motion) {
        fromRawValue(context, value, motion.animationDurationRaw, {});
        motion.animation = buildAnimation(
            motion.animationKeyframesRaw,
            motion.animationDurationRaw,
            motion.animationDelayRaw,
            motion.animationTimingFunctionRaw,
            motion.animationIterationCountRaw,
            motion.animationDirectionRaw,
            motion.animationFillModeRaw);
      });
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("animationDelay"):
      updateCssExtras([&](CssExtras& motion) {
        fromRawValue(context, value, motion.animationDelayRaw, {});
        motion.animation = buildAnimation(
            motion.animationKeyframesRaw,
            motion.animationDurationRaw,
            motion.animationDelayRaw,
            motion.animationTimingFunctionRaw,
            motion.animationIterationCountRaw,
            motion.animationDirectionRaw,
            motion.animationFillModeRaw);
      });
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("animationTimingFunction"):
      updateCssExtras([&](CssExtras& motion) {
        fromRawValue(context, value, motion.animationTimingFunctionRaw, {});
        motion.animation = buildAnimation(
            motion.animationKeyframesRaw,
            motion.animationDurationRaw,
            motion.animationDelayRaw,
            motion.animationTimingFunctionRaw,
            motion.animationIterationCountRaw,
            motion.animationDirectionRaw,
            motion.animationFillModeRaw);
      });
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("animationIterationCount"):
      if (value.hasValue()) {
        std::optional<std::string> parsed;
        if (value.hasType<std::string>()) {
          parsed = (std::string)value;
        } else if (value.hasType<Float>()) {
          parsed = std::to_string((Float)value);
        }
        if (parsed.has_value()) {
          updateCssExtras([&](CssExtras& motion) {
            motion.animationIterationCountRaw = std::move(*parsed);
            motion.animation = buildAnimation(
                motion.animationKeyframesRaw,
                motion.animationDurationRaw,
                motion.animationDelayRaw,
                motion.animationTimingFunctionRaw,
                motion.animationIterationCountRaw,
                motion.animationDirectionRaw,
                motion.animationFillModeRaw);
          });
        }
      }
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("animationDirection"):
      updateCssExtras([&](CssExtras& motion) {
        fromRawValue(context, value, motion.animationDirectionRaw, {});
        motion.animation = buildAnimation(
            motion.animationKeyframesRaw,
            motion.animationDurationRaw,
            motion.animationDelayRaw,
            motion.animationTimingFunctionRaw,
            motion.animationIterationCountRaw,
            motion.animationDirectionRaw,
            motion.animationFillModeRaw);
      });
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("animationFillMode"):
      updateCssExtras([&](CssExtras& motion) {
        fromRawValue(context, value, motion.animationFillModeRaw, {});
        motion.animation = buildAnimation(
            motion.animationKeyframesRaw,
            motion.animationDurationRaw,
            motion.animationDelayRaw,
            motion.animationTimingFunctionRaw,
            motion.animationIterationCountRaw,
            motion.animationDirectionRaw,
            motion.animationFillModeRaw);
      });
      return;
      RAW_SET_PROP_SWITCH_CASE_BASIC(collapsable);
      RAW_SET_PROP_SWITCH_CASE_BASIC(collapsableChildren);
      RAW_SET_PROP_SWITCH_CASE_BASIC(removeClippedSubviews);
      RAW_SET_PROP_SWITCH_CASE_BASIC(cursor);
    case CONSTEXPR_RAW_PROPS_KEY_HASH("userSelect"):
      if (ReactNativeFeatureFlags::enableStringChildren()) {
        fromRawValue(context, value, userSelect, defaults.userSelect);
      }
      return;
      RAW_SET_PROP_SWITCH_CASE_BASIC(outlineColor);
      RAW_SET_PROP_SWITCH_CASE_BASIC(outlineOffset);
      RAW_SET_PROP_SWITCH_CASE_BASIC(outlineStyle);
      RAW_SET_PROP_SWITCH_CASE_BASIC(outlineWidth);
      RAW_SET_PROP_SWITCH_CASE_BASIC(filter);
      RAW_SET_PROP_SWITCH_CASE_BASIC(boxShadow);
      RAW_SET_PROP_SWITCH_CASE_BASIC(mixBlendMode);
      // events field
      VIEW_EVENT_CASE(PointerEnter);
      VIEW_EVENT_CASE(PointerEnterCapture);
      VIEW_EVENT_CASE(PointerMove);
      VIEW_EVENT_CASE(PointerMoveCapture);
      VIEW_EVENT_CASE(PointerLeave);
      VIEW_EVENT_CASE(PointerLeaveCapture);
      VIEW_EVENT_CASE(PointerOver);
      VIEW_EVENT_CASE(PointerOverCapture);
      VIEW_EVENT_CASE(PointerOut);
      VIEW_EVENT_CASE(PointerOutCapture);
      VIEW_EVENT_CASE(Click);
      VIEW_EVENT_CASE(ClickCapture);
      VIEW_EVENT_CASE(PointerDown);
      VIEW_EVENT_CASE(PointerDownCapture);
      VIEW_EVENT_CASE(PointerUp);
      VIEW_EVENT_CASE(PointerUpCapture);
      VIEW_EVENT_CASE(GotPointerCapture);
      VIEW_EVENT_CASE(LostPointerCapture);
      VIEW_EVENT_CASE(MoveShouldSetResponder);
      VIEW_EVENT_CASE(MoveShouldSetResponderCapture);
      VIEW_EVENT_CASE(StartShouldSetResponder);
      VIEW_EVENT_CASE(StartShouldSetResponderCapture);
      VIEW_EVENT_CASE(ResponderGrant);
      VIEW_EVENT_CASE(ResponderReject);
      VIEW_EVENT_CASE(ResponderStart);
      VIEW_EVENT_CASE(ResponderEnd);
      VIEW_EVENT_CASE(ResponderRelease);
      VIEW_EVENT_CASE(ResponderMove);
      VIEW_EVENT_CASE(ResponderTerminate);
      VIEW_EVENT_CASE(ResponderTerminationRequest);
      VIEW_EVENT_CASE(ShouldBlockNativeResponder);
      VIEW_EVENT_CASE(TouchStart);
      VIEW_EVENT_CASE(TouchMove);
      VIEW_EVENT_CASE(TouchEnd);
      VIEW_EVENT_CASE(TouchCancel);
      // BorderRadii
      SET_CASCADED_RECTANGLE_CORNERS(borderRadii, "border", "Radius", value);
      SET_CASCADED_RECTANGLE_EDGES(borderColors, "border", "Color", value);
      SET_CASCADED_RECTANGLE_CORNERS(borderCurves, "border", "Curve", value);
      SET_CASCADED_RECTANGLE_CORNERS(cornerShapes, "corner", "Shape", value);
      SET_CASCADED_RECTANGLE_EDGES(borderStyles, "border", "Style", value);
    case CONSTEXPR_RAW_PROPS_KEY_HASH("nativeID"):
      if (hasWebPropOverrides()) {
        updateOverlayProp(context, hash, value, &nativeId);
      }
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("id"):
      updateOverlayProp(context, hash, value, &nativeId);
      return;
  }
}

#pragma mark - Convenience Methods

static BorderRadii ensureNoOverlap(const BorderRadii& radii, const Size& size) {
  // "Corner curves must not overlap: When the sum of any two adjacent border
  // radii exceeds the size of the border box, UAs must proportionally reduce
  // the used values of all border radii until none of them overlap."
  // Source: https://www.w3.org/TR/css-backgrounds-3/#corner-overlap

  float leftEdgeRadii = radii.topLeft.vertical + radii.bottomLeft.vertical;
  float topEdgeRadii = radii.topLeft.horizontal + radii.topRight.horizontal;
  float rightEdgeRadii = radii.topRight.vertical + radii.bottomRight.vertical;
  float bottomEdgeRadii =
      radii.bottomLeft.horizontal + radii.bottomRight.horizontal;

  float leftEdgeRadiiScale =
      (leftEdgeRadii > 0) ? std::min(size.height / leftEdgeRadii, (Float)1) : 0;
  float topEdgeRadiiScale =
      (topEdgeRadii > 0) ? std::min(size.width / topEdgeRadii, (Float)1) : 0;
  float rightEdgeRadiiScale = (rightEdgeRadii > 0)
      ? std::min(size.height / rightEdgeRadii, (Float)1)
      : 0;
  float bottomEdgeRadiiScale = (bottomEdgeRadii > 0)
      ? std::min(size.width / bottomEdgeRadii, (Float)1)
      : 0;

  return BorderRadii{
      .topLeft =
          {static_cast<float>(
               radii.topLeft.vertical *
               std::min(topEdgeRadiiScale, leftEdgeRadiiScale)),
           static_cast<float>(
               radii.topLeft.horizontal *
               std::min(topEdgeRadiiScale, leftEdgeRadiiScale))},
      .topRight =
          {static_cast<float>(
               radii.topRight.vertical *
               std::min(topEdgeRadiiScale, rightEdgeRadiiScale)),
           static_cast<float>(
               radii.topRight.horizontal *
               std::min(topEdgeRadiiScale, rightEdgeRadiiScale))},
      .bottomLeft =
          {static_cast<float>(
               radii.bottomLeft.vertical *
               std::min(bottomEdgeRadiiScale, leftEdgeRadiiScale)),
           static_cast<float>(
               radii.bottomLeft.horizontal *
               std::min(bottomEdgeRadiiScale, leftEdgeRadiiScale))},
      .bottomRight =
          {static_cast<float>(
               radii.bottomRight.vertical *
               std::min(bottomEdgeRadiiScale, rightEdgeRadiiScale)),
           static_cast<float>(
               radii.bottomRight.horizontal *
               std::min(bottomEdgeRadiiScale, rightEdgeRadiiScale))},
  };
}

static BorderRadii radiiPercentToPoint(
    const RectangleCorners<ValueUnit>& radii,
    const Size& size) {
  return BorderRadii{
      .topLeft =
          {radii.topLeft.resolve(size.height),
           radii.topLeft.resolve(size.width)},
      .topRight =
          {radii.topRight.resolve(size.height),
           radii.topRight.resolve(size.width)},
      .bottomLeft =
          {radii.bottomLeft.resolve(size.height),
           radii.bottomLeft.resolve(size.width)},
      .bottomRight =
          {radii.bottomRight.resolve(size.height),
           radii.bottomRight.resolve(size.width)},
  };
}

CascadedBorderWidths BaseViewProps::getBorderWidths() const {
  auto pick = [](const yoga::Style::Length& value,
                 const yoga::Style::Length& fallback) {
    return optionalFloatFromYogaValue(value.isDefined() ? value : fallback);
  };

  return CascadedBorderWidths{
      .left = optionalFloatFromYogaValue(yogaStyle.border(yoga::Edge::Left)),
      .top = pick(yogaStyle.border(yoga::Edge::Top), borderBlockStartWidth),
      .right = optionalFloatFromYogaValue(yogaStyle.border(yoga::Edge::Right)),
      .bottom = pick(yogaStyle.border(yoga::Edge::Bottom), borderBlockEndWidth),
      .start =
          pick(borderInlineStartWidth, yogaStyle.border(yoga::Edge::Start)),
      .end = pick(borderInlineEndWidth, yogaStyle.border(yoga::Edge::End)),
      .horizontal =
          pick(borderInlineWidth, yogaStyle.border(yoga::Edge::Horizontal)),
      .vertical =
          pick(borderBlockWidth, yogaStyle.border(yoga::Edge::Vertical)),
      .all = optionalFloatFromYogaValue(yogaStyle.border(yoga::Edge::All)),
  };
}

BorderMetrics BaseViewProps::resolveBorderMetrics(
    const LayoutMetrics& layoutMetrics) const {
  auto isRTL =
      bool{layoutMetrics.layoutDirection == LayoutDirection::RightToLeft};

  auto borderWidths = getBorderWidths();

  BorderRadii radii = radiiPercentToPoint(
      borderRadii.resolve(isRTL, ValueUnit{0.0f, UnitType::Point}),
      layoutMetrics.frame.size);

  return {
      .borderColors = borderColors.resolve(isRTL, {}),
      .borderWidths = borderWidths.resolve(isRTL, 0),
      .borderRadii = ensureNoOverlap(radii, layoutMetrics.frame.size),
      .borderCurves = borderCurves.resolve(isRTL, BorderCurve::Circular),
      .cornerShapes = cornerShapes.resolve(isRTL, CornerShape{}),
      .borderStyles = borderStyles.resolve(isRTL, BorderStyle::Solid),
  };
}

Transform BaseViewProps::resolveTransform(
    const LayoutMetrics& layoutMetrics) const {
  const auto& frameSize = layoutMetrics.frame.size;
  return resolveTransform(frameSize, transform, transformOrigin);
}

Transform BaseViewProps::resolveTransform(
    const Size& frameSize,
    const Transform& transform,
    const TransformOrigin& transformOrigin) {
  auto transformMatrix = Transform{};

  // transform is matrix
  if (transform.operations.size() == 1 &&
      transform.operations[0].type == TransformOperationType::Arbitrary) {
    transformMatrix = transform;
  } else {
    for (const auto& operation : transform.operations) {
      transformMatrix = transformMatrix *
          Transform::FromTransformOperation(operation, frameSize, transform);
    }
  }

  if (transformOrigin.isSet()) {
    std::array<float, 3> translateOffsets = getTranslateForTransformOrigin(
        frameSize.width, frameSize.height, transformOrigin);
    transformMatrix =
        Transform::Translate(
            translateOffsets[0], translateOffsets[1], translateOffsets[2]) *
        transformMatrix *
        Transform::Translate(
            -translateOffsets[0], -translateOffsets[1], -translateOffsets[2]);
  }

  return transformMatrix;
}

bool BaseViewProps::getClipsContentToBounds() const {
  return yogaStyle.overflow() != yoga::Overflow::Visible;
}

ParagraphAttributes BaseViewProps::runParagraphAttributes(
    const TextAttributes& cascade) const {
  auto paragraphAttributes = ParagraphAttributes{};
  // `line-clamp` limits the lines and ends the last with an ellipsis
  // (css-overflow-4 §5: `max-lines` with `block-ellipsis: auto`)
  if (lineClamp > 0) {
    paragraphAttributes.maximumNumberOfLines = lineClamp;
    paragraphAttributes.ellipsizeMode = EllipsizeMode::Tail;
    return paragraphAttributes;
  }
  // `text-overflow: ellipsis` applies to a box that clips (css-overflow-3
  // §5.1, "overflow other than visible"). The platforms ellipsize a line
  // only under a line limit, so it is a limit of one line, which is exactly
  // `white-space: nowrap` text, the case the property is written for. A
  // wrapping run overflows only on an unbreakable word, and `pre` keeps
  // several lines a limit of one would hide; both keep their clip.
  // DOM-CSS-LIMITATION(text-overflow-per-line).
  if (textOverflow == TextOverflow::Ellipsis &&
      yogaStyle.overflow() != yoga::Overflow::Visible &&
      cascade.whiteSpace.value_or(WhiteSpace::Normal) == WhiteSpace::NoWrap) {
    paragraphAttributes.maximumNumberOfLines = 1;
    paragraphAttributes.ellipsizeMode = EllipsizeMode::Tail;
  }
  return paragraphAttributes;
}

void BaseViewProps::applyInheritedTextAttributes(
    TextAttributes& textAttributes) const {
  if (inheritedColor) {
    textAttributes.foregroundColor = inheritedColor;
  }
  /*
   * Deferred: whether a platform text role answers is decided below, and the
   * role outranks the user-agent sheet's own size. Everything else about the
   * decision is knowable now and read now, because
   * `textAttributes.fontSize` still holds the INHERITED size at this point and
   * an `em` resolves against exactly that.
   */
  const Float inheritedSizeForEm = textAttributes.fontSize;
  if (!inheritedFontFamily.empty()) {
    textAttributes.fontFamily = inheritedFontFamily;
  }
  if (inheritedFontWeight) {
    textAttributes.fontWeight = inheritedFontWeight;
  }
  if (inheritedFontStyle) {
    textAttributes.fontStyle = inheritedFontStyle;
  }
  if (inheritedFontVariant) {
    textAttributes.fontVariant = inheritedFontVariant;
  }
  if (!std::isnan(inheritedLetterSpacing)) {
    textAttributes.letterSpacing = inheritedLetterSpacing;
  }
  if (!std::isnan(inheritedLineHeight)) {
    textAttributes.lineHeight = inheritedLineHeight;
  }
  if (inheritedTextAlign) {
    textAttributes.alignment = inheritedTextAlign;
  }
  /*
   * Whether anything can turn this element's text role into a font. Asked
   * ONCE, because the size and the weight must not answer it differently — a
   * heading drawn at the sheet's size in the platform's weight would be
   * neither.
   */
  const bool platformAnswers = inheritedDynamicTypeRamp.has_value() &&
      TextRoleMetrics::sizeOf(*inheritedDynamicTypeRamp).has_value();

  /*
   * The size, decided for EVERY element rather than only for one that names a
   * role. It used to sit inside the role branch, which is how `<pre>` — a
   * block element with `font-size: 0.8125em` and no role at all — never got a
   * size of its own, and passed its parent's straight through.
   *
   * `nullopt` means this element declares nothing, so the inherited size
   * stands. See `resolveFontSize` for why an engaged NaN is a different answer
   * from no answer.
   */
  if (const auto resolved = TextAttributes::resolveFontSize(
          inheritedFontSize,
          inheritedFontSizeEm,
          inheritedFontSizeRem,
          uaFontSizeEm,
          platformAnswers,
          inheritedSizeForEm)) {
    textAttributes.fontSize = *resolved;
  }

  if (inheritedDynamicTypeRamp) {
    textAttributes.dynamicTypeRamp = inheritedDynamicTypeRamp;
    /*
     * A role supplies the size and the weight, so it has to CLEAR what it
     * supersedes — but only where this element stated neither. There is no
     * such thing as an unsized run to fall through to: the cascade is seeded
     * with the platform's default text attributes, so a role that only filled
     * in blanks would never fill anything, which is exactly how this first
     * behaved — every heading rendered at body size while faithfully carrying
     * a role nothing consulted.
     */
    if (!inheritedFontWeight.has_value()) {
      // Same rule, same reason: cleared so the platform's font supplies it,
      // and only stood in for where no platform will.
      if (!platformAnswers && uaFontWeight.has_value()) {
        textAttributes.fontWeight = uaFontWeight;
      } else {
        textAttributes.fontWeight.reset();
      }
    }
  }
  if (inheritedTextTransform) {
    textAttributes.textTransform = inheritedTextTransform;
  }
  if (inheritedWhiteSpace) {
    textAttributes.whiteSpace = inheritedWhiteSpace;
  }
  if (inheritedOverflowWrap) {
    textAttributes.overflowWrap = inheritedOverflowWrap;
  }
  if (inheritedHugsWrappedLines) {
    textAttributes.hugsWrappedLines = inheritedHugsWrappedLines;
  }
  if (inheritedDynamicRangeLimit) {
    textAttributes.dynamicRangeLimit = inheritedDynamicRangeLimit;
  }
}

#pragma mark - DebugStringConvertible

#if RN_DEBUG_STRING_CONVERTIBLE
namespace {
/*
 * The four resolved corner shapes, as the spec's `k` clockwise from top-left.
 *
 * This exists so `corner-shape` is OBSERVABLE. Fantom can only assert on props
 * that reach `getDebugProps`, and the shape's whole journey — style attribute,
 * view config, `fromRawValue`, the cascade — is silent from JS otherwise: a
 * property dropped anywhere along it renders exactly like the initial value.
 * The drawing itself still has to be checked on a device; this pins everything
 * up to it.
 *
 * Resolved rather than cascaded, so the longhand-to-shorthand fallback is
 * covered too. LTR, because none of the four is direction-dependent — the
 * cascade's `resolve` takes the flag for the logical *edges*, and shapes have
 * none.
 */
std::string cornerShapesString(const CascadedCornerShapes& cascaded) {
  const auto resolved = cascaded.resolve(false, CornerShape{});
  const auto one = [](const CornerShape& shape) {
    if (shape.k == std::numeric_limits<Float>::infinity()) {
      return std::string{"square"};
    }
    if (shape.k == -std::numeric_limits<Float>::infinity()) {
      return std::string{"notch"};
    }
    return toString((float)shape.k);
  };
  return one(resolved.topLeft) + " " + one(resolved.topRight) + " " +
      one(resolved.bottomRight) + " " + one(resolved.bottomLeft);
}
} // namespace

SharedDebugStringConvertibleList BaseViewProps::getDebugProps() const {
  const auto& defaultBaseViewProps = BaseViewProps();

  return AccessibilityProps::getDebugProps() +
      YogaStylableProps::getDebugProps() +
      SharedDebugStringConvertibleList{
          debugStringConvertibleItem(
              "opacity", opacity, defaultBaseViewProps.opacity),
          debugStringConvertibleItem(
              "backgroundColor",
              backgroundColor,
              defaultBaseViewProps.backgroundColor),
          debugStringConvertibleItem(
              "zIndex", zIndex, defaultBaseViewProps.zIndex.value_or(0)),
          debugStringConvertibleItem(
              "pointerEvents",
              pointerEvents,
              defaultBaseViewProps.pointerEvents),
          debugStringConvertibleItem(
              "textOverflow", textOverflow, defaultBaseViewProps.textOverflow),
          debugStringConvertibleItem(
              "lineClamp", lineClamp, defaultBaseViewProps.lineClamp),
          debugStringConvertibleItem(
              "transform", transform, defaultBaseViewProps.transform),
          debugStringConvertibleItem(
              "backgroundImage",
              backgroundImage,
              defaultBaseViewProps.backgroundImage),
          debugStringConvertibleItem(
              "experimental_onSafeAreaInsetsChange",
              onSafeAreaInsetsChange,
              defaultBaseViewProps.onSafeAreaInsetsChange),
          debugStringConvertibleItem(
              "cornerShape",
              cornerShapesString(cornerShapes),
              cornerShapesString(defaultBaseViewProps.cornerShapes)),
      };
}
#endif

} // namespace facebook::react

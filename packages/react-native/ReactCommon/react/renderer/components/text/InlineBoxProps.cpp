/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "InlineBoxProps.h"

#include <react/renderer/core/PropsMacros.h>
#include <react/renderer/core/graphicsConversions.h>
#include <react/renderer/core/propsConversions.h>

namespace facebook::react {

namespace {

using OptionalFloat = std::optional<Float>;

// Reads one prop, distinguishing "absent" from "present and zero" — which the
// CSS cascade below needs and a plain Float cannot express.
OptionalFloat optionalProp(
    const PropsParserContext& context,
    const RawProps& rawProps,
    RawPropName name) {
  return convertRawProp(
      context, rawProps, name, OptionalFloat{}, OptionalFloat{});
}

// First authored value wins; absent stays absent.
template <typename... Rest>
OptionalFloat firstOf(OptionalFloat first, Rest... rest) {
  if (first.has_value()) {
    return first;
  }
  if constexpr (sizeof...(rest) == 0) {
    return {};
  } else {
    return firstOf(rest...);
  }
}

// Nothing authored keeps the source props' value, which is how every other
// prop group clones.
Float resolve(OptionalFloat value, Float sourceValue) {
  return value.has_value() ? *value : sourceValue;
}

struct EdgeNames {
  RawPropName left;
  RawPropName top;
  RawPropName right;
  RawPropName bottom;
  RawPropName horizontal;
  RawPropName vertical;
  RawPropName all;
  // CSS logical properties. Astryx styles almost exclusively in these.
  RawPropName start;
  RawPropName end;
  RawPropName inlineStart;
  RawPropName inlineEnd;
  RawPropName inlineAxis;
  RawPropName blockStart;
  RawPropName blockEnd;
  RawPropName blockAxis;
};

/*
 * Every name is read EXACTLY ONCE, and the cascade is resolved afterwards in
 * plain C++.
 *
 * This is not a style preference. `RawProps` is a cursor over the keys in the
 * order they were seen when the parser was prepared, so reading the same name
 * more than once per props construction is not reliable. Every other prop
 * group in the renderer (see ViewProps' propsConversions.h) reads each name
 * once; this does too.
 *
 * The precedence deliberately mirrors what a `<View>` does, so the same style
 * object means the same thing on a `<div>` and a `<span>`. It is the
 * composition of Yoga's edge resolution (`Style::computeLeftEdge` et al:
 * Start > Left > Horizontal > All in LTR) with the order
 * `YogaLayoutableShadowNode` applies the logical props in — `inlineStart`
 * overwrites `start`, `inlineAxis` overwrites the physical axis, while
 * `blockStart`/`blockEnd` are applied only when the physical edge is
 * undefined.
 *
 * Both directions are resolved here, because that is the only place where
 * the names may be read: the direction is a layout result and is not known
 * yet, but the two answers differ ONLY in which physical edge each logical
 * value lands on, which is decidable from the same single read of each name.
 */
struct ResolvedEdges {
  RectangleEdges<Float> ltr;
  /** The inline-axis pair under RTL; the block axis cannot differ. */
  Float rtlLeft;
  Float rtlRight;
};

ResolvedEdges edges(
    const PropsParserContext& context,
    const RawProps& rawProps,
    const RectangleEdges<Float>& sourceValue,
    const EdgeNames& names) {
  auto all = optionalProp(context, rawProps, names.all);
  auto horizontal = optionalProp(context, rawProps, names.horizontal);
  auto vertical = optionalProp(context, rawProps, names.vertical);
  auto left = optionalProp(context, rawProps, names.left);
  auto top = optionalProp(context, rawProps, names.top);
  auto right = optionalProp(context, rawProps, names.right);
  auto bottom = optionalProp(context, rawProps, names.bottom);
  auto start = optionalProp(context, rawProps, names.start);
  auto end = optionalProp(context, rawProps, names.end);
  auto inlineStart = optionalProp(context, rawProps, names.inlineStart);
  auto inlineEnd = optionalProp(context, rawProps, names.inlineEnd);
  auto inlineAxis = optionalProp(context, rawProps, names.inlineAxis);
  auto blockStart = optionalProp(context, rawProps, names.blockStart);
  auto blockEnd = optionalProp(context, rawProps, names.blockEnd);
  auto blockAxis = optionalProp(context, rawProps, names.blockAxis);

  auto inlineFallback = firstOf(inlineAxis, horizontal, all);
  auto blockFallback = firstOf(blockAxis, vertical, all);

  // Under RTL the inline-START edge is the right one and the inline-END edge
  // is the left, so the logical names swap sides while the physical `left` /
  // `right` and the axis shorthands stay exactly where they were authored.
  return ResolvedEdges{
      .ltr =
          RectangleEdges<Float>{
              .left = resolve(
                  firstOf(inlineStart, start, left, inlineFallback),
                  sourceValue.left),
              .top = resolve(
                  firstOf(top, blockStart, blockFallback), sourceValue.top),
              .right = resolve(
                  firstOf(inlineEnd, end, right, inlineFallback),
                  sourceValue.right),
              .bottom = resolve(
                  firstOf(bottom, blockEnd, blockFallback),
                  sourceValue.bottom)},
      .rtlLeft = resolve(
          firstOf(inlineEnd, end, left, inlineFallback), sourceValue.left),
      .rtlRight = resolve(
          firstOf(inlineStart, start, right, inlineFallback),
          sourceValue.right)};
}

} // namespace

InlineBoxProps parseInlineBoxProps(
    const PropsParserContext& context,
    const InlineBoxProps& sourceProps,
    const RawProps& rawProps) {
  InlineBoxProps props{};

  auto margin = edges(
      context,
      rawProps,
      sourceProps.ltr.margin,
      EdgeNames{
          .left = "marginLeft",
          .top = "marginTop",
          .right = "marginRight",
          .bottom = "marginBottom",
          .horizontal = "marginHorizontal",
          .vertical = "marginVertical",
          .all = "margin",
          .start = "marginStart",
          .end = "marginEnd",
          .inlineStart = "marginInlineStart",
          .inlineEnd = "marginInlineEnd",
          .inlineAxis = "marginInline",
          .blockStart = "marginBlockStart",
          .blockEnd = "marginBlockEnd",
          .blockAxis = "marginBlock"});
  props.ltr.margin = margin.ltr;
  props.rtlMarginLeft = margin.rtlLeft;
  props.rtlMarginRight = margin.rtlRight;

  auto padding = edges(
      context,
      rawProps,
      sourceProps.ltr.padding,
      EdgeNames{
          .left = "paddingLeft",
          .top = "paddingTop",
          .right = "paddingRight",
          .bottom = "paddingBottom",
          .horizontal = "paddingHorizontal",
          .vertical = "paddingVertical",
          .all = "padding",
          .start = "paddingStart",
          .end = "paddingEnd",
          .inlineStart = "paddingInlineStart",
          .inlineEnd = "paddingInlineEnd",
          .inlineAxis = "paddingInline",
          .blockStart = "paddingBlockStart",
          .blockEnd = "paddingBlockEnd",
          .blockAxis = "paddingBlock"});
  props.ltr.padding = padding.ltr;
  props.rtlPaddingLeft = padding.rtlLeft;
  props.rtlPaddingRight = padding.rtlRight;

  // Border has no axis or logical shorthands in RN — just the per-edge widths
  // and the all-edges `borderWidth`.
  {
    auto all = optionalProp(context, rawProps, "borderWidth");
    auto left = optionalProp(context, rawProps, "borderLeftWidth");
    auto top = optionalProp(context, rawProps, "borderTopWidth");
    auto right = optionalProp(context, rawProps, "borderRightWidth");
    auto bottom = optionalProp(context, rawProps, "borderBottomWidth");
    props.ltr.borderWidth = RectangleEdges<Float>{
        .left = resolve(firstOf(left, all), sourceProps.ltr.borderWidth.left),
        .top = resolve(firstOf(top, all), sourceProps.ltr.borderWidth.top),
        .right =
            resolve(firstOf(right, all), sourceProps.ltr.borderWidth.right),
        .bottom =
            resolve(firstOf(bottom, all), sourceProps.ltr.borderWidth.bottom)};
  }

  // Read once, used as the fallback for all four edges.
  auto borderColorAll = convertRawProp(
      context,
      rawProps,
      "borderColor",
      sourceProps.ltr.borderColor.left,
      sourceProps.ltr.borderColor.left);
  props.ltr.borderColor = RectangleEdges<SharedColor>{
      .left = convertRawProp(
          context, rawProps, "borderLeftColor", borderColorAll, borderColorAll),
      .top = convertRawProp(
          context, rawProps, "borderTopColor", borderColorAll, borderColorAll),
      .right = convertRawProp(
          context,
          rawProps,
          "borderRightColor",
          borderColorAll,
          borderColorAll),
      .bottom = convertRawProp(
          context,
          rawProps,
          "borderBottomColor",
          borderColorAll,
          borderColorAll)};

  props.ltr.borderRadius = convertRawProp(
      context,
      rawProps,
      "borderRadius",
      sourceProps.ltr.borderRadius,
      sourceProps.ltr.borderRadius);

  props.ltr.outlineColor = convertRawProp(
      context,
      rawProps,
      "outlineColor",
      sourceProps.ltr.outlineColor,
      sourceProps.ltr.outlineColor);
  props.ltr.outlineWidth = convertRawProp(
      context,
      rawProps,
      "outlineWidth",
      sourceProps.ltr.outlineWidth,
      sourceProps.ltr.outlineWidth);
  props.ltr.outlineOffset = convertRawProp(
      context,
      rawProps,
      "outlineOffset",
      sourceProps.ltr.outlineOffset,
      sourceProps.ltr.outlineOffset);

  return props;
}

struct InlineBoxProps::AuthoredEdges {
  struct EdgeValues {
    OptionalFloat all{};
    OptionalFloat horizontal{};
    OptionalFloat vertical{};
    OptionalFloat left{};
    OptionalFloat top{};
    OptionalFloat right{};
    OptionalFloat bottom{};
    OptionalFloat start{};
    OptionalFloat end{};
    OptionalFloat inlineStart{};
    OptionalFloat inlineEnd{};
    OptionalFloat inlineAxis{};
    OptionalFloat blockStart{};
    OptionalFloat blockEnd{};
    OptionalFloat blockAxis{};
  };

  struct BorderWidthValues {
    OptionalFloat all{};
    OptionalFloat left{};
    OptionalFloat top{};
    OptionalFloat right{};
    OptionalFloat bottom{};
  };

  struct BorderColorValues {
    std::optional<SharedColor> all{};
    std::optional<SharedColor> left{};
    std::optional<SharedColor> top{};
    std::optional<SharedColor> right{};
    std::optional<SharedColor> bottom{};
  };

  EdgeValues margin{};
  EdgeValues padding{};
  BorderWidthValues borderWidth{};
  BorderColorValues borderColor{};
};

namespace {

ResolvedEdges resolveAuthoredEdges(
    const InlineBoxProps::AuthoredEdges::EdgeValues& e,
    const RectangleEdges<Float>& fallback) {
  auto inlineFallback = firstOf(e.inlineAxis, e.horizontal, e.all);
  auto blockFallback = firstOf(e.blockAxis, e.vertical, e.all);
  return ResolvedEdges{
      .ltr =
          RectangleEdges<Float>{
              .left = resolve(
                  firstOf(e.inlineStart, e.start, e.left, inlineFallback),
                  fallback.left),
              .top = resolve(
                  firstOf(e.top, e.blockStart, blockFallback), fallback.top),
              .right = resolve(
                  firstOf(e.inlineEnd, e.end, e.right, inlineFallback),
                  fallback.right),
              .bottom = resolve(
                  firstOf(e.bottom, e.blockEnd, blockFallback),
                  fallback.bottom)},
      .rtlLeft = resolve(
          firstOf(e.inlineEnd, e.end, e.left, inlineFallback), fallback.left),
      .rtlRight = resolve(
          firstOf(e.inlineStart, e.start, e.right, inlineFallback),
          fallback.right)};
}

} // namespace

void InlineBoxProps::setProp(
    const PropsParserContext& context,
    RawPropsPropNameHash hash,
    const RawValue& value) {
  auto parseOptionalFloat = [&]() -> OptionalFloat {
    OptionalFloat parsed{};
    fromRawValue(context, value, parsed, OptionalFloat{});
    return parsed;
  };

  auto updateMargin = [&](auto member) {
    auto next = authored_ ? std::make_shared<AuthoredEdges>(*authored_)
                          : std::make_shared<AuthoredEdges>();
    next->margin.*member = parseOptionalFloat();
    auto resolved = resolveAuthoredEdges(next->margin, RectangleEdges<Float>{});
    ltr.margin = resolved.ltr;
    rtlMarginLeft = resolved.rtlLeft;
    rtlMarginRight = resolved.rtlRight;
    authored_ = std::move(next);
  };

  auto updatePadding = [&](auto member) {
    auto next = authored_ ? std::make_shared<AuthoredEdges>(*authored_)
                          : std::make_shared<AuthoredEdges>();
    next->padding.*member = parseOptionalFloat();
    auto resolved =
        resolveAuthoredEdges(next->padding, RectangleEdges<Float>{});
    ltr.padding = resolved.ltr;
    rtlPaddingLeft = resolved.rtlLeft;
    rtlPaddingRight = resolved.rtlRight;
    authored_ = std::move(next);
  };

  auto updateBorderWidth = [&](auto member) {
    auto next = authored_ ? std::make_shared<AuthoredEdges>(*authored_)
                          : std::make_shared<AuthoredEdges>();
    next->borderWidth.*member = parseOptionalFloat();
    const auto& bw = next->borderWidth;
    auto pick = [](OptionalFloat v) { return v.value_or(0); };
    ltr.borderWidth = RectangleEdges<Float>{
        .left = pick(firstOf(bw.left, bw.all)),
        .top = pick(firstOf(bw.top, bw.all)),
        .right = pick(firstOf(bw.right, bw.all)),
        .bottom = pick(firstOf(bw.bottom, bw.all))};
    authored_ = std::move(next);
  };

  auto updateBorderColor = [&](auto member) {
    auto next = authored_ ? std::make_shared<AuthoredEdges>(*authored_)
                          : std::make_shared<AuthoredEdges>();
    std::optional<SharedColor> parsed{};
    fromRawValue(context, value, parsed, std::optional<SharedColor>{});
    next->borderColor.*member = std::move(parsed);
    const auto& bc = next->borderColor;
    const auto fallback = bc.all.value_or(SharedColor{});
    ltr.borderColor = RectangleEdges<SharedColor>{
        .left = bc.left.value_or(fallback),
        .top = bc.top.value_or(fallback),
        .right = bc.right.value_or(fallback),
        .bottom = bc.bottom.value_or(fallback)};
    authored_ = std::move(next);
  };

  switch (hash) {
    case CONSTEXPR_RAW_PROPS_KEY_HASH("margin"):
      updateMargin(&AuthoredEdges::EdgeValues::all);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("marginHorizontal"):
      updateMargin(&AuthoredEdges::EdgeValues::horizontal);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("marginVertical"):
      updateMargin(&AuthoredEdges::EdgeValues::vertical);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("marginLeft"):
      updateMargin(&AuthoredEdges::EdgeValues::left);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("marginTop"):
      updateMargin(&AuthoredEdges::EdgeValues::top);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("marginRight"):
      updateMargin(&AuthoredEdges::EdgeValues::right);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("marginBottom"):
      updateMargin(&AuthoredEdges::EdgeValues::bottom);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("marginStart"):
      updateMargin(&AuthoredEdges::EdgeValues::start);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("marginEnd"):
      updateMargin(&AuthoredEdges::EdgeValues::end);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("marginInlineStart"):
      updateMargin(&AuthoredEdges::EdgeValues::inlineStart);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("marginInlineEnd"):
      updateMargin(&AuthoredEdges::EdgeValues::inlineEnd);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("marginInline"):
      updateMargin(&AuthoredEdges::EdgeValues::inlineAxis);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("marginBlockStart"):
      updateMargin(&AuthoredEdges::EdgeValues::blockStart);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("marginBlockEnd"):
      updateMargin(&AuthoredEdges::EdgeValues::blockEnd);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("marginBlock"):
      updateMargin(&AuthoredEdges::EdgeValues::blockAxis);
      return;

    case CONSTEXPR_RAW_PROPS_KEY_HASH("padding"):
      updatePadding(&AuthoredEdges::EdgeValues::all);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("paddingHorizontal"):
      updatePadding(&AuthoredEdges::EdgeValues::horizontal);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("paddingVertical"):
      updatePadding(&AuthoredEdges::EdgeValues::vertical);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("paddingLeft"):
      updatePadding(&AuthoredEdges::EdgeValues::left);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("paddingTop"):
      updatePadding(&AuthoredEdges::EdgeValues::top);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("paddingRight"):
      updatePadding(&AuthoredEdges::EdgeValues::right);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("paddingBottom"):
      updatePadding(&AuthoredEdges::EdgeValues::bottom);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("paddingStart"):
      updatePadding(&AuthoredEdges::EdgeValues::start);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("paddingEnd"):
      updatePadding(&AuthoredEdges::EdgeValues::end);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("paddingInlineStart"):
      updatePadding(&AuthoredEdges::EdgeValues::inlineStart);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("paddingInlineEnd"):
      updatePadding(&AuthoredEdges::EdgeValues::inlineEnd);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("paddingInline"):
      updatePadding(&AuthoredEdges::EdgeValues::inlineAxis);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("paddingBlockStart"):
      updatePadding(&AuthoredEdges::EdgeValues::blockStart);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("paddingBlockEnd"):
      updatePadding(&AuthoredEdges::EdgeValues::blockEnd);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("paddingBlock"):
      updatePadding(&AuthoredEdges::EdgeValues::blockAxis);
      return;

    case CONSTEXPR_RAW_PROPS_KEY_HASH("borderWidth"):
      updateBorderWidth(&AuthoredEdges::BorderWidthValues::all);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("borderLeftWidth"):
      updateBorderWidth(&AuthoredEdges::BorderWidthValues::left);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("borderTopWidth"):
      updateBorderWidth(&AuthoredEdges::BorderWidthValues::top);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("borderRightWidth"):
      updateBorderWidth(&AuthoredEdges::BorderWidthValues::right);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("borderBottomWidth"):
      updateBorderWidth(&AuthoredEdges::BorderWidthValues::bottom);
      return;

    case CONSTEXPR_RAW_PROPS_KEY_HASH("borderColor"):
      updateBorderColor(&AuthoredEdges::BorderColorValues::all);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("borderLeftColor"):
      updateBorderColor(&AuthoredEdges::BorderColorValues::left);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("borderTopColor"):
      updateBorderColor(&AuthoredEdges::BorderColorValues::top);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("borderRightColor"):
      updateBorderColor(&AuthoredEdges::BorderColorValues::right);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("borderBottomColor"):
      updateBorderColor(&AuthoredEdges::BorderColorValues::bottom);
      return;

    case CONSTEXPR_RAW_PROPS_KEY_HASH("borderRadius"):
      fromRawValue(context, value, ltr.borderRadius, Float{0});
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("outlineColor"):
      fromRawValue(context, value, ltr.outlineColor, SharedColor{});
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("outlineWidth"):
      fromRawValue(context, value, ltr.outlineWidth, Float{0});
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("outlineOffset"):
      fromRawValue(context, value, ltr.outlineOffset, Float{0});
      return;
  }
}

} // namespace facebook::react

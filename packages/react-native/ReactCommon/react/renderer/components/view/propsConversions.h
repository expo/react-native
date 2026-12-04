/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <react/cxxstableapi/PrivateGuard.h>

#include <react/renderer/components/view/conversions.h>
#include <react/renderer/core/PropsParserContext.h>
#include <react/renderer/core/propsConversions.h>

namespace facebook::react {

// Nearly this entire file can be deleted when iterator-style Prop parsing
// ships fully for View

static inline yoga::Style convertRawProp(
    const PropsParserContext &context,
    const RawProps &rawProps,
    const yoga::Style &sourceValue,
    bool *hasExplicitJustifyContent = nullptr,
    bool *hasExplicitAlignContent = nullptr)
{
  yoga::Style yogaStyle{};

  yogaStyle.setDirection(
      convertRawProp(context, rawProps, "direction", sourceValue.direction(), yogaStyle.direction()));

  yogaStyle.setFlexDirection(
      convertRawProp(context, rawProps, "flexDirection", sourceValue.flexDirection(), yogaStyle.flexDirection()));

  {
    const auto *rawJustifyContent = rawProps.at("justifyContent");
    if (rawJustifyContent != nullptr) {
      if (hasExplicitJustifyContent != nullptr) {
        *hasExplicitJustifyContent = rawJustifyContent->hasValue();
      }
      if (rawJustifyContent->hasValue()) {
        try {
          yoga::Justify parsed{};
          fromRawValue(context, *rawJustifyContent, parsed);
          yogaStyle.setJustifyContent(parsed);
        } catch (const std::exception &e) {
          LOG(ERROR) << "Error while converting prop 'justifyContent': " << e.what();
        }
      }
    } else {
      yogaStyle.setJustifyContent(sourceValue.justifyContent());
    }
  }

  {
    const auto *rawAlignContent = rawProps.at("alignContent");
    if (rawAlignContent != nullptr) {
      if (hasExplicitAlignContent != nullptr) {
        *hasExplicitAlignContent = rawAlignContent->hasValue();
      }
      if (rawAlignContent->hasValue()) {
        try {
          yoga::Align parsed{};
          fromRawValue(context, *rawAlignContent, parsed);
          yogaStyle.setAlignContent(parsed);
        } catch (const std::exception &e) {
          LOG(ERROR) << "Error while converting prop 'alignContent': " << e.what();
        }
      }
    } else {
      yogaStyle.setAlignContent(sourceValue.alignContent());
    }
  }

  yogaStyle.setAlignItems(
      convertRawProp(context, rawProps, "alignItems", sourceValue.alignItems(), yogaStyle.alignItems()));

  yogaStyle.setAlignSelf(
      convertRawProp(context, rawProps, "alignSelf", sourceValue.alignSelf(), yogaStyle.alignSelf()));

  yogaStyle.setPositionType(
      convertRawProp(context, rawProps, "position", sourceValue.positionType(), yogaStyle.positionType()));

  yogaStyle.setFlexWrap(convertRawProp(context, rawProps, "flexWrap", sourceValue.flexWrap(), yogaStyle.flexWrap()));

  yogaStyle.setOverflow(convertRawProp(context, rawProps, "overflow", sourceValue.overflow(), yogaStyle.overflow()));

  // ---------------------------------------------------------------------
  // ADDING A NEW YOGA STYLE PROP? It must be wired in THREE places or it is
  // silently dropped — the prop simply never reaches native, with no error:
  //
  //   1. HERE (the `convertRawProp` list). This is the path that actually
  //      parses `style` into `yoga::Style` on a full props build. Adding a
  //      case to `YogaStylableProps::setProp` ALONE does nothing; that switch
  //      is a different (per-prop update) path and never sees these on the
  //      construction path. `display` is wired in both, which is the pattern
  //      to copy.
  //   2. `YogaStylableProps::setProp` (the REBUILD_FIELD_SWITCH_CASE macros),
  //      for the per-prop update path.
  //   3. `Libraries/Components/View/ReactNativeStyleAttributes.js` — the JS
  //      allowlist used when diffing `style`. A key missing there is stripped
  //      before it ever crosses the bridge.
  //
  // Test a new layout prop with a case whose result differs from the default
  // behaviour, not just with a plausible number: in-flow layout produces the
  // same numbers as floated layout for many `clear` cases, so a prop missing
  // from (1) can still pass them.
  // ---------------------------------------------------------------------
  yogaStyle.setDisplay(convertRawProp(context, rawProps, "display", sourceValue.display(), yogaStyle.display()));

  // Grid container tracks. The parsed value carries both the track list and
  // the position of any repeat(auto-fill|auto-fit, ...) inside it, so the two
  // are set together.
  {
    const auto columns = convertRawProp(
        context,
        rawProps,
        "gridTemplateColumns",
        ParsedGridTrackList{sourceValue.gridTemplateColumns(), sourceValue.gridTemplateColumnsAutoRepeat()},
        ParsedGridTrackList{});
    yogaStyle.setGridTemplateColumns(columns.tracks);
    yogaStyle.setGridTemplateColumnsAutoRepeat(columns.autoRepeat);

    const auto rows = convertRawProp(
        context,
        rawProps,
        "gridTemplateRows",
        ParsedGridTrackList{sourceValue.gridTemplateRows(), sourceValue.gridTemplateRowsAutoRepeat()},
        ParsedGridTrackList{});
    yogaStyle.setGridTemplateRows(rows.tracks);
    yogaStyle.setGridTemplateRowsAutoRepeat(rows.autoRepeat);

    const auto autoColumns = convertRawProp(
        context,
        rawProps,
        "gridAutoColumns",
        ParsedGridTrackList{sourceValue.gridAutoColumns(), {}},
        ParsedGridTrackList{});
    yogaStyle.setGridAutoColumns(autoColumns.tracks);

    const auto autoRows = convertRawProp(
        context, rawProps, "gridAutoRows", ParsedGridTrackList{sourceValue.gridAutoRows(), {}}, ParsedGridTrackList{});
    yogaStyle.setGridAutoRows(autoRows.tracks);
  }

  // Grid item placement.
  yogaStyle.setGridColumnStart(
      convertRawProp(context, rawProps, "gridColumnStart", sourceValue.gridColumnStart(), yogaStyle.gridColumnStart()));
  yogaStyle.setGridColumnEnd(
      convertRawProp(context, rawProps, "gridColumnEnd", sourceValue.gridColumnEnd(), yogaStyle.gridColumnEnd()));
  yogaStyle.setGridRowStart(
      convertRawProp(context, rawProps, "gridRowStart", sourceValue.gridRowStart(), yogaStyle.gridRowStart()));
  yogaStyle.setGridRowEnd(
      convertRawProp(context, rawProps, "gridRowEnd", sourceValue.gridRowEnd(), yogaStyle.gridRowEnd()));
  yogaStyle.setOrder(convertRawProp(context, rawProps, "order", sourceValue.order(), yogaStyle.order()));

  yogaStyle.setGridAutoFlow(
      convertRawProp(context, rawProps, "gridAutoFlow", sourceValue.gridAutoFlow(), yogaStyle.gridAutoFlow()));
  yogaStyle.setFlowTolerance(
      convertRawProp(context, rawProps, "flowTolerance", sourceValue.flowTolerance(), yogaStyle.flowTolerance()));
  yogaStyle.setGridTemplateAreas(convertRawProp(
      context, rawProps, "gridTemplateAreas", sourceValue.gridTemplateAreas(), yogaStyle.gridTemplateAreas()));
  yogaStyle.setGridArea(convertRawProp(context, rawProps, "gridArea", sourceValue.gridArea(), yogaStyle.gridArea()));

  // Grid box alignment.
  yogaStyle.setJustifyItems(
      convertRawProp(context, rawProps, "justifyItems", sourceValue.justifyItems(), yogaStyle.justifyItems()));
  yogaStyle.setJustifySelf(
      convertRawProp(context, rawProps, "justifySelf", sourceValue.justifySelf(), yogaStyle.justifySelf()));

  // CSS's initial value for both content-distribution properties is `normal`,
  // which on a GRID container behaves as `stretch`: auto-sized tracks absorb
  // the leftover space (css-grid-2 §12.8). Yoga has no `normal` and defaults
  // to the flex value, flex-start, so without this an auto track shrink-wraps
  // instead of filling. Only applied when the author said nothing, so an
  // explicit `justifyContent: 'flex-start'` still means flex-start.
  if (yogaStyle.display() == yoga::Display::Grid || yogaStyle.display() == yoga::Display::GridLanes) {
    const bool explicitJustify = hasExplicitJustifyContent != nullptr
        ? *hasExplicitJustifyContent
        : (rawProps.at("justifyContent", nullptr, nullptr) != nullptr);
    const bool explicitAlign = hasExplicitAlignContent != nullptr
        ? *hasExplicitAlignContent
        : (rawProps.at("alignContent", nullptr, nullptr) != nullptr);
    if (!explicitJustify) {
      yogaStyle.setJustifyContent(yoga::Justify::Stretch);
    }
    if (!explicitAlign) {
      yogaStyle.setAlignContent(yoga::Align::Stretch);
    }
  } else {
    if (hasExplicitJustifyContent != nullptr && !*hasExplicitJustifyContent) {
      yogaStyle.setJustifyContent(yoga::Style{}.justifyContent());
    }
    if (hasExplicitAlignContent != nullptr && !*hasExplicitAlignContent) {
      yogaStyle.setAlignContent(yoga::Style{}.alignContent());
    }
  }
  yogaStyle.setFloatSide(convertRawProp(context, rawProps, "float", sourceValue.floatSide(), yogaStyle.floatSide()));
  yogaStyle.setClear(convertRawProp(context, rawProps, "clear", sourceValue.clear(), yogaStyle.clear()));

  yogaStyle.setFlex(convertRawProp(context, rawProps, "flex", sourceValue.flex(), yogaStyle.flex()));

  yogaStyle.setFlexGrow(convertRawProp(context, rawProps, "flexGrow", sourceValue.flexGrow(), yogaStyle.flexGrow()));

  yogaStyle.setFlexShrink(
      convertRawProp(context, rawProps, "flexShrink", sourceValue.flexShrink(), yogaStyle.flexShrink()));

  yogaStyle.setFlexBasis(
      convertRawProp(context, rawProps, "flexBasis", sourceValue.flexBasis(), yogaStyle.flexBasis()));

  yogaStyle.setMargin(
      yoga::Edge::Left,
      convertRawProp(
          context, rawProps, "marginLeft", sourceValue.margin(yoga::Edge::Left), yogaStyle.margin(yoga::Edge::Left)));

  yogaStyle.setMargin(
      yoga::Edge::Top,
      convertRawProp(
          context, rawProps, "marginTop", sourceValue.margin(yoga::Edge::Top), yogaStyle.margin(yoga::Edge::Top)));

  yogaStyle.setMargin(
      yoga::Edge::Right,
      convertRawProp(
          context,
          rawProps,
          "marginRight",
          sourceValue.margin(yoga::Edge::Right),
          yogaStyle.margin(yoga::Edge::Right)));

  yogaStyle.setMargin(
      yoga::Edge::Bottom,
      convertRawProp(
          context,
          rawProps,
          "marginBottom",
          sourceValue.margin(yoga::Edge::Bottom),
          yogaStyle.margin(yoga::Edge::Bottom)));

  yogaStyle.setMargin(
      yoga::Edge::Start,
      convertRawProp(
          context,
          rawProps,
          "marginStart",
          sourceValue.margin(yoga::Edge::Start),
          yogaStyle.margin(yoga::Edge::Start)));

  yogaStyle.setMargin(
      yoga::Edge::End,
      convertRawProp(
          context, rawProps, "marginEnd", sourceValue.margin(yoga::Edge::End), yogaStyle.margin(yoga::Edge::End)));

  yogaStyle.setMargin(
      yoga::Edge::Horizontal,
      convertRawProp(
          context,
          rawProps,
          "marginHorizontal",
          sourceValue.margin(yoga::Edge::Horizontal),
          yogaStyle.margin(yoga::Edge::Horizontal)));

  yogaStyle.setMargin(
      yoga::Edge::Vertical,
      convertRawProp(
          context,
          rawProps,
          "marginVertical",
          sourceValue.margin(yoga::Edge::Vertical),
          yogaStyle.margin(yoga::Edge::Vertical)));

  yogaStyle.setMargin(
      yoga::Edge::All,
      convertRawProp(
          context, rawProps, "margin", sourceValue.margin(yoga::Edge::All), yogaStyle.margin(yoga::Edge::All)));

  yogaStyle.setPosition(
      yoga::Edge::Left,
      convertRawProp(
          context, rawProps, "left", sourceValue.position(yoga::Edge::Left), yogaStyle.position(yoga::Edge::Left)));

  yogaStyle.setPosition(
      yoga::Edge::Top,
      convertRawProp(
          context, rawProps, "top", sourceValue.position(yoga::Edge::Top), yogaStyle.position(yoga::Edge::Top)));

  yogaStyle.setPosition(
      yoga::Edge::Right,
      convertRawProp(
          context, rawProps, "right", sourceValue.position(yoga::Edge::Right), yogaStyle.position(yoga::Edge::Right)));

  yogaStyle.setPosition(
      yoga::Edge::Bottom,
      convertRawProp(
          context,
          rawProps,
          "bottom",
          sourceValue.position(yoga::Edge::Bottom),
          yogaStyle.position(yoga::Edge::Bottom)));

  yogaStyle.setPosition(
      yoga::Edge::Start,
      convertRawProp(
          context, rawProps, "start", sourceValue.position(yoga::Edge::Start), yogaStyle.position(yoga::Edge::Start)));

  yogaStyle.setPosition(
      yoga::Edge::End,
      convertRawProp(
          context, rawProps, "end", sourceValue.position(yoga::Edge::End), yogaStyle.position(yoga::Edge::End)));

  yogaStyle.setPosition(
      yoga::Edge::Horizontal,
      convertRawProp(
          context,
          rawProps,
          "insetInline",
          sourceValue.position(yoga::Edge::Horizontal),
          yogaStyle.position(yoga::Edge::Horizontal)));

  yogaStyle.setPosition(
      yoga::Edge::Vertical,
      convertRawProp(
          context,
          rawProps,
          "insetBlock",
          sourceValue.position(yoga::Edge::Vertical),
          yogaStyle.position(yoga::Edge::Vertical)));

  yogaStyle.setPosition(
      yoga::Edge::All,
      convertRawProp(
          context, rawProps, "inset", sourceValue.position(yoga::Edge::All), yogaStyle.position(yoga::Edge::All)));

  yogaStyle.setPadding(
      yoga::Edge::Left,
      convertRawProp(
          context,
          rawProps,
          "paddingLeft",
          sourceValue.padding(yoga::Edge::Left),
          yogaStyle.padding(yoga::Edge::Left)));

  yogaStyle.setPadding(
      yoga::Edge::Top,
      convertRawProp(
          context, rawProps, "paddingTop", sourceValue.padding(yoga::Edge::Top), yogaStyle.padding(yoga::Edge::Top)));

  yogaStyle.setPadding(
      yoga::Edge::Right,
      convertRawProp(
          context,
          rawProps,
          "paddingRight",
          sourceValue.padding(yoga::Edge::Right),
          yogaStyle.padding(yoga::Edge::Right)));

  yogaStyle.setPadding(
      yoga::Edge::Bottom,
      convertRawProp(
          context,
          rawProps,
          "paddingBottom",
          sourceValue.padding(yoga::Edge::Bottom),
          yogaStyle.padding(yoga::Edge::Bottom)));

  yogaStyle.setPadding(
      yoga::Edge::Start,
      convertRawProp(
          context,
          rawProps,
          "paddingStart",
          sourceValue.padding(yoga::Edge::Start),
          yogaStyle.padding(yoga::Edge::Start)));

  yogaStyle.setPadding(
      yoga::Edge::End,
      convertRawProp(
          context, rawProps, "paddingEnd", sourceValue.padding(yoga::Edge::End), yogaStyle.padding(yoga::Edge::End)));

  yogaStyle.setPadding(
      yoga::Edge::Horizontal,
      convertRawProp(
          context,
          rawProps,
          "paddingHorizontal",
          sourceValue.padding(yoga::Edge::Horizontal),
          yogaStyle.padding(yoga::Edge::Horizontal)));

  yogaStyle.setPadding(
      yoga::Edge::Vertical,
      convertRawProp(
          context,
          rawProps,
          "paddingVertical",
          sourceValue.padding(yoga::Edge::Vertical),
          yogaStyle.padding(yoga::Edge::Vertical)));

  yogaStyle.setPadding(
      yoga::Edge::All,
      convertRawProp(
          context, rawProps, "padding", sourceValue.padding(yoga::Edge::All), yogaStyle.padding(yoga::Edge::All)));

  yogaStyle.setGap(
      yoga::Gutter::Row,
      convertRawProp(
          context, rawProps, "rowGap", sourceValue.gap(yoga::Gutter::Row), yogaStyle.gap(yoga::Gutter::Row)));

  yogaStyle.setGap(
      yoga::Gutter::Column,
      convertRawProp(
          context, rawProps, "columnGap", sourceValue.gap(yoga::Gutter::Column), yogaStyle.gap(yoga::Gutter::Column)));

  yogaStyle.setGap(
      yoga::Gutter::All,
      convertRawProp(context, rawProps, "gap", sourceValue.gap(yoga::Gutter::All), yogaStyle.gap(yoga::Gutter::All)));

  yogaStyle.setBorder(
      yoga::Edge::Left,
      convertRawProp(
          context,
          rawProps,
          "borderLeftWidth",
          sourceValue.border(yoga::Edge::Left),
          yogaStyle.border(yoga::Edge::Left)));

  yogaStyle.setBorder(
      yoga::Edge::Top,
      convertRawProp(
          context, rawProps, "borderTopWidth", sourceValue.border(yoga::Edge::Top), yogaStyle.border(yoga::Edge::Top)));

  yogaStyle.setBorder(
      yoga::Edge::Right,
      convertRawProp(
          context,
          rawProps,
          "borderRightWidth",
          sourceValue.border(yoga::Edge::Right),
          yogaStyle.border(yoga::Edge::Right)));

  yogaStyle.setBorder(
      yoga::Edge::Bottom,
      convertRawProp(
          context,
          rawProps,
          "borderBottomWidth",
          sourceValue.border(yoga::Edge::Bottom),
          yogaStyle.border(yoga::Edge::Bottom)));

  yogaStyle.setBorder(
      yoga::Edge::Start,
      convertRawProp(
          context,
          rawProps,
          "borderStartWidth",
          sourceValue.border(yoga::Edge::Start),
          yogaStyle.border(yoga::Edge::Start)));

  yogaStyle.setBorder(
      yoga::Edge::End,
      convertRawProp(
          context, rawProps, "borderEndWidth", sourceValue.border(yoga::Edge::End), yogaStyle.border(yoga::Edge::End)));

  yogaStyle.setBorder(
      yoga::Edge::Horizontal,
      convertRawProp(
          context,
          rawProps,
          "borderHorizontalWidth",
          sourceValue.border(yoga::Edge::Horizontal),
          yogaStyle.border(yoga::Edge::Horizontal)));

  yogaStyle.setBorder(
      yoga::Edge::Vertical,
      convertRawProp(
          context,
          rawProps,
          "borderVerticalWidth",
          sourceValue.border(yoga::Edge::Vertical),
          yogaStyle.border(yoga::Edge::Vertical)));

  yogaStyle.setBorder(
      yoga::Edge::All,
      convertRawProp(
          context, rawProps, "borderWidth", sourceValue.border(yoga::Edge::All), yogaStyle.border(yoga::Edge::All)));

  yogaStyle.setDimension(
      yoga::Dimension::Width,
      convertRawProp(context, rawProps, "width", sourceValue.dimension(yoga::Dimension::Width), {}));

  yogaStyle.setDimension(
      yoga::Dimension::Height,
      convertRawProp(context, rawProps, "height", sourceValue.dimension(yoga::Dimension::Height), {}));

  yogaStyle.setMinDimension(
      yoga::Dimension::Width,
      convertRawProp(context, rawProps, "minWidth", sourceValue.minDimension(yoga::Dimension::Width), {}));

  yogaStyle.setMinDimension(
      yoga::Dimension::Height,
      convertRawProp(context, rawProps, "minHeight", sourceValue.minDimension(yoga::Dimension::Height), {}));

  yogaStyle.setMaxDimension(
      yoga::Dimension::Width,
      convertRawProp(context, rawProps, "maxWidth", sourceValue.maxDimension(yoga::Dimension::Width), {}));

  yogaStyle.setMaxDimension(
      yoga::Dimension::Height,
      convertRawProp(context, rawProps, "maxHeight", sourceValue.maxDimension(yoga::Dimension::Height), {}));

  {
    const auto *rawValue = rawProps.at("aspectRatio");
    if (rawValue != nullptr) {
      yogaStyle.setAspectRatio(rawValue->hasValue() ? convertAspectRatio(context, *rawValue) : yogaStyle.aspectRatio());
    } else {
      yogaStyle.setAspectRatio(sourceValue.aspectRatio());
    }
  }

  yogaStyle.setBoxSizing(
      convertRawProp(context, rawProps, "boxSizing", sourceValue.boxSizing(), yogaStyle.boxSizing()));

  return yogaStyle;
}

struct CascadedRectangleCornersNames {
  const char *topLeft;
  const char *topRight;
  const char *bottomLeft;
  const char *bottomRight;
  const char *topStart;
  const char *topEnd;
  const char *bottomStart;
  const char *bottomEnd;
  const char *endEnd;
  const char *endStart;
  const char *startEnd;
  const char *startStart;
  const char *all;
};

struct CascadedRectangleEdgesNames {
  const char *left;
  const char *right;
  const char *top;
  const char *bottom;
  const char *start;
  const char *end;
  const char *horizontal;
  const char *vertical;
  const char *block;
  const char *blockEnd;
  const char *blockStart;
  const char *inline_;
  const char *inlineEnd;
  const char *inlineStart;
  const char *all;
};

// This can be deleted when non-iterator ViewProp parsing is deleted
template <typename T>
static inline CascadedRectangleCorners<T> convertRawProp(
    const PropsParserContext &context,
    const RawProps &rawProps,
    const CascadedRectangleCornersNames &names,
    const CascadedRectangleCorners<T> &sourceValue,
    const CascadedRectangleCorners<T> &defaultValue)
{
  CascadedRectangleCorners<T> result;

  result.topLeft = convertRawProp(context, rawProps, names.topLeft, sourceValue.topLeft, defaultValue.topLeft);
  result.topRight = convertRawProp(context, rawProps, names.topRight, sourceValue.topRight, defaultValue.topRight);
  result.bottomLeft =
      convertRawProp(context, rawProps, names.bottomLeft, sourceValue.bottomLeft, defaultValue.bottomLeft);
  result.bottomRight =
      convertRawProp(context, rawProps, names.bottomRight, sourceValue.bottomRight, defaultValue.bottomRight);

  result.topStart = convertRawProp(context, rawProps, names.topStart, sourceValue.topStart, defaultValue.topStart);
  result.topEnd = convertRawProp(context, rawProps, names.topEnd, sourceValue.topEnd, defaultValue.topEnd);
  result.bottomStart =
      convertRawProp(context, rawProps, names.bottomStart, sourceValue.bottomStart, defaultValue.bottomStart);
  result.bottomEnd = convertRawProp(context, rawProps, names.bottomEnd, sourceValue.bottomEnd, defaultValue.bottomEnd);
  result.endEnd = convertRawProp(context, rawProps, names.endEnd, sourceValue.endEnd, defaultValue.endEnd);
  result.endStart = convertRawProp(context, rawProps, names.endStart, sourceValue.endStart, defaultValue.endStart);
  result.startEnd = convertRawProp(context, rawProps, names.startEnd, sourceValue.startEnd, defaultValue.startEnd);
  result.startStart =
      convertRawProp(context, rawProps, names.startStart, sourceValue.startStart, defaultValue.startStart);

  result.all = convertRawProp(context, rawProps, names.all, sourceValue.all, defaultValue.all);

  return result;
}

template <typename T>
static inline CascadedRectangleEdges<T> convertRawProp(
    const PropsParserContext &context,
    const RawProps &rawProps,
    const CascadedRectangleEdgesNames &names,
    const CascadedRectangleEdges<T> &sourceValue,
    const CascadedRectangleEdges<T> &defaultValue)
{
  CascadedRectangleEdges<T> result;

  result.left = convertRawProp(context, rawProps, names.left, sourceValue.left, defaultValue.left);
  result.right = convertRawProp(context, rawProps, names.right, sourceValue.right, defaultValue.right);
  result.top = convertRawProp(context, rawProps, names.top, sourceValue.top, defaultValue.top);
  result.bottom = convertRawProp(context, rawProps, names.bottom, sourceValue.bottom, defaultValue.bottom);

  result.start = convertRawProp(context, rawProps, names.start, sourceValue.start, defaultValue.start);
  result.end = convertRawProp(context, rawProps, names.end, sourceValue.end, defaultValue.end);
  result.horizontal =
      convertRawProp(context, rawProps, names.horizontal, sourceValue.horizontal, defaultValue.horizontal);
  result.vertical = convertRawProp(context, rawProps, names.vertical, sourceValue.vertical, defaultValue.vertical);
  result.block = convertRawProp(context, rawProps, names.block, sourceValue.block, defaultValue.block);
  result.blockEnd = convertRawProp(context, rawProps, names.blockEnd, sourceValue.blockEnd, defaultValue.blockEnd);
  result.blockStart =
      convertRawProp(context, rawProps, names.blockStart, sourceValue.blockStart, defaultValue.blockStart);
  result.inline_ = convertRawProp(context, rawProps, names.inline_, sourceValue.inline_, defaultValue.inline_);
  result.inlineEnd = convertRawProp(context, rawProps, names.inlineEnd, sourceValue.inlineEnd, defaultValue.inlineEnd);
  result.inlineStart =
      convertRawProp(context, rawProps, names.inlineStart, sourceValue.inlineStart, defaultValue.inlineStart);

  result.all = convertRawProp(context, rawProps, names.all, sourceValue.all, defaultValue.all);

  return result;
}

// This can be deleted when non-iterator ViewProp parsing is deleted
static inline ViewEvents convertRawProp(
    const PropsParserContext &context,
    const RawProps &rawProps,
    const ViewEvents &sourceValue,
    const ViewEvents &defaultValue)
{
  ViewEvents result{};
  using Offset = ViewEvents::Offset;

  result[Offset::PointerEnter] = convertRawProp(
      context, rawProps, "onPointerEnter", sourceValue[Offset::PointerEnter], defaultValue[Offset::PointerEnter]);
  result[Offset::PointerMove] = convertRawProp(
      context, rawProps, "onPointerMove", sourceValue[Offset::PointerMove], defaultValue[Offset::PointerMove]);
  result[Offset::PointerLeave] = convertRawProp(
      context, rawProps, "onPointerLeave", sourceValue[Offset::PointerLeave], defaultValue[Offset::PointerLeave]);

  // Experimental W3C Pointer callbacks
  result[Offset::PointerEnterCapture] = convertRawProp(
      context,
      rawProps,
      "onPointerEnterCapture",
      sourceValue[Offset::PointerEnterCapture],
      defaultValue[Offset::PointerEnterCapture]);
  result[Offset::PointerMoveCapture] = convertRawProp(
      context,
      rawProps,
      "onPointerMoveCapture",
      sourceValue[Offset::PointerMoveCapture],
      defaultValue[Offset::PointerMoveCapture]);
  result[Offset::PointerLeaveCapture] = convertRawProp(
      context,
      rawProps,
      "onPointerLeaveCapture",
      sourceValue[Offset::PointerLeaveCapture],
      defaultValue[Offset::PointerLeaveCapture]);
  result[Offset::PointerOver] = convertRawProp(
      context, rawProps, "onPointerOver", sourceValue[Offset::PointerOver], defaultValue[Offset::PointerOver]);
  result[Offset::PointerOverCapture] = convertRawProp(
      context,
      rawProps,
      "onPointerOverCapture",
      sourceValue[Offset::PointerOverCapture],
      defaultValue[Offset::PointerOverCapture]);
  result[Offset::PointerOut] = convertRawProp(
      context, rawProps, "onPointerOut", sourceValue[Offset::PointerOut], defaultValue[Offset::PointerOut]);
  result[Offset::PointerOutCapture] = convertRawProp(
      context,
      rawProps,
      "onPointerOutCapture",
      sourceValue[Offset::PointerOutCapture],
      defaultValue[Offset::PointerOutCapture]);
  result[Offset::Click] =
      convertRawProp(context, rawProps, "onClick", sourceValue[Offset::Click], defaultValue[Offset::Click]);
  result[Offset::ClickCapture] = convertRawProp(
      context, rawProps, "onClickCapture", sourceValue[Offset::ClickCapture], defaultValue[Offset::ClickCapture]);
  result[Offset::PointerDown] = convertRawProp(
      context, rawProps, "onPointerDown", sourceValue[Offset::PointerDown], defaultValue[Offset::PointerDown]);
  result[Offset::PointerDownCapture] = convertRawProp(
      context,
      rawProps,
      "onPointerDownCapture",
      sourceValue[Offset::PointerDownCapture],
      defaultValue[Offset::PointerDownCapture]);
  result[Offset::PointerUp] =
      convertRawProp(context, rawProps, "onPointerUp", sourceValue[Offset::PointerUp], defaultValue[Offset::PointerUp]);
  result[Offset::PointerUpCapture] = convertRawProp(
      context,
      rawProps,
      "onPointerUpCapture",
      sourceValue[Offset::PointerUpCapture],
      defaultValue[Offset::PointerUpCapture]);
  result[Offset::GotPointerCapture] = convertRawProp(
      context,
      rawProps,
      "onGotPointerCapture",
      sourceValue[Offset::GotPointerCapture],
      defaultValue[Offset::GotPointerCapture]);
  result[Offset::LostPointerCapture] = convertRawProp(
      context,
      rawProps,
      "onLostPointerCapture",
      sourceValue[Offset::LostPointerCapture],
      defaultValue[Offset::LostPointerCapture]);

  // PanResponder callbacks
  result[Offset::MoveShouldSetResponder] = convertRawProp(
      context,
      rawProps,
      "onMoveShouldSetResponder",
      sourceValue[Offset::MoveShouldSetResponder],
      defaultValue[Offset::MoveShouldSetResponder]);
  result[Offset::MoveShouldSetResponderCapture] = convertRawProp(
      context,
      rawProps,
      "onMoveShouldSetResponderCapture",
      sourceValue[Offset::MoveShouldSetResponderCapture],
      defaultValue[Offset::MoveShouldSetResponderCapture]);
  result[Offset::StartShouldSetResponder] = convertRawProp(
      context,
      rawProps,
      "onStartShouldSetResponder",
      sourceValue[Offset::StartShouldSetResponder],
      defaultValue[Offset::StartShouldSetResponder]);
  result[Offset::StartShouldSetResponderCapture] = convertRawProp(
      context,
      rawProps,
      "onStartShouldSetResponderCapture",
      sourceValue[Offset::StartShouldSetResponderCapture],
      defaultValue[Offset::StartShouldSetResponderCapture]);
  result[Offset::ResponderGrant] = convertRawProp(
      context, rawProps, "onResponderGrant", sourceValue[Offset::ResponderGrant], defaultValue[Offset::ResponderGrant]);
  result[Offset::ResponderReject] = convertRawProp(
      context,
      rawProps,
      "onResponderReject",
      sourceValue[Offset::ResponderReject],
      defaultValue[Offset::ResponderReject]);
  result[Offset::ResponderStart] = convertRawProp(
      context, rawProps, "onResponderStart", sourceValue[Offset::ResponderStart], defaultValue[Offset::ResponderStart]);
  result[Offset::ResponderEnd] = convertRawProp(
      context, rawProps, "onResponderEnd", sourceValue[Offset::ResponderEnd], defaultValue[Offset::ResponderEnd]);
  result[Offset::ResponderRelease] = convertRawProp(
      context,
      rawProps,
      "onResponderRelease",
      sourceValue[Offset::ResponderRelease],
      defaultValue[Offset::ResponderRelease]);
  result[Offset::ResponderMove] = convertRawProp(
      context, rawProps, "onResponderMove", sourceValue[Offset::ResponderMove], defaultValue[Offset::ResponderMove]);
  result[Offset::ResponderTerminate] = convertRawProp(
      context,
      rawProps,
      "onResponderTerminate",
      sourceValue[Offset::ResponderTerminate],
      defaultValue[Offset::ResponderTerminate]);
  result[Offset::ResponderTerminationRequest] = convertRawProp(
      context,
      rawProps,
      "onResponderTerminationRequest",
      sourceValue[Offset::ResponderTerminationRequest],
      defaultValue[Offset::ResponderTerminationRequest]);
  result[Offset::ShouldBlockNativeResponder] = convertRawProp(
      context,
      rawProps,
      "onShouldBlockNativeResponder",
      sourceValue[Offset::ShouldBlockNativeResponder],
      defaultValue[Offset::ShouldBlockNativeResponder]);

  // Touch events
  result[Offset::TouchStart] = convertRawProp(
      context, rawProps, "onTouchStart", sourceValue[Offset::TouchStart], defaultValue[Offset::TouchStart]);
  result[Offset::TouchMove] =
      convertRawProp(context, rawProps, "onTouchMove", sourceValue[Offset::TouchMove], defaultValue[Offset::TouchMove]);
  result[Offset::TouchEnd] =
      convertRawProp(context, rawProps, "onTouchEnd", sourceValue[Offset::TouchEnd], defaultValue[Offset::TouchEnd]);
  result[Offset::TouchCancel] = convertRawProp(
      context, rawProps, "onTouchCancel", sourceValue[Offset::TouchCancel], defaultValue[Offset::TouchCancel]);

  return result;
}

} // namespace facebook::react

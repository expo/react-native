/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "YogaStylableProps.h"

#include <react/renderer/components/view/conversions.h>
#include <react/renderer/components/view/propsConversions.h>
#include <react/renderer/core/propsConversions.h>
#include <react/renderer/debug/debugStringConvertibleUtils.h>
#include <yoga/Yoga.h>
#include <yoga/style/StyleLength.h>

#include "conversions.h"

namespace facebook::react {

namespace {

/*
 * Points the `env()` collector at `dependencies` for the duration of a
 * conversion, and puts back whatever was there before — props can be built
 * while another build is on the stack (a nested conversion, a measurement), and
 * a collector left dangling would attribute one element's `env()` to another.
 */
class ScopedEnvironmentCollector {
 public:
  explicit ScopedEnvironmentCollector(
      std::vector<EnvironmentDependency>& dependencies)
      : previous_(std::exchange(currentEnvironmentCollector, &dependencies)) {}
  ScopedEnvironmentCollector(const ScopedEnvironmentCollector&) = delete;
  ScopedEnvironmentCollector& operator=(const ScopedEnvironmentCollector&) =
      delete;
  ~ScopedEnvironmentCollector() {
    currentEnvironmentCollector = previous_;
  }

 private:
  std::vector<EnvironmentDependency>* previous_;
};

/*
 * Parses the Yoga style while collecting the `env()`s written in it.
 */
yoga::Style convertYogaStyleCollectingEnvironment(
    const PropsParserContext& context,
    const RawProps& rawProps,
    const yoga::Style& sourceValue,
    std::vector<EnvironmentDependency>& dependencies,
    bool& hasExplicitJustifyContent,
    bool& hasExplicitAlignContent) {
  ScopedEnvironmentCollector scopedCollector{dependencies};
  auto style = convertRawProp(
      context,
      rawProps,
      sourceValue,
      &hasExplicitJustifyContent,
      &hasExplicitAlignContent);
  if (const auto* overflow = rawProps.at("overflow", nullptr, nullptr)) {
    style.setOverflowClip(
        overflow->hasValue() && overflow->hasType<std::string>() &&
        (std::string)*overflow == "clip");
  }
  return style;
}

AtomicInlineVerticalAlign parseAtomicInlineVerticalAlign(
    const RawValue& rawVerticalAlign) {
  const auto value =
      rawVerticalAlign.hasValue() && rawVerticalAlign.hasType<std::string>()
      ? (std::string)rawVerticalAlign
      : std::string{};
  if (value == "top") {
    return AtomicInlineVerticalAlign::Top;
  }
  if (value == "bottom") {
    return AtomicInlineVerticalAlign::Bottom;
  }
  if (value == "middle") {
    return AtomicInlineVerticalAlign::Middle;
  }
  // `baseline`, `auto` (React Native's spelling of the default) and anything
  // unrecognised: the initial value. Falling back rather than rejecting keeps
  // an unsupported keyword rendering like a browser's default instead of not
  // rendering.
  return AtomicInlineVerticalAlign::Baseline;
}

} // namespace

YogaStylableProps::YogaStylableProps(
    const PropsParserContext& context,
    const YogaStylableProps& sourceProps,
    const RawProps& rawProps,
    const std::function<bool(const std::string&)>& filterObjectKeys)
    : Props(context, sourceProps, rawProps, filterObjectKeys),
      // INHERITED, not rebuilt. An incremental props update carries only the
      // properties that changed, and `yogaStyle` inherits the rest from
      // `sourceProps` — so a dependency list built from this update alone would
      // drop every `env()` whose property was not re-stated, and the style
      // would silently fall back to the unresolved value. Measured: a `<View>`
      // whose only change was its background colour lost a 59pt height. The
      // conversion forgets a dependency as it re-states its property, so an
      // inherited entry that is now stale is removed rather than kept.
      environmentDependencies{sourceProps.environmentDependencies},
      hasExplicitJustifyContent(sourceProps.hasExplicitJustifyContent),
      hasExplicitAlignContent(sourceProps.hasExplicitAlignContent) {
  yogaStyle = convertYogaStyleCollectingEnvironment(
      context,
      rawProps,
      sourceProps.yogaStyle,
      environmentDependencies,
      hasExplicitJustifyContent,
      hasExplicitAlignContent);
  convertRawPropAliases(context, sourceProps, rawProps);

  displayBlock = sourceProps.displayBlock;
  displayFlowRoot = sourceProps.displayFlowRoot;
  displayInline = sourceProps.displayInline;
  displayInlineAtomic = sourceProps.displayInlineAtomic;
  if (const auto* rawDisplay = rawProps.at("display", nullptr, nullptr)) {
    const auto displayValue =
        rawDisplay->hasValue() && rawDisplay->hasType<std::string>()
        ? (std::string)*rawDisplay
        : std::string{};
    // `display` sets an OUTER and an INNER display (css-display-3 §2).
    // `inline-block` is `inline flow-root`: inline on the outside, but BLOCK
    // on the inside, so its children stack as block boxes exactly like a
    // `<div>`'s. `inline-flex` is `inline flex` and keeps a flex inner
    // display. Recording the inner display is what makes that difference real
    // rather than incidental — until now both were left as Yoga's flex box,
    // and an inline-block only stacked its children because React Native's
    // flex direction happens to default to column.
    displayBlock = displayValue == "block" || displayValue == "inline-block" ||
        displayValue == "flow-root";
    displayFlowRoot = displayValue == "flow-root";
    // Outer display. Every `inline-*` value is inline-level, and plain
    // `inline` is the only one of them that does not establish a formatting
    // context of its own — so it is the only non-atomic member
    // (css-display-3 §2).
    displayInline = displayValue == "inline" || displayValue == "inline-flex" ||
        displayValue == "inline-block" || displayValue == "inline-grid" ||
        displayValue == "inline-grid-lanes";
    displayInlineAtomic = displayInline && displayValue != "inline";
  }

  // `vertical-align`. Inherited from the source props so it survives a clone
  // that does not re-state it, exactly like the display fields above.
  verticalAlign = sourceProps.verticalAlign;
  if (const auto* rawVerticalAlign =
          rawProps.at("verticalAlign", nullptr, nullptr)) {
    verticalAlign = parseAtomicInlineVerticalAlign(*rawVerticalAlign);
  }
};

template <typename T>
static inline const T getFieldValue(
    const PropsParserContext& context,
    const RawValue& value,
    const T& defaultValue) {
  if (value.hasValue()) {
    try {
      T res{};
      fromRawValue(context, value, res);
      return res;
    } catch (const std::exception& e) {
      LOG(ERROR) << "Error while converting Yoga prop: " << e.what();
      return defaultValue;
    }
  }

  forgetEnvironmentDependencyForCurrentProp();
  return defaultValue;
}

#define REBUILD_FIELD_SWITCH_CASE2(field, setter, fieldName)             \
  case CONSTEXPR_RAW_PROPS_KEY_HASH(fieldName): {                        \
    yogaStyle.setter(getFieldValue(context, value, ygDefaults.field())); \
    return;                                                              \
  }

#define REBUILD_FIELD_SWITCH_CASE_YSP(field, setter) \
  REBUILD_FIELD_SWITCH_CASE2(field, setter, #field)

#define REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(field, setter, index, fieldName) \
  case CONSTEXPR_RAW_PROPS_KEY_HASH(fieldName): {                             \
    yogaStyle.setter(                                                         \
        index, getFieldValue(context, value, ygDefaults.field(index)));       \
    return;                                                                   \
  }

#define REBUILD_FIELD_YG_DIMENSION(field, setter, widthStr, heightStr) \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                                \
      field, setter, yoga::Dimension::Width, widthStr);                \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                                \
      field, setter, yoga::Dimension::Height, heightStr);

#define REBUILD_FIELD_YG_GUTTER(                          \
    field, setter, rowGapStr, columnGapStr, gapStr)       \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                   \
      field, setter, yoga::Gutter::Row, rowGapStr);       \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                   \
      field, setter, yoga::Gutter::Column, columnGapStr); \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                   \
      field, setter, yoga::Gutter::All, gapStr);

#define REBUILD_FIELD_YG_EDGES(field, setter, prefix, suffix)             \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                                   \
      field, setter, yoga::Edge::Left, prefix "Left" suffix);             \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                                   \
      field, setter, yoga::Edge::Top, prefix "Top" suffix);               \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                                   \
      field, setter, yoga::Edge::Right, prefix "Right" suffix);           \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                                   \
      field, setter, yoga::Edge::Bottom, prefix "Bottom" suffix);         \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                                   \
      field, setter, yoga::Edge::Start, prefix "Start" suffix);           \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                                   \
      field, setter, yoga::Edge::End, prefix "End" suffix);               \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                                   \
      field, setter, yoga::Edge::Horizontal, prefix "Horizontal" suffix); \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                                   \
      field, setter, yoga::Edge::Vertical, prefix "Vertical" suffix);     \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                                   \
      field, setter, yoga::Edge::All, prefix "" suffix);

#define REBUILD_FIELD_YG_EDGES_POSITION()                            \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                              \
      position, setPosition, yoga::Edge::Left, "left");              \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                              \
      position, setPosition, yoga::Edge::Top, "top");                \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                              \
      position, setPosition, yoga::Edge::Right, "right");            \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                              \
      position, setPosition, yoga::Edge::Bottom, "bottom");          \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                              \
      position, setPosition, yoga::Edge::Start, "start");            \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                              \
      position, setPosition, yoga::Edge::End, "end");                \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                              \
      position, setPosition, yoga::Edge::Horizontal, "insetInline"); \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                              \
      position, setPosition, yoga::Edge::Vertical, "insetBlock");    \
  REBUILD_YG_FIELD_SWITCH_CASE_INDEXED(                              \
      position, setPosition, yoga::Edge::All, "inset");

void YogaStylableProps::setProp(
    const PropsParserContext& context,
    RawPropsPropNameHash hash,
    const char* propName,
    const RawValue& value) {
  static constinit const auto ygDefaults = yoga::Style{};
  static const auto defaults = YogaStylableProps{};

  Props::setProp(context, hash, propName, value);

  // This path REPLACES one property, so whatever that property said before is
  // gone — including an `env()`. The length conversions drop the old dependency
  // as they re-state their property, so the collector only has to be in place.
  ScopedEnvironmentCollector scopedCollector{environmentDependencies};
  // The conversions below are handed a `RawValue` and not the name it came
  // under — unlike the full build, which goes through the name-taking
  // `convertRawProp`. Publish it so an `env()` still knows what it is on.
  ScopedConvertedPropName scopedName{propName};

  const auto isGridDisplay = [](yoga::Display display) {
    return display == yoga::Display::Grid ||
        display == yoga::Display::GridLanes;
  };

  switch (hash) {
    REBUILD_FIELD_SWITCH_CASE_YSP(direction, setDirection);
    REBUILD_FIELD_SWITCH_CASE_YSP(flexDirection, setFlexDirection);
    case CONSTEXPR_RAW_PROPS_KEY_HASH("justifyContent"): {
      hasExplicitJustifyContent = value.hasValue();
      if (value.hasValue()) {
        yogaStyle.setJustifyContent(
            getFieldValue(context, value, ygDefaults.justifyContent()));
      } else {
        yogaStyle.setJustifyContent(
            isGridDisplay(yogaStyle.display()) ? yoga::Justify::Stretch
                                               : ygDefaults.justifyContent());
      }
      return;
    }
    case CONSTEXPR_RAW_PROPS_KEY_HASH("alignContent"): {
      hasExplicitAlignContent = value.hasValue();
      if (value.hasValue()) {
        yogaStyle.setAlignContent(
            getFieldValue(context, value, ygDefaults.alignContent()));
      } else {
        yogaStyle.setAlignContent(
            isGridDisplay(yogaStyle.display()) ? yoga::Align::Stretch
                                               : ygDefaults.alignContent());
      }
      return;
    }
      REBUILD_FIELD_SWITCH_CASE_YSP(alignItems, setAlignItems);
      REBUILD_FIELD_SWITCH_CASE_YSP(alignSelf, setAlignSelf);
      REBUILD_FIELD_SWITCH_CASE_YSP(flexWrap, setFlexWrap);
    case CONSTEXPR_RAW_PROPS_KEY_HASH("overflow"): {
      yogaStyle.setOverflow(
          getFieldValue(context, value, ygDefaults.overflow()));
      yogaStyle.setOverflowClip(
          value.hasValue() && value.hasType<std::string>() &&
          (std::string)value == "clip");
      return;
    }
    case CONSTEXPR_RAW_PROPS_KEY_HASH("display"): {
      const auto displayValue = value.hasValue() && value.hasType<std::string>()
          ? (std::string)value
          : std::string{};
      displayBlock = displayValue == "block" ||
          displayValue == "inline-block" || displayValue == "flow-root";
      displayFlowRoot = displayValue == "flow-root";
      displayInline = displayValue == "inline" ||
          displayValue == "inline-flex" || displayValue == "inline-block" ||
          displayValue == "inline-grid" || displayValue == "inline-grid-lanes";
      displayInlineAtomic = displayInline && displayValue != "inline";

      const auto display = getFieldValue(context, value, ygDefaults.display());
      yogaStyle.setDisplay(display);
      if (isGridDisplay(display)) {
        if (!hasExplicitJustifyContent) {
          yogaStyle.setJustifyContent(yoga::Justify::Stretch);
        }
        if (!hasExplicitAlignContent) {
          yogaStyle.setAlignContent(yoga::Align::Stretch);
        }
      } else {
        if (!hasExplicitJustifyContent) {
          yogaStyle.setJustifyContent(ygDefaults.justifyContent());
        }
        if (!hasExplicitAlignContent) {
          yogaStyle.setAlignContent(ygDefaults.alignContent());
        }
      }
      return;
    }
    case CONSTEXPR_RAW_PROPS_KEY_HASH("verticalAlign"): {
      verticalAlign = parseAtomicInlineVerticalAlign(value);
      return;
    }
    case CONSTEXPR_RAW_PROPS_KEY_HASH("gridTemplateColumns"): {
      const auto columns = getFieldValue(context, value, ParsedGridTrackList{});
      yogaStyle.setGridTemplateColumns(columns.tracks);
      yogaStyle.setGridTemplateColumnsAutoRepeat(columns.autoRepeat);
      return;
    }
    case CONSTEXPR_RAW_PROPS_KEY_HASH("gridTemplateRows"): {
      const auto rows = getFieldValue(context, value, ParsedGridTrackList{});
      yogaStyle.setGridTemplateRows(rows.tracks);
      yogaStyle.setGridTemplateRowsAutoRepeat(rows.autoRepeat);
      return;
    }
    case CONSTEXPR_RAW_PROPS_KEY_HASH("gridAutoColumns"): {
      const auto autoColumns =
          getFieldValue(context, value, ParsedGridTrackList{});
      yogaStyle.setGridAutoColumns(autoColumns.tracks);
      return;
    }
    case CONSTEXPR_RAW_PROPS_KEY_HASH("gridAutoRows"): {
      const auto autoRows =
          getFieldValue(context, value, ParsedGridTrackList{});
      yogaStyle.setGridAutoRows(autoRows.tracks);
      return;
    }
      REBUILD_FIELD_SWITCH_CASE_YSP(gridColumnStart, setGridColumnStart);
      REBUILD_FIELD_SWITCH_CASE_YSP(gridColumnEnd, setGridColumnEnd);
      REBUILD_FIELD_SWITCH_CASE_YSP(gridRowStart, setGridRowStart);
      REBUILD_FIELD_SWITCH_CASE_YSP(gridRowEnd, setGridRowEnd);
      REBUILD_FIELD_SWITCH_CASE_YSP(order, setOrder);
      REBUILD_FIELD_SWITCH_CASE_YSP(gridAutoFlow, setGridAutoFlow);
      REBUILD_FIELD_SWITCH_CASE_YSP(flowTolerance, setFlowTolerance);
      REBUILD_FIELD_SWITCH_CASE_YSP(gridTemplateAreas, setGridTemplateAreas);
      REBUILD_FIELD_SWITCH_CASE_YSP(gridArea, setGridArea);
      REBUILD_FIELD_SWITCH_CASE_YSP(justifyItems, setJustifyItems);
      REBUILD_FIELD_SWITCH_CASE_YSP(justifySelf, setJustifySelf);
      REBUILD_FIELD_SWITCH_CASE2(floatSide, setFloatSide, "float");
      REBUILD_FIELD_SWITCH_CASE_YSP(clear, setClear);
      REBUILD_FIELD_SWITCH_CASE_YSP(flex, setFlex);
      REBUILD_FIELD_SWITCH_CASE_YSP(flexGrow, setFlexGrow);
      REBUILD_FIELD_SWITCH_CASE_YSP(flexShrink, setFlexShrink);
      REBUILD_FIELD_SWITCH_CASE_YSP(flexBasis, setFlexBasis);
      REBUILD_FIELD_SWITCH_CASE2(positionType, setPositionType, "position");
      REBUILD_FIELD_YG_GUTTER(gap, setGap, "rowGap", "columnGap", "gap");
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aspectRatio"): {
      yogaStyle.setAspectRatio(
          value.hasValue() ? convertAspectRatio(context, value)
                           : ygDefaults.aspectRatio());
      return;
    }
      REBUILD_FIELD_SWITCH_CASE_YSP(boxSizing, setBoxSizing);
      REBUILD_FIELD_YG_DIMENSION(dimension, setDimension, "width", "height");
      REBUILD_FIELD_YG_DIMENSION(
          minDimension, setMinDimension, "minWidth", "minHeight");
      REBUILD_FIELD_YG_DIMENSION(
          maxDimension, setMaxDimension, "maxWidth", "maxHeight");
      REBUILD_FIELD_YG_EDGES_POSITION();
      REBUILD_FIELD_YG_EDGES(margin, setMargin, "margin", "");
      REBUILD_FIELD_YG_EDGES(padding, setPadding, "padding", "");
      REBUILD_FIELD_YG_EDGES(border, setBorder, "border", "Width");

      // Aliases
      RAW_SET_PROP_SWITCH_CASE(insetBlockEnd, "insetBlockEnd");
      RAW_SET_PROP_SWITCH_CASE(insetBlockStart, "insetBlockStart");
      RAW_SET_PROP_SWITCH_CASE(insetInlineEnd, "insetInlineEnd");
      RAW_SET_PROP_SWITCH_CASE(insetInlineStart, "insetInlineStart");
      RAW_SET_PROP_SWITCH_CASE(marginInline, "marginInline");
      RAW_SET_PROP_SWITCH_CASE(marginInlineStart, "marginInlineStart");
      RAW_SET_PROP_SWITCH_CASE(marginInlineEnd, "marginInlineEnd");
      RAW_SET_PROP_SWITCH_CASE(marginBlock, "marginBlock");
      RAW_SET_PROP_SWITCH_CASE(marginBlockStart, "marginBlockStart");
      RAW_SET_PROP_SWITCH_CASE(marginBlockEnd, "marginBlockEnd");
      RAW_SET_PROP_SWITCH_CASE(paddingInline, "paddingInline");
      RAW_SET_PROP_SWITCH_CASE(paddingInlineStart, "paddingInlineStart");
      RAW_SET_PROP_SWITCH_CASE(paddingInlineEnd, "paddingInlineEnd");
      RAW_SET_PROP_SWITCH_CASE(paddingBlock, "paddingBlock");
      RAW_SET_PROP_SWITCH_CASE(paddingBlockStart, "paddingBlockStart");
      RAW_SET_PROP_SWITCH_CASE(paddingBlockEnd, "paddingBlockEnd");
      RAW_SET_PROP_SWITCH_CASE(borderBlockWidth, "borderBlockWidth");
      RAW_SET_PROP_SWITCH_CASE(borderBlockStartWidth, "borderBlockStartWidth");
      RAW_SET_PROP_SWITCH_CASE(borderBlockEndWidth, "borderBlockEndWidth");
      RAW_SET_PROP_SWITCH_CASE(borderInlineWidth, "borderInlineWidth");
      RAW_SET_PROP_SWITCH_CASE(
          borderInlineStartWidth, "borderInlineStartWidth");
      RAW_SET_PROP_SWITCH_CASE(borderInlineEndWidth, "borderInlineEndWidth");
  }
}

#pragma mark - DebugStringConvertible

#if RN_DEBUG_STRING_CONVERTIBLE
SharedDebugStringConvertibleList YogaStylableProps::getDebugProps() const {
  const auto defaultYogaStyle = yoga::Style{};
  return Props::getDebugProps() +
      SharedDebugStringConvertibleList{
          debugStringConvertibleItem(
              "direction", yogaStyle.direction(), defaultYogaStyle.direction()),
          debugStringConvertibleItem(
              "flexDirection",
              yogaStyle.flexDirection(),
              defaultYogaStyle.flexDirection()),
          debugStringConvertibleItem(
              "justifyContent",
              yogaStyle.justifyContent(),
              defaultYogaStyle.justifyContent()),
          debugStringConvertibleItem(
              "alignContent",
              yogaStyle.alignContent(),
              defaultYogaStyle.alignContent()),
          debugStringConvertibleItem(
              "alignItems",
              yogaStyle.alignItems(),
              defaultYogaStyle.alignItems()),
          debugStringConvertibleItem(
              "alignSelf", yogaStyle.alignSelf(), defaultYogaStyle.alignSelf()),
          debugStringConvertibleItem(
              "positionType",
              yogaStyle.positionType(),
              defaultYogaStyle.positionType()),
          debugStringConvertibleItem(
              "flexWrap", yogaStyle.flexWrap(), defaultYogaStyle.flexWrap()),
          debugStringConvertibleItem(
              "overflow", yogaStyle.overflow(), defaultYogaStyle.overflow()),
          debugStringConvertibleItem(
              "display", yogaStyle.display(), defaultYogaStyle.display()),
          debugStringConvertibleItem(
              "flex", yogaStyle.flex(), defaultYogaStyle.flex()),
          debugStringConvertibleItem(
              "flexGrow", yogaStyle.flexGrow(), defaultYogaStyle.flexGrow()),
          debugStringConvertibleItem(
              "rowGap",
              yogaStyle.gap(yoga::Gutter::Row),
              defaultYogaStyle.gap(yoga::Gutter::Row)),
          debugStringConvertibleItem(
              "columnGap",
              yogaStyle.gap(yoga::Gutter::Column),
              defaultYogaStyle.gap(yoga::Gutter::Column)),
          debugStringConvertibleItem(
              "gap",
              yogaStyle.gap(yoga::Gutter::All),
              defaultYogaStyle.gap(yoga::Gutter::All)),
          debugStringConvertibleItem(
              "flexShrink",
              yogaStyle.flexShrink(),
              defaultYogaStyle.flexShrink()),
          debugStringConvertibleItem(
              "flexBasis", yogaStyle.flexBasis(), defaultYogaStyle.flexBasis()),
          debugStringConvertibleItem(
              "marginLeft",
              yogaStyle.margin(yoga::Edge::Left),
              defaultYogaStyle.margin(yoga::Edge::Left)),
          debugStringConvertibleItem(
              "marginTop",
              yogaStyle.margin(yoga::Edge::Top),
              defaultYogaStyle.margin(yoga::Edge::Top)),
          debugStringConvertibleItem(
              "marginRight",
              yogaStyle.margin(yoga::Edge::Right),
              defaultYogaStyle.margin(yoga::Edge::Right)),
          debugStringConvertibleItem(
              "marginBottom",
              yogaStyle.margin(yoga::Edge::Bottom),
              defaultYogaStyle.margin(yoga::Edge::Bottom)),
          debugStringConvertibleItem(
              "marginStart",
              yogaStyle.margin(yoga::Edge::Start),
              defaultYogaStyle.margin(yoga::Edge::Start)),
          debugStringConvertibleItem(
              "marginEnd",
              yogaStyle.margin(yoga::Edge::End),
              defaultYogaStyle.margin(yoga::Edge::End)),
          debugStringConvertibleItem(
              "marginHorizontal",
              yogaStyle.margin(yoga::Edge::Horizontal),
              defaultYogaStyle.margin(yoga::Edge::Horizontal)),
          debugStringConvertibleItem(
              "marginVertical",
              yogaStyle.margin(yoga::Edge::Vertical),
              defaultYogaStyle.margin(yoga::Edge::Vertical)),
          debugStringConvertibleItem(
              "margin",
              yogaStyle.margin(yoga::Edge::All),
              defaultYogaStyle.margin(yoga::Edge::All)),
          debugStringConvertibleItem(
              "left",
              yogaStyle.position(yoga::Edge::Left),
              defaultYogaStyle.position(yoga::Edge::Left)),
          debugStringConvertibleItem(
              "top",
              yogaStyle.position(yoga::Edge::Top),
              defaultYogaStyle.position(yoga::Edge::Top)),
          debugStringConvertibleItem(
              "right",
              yogaStyle.position(yoga::Edge::Right),
              defaultYogaStyle.position(yoga::Edge::Right)),
          debugStringConvertibleItem(
              "bottom",
              yogaStyle.position(yoga::Edge::Bottom),
              defaultYogaStyle.position(yoga::Edge::Bottom)),
          debugStringConvertibleItem(
              "start",
              yogaStyle.position(yoga::Edge::Start),
              defaultYogaStyle.position(yoga::Edge::Start)),
          debugStringConvertibleItem(
              "end",
              yogaStyle.position(yoga::Edge::End),
              defaultYogaStyle.position(yoga::Edge::End)),
          debugStringConvertibleItem(
              "inseInline",
              yogaStyle.position(yoga::Edge::Horizontal),
              defaultYogaStyle.position(yoga::Edge::Horizontal)),
          debugStringConvertibleItem(
              "insetBlock",
              yogaStyle.position(yoga::Edge::Vertical),
              defaultYogaStyle.position(yoga::Edge::Vertical)),
          debugStringConvertibleItem(
              "inset",
              yogaStyle.position(yoga::Edge::All),
              defaultYogaStyle.position(yoga::Edge::All)),
          debugStringConvertibleItem(
              "paddingLeft",
              yogaStyle.padding(yoga::Edge::Left),
              defaultYogaStyle.padding(yoga::Edge::Left)),
          debugStringConvertibleItem(
              "paddingTop",
              yogaStyle.padding(yoga::Edge::Top),
              defaultYogaStyle.padding(yoga::Edge::Top)),
          debugStringConvertibleItem(
              "paddingRight",
              yogaStyle.padding(yoga::Edge::Right),
              defaultYogaStyle.padding(yoga::Edge::Right)),
          debugStringConvertibleItem(
              "paddingBottom",
              yogaStyle.padding(yoga::Edge::Bottom),
              defaultYogaStyle.padding(yoga::Edge::Bottom)),
          debugStringConvertibleItem(
              "paddingStart",
              yogaStyle.padding(yoga::Edge::Start),
              defaultYogaStyle.padding(yoga::Edge::Start)),
          debugStringConvertibleItem(
              "paddingEnd",
              yogaStyle.padding(yoga::Edge::End),
              defaultYogaStyle.padding(yoga::Edge::End)),
          debugStringConvertibleItem(
              "paddingHorizontal",
              yogaStyle.padding(yoga::Edge::Horizontal),
              defaultYogaStyle.padding(yoga::Edge::Horizontal)),
          debugStringConvertibleItem(
              "paddingVertical",
              yogaStyle.padding(yoga::Edge::Vertical),
              defaultYogaStyle.padding(yoga::Edge::Vertical)),
          debugStringConvertibleItem(
              "padding",
              yogaStyle.padding(yoga::Edge::All),
              defaultYogaStyle.padding(yoga::Edge::All)),
          debugStringConvertibleItem(
              "borderLeftWidth",
              yogaStyle.border(yoga::Edge::Left),
              defaultYogaStyle.border(yoga::Edge::Left)),
          debugStringConvertibleItem(
              "borderTopWidth",
              yogaStyle.border(yoga::Edge::Top),
              defaultYogaStyle.border(yoga::Edge::Top)),
          debugStringConvertibleItem(
              "borderRightWidth",
              yogaStyle.border(yoga::Edge::Right),
              defaultYogaStyle.border(yoga::Edge::Right)),
          debugStringConvertibleItem(
              "borderBottomWidth",
              yogaStyle.border(yoga::Edge::Bottom),
              defaultYogaStyle.border(yoga::Edge::Bottom)),
          debugStringConvertibleItem(
              "borderStartWidth",
              yogaStyle.border(yoga::Edge::Start),
              defaultYogaStyle.border(yoga::Edge::Start)),
          debugStringConvertibleItem(
              "borderEndWidth",
              yogaStyle.border(yoga::Edge::End),
              defaultYogaStyle.border(yoga::Edge::End)),
          debugStringConvertibleItem(
              "borderHorizontalWidth",
              yogaStyle.border(yoga::Edge::Horizontal),
              defaultYogaStyle.border(yoga::Edge::Horizontal)),
          debugStringConvertibleItem(
              "borderVerticalWidth",
              yogaStyle.border(yoga::Edge::Vertical),
              defaultYogaStyle.border(yoga::Edge::Vertical)),
          debugStringConvertibleItem(
              "borderWidth",
              yogaStyle.border(yoga::Edge::All),
              defaultYogaStyle.border(yoga::Edge::All)),
          debugStringConvertibleItem(
              "width",
              yogaStyle.dimension(yoga::Dimension::Width),
              defaultYogaStyle.dimension(yoga::Dimension::Width)),
          debugStringConvertibleItem(
              "height",
              yogaStyle.dimension(yoga::Dimension::Height),
              defaultYogaStyle.dimension(yoga::Dimension::Height)),
          debugStringConvertibleItem(
              "minWidth",
              yogaStyle.minDimension(yoga::Dimension::Width),
              defaultYogaStyle.minDimension(yoga::Dimension::Width)),
          debugStringConvertibleItem(
              "minHeight",
              yogaStyle.minDimension(yoga::Dimension::Height),
              defaultYogaStyle.minDimension(yoga::Dimension::Height)),
          debugStringConvertibleItem(
              "maxWidth",
              yogaStyle.maxDimension(yoga::Dimension::Width),
              defaultYogaStyle.maxDimension(yoga::Dimension::Width)),
          debugStringConvertibleItem(
              "maxHeight",
              yogaStyle.maxDimension(yoga::Dimension::Height),
              defaultYogaStyle.maxDimension(yoga::Dimension::Height)),
          debugStringConvertibleItem(
              "aspectRatio",
              yogaStyle.aspectRatio(),
              defaultYogaStyle.aspectRatio()),
      };
}
#endif

yoga::Style YogaStylableProps::resolveEnvironment(
    const EnvironmentValues& environmentValues) const {
  if (environmentDependencies.empty()) [[likely]] {
    return yogaStyle;
  }

  auto style = yogaStyle;
  for (const auto& dependency : environmentDependencies) {
    if (!dependency.expression.empty()) {
      applyEnvironmentExpression(style, dependency, environmentValues);
    } else {
      applyEnvironmentDependency(
          style, dependency, environmentValues.resolve(dependency.variable));
    }
  }
  return style;
}

void YogaStylableProps::convertRawPropAliases(
    const PropsParserContext& context,
    const YogaStylableProps& sourceProps,
    const RawProps& rawProps) {
  insetBlockEnd = convertRawProp(
      context,
      rawProps,
      "insetBlockEnd",
      sourceProps.insetBlockEnd,
      yoga::StyleLength::undefined());
  insetBlockStart = convertRawProp(
      context,
      rawProps,
      "insetBlockStart",
      sourceProps.insetBlockStart,
      yoga::StyleLength::undefined());
  insetInlineEnd = convertRawProp(
      context,
      rawProps,
      "insetInlineEnd",
      sourceProps.insetInlineEnd,
      yoga::StyleLength::undefined());
  insetInlineStart = convertRawProp(
      context,
      rawProps,
      "insetInlineStart",
      sourceProps.insetInlineStart,
      yoga::StyleLength::undefined());
  marginInline = convertRawProp(
      context,
      rawProps,
      "marginInline",
      sourceProps.marginInline,
      yoga::StyleLength::undefined());
  marginInlineStart = convertRawProp(
      context,
      rawProps,
      "marginInlineStart",
      sourceProps.marginInlineStart,
      yoga::StyleLength::undefined());
  marginInlineEnd = convertRawProp(
      context,
      rawProps,
      "marginInlineEnd",
      sourceProps.marginInlineEnd,
      yoga::StyleLength::undefined());
  marginBlock = convertRawProp(
      context,
      rawProps,
      "marginBlock",
      sourceProps.marginBlock,
      yoga::StyleLength::undefined());
  marginBlockStart = convertRawProp(
      context,
      rawProps,
      "marginBlockStart",
      sourceProps.marginBlockStart,
      yoga::StyleLength::undefined());
  marginBlockEnd = convertRawProp(
      context,
      rawProps,
      "marginBlockEnd",
      sourceProps.marginBlockEnd,
      yoga::StyleLength::undefined());

  paddingInline = convertRawProp(
      context,
      rawProps,
      "paddingInline",
      sourceProps.paddingInline,
      yoga::StyleLength::undefined());
  paddingInlineStart = convertRawProp(
      context,
      rawProps,
      "paddingInlineStart",
      sourceProps.paddingInlineStart,
      yoga::StyleLength::undefined());
  paddingInlineEnd = convertRawProp(
      context,
      rawProps,
      "paddingInlineEnd",
      sourceProps.paddingInlineEnd,
      yoga::StyleLength::undefined());
  paddingBlock = convertRawProp(
      context,
      rawProps,
      "paddingBlock",
      sourceProps.paddingBlock,
      yoga::StyleLength::undefined());
  paddingBlockStart = convertRawProp(
      context,
      rawProps,
      "paddingBlockStart",
      sourceProps.paddingBlockStart,
      yoga::StyleLength::undefined());
  paddingBlockEnd = convertRawProp(
      context,
      rawProps,
      "paddingBlockEnd",
      sourceProps.paddingBlockEnd,
      yoga::StyleLength::undefined());

  borderBlockWidth = convertRawProp(
      context,
      rawProps,
      "borderBlockWidth",
      sourceProps.borderBlockWidth,
      yoga::StyleLength::undefined());
  borderBlockStartWidth = convertRawProp(
      context,
      rawProps,
      "borderBlockStartWidth",
      sourceProps.borderBlockStartWidth,
      yoga::StyleLength::undefined());
  borderBlockEndWidth = convertRawProp(
      context,
      rawProps,
      "borderBlockEndWidth",
      sourceProps.borderBlockEndWidth,
      yoga::StyleLength::undefined());
  borderInlineWidth = convertRawProp(
      context,
      rawProps,
      "borderInlineWidth",
      sourceProps.borderInlineWidth,
      yoga::StyleLength::undefined());
  borderInlineStartWidth = convertRawProp(
      context,
      rawProps,
      "borderInlineStartWidth",
      sourceProps.borderInlineStartWidth,
      yoga::StyleLength::undefined());
  borderInlineEndWidth = convertRawProp(
      context,
      rawProps,
      "borderInlineEndWidth",
      sourceProps.borderInlineEndWidth,
      yoga::StyleLength::undefined());
}

} // namespace facebook::react

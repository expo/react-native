/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "NativeStyleMerge.h"

#include "NativeStyleValues.h"

#include <folly/Conv.h>
#include <folly/json.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace facebook::react::nativestyle {

namespace {

// Edge coverage and Yoga precedence of the box props, so a prop from a
// higher-priority StyleX rule displaces one Yoga would otherwise prefer
constexpr int kTop = 1;
constexpr int kBottom = 2;
constexpr int kLeft = 4;
constexpr int kRight = 8;
constexpr int kStart = 16;
constexpr int kEnd = 32;
constexpr int kHorizontal = kLeft | kRight | kStart | kEnd;
constexpr int kAll = kTop | kBottom | kHorizontal;

struct Edge {
  std::string group;
  int edges;
  int rank;
};

const std::unordered_map<std::string, Edge>& edgeProps() {
  static const auto* table = [] {
    auto* map = new std::unordered_map<std::string, Edge>();
    for (const auto& [prefix, suffix] :
         std::initializer_list<std::pair<std::string_view, std::string_view>>{
             {"margin", ""},
             {"padding", ""},
             {"border", "Width"},
             {"border", "Color"}}) {
      auto name = [&](std::string_view part) {
        return std::string(prefix) + std::string(part) + std::string(suffix);
      };
      auto group = name("");
      (*map)[name("")] = {group, kAll, 0};
      (*map)[name("Block")] = {group, kTop | kBottom, 1};
      (*map)[name("Vertical")] = {group, kTop | kBottom, 1};
      (*map)[name("Inline")] = {group, kHorizontal, 1};
      (*map)[name("Horizontal")] = {group, kHorizontal, 1};
      (*map)[name("Left")] = {group, kLeft, 2};
      (*map)[name("Right")] = {group, kRight, 2};
      (*map)[name("Top")] = {group, kTop, 3};
      (*map)[name("Bottom")] = {group, kBottom, 3};
      (*map)[name("Start")] = {group, kStart, 3};
      (*map)[name("End")] = {group, kEnd, 3};
      (*map)[name("InlineStart")] = {group, kStart, 3};
      (*map)[name("InlineEnd")] = {group, kEnd, 3};
      (*map)[name("BlockStart")] = {group, kTop, 3};
      (*map)[name("BlockEnd")] = {group, kBottom, 3};
    }
    (*map)["inset"] = {"inset", kAll, 0};
    (*map)["insetBlock"] = {"inset", kTop | kBottom, 1};
    (*map)["insetInline"] = {"inset", kHorizontal, 1};
    (*map)["left"] = {"inset", kLeft, 2};
    (*map)["right"] = {"inset", kRight, 2};
    (*map)["top"] = {"inset", kTop, 3};
    (*map)["bottom"] = {"inset", kBottom, 3};
    (*map)["insetInlineStart"] = {"inset", kStart, 3};
    (*map)["insetInlineEnd"] = {"inset", kEnd, 3};
    return map;
  }();
  return *table;
}

const Edge* edgeOf(const std::string& prop) {
  const auto& table = edgeProps();
  auto found = table.find(prop);
  return found != table.end() ? &found->second : nullptr;
}

// Whether `other` covers only edges `edge` covers, and Yoga prefers it
bool outranks(const Edge& other, const Edge& edge) {
  return other.group == edge.group && other.rank > edge.rank &&
      (other.edges & ~edge.edges) == 0;
}

struct Variant {
  double priority;
  const folly::dynamic* condition;
  const folly::dynamic* fragment;
};

struct Box {
  folly::dynamic style = folly::dynamic::object();
  folly::dynamic native = folly::dynamic::object();
  folly::dynamic pending = folly::dynamic::object();
  std::unordered_map<std::string, double> ranks;
  std::vector<Variant> variants;
};

const folly::dynamic* field(const folly::dynamic& object, const char* name) {
  if (!object.isObject()) {
    return nullptr;
  }
  const auto* value = object.get_ptr(name);
  return value != nullptr && !value->isNull() ? value : nullptr;
}

double number(const folly::dynamic* value, double fallback) {
  return value != nullptr && value->isNumber() ? value->asDouble() : fallback;
}

// The priority of an entry's unconditional value
double rank(const folly::dynamic& entry) {
  return number(field(entry, "t"), 0) + number(field(entry, "b"), 0);
}

// `Math.round(value * 10000) / 10000`
double round4(double value) {
  return std::floor(value * 10000 + 0.5) / 10000;
}

// A number as JavaScript's `String(number)` writes it
std::string formatNumber(double value) {
  return folly::to<std::string>(value);
}

// Removes the props of the same box group that cover only edges `prop` also
// covers but that Yoga would prefer to it
void displaceOutranked(Box& box, const std::string& prop) {
  const auto* edge = edgeOf(prop);
  if (edge == nullptr) {
    return;
  }
  for (auto* target : {&box.style, &box.native, &box.pending}) {
    std::vector<std::string> outranked;
    for (const auto& [key, value] : target->items()) {
      const auto* other = edgeOf(key.getString());
      if (other != nullptr && outranks(*other, *edge)) {
        outranked.push_back(key.getString());
      }
    }
    for (const auto& name : outranked) {
      target->erase(name);
    }
  }
}

void applyFragment(Box& box, const folly::dynamic& fragment, double priority) {
  static constexpr const char* kSources[] = {"s", "r", "p"};
  for (const auto* name : kSources) {
    const auto* source = field(fragment, name);
    if (source == nullptr || !source->isObject()) {
      continue;
    }
    for (const auto& [key, value] : source->items()) {
      const auto& prop = key.getString();
      displaceOutranked(box, prop);
      box.style.erase(prop);
      box.native.erase(prop);
      box.pending.erase(prop);
      box.ranks[prop] = priority;
    }
  }
  auto assign = [&](const char* name, folly::dynamic& target) {
    const auto* source = field(fragment, name);
    if (source != nullptr && source->isObject()) {
      for (const auto& [key, value] : source->items()) {
        target[key] = value;
      }
    }
  };
  assign("s", box.style);
  assign("r", box.native);
  assign("p", box.pending);
}

void composeIndividualTransforms(folly::dynamic& style) {
  if (style.count("$translate") == 0 && style.count("$rotate") == 0 &&
      style.count("$scale") == 0) {
    return;
  }
  auto composed = folly::dynamic::array();
  for (const auto* name : {"$translate", "$rotate", "$scale", "transform"}) {
    const auto* part = style.get_ptr(name);
    if (part != nullptr && part->isArray()) {
      for (const auto& item : *part) {
        composed.push_back(item);
      }
    }
  }
  style.erase("$translate");
  style.erase("$rotate");
  style.erase("$scale");
  style["transform"] = std::move(composed);
}

void extractMeta(folly::dynamic& style, folly::dynamic& result) {
  if (const auto* content = style.get_ptr("$content")) {
    result["$$content"] = *content;
    style.erase("$content");
  }
  if (const auto* scheme = style.get_ptr("$colorScheme")) {
    result["$$colorScheme"] = *scheme;
    style.erase("$colorScheme");
  }
  if (style.count("$containerType") != 0 ||
      style.count("$containerName") != 0) {
    const auto* typePointer = field(style, "$containerType");
    folly::dynamic type =
        typePointer != nullptr ? *typePointer : folly::dynamic("normal");
    auto names = folly::dynamic::array();
    const auto* namesPointer = field(style, "$containerName");
    if (namesPointer != nullptr && namesPointer->isString() &&
        namesPointer->getString() != "none") {
      const auto& text = namesPointer->getString();
      size_t start = 0;
      while (start < text.size()) {
        auto end = text.find_first_of(" \t\n\r\f", start);
        if (end == std::string::npos) {
          end = text.size();
        }
        if (end > start) {
          names.push_back(text.substr(start, end - start));
        }
        start = end + 1;
      }
    }
    style.erase("$containerType");
    style.erase("$containerName");
    // Read by the native side, which evaluates `@container` against the
    // container in effect: a variant may change a `normal` type
    result["$$container"] =
        folly::dynamic::object("t", std::move(type))("n", std::move(names));
  }
}

// Gives the edge props of lower priority that Yoga would prefer to `prop` the
// variant's value too, so the variant wins over them as it does on the web
void takeOverOutranked(
    const Box& box,
    const std::string& prop,
    const folly::dynamic& value,
    double priority,
    folly::dynamic& patch) {
  const auto* edge = edgeOf(prop);
  if (edge == nullptr) {
    return;
  }
  for (const auto* target : {&box.style, &box.native}) {
    for (const auto& [key, otherValue] : target->items()) {
      const auto& other = key.getString();
      const auto* otherEdge = edgeOf(other);
      if (otherEdge == nullptr || !outranks(*otherEdge, *edge)) {
        continue;
      }
      auto otherRank = box.ranks.find(other);
      double otherPriority =
          otherRank != box.ranks.end() ? otherRank->second : 0;
      if (otherPriority < priority && patch.count(key) == 0) {
        patch[key] = value;
      }
    }
  }
}

double rankIn(const Box& box, const std::string& prop) {
  auto found = box.ranks.find(prop);
  return found != box.ranks.end() ? found->second : -1;
}

/*
 * The variants as the native payload carries them. Consecutive variants with
 * the same condition share one patch. A patch also takes over the box props
 * of lower priority that Yoga would prefer to its own.
 */
folly::dynamic encodeVariants(const Box& box, std::optional<double> fontSize) {
  auto encoded = folly::dynamic::array();
  const folly::dynamic* previousCondition = nullptr;
  for (const auto& variant : box.variants) {
    folly::dynamic patch = folly::dynamic::object();
    for (const auto* name : {"s", "r"}) {
      const auto* source = field(*variant.fragment, name);
      if (source == nullptr || !source->isObject()) {
        continue;
      }
      for (const auto& [key, value] : source->items()) {
        const auto& prop = key.getString();
        // The unconditional declaration of the prop applies under the
        // variant's condition too, and wins when its priority is higher, as
        // a longhand does over a conditional shorthand
        if (rankIn(box, prop) > variant.priority) {
          continue;
        }
        patch[key] = value;
        takeOverOutranked(box, prop, value, variant.priority, patch);
      }
    }
    if (const auto* pending = field(*variant.fragment, "p");
        pending != nullptr && pending->isObject()) {
      for (const auto& [key, factor] : pending->items()) {
        if (rankIn(box, key.getString()) > variant.priority) {
          continue;
        }
        patch[key] = fontSize
            ? folly::dynamic(round4(factor.asDouble() * *fontSize))
            : folly::dynamic(formatNumber(factor.asDouble()) + "em");
      }
    }
    composeIndividualTransforms(patch);
    // A variant whose every prop the base outranks changes nothing
    if (patch.empty()) {
      continue;
    }
    auto finished = finishProps(patch);
    if (previousCondition != nullptr &&
        *previousCondition == *variant.condition) {
      auto& last = encoded[encoded.size() - 1][1];
      for (const auto& [key, value] : finished.items()) {
        last[key] = value;
      }
    } else {
      encoded.push_back(folly::dynamic::array(*variant.condition, finished));
      previousCondition = variant.condition;
    }
  }
  return encoded;
}

folly::dynamic finishBox(Box& box) {
  auto& style = box.style;
  auto& native = box.native;
  std::stable_sort(
      box.variants.begin(),
      box.variants.end(),
      [](const Variant& a, const Variant& b) {
        return a.priority < b.priority;
      });

  // The font size the `em` values and unitless line heights resolve against:
  // a constant that no variant changes
  std::optional<double> fontSize;
  if (const auto* value = style.get_ptr("fontSize");
      value != nullptr && value->isNumber()) {
    bool changes = std::any_of(
        box.variants.begin(), box.variants.end(), [](const Variant& variant) {
          for (const auto* name : {"s", "r"}) {
            const auto* source = field(*variant.fragment, name);
            if (source != nullptr && source->isObject() &&
                source->count("fontSize") != 0) {
              return true;
            }
          }
          return false;
        });
    if (!changes) {
      fontSize = value->asDouble();
    }
  }
  for (const auto& [key, factor] : box.pending.items()) {
    if (fontSize) {
      style[key] = round4(factor.asDouble() * *fontSize);
    } else {
      native[key] = formatNumber(factor.asDouble()) + "em";
    }
  }

  composeIndividualTransforms(style);

  folly::dynamic result = folly::dynamic::object();
  if (!style.empty() &&
      (style.count("$content") != 0 || style.count("$containerType") != 0 ||
       style.count("$containerName") != 0 ||
       style.count("$colorScheme") != 0)) {
    extractMeta(style, result);
  }
  folly::dynamic nativeStyle = folly::dynamic::object();
  if (const auto* container = result.get_ptr("$$container")) {
    nativeStyle["c"] = *container;
    result.erase("$$container");
  }
  if (const auto* scheme = result.get_ptr("$$colorScheme")) {
    nativeStyle["s"] = *scheme;
    result.erase("$$colorScheme");
  }
  if (!native.empty()) {
    nativeStyle["r"] = native;
  }
  if (!box.variants.empty()) {
    auto encoded = encodeVariants(box, fontSize);
    if (!encoded.empty()) {
      nativeStyle["v"] = std::move(encoded);
    }
  }
  if (!style.empty()) {
    result["style"] = style;
  }
  if (!nativeStyle.empty()) {
    result["nativeStyle"] = std::move(nativeStyle);
  }
  return result;
}

bool isColorProp(std::string_view name) {
  return name == "color" || name.ends_with("Color");
}

// Keyframe stops reach the native animation backend as they are, so their
// colors are converted once here
std::string finishKeyframes(const std::string& json) {
  folly::dynamic stops;
  try {
    stops = folly::parseJson(json);
  } catch (const std::exception&) {
    return json;
  }
  if (!stops.isArray()) {
    return json;
  }
  for (auto& stop : stops) {
    if (!stop.isObject()) {
      continue;
    }
    for (auto& [key, value] : stop.items()) {
      const auto& name = key.getString();
      if (name != "transform" && name != "offset" && value.isString() &&
          isColorProp(name) && !needsResolution(value.getString())) {
        auto converted = convert(name, value.getString(), ValueContext{});
        if (converted.isNumber()) {
          value = std::move(converted);
        }
      }
    }
  }
  return folly::toJson(stops);
}

} // namespace

folly::dynamic finishProps(const folly::dynamic& props) {
  if (!props.isObject()) {
    return props;
  }
  folly::dynamic out = props;
  // The text props `Text` makes of these style values in JavaScript, where a
  // handle's props never pass (Libraries/Text/Text.js)
  if (const auto* userSelect = out.get_ptr("userSelect");
      userSelect != nullptr && userSelect->isString()) {
    out["selectable"] = userSelect->getString() != "none";
    out.erase("userSelect");
  }
  // The resize mode `Image` makes of `objectFit`, which wins over a
  // `resizeMode` (Libraries/Image/ImageUtils.js)
  if (const auto* objectFit = out.get_ptr("objectFit");
      objectFit != nullptr && objectFit->isString()) {
    const auto& value = objectFit->getString();
    if (value == "contain" || value == "cover" || value == "none") {
      out["resizeMode"] = value;
    } else if (value == "fill") {
      out["resizeMode"] = "stretch";
    } else if (value == "scale-down") {
      out["resizeMode"] = "contain";
    }
  }
  if (const auto* verticalAlign = out.get_ptr("verticalAlign");
      verticalAlign != nullptr && verticalAlign->isString()) {
    const auto& value = verticalAlign->getString();
    if (value == "auto" || value == "top" || value == "bottom" ||
        value == "middle") {
      out["textAlignVertical"] = value == "middle" ? "center" : value;
    }
    out.erase("verticalAlign");
  }
  for (auto& [key, value] : out.items()) {
    if (!value.isString()) {
      continue;
    }
    const auto& name = key.getString();
    if (isColorProp(name)) {
      if (!needsResolution(value.getString())) {
        auto converted = convert(name, value.getString(), ValueContext{});
        if (converted.isNumber()) {
          value = std::move(converted);
        }
      }
    } else if (name == "animationKeyframes") {
      value = finishKeyframes(value.getString());
    }
  }
  return out;
}

folly::dynamic mergeNamespaces(
    std::span<const folly::dynamic* const> namespaces) {
  // The entries by key in the order a JavaScript `Map` keeps them: a later
  // namespace's key replaces the earlier one and moves to the end
  std::vector<std::pair<std::string, const folly::dynamic*>> merged;
  std::unordered_map<std::string, size_t> positions;
  for (const auto* namespace_ : namespaces) {
    if (namespace_ == nullptr || !namespace_->isArray() ||
        namespace_->size() < 2) {
      continue;
    }
    const auto& keys = (*namespace_)[0];
    const auto& entries = (*namespace_)[1];
    if (!keys.isArray()) {
      continue;
    }
    for (const auto& key : keys) {
      if (!key.isString()) {
        continue;
      }
      const auto& name = key.getString();
      const auto* entry = entries.isObject() ? entries.get_ptr(name) : nullptr;
      if (auto found = positions.find(name); found != positions.end()) {
        merged[found->second].second = nullptr;
      }
      positions[name] = merged.size();
      merged.emplace_back(name, entry);
    }
  }
  std::vector<std::pair<std::string, const folly::dynamic*>> ordered;
  for (size_t i = 0; i < merged.size(); i++) {
    const auto& [name, entry] = merged[i];
    if (entry != nullptr && !entry->isNull() && positions[name] == i) {
      ordered.emplace_back(name, entry);
    }
  }
  std::stable_sort(
      ordered.begin(), ordered.end(), [](const auto& a, const auto& b) {
        return rank(*a.second) < rank(*b.second);
      });

  Box own;
  std::vector<std::pair<std::string, std::unique_ptr<Box>>> pseudoElements;
  folly::dynamic tokens = nullptr;
  folly::dynamic markers = nullptr;
  for (const auto& [key, entry] : ordered) {
    if (entry->isObject() && entry->count("tk") != 0) {
      if (tokens.isNull()) {
        tokens = folly::dynamic::object();
      }
      tokens[key] = (*entry)["tk"];
      continue;
    }
    if (const auto* marker = field(*entry, "m")) {
      if (markers.isNull()) {
        markers = folly::dynamic::array();
      }
      markers.push_back(*marker);
      continue;
    }
    Box* box = &own;
    if (const auto* pseudoElement = field(*entry, "pe");
        pseudoElement != nullptr && pseudoElement->isString()) {
      const auto& name = pseudoElement->getString();
      auto found = std::find_if(
          pseudoElements.begin(), pseudoElements.end(), [&](const auto& pair) {
            return pair.first == name;
          });
      if (found == pseudoElements.end()) {
        pseudoElements.emplace_back(name, std::make_unique<Box>());
        box = pseudoElements.back().second.get();
      } else {
        box = found->second.get();
      }
    }
    if (const auto* fragment = field(*entry, "f")) {
      applyFragment(*box, *fragment, rank(*entry));
    }
    if (const auto* variants = field(*entry, "v");
        variants != nullptr && variants->isArray()) {
      for (const auto& variant : *variants) {
        if (variant.isArray() && variant.size() >= 3 && variant[0].isNumber()) {
          box->variants.push_back(
              {variant[0].asDouble(), &variant[1], &variant[2]});
        }
      }
    }
  }

  auto result = finishBox(own);
  if (!tokens.isNull() || !markers.isNull()) {
    auto nativeStyle = result.count("nativeStyle") != 0
        ? result["nativeStyle"]
        : folly::dynamic::object();
    if (!tokens.isNull()) {
      nativeStyle["t"] = std::move(tokens);
    }
    if (!markers.isNull()) {
      nativeStyle["m"] = std::move(markers);
    }
    result["nativeStyle"] = std::move(nativeStyle);
  }
  for (auto& [name, box] : pseudoElements) {
    auto finished = finishBox(*box);
    const auto* style = field(finished, "style");
    if (name == "::placeholder") {
      if (const auto* color =
              style != nullptr ? field(*style, "color") : nullptr) {
        result["placeholderTextColor"] = *color;
      }
    } else if (name == "::selection") {
      const auto* color = style == nullptr ? nullptr
          : field(*style, "backgroundColor") != nullptr
          ? field(*style, "backgroundColor")
          : field(*style, "color");
      if (color != nullptr) {
        result["selectionColor"] = *color;
      }
    } else if (name == "::before") {
      result["$$before"] = std::move(finished);
    } else if (name == "::after") {
      result["$$after"] = std::move(finished);
    } else {
      result["$$" + name.substr(2)] = std::move(finished);
    }
  }
  return result;
}

} // namespace facebook::react::nativestyle

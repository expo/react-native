/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "NativeStyleRegistry.h"

#include "NativeStyle.h"
#include "NativeStyleMerge.h"

#include <folly/Conv.h>
#include <folly/json.h>
#include <glog/logging.h>

#include <algorithm>
#include <atomic>
#include <initializer_list>
#include <string>

namespace facebook::react {

namespace {

constexpr int64_t kHandleMask = (int64_t{1} << 52) - 1;

int64_t integer(const folly::dynamic& value) {
  return value.isInt() ? value.asInt() : static_cast<int64_t>(value.asDouble());
}

// Whether the payload's variants answer the finger: `:hover` or `:active`
// (conditions.js `STATE`)
bool answersPress(const folly::dynamic& payload) {
  const auto* variants = payload.isObject() ? payload.get_ptr("v") : nullptr;
  if (variants == nullptr || !variants->isArray()) {
    return false;
  }
  for (const auto& variant : *variants) {
    if (variant.isArray() && variant.size() == 2 && variant[1].isObject() &&
        !variant[1].empty() && variant[0].isArray() && !variant[0].empty() &&
        variant[0][0].isNumber() && (integer(variant[0][0]) & 3) != 0) {
      return true;
    }
  }
  return false;
}

// The width props of each border side, and the props that set them
const std::vector<std::pair<const char*, std::vector<const char*>>>&
borderSides() {
  static const auto* sides =
      new std::vector<std::pair<const char*, std::vector<const char*>>>{
          {"borderTopWidth",
           {"borderWidth",
            "borderBlockWidth",
            "borderTopWidth",
            "borderBlockStartWidth"}},
          {"borderBottomWidth",
           {"borderWidth",
            "borderBlockWidth",
            "borderBottomWidth",
            "borderBlockEndWidth"}},
          {"borderInlineStartWidth",
           {"borderWidth",
            "borderInlineWidth",
            "borderLeftWidth",
            "borderStartWidth",
            "borderInlineStartWidth"}},
          {"borderInlineEndWidth",
           {"borderWidth",
            "borderInlineWidth",
            "borderRightWidth",
            "borderEndWidth",
            "borderInlineEndWidth"}},
      };
  return *sides;
}

// Gives a styled border side that nothing sets a width the `medium` width
// (css-backgrounds-3 §3.3), which every browser draws as 3px
void addMediumBorders(folly::dynamic& props) {
  const auto* borderStyle = props.get_ptr("borderStyle");
  if (borderStyle == nullptr || borderStyle->isNull() ||
      (borderStyle->isString() &&
       (borderStyle->getString() == "none" ||
        borderStyle->getString() == "hidden"))) {
    return;
  }
  for (const auto& [side, setters] : borderSides()) {
    bool set =
        std::any_of(setters.begin(), setters.end(), [&](const char* name) {
          const auto* value = props.get_ptr(name);
          return value != nullptr && !value->isNull();
        });
    if (!set) {
      props[side] = 3;
    }
  }
}

// What the handle of a combination's pseudo-element box hashes
std::string boxKey(int64_t handle, std::string_view which) {
  return std::string("p:") + std::to_string(handle) + "," + std::string(which);
}

} // namespace

namespace {
std::atomic<size_t> liveStyles{0};
} // namespace

CompiledStyle::CompiledStyle() {
  liveStyles.fetch_add(1, std::memory_order_relaxed);
}

CompiledStyle::~CompiledStyle() {
  liveStyles.fetch_sub(1, std::memory_order_relaxed);
}

size_t CompiledStyle::live() {
  return liveStyles.load(std::memory_order_relaxed);
}

bool CompiledStyle::answersPress() const {
  return payload.isObject() && facebook::react::answersPress(payload);
}

Props::Shared CompiledStyle::parsedFor(
    const ComponentDescriptor& componentDescriptor,
    const PropsParserContext& context,
    const folly::dynamic& overlay) const {
  auto component = componentDescriptor.getComponentHandle();
  // Parsing may read the surface's context, so props are not shared across
  // surfaces
  auto surface = context.surfaceId;
  const bool overlaid = overlay.isObject() && !overlay.empty();
  // Most recently used last
  auto find = [&]() -> Props::Shared {
    for (auto it = parsed_.begin(); it != parsed_.end(); ++it) {
      if (it->component == component && it->surface == surface &&
          (overlaid ? it->overlay == overlay : it->overlay.isNull())) {
        auto props = it->props;
        if (std::next(it) != parsed_.end()) {
          std::rotate(it, std::next(it), parsed_.end());
        }
        return props;
      }
    }
    return nullptr;
  };
  {
    std::lock_guard lock(mutex_);
    if (auto found = find()) {
      return found;
    }
  }
  folly::dynamic layered = base;
  for (const auto& [key, value] : props.items()) {
    layered[key] = value;
  }
  RawProps raw(std::move(layered));
  if (overlaid) {
    raw.overlay(overlay);
  }
  auto parsed =
      componentDescriptor.cloneProps(context, nullptr, std::move(raw));
  std::lock_guard lock(mutex_);
  if (auto found = find()) {
    return found;
  }
  // Bounded across components, surfaces and overlays: a view whose props
  // fell out still has them, and its next clone parses
  constexpr size_t kParsedLimit = 32;
  if (parsed_.size() >= kParsedLimit) {
    parsed_.erase(parsed_.begin());
  }
  parsed_.push_back(
      {component,
       surface,
       overlaid ? overlay : folly::dynamic(nullptr),
       parsed});
  return parsed;
}

std::shared_ptr<const NativeStyleInput> CompiledStyle::inputWith(
    const folly::dynamic& values) const {
  {
    std::lock_guard lock(mutex_);
    if (lastInput_ != nullptr && lastValues_ == values) {
      return lastInput_;
    }
  }
  folly::dynamic withValues =
      payload.isObject() ? payload : folly::dynamic::object();
  folly::dynamic declarations =
      withValues.count("t") != 0 && withValues["t"].isObject()
      ? withValues["t"]
      : folly::dynamic::object();
  size_t index = 0;
  for (const auto& [id, count] : slots) {
    for (size_t slot = 0; slot < count; slot++, index++) {
      if (!values.isArray() || index >= values.size()) {
        continue;
      }
      const auto& value = values[index];
      auto name =
          std::string("--d") + std::to_string(id) + "_" + std::to_string(slot);
      // A null value declares nothing: the property it fills is unset
      if (value.isString()) {
        declarations[name] = value;
      } else if (value.isNumber()) {
        declarations[name] = folly::to<std::string>(value.asDouble());
      }
    }
  }
  withValues["t"] = std::move(declarations);
  auto input = NativeStyle::parse(withValues);
  std::lock_guard lock(mutex_);
  lastValues_ = values;
  lastInput_ = input;
  return input;
}

bool CompiledStyle::parses(const Props* props) const {
  std::lock_guard lock(mutex_);
  return std::any_of(parsed_.begin(), parsed_.end(), [&](const auto& entry) {
    return entry.props.get() == props;
  });
}

int64_t NativeStyleRegistry::hash(std::string_view text) {
  uint64_t value = 0xcbf29ce484222325ULL;
  for (unsigned char character : text) {
    value ^= character;
    value *= 0x100000001b3ULL;
  }
  return static_cast<int64_t>(value) & kHandleMask;
}

void NativeStyleRegistry::add(folly::dynamic table) {
  if (table.isString()) {
    folly::dynamic parsed;
    try {
      parsed = folly::parseJson(table.getString());
    } catch (const std::exception& e) {
      LOG(ERROR) << "StyleX: a module's style table is not JSON: " << e.what();
      return;
    }
    std::lock_guard lock(mutex_);
    if (auto* namespaces = parsed.get_ptr("n")) {
      addNamespacesLocked(*namespaces);
    }
    if (const auto* combinations = parsed.get_ptr("c");
        combinations != nullptr && combinations->isArray()) {
      for (const auto& combination : *combinations) {
        if (!combination.isArray() || combination.size() < 2 ||
            !combination[0].isNumber() || !combination[1].isArray()) {
          continue;
        }
        auto handle = integer(combination[0]);
        if (styles_.count(handle) != 0) {
          continue;
        }
        std::vector<int64_t> ids;
        for (const auto& id : combination[1]) {
          ids.push_back(integer(id));
        }
        combinations_[handle] = std::move(ids);
        boxes_[hash(boxKey(handle, "before"))] = handle;
        boxes_[hash(boxKey(handle, "after"))] = handle;
      }
    }
    return;
  }
  std::lock_guard lock(mutex_);
  addNamespacesLocked(table);
}

void NativeStyleRegistry::addNamespacesLocked(folly::dynamic& namespaces) {
  if (!namespaces.isArray()) {
    return;
  }
  for (auto& entry : namespaces) {
    if (!entry.isArray() || entry.size() < 3 || !entry[0].isNumber()) {
      continue;
    }
    auto id = integer(entry[0]);
    auto namespace_ =
        folly::dynamic::array(std::move(entry[1]), std::move(entry[2]));
    // IDs hash a namespace's content, so one with other content under an
    // existing ID is a collision: its combinations would merge the wrong one
    if (auto existing = namespaces_.find(id);
        existing != namespaces_.end() && existing->second != namespace_) {
      LOG(ERROR) << "StyleX: two namespaces with different content share ID "
                 << id << "; the later one replaces the earlier";
    }
    namespaces_[id] = std::move(namespace_);
    if (entry.size() > 3 && entry[3].isNumber()) {
      slotCounts_[id] = static_cast<size_t>(integer(entry[3]));
    }
  }
}

folly::dynamic NativeStyleRegistry::combine(const folly::dynamic& ids) {
  std::vector<int64_t> list;
  std::string key = "c:";
  if (ids.isArray()) {
    for (const auto& id : ids) {
      if (!list.empty()) {
        key += ',';
      }
      list.push_back(id.isNumber() ? integer(id) : 0);
      key += std::to_string(list.back());
    }
  }
  auto handle = hash(key);
  std::lock_guard lock(mutex_);
  if (auto found = styles_.find(handle); found != styles_.end()) {
    return found->second->javaScript;
  }
  return combineLocked(handle, list)->javaScript;
}

std::shared_ptr<const CompiledStyle> NativeStyleRegistry::combineLocked(
    int64_t handle,
    const std::vector<int64_t>& ids) {
  std::vector<const folly::dynamic*> list;
  std::vector<std::pair<int64_t, size_t>> slots;
  for (auto id : ids) {
    auto found = namespaces_.find(id);
    if (found == namespaces_.end()) {
      LOG(ERROR) << "StyleX: no namespace registered as " << id
                 << "; its module did not register it";
      continue;
    }
    list.push_back(&found->second);
    if (auto count = slotCounts_.find(id); count != slotCounts_.end()) {
      slots.emplace_back(id, count->second);
    }
  }
  combinations_.erase(handle);
  return compileLocked(
      handle, nativestyle::mergeNamespaces(list), std::move(slots));
}

folly::dynamic NativeStyleRegistry::stats() {
  std::lock_guard lock(mutex_);
  for (auto it = remembered_.begin(); it != remembered_.end();) {
    it = it->second.props.expired() ? remembered_.erase(it) : std::next(it);
  }
  return folly::dynamic::object("namespaces", namespaces_.size())(
      "styles", styles_.size())("transient", transient_.size())(
      "live", CompiledStyle::live());
}

std::shared_ptr<const CompiledStyle> NativeStyleRegistry::transient(
    const folly::dynamic& payload) {
  constexpr size_t kTransientLimit = 256;
  const auto* items = payload.get_ptr("ns");
  if (items == nullptr || !items->isArray()) {
    return nullptr;
  }
  const auto* baseId = payload.get_ptr("b");
  const auto* box = payload.get_ptr("p");
  auto combination = std::string("t:") + folly::toJson(*items);
  auto handle = hash(
      combination + ":" +
      (baseId != nullptr ? folly::toJson(*baseId) : std::string()) + ":" +
      (box != nullptr ? folly::toJson(*box) : std::string()));
  std::lock_guard lock(mutex_);
  auto cached = [&](int64_t key) -> std::shared_ptr<const CompiledStyle> {
    auto found = transientIndex_.find(key);
    if (found == transientIndex_.end()) {
      return nullptr;
    }
    transient_.splice(transient_.begin(), transient_, found->second);
    return found->second->second;
  };
  auto keep = [&](int64_t key, std::shared_ptr<const CompiledStyle> style) {
    transient_.emplace_front(key, style);
    transientIndex_[key] = transient_.begin();
    if (transient_.size() > kTransientLimit) {
      transientIndex_.erase(transient_.back().first);
      transient_.pop_back();
    }
    return style;
  };
  if (auto found = cached(handle)) {
    return found;
  }
  // The combination itself, with its boxes, and then its box or its style
  // over the base
  auto combined = cached(hash(combination));
  if (combined == nullptr) {
    std::vector<const folly::dynamic*> list;
    std::vector<std::pair<int64_t, size_t>> slots;
    for (const auto& item : *items) {
      if (item.isArray()) {
        list.push_back(&item);
        continue;
      }
      auto id = item.isNumber() ? integer(item) : 0;
      auto found = namespaces_.find(id);
      if (found == namespaces_.end()) {
        LOG(ERROR) << "StyleX: no namespace registered as " << id;
        continue;
      }
      list.push_back(&found->second);
      if (auto count = slotCounts_.find(id); count != slotCounts_.end()) {
        slots.emplace_back(id, count->second);
      }
    }
    combined = keep(
        hash(combination),
        compileLocked(
            hash(combination),
            nativestyle::mergeNamespaces(list),
            std::move(slots),
            false));
  }
  if (box == nullptr && baseId == nullptr) {
    return combined;
  }
  std::shared_ptr<const CompiledStyle> source = combined;
  if (box != nullptr) {
    auto found = box->isString() ? combined->boxes.find(box->getString())
                                 : combined->boxes.end();
    if (found == combined->boxes.end()) {
      return nullptr;
    }
    source = found->second;
  }
  if (baseId == nullptr || !baseId->isNumber()) {
    return source;
  }
  auto base = bases_.find(integer(*baseId));
  if (base == bases_.end()) {
    return source;
  }
  return keep(handle, overBaseLocked(*source, handle, base->second));
}

std::shared_ptr<const CompiledStyle> NativeStyleRegistry::without(
    std::shared_ptr<const CompiledStyle> source,
    const folly::dynamic& names) {
  if (source == nullptr || !names.isArray() || names.empty()) {
    return source;
  }
  const auto handle =
      hash("o:" + std::to_string(source->handle) + ":" + folly::toJson(names));
  std::lock_guard lock(mutex_);
  if (auto found = styles_.find(handle); found != styles_.end()) {
    return found->second;
  }
  auto filtered = std::make_shared<CompiledStyle>();
  filtered->handle = handle;
  filtered->cacheable = source->cacheable;
  filtered->props = source->props;
  filtered->base = source->base;
  filtered->payload = source->payload;
  filtered->slots = source->slots;
  auto remove = [&](folly::dynamic* values) {
    if (values != nullptr && values->isObject()) {
      for (const auto& name : names) {
        if (name.isString()) {
          values->erase(name);
        }
      }
    }
  };
  remove(&filtered->props);
  if (filtered->payload.isObject()) {
    remove(filtered->payload.get_ptr("r"));
    if (auto* variants = filtered->payload.get_ptr("v");
        variants != nullptr && variants->isArray()) {
      for (auto& entry : *variants) {
        if (entry.isArray() && entry.size() == 2) {
          remove(&entry[1]);
        }
      }
    }
  }
  if (filtered->props == source->props &&
      filtered->payload == source->payload) {
    return source;
  }
  filtered->input = NativeStyle::parse(filtered->payload);
  if (filtered->cacheable) {
    styles_[handle] = filtered;
  }
  return filtered;
}

std::shared_ptr<CompiledStyle> NativeStyleRegistry::overBaseLocked(
    const CompiledStyle& source,
    int64_t handle,
    const folly::dynamic& base) const {
  auto compiled = std::make_shared<CompiledStyle>();
  compiled->handle = handle;
  compiled->cacheable = source.cacheable;
  compiled->props = source.props;
  compiled->input = source.input;
  compiled->payload = source.payload;
  compiled->slots = source.slots;
  compiled->boxes = source.boxes;
  compiled->javaScript = source.javaScript.isObject()
      ? source.javaScript
      : folly::dynamic::object();
  compiled->javaScript["h"] = handle;
  applyBaseLocked(*compiled, base);
  if (compiled->javaScript.size() == 1) {
    compiled->javaScript = handle;
  }
  return compiled;
}

void NativeStyleRegistry::applyBaseLocked(
    CompiledStyle& compiled,
    const folly::dynamic& base) const {
  folly::dynamic layered = base;
  for (const auto& [name, value] : compiled.props.items()) {
    layered[name] = value;
  }
  folly::dynamic medium = layered;
  addMediumBorders(medium);
  for (const auto& [name, value] : medium.items()) {
    if (layered.count(name) == 0) {
      compiled.props[name] = value;
    }
  }
  compiled.base = base;
  // The display of each layer, which picks the host component of an element
  // that is inline unless a style gives it a box: the style's wins over
  // React's, and React's over the base's
  if (!compiled.javaScript.isObject()) {
    compiled.javaScript = folly::dynamic::object("h", compiled.handle);
  }
  if (const auto* display = compiled.props.get_ptr("display");
      display != nullptr && display->isString()) {
    compiled.javaScript["display"] = *display;
  }
  if (const auto* display = base.get_ptr("display");
      display != nullptr && display->isString()) {
    compiled.javaScript["baseDisplay"] = *display;
  }
}

std::shared_ptr<const CompiledStyle> NativeStyleRegistry::compileLocked(
    int64_t handle,
    folly::dynamic merged,
    std::vector<std::pair<int64_t, size_t>> slots,
    bool store) {
  auto compiled = std::make_shared<CompiledStyle>();
  compiled->handle = handle;
  compiled->cacheable = store;
  compiled->slots = std::move(slots);
  folly::dynamic props =
      merged.count("style") != 0 && merged["style"].isObject()
      ? merged["style"]
      : folly::dynamic::object();
  for (const auto* name : {"placeholderTextColor", "selectionColor"}) {
    if (const auto* value = merged.get_ptr(name)) {
      props[name] = *value;
    }
  }
  compiled->props = nativestyle::finishProps(props);
  const auto* payload = merged.get_ptr("nativeStyle");
  if (payload != nullptr && payload->isObject()) {
    compiled->payload = *payload;
    compiled->input = NativeStyle::parse(*payload);
  }

  folly::dynamic descriptor = folly::dynamic::object();
  for (const auto& [name, which] :
       std::initializer_list<std::pair<const char*, const char*>>{
           {"$$before", "before"}, {"$$after", "after"}}) {
    const auto* box = merged.get_ptr(name);
    if (box == nullptr || !box->isObject()) {
      continue;
    }
    auto boxHandle = hash(boxKey(handle, which));
    auto boxStyle = std::make_shared<CompiledStyle>();
    boxStyle->handle = boxHandle;
    if (const auto* style = box->get_ptr("style");
        style != nullptr && style->isObject()) {
      boxStyle->props = nativestyle::finishProps(*style);
    }
    // Marked as generated: selectors do not count it among the children
    const auto* boxPayload = box->get_ptr("nativeStyle");
    folly::dynamic generated = boxPayload != nullptr && boxPayload->isObject()
        ? *boxPayload
        : folly::dynamic::object();
    generated["g"] = true;
    boxStyle->input = NativeStyle::parse(generated);
    boxStyle->javaScript = boxHandle;
    if (store) {
      styles_[boxHandle] = boxStyle;
    } else {
      boxStyle->cacheable = false;
      compiled->boxes[which] = boxStyle;
    }
    const auto* content = box->get_ptr("$$content");
    descriptor[which] = folly::dynamic::object("h", boxHandle)(
        "content", content != nullptr ? *content : folly::dynamic(nullptr));
  }
  if (payload != nullptr && answersPress(*payload)) {
    descriptor["press"] = true;
  }
  if (descriptor.empty()) {
    compiled->javaScript = handle;
  } else {
    descriptor["h"] = handle;
    compiled->javaScript = std::move(descriptor);
  }
  if (store) {
    styles_[handle] = compiled;
  }
  return compiled;
}

int64_t NativeStyleRegistry::addBase(
    const folly::dynamic& initial,
    const folly::dynamic& handles) {
  auto key =
      std::string("b:") + folly::toJson(initial) + ":" + folly::toJson(handles);
  auto id = hash(key);
  std::lock_guard lock(mutex_);
  if (bases_.count(id) != 0) {
    return id;
  }
  folly::dynamic props =
      initial.isObject() ? initial : folly::dynamic::object();
  if (handles.isArray()) {
    for (const auto& handle : handles) {
      if (!handle.isNumber()) {
        continue;
      }
      auto found = findLocked(integer(handle));
      if (found == nullptr) {
        continue;
      }
      for (const auto& [name, value] : found->props.items()) {
        props[name] = value;
      }
    }
  }
  bases_[id] = nativestyle::finishProps(props);
  return id;
}

folly::dynamic NativeStyleRegistry::element(int64_t handle, int64_t base) {
  auto id = hash(
      std::string("e:") + std::to_string(handle) + "," + std::to_string(base));
  std::lock_guard lock(mutex_);
  if (auto found = styles_.find(id); found != styles_.end()) {
    return found->second->javaScript;
  }
  auto source = findLocked(handle);
  auto baseProps = bases_.find(base);
  if (source == nullptr || baseProps == bases_.end()) {
    LOG(ERROR) << "StyleX: no style registered as " << handle << " or base "
               << base;
    return handle;
  }
  auto compiled = overBaseLocked(*source, id, baseProps->second);
  styles_[id] = compiled;
  return compiled->javaScript;
}

std::shared_ptr<const CompiledStyle> NativeStyleRegistry::find(int64_t handle) {
  std::lock_guard lock(mutex_);
  return findLocked(handle);
}

std::shared_ptr<const CompiledStyle> NativeStyleRegistry::findLocked(
    int64_t handle) {
  if (auto found = styles_.find(handle); found != styles_.end()) {
    return found->second;
  }
  // A static combination, or a pseudo-element box of one, which React
  // creates before the element that holds it
  auto combination = combinations_.find(handle);
  if (combination == combinations_.end()) {
    auto box = boxes_.find(handle);
    if (box == boxes_.end()) {
      return nullptr;
    }
    combination = combinations_.find(box->second);
    if (combination == combinations_.end()) {
      return nullptr;
    }
  }
  auto ids = combination->second;
  combineLocked(combination->first, ids);
  auto found = styles_.find(handle);
  return found != styles_.end() ? found->second : nullptr;
}

void NativeStyleRegistry::remember(
    const Props::Shared& props,
    std::shared_ptr<const CompiledStyle> compiled,
    folly::dynamic shadowed) {
  if (props == nullptr || compiled == nullptr) {
    return;
  }
  std::lock_guard lock(mutex_);
  remembered_[props.get()] = {
      props, {std::move(compiled), std::move(shadowed)}};
  if (remembered_.size() >= sweepAt_) {
    for (auto it = remembered_.begin(); it != remembered_.end();) {
      it = it->second.props.expired() ? remembered_.erase(it) : std::next(it);
    }
    sweepAt_ = std::max<size_t>(1024, remembered_.size() * 2);
  }
}

std::optional<NativeStyleRegistry::Origin> NativeStyleRegistry::originOf(
    const Props* props) {
  std::lock_guard lock(mutex_);
  auto found = remembered_.find(props);
  if (found == remembered_.end() || found->second.props.lock().get() != props) {
    return std::nullopt;
  }
  return found->second.origin;
}

} // namespace facebook::react

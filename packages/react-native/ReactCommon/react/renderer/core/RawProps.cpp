/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "RawProps.h"

#include <jsi/JSIDynamic.h>

#include <cxxreact/TraceSection.h>
#include <react/debug/react_native_assert.h>
#include <react/renderer/core/RawPropsParser.h>

namespace facebook::react {

/*
 * Creates an object with given `runtime` and `value`.
 */
RawProps::RawProps(jsi::Runtime& runtime, const jsi::Value& value) noexcept {
  if (value.isNull()) {
    mode_ = Mode::Empty;
    return;
  }

  mode_ = Mode::JSI;
  runtime_ = &runtime;
  value_ = jsi::Value(runtime, value);
}

/*
 * Creates an object with given `folly::dynamic` object.
 * Deprecated. Do not use.
 * We need this temporary, only because we have a callsite that does not have
 * a `jsi::Runtime` behind the data.
 */
RawProps::RawProps(folly::dynamic dynamic) noexcept {
  if (dynamic.isNull()) {
    mode_ = Mode::Empty;
    return;
  }

  mode_ = Mode::Dynamic;
  dynamic_ = std::move(dynamic);
}

RawProps::RawProps(const RawProps& other) noexcept
    : mode_(other.mode_),
      overlay_(other.overlay_),
      style_(other.style_),
      styleAdds_(other.styleAdds_),
      shadowed_(other.shadowed_),
      underlay_(other.underlay_),
      defaults_(other.defaults_) {
  if (mode_ == Mode::JSI) {
    runtime_ = other.runtime_;
    value_ = jsi::Value(*runtime_, other.value_);
  } else if (mode_ == Mode::Dynamic) {
    dynamic_ = other.dynamic_;
  }
}

void RawProps::parse(const RawPropsParser& parser) noexcept {
  react_native_assert(parser_ == nullptr && "A parser was already assigned.");
  parser_ = &parser;
  parser.preparse(*this);
}

/*
 * Deprecated. Do not use.
 * The support for explicit conversion to `folly::dynamic` is deprecated and
 * will be removed as soon Android implementation does not need it.
 */
RawProps::operator folly::dynamic() const {
  return toDynamic();
}

/*
 * Deprecated. Do not use.
 * The support for explicit conversion to `folly::dynamic` is deprecated and
 * will be removed as soon Android implementation does not need it.
 */
folly::dynamic RawProps::toDynamic(
    const std::function<bool(const std::string&)>& filterObjectKeys) const {
  if (overlay_.isObject() || style_.isObject() || underlay_.isObject() ||
      defaults_.isObject()) {
    auto result = toSourceDynamic(filterObjectKeys);
    auto keep = [&](const folly::dynamic& key) {
      return filterObjectKeys == nullptr || !filterObjectKeys(key.getString());
    };
    if (style_.isObject()) {
      for (const auto& [key, value] : style_.items()) {
        if (keep(key) && (styleAdds_ || result.count(key) != 0)) {
          result[key] = value;
        }
      }
    }
    for (const auto* layer : {&underlay_, &defaults_}) {
      if (!layer->isObject()) {
        continue;
      }
      for (const auto& [key, value] : layer->items()) {
        const auto* source = result.get_ptr(key);
        if (keep(key) &&
            (source == nullptr ? layer == &underlay_ : source->isNull())) {
          result[key] = value;
        }
      }
    }
    if (overlay_.isObject()) {
      for (const auto& [key, value] : overlay_.items()) {
        if (keep(key)) {
          result[key] = value;
        }
      }
    }
    return result;
  }
  return toSourceDynamic(filterObjectKeys);
}

folly::dynamic RawProps::toSourceDynamic(
    const std::function<bool(const std::string&)>& filterObjectKeys) const {
  switch (mode_) {
    case Mode::Empty:
      return folly::dynamic::object();
    case Mode::JSI: {
      if (filterObjectKeys != nullptr) {
        // We need to filter props
        return jsi::dynamicFromValue(
            *runtime_, value_, [&](const std::string& key) {
              if (filterObjectKeys) {
                return filterObjectKeys(key);
              }
              return false;
            });
      } else {
        // We don't need to filter, just include all props by default
        return jsi::dynamicFromValue(*runtime_, value_, nullptr);
      }
    }
    case Mode::Dynamic:
      return dynamic_;
  }
}

/*
 * Returns `true` if the object is empty.
 * Empty `RawProps` does not have any stored data.
 */
bool RawProps::isEmpty() const noexcept {
  return mode_ == Mode::Empty && (!overlay_.isObject() || overlay_.empty()) &&
      (!styleAdds_ || !style_.isObject() || style_.empty()) &&
      (!underlay_.isObject() || underlay_.empty());
}

std::optional<RawValue> RawProps::findUnparsed(const char* name) const {
  if (overlay_.isObject()) {
    if (auto value = overlay_.find(name); value != overlay_.items().end()) {
      return RawValue{value->second};
    }
  }
  if (style_.isObject()) {
    if (auto value = style_.find(name);
        value != style_.items().end() && (styleAdds_ || sourceHas(name))) {
      return RawValue{value->second};
    }
  }
  // A source null falls to the lower layers
  bool sourceIsNull = false;
  if (mode_ == Mode::JSI) {
    auto value = value_.asObject(*runtime_).getProperty(*runtime_, name);
    if (!value.isUndefined() && !value.isNull()) {
      return RawValue{*runtime_, std::move(value)};
    }
    sourceIsNull = value.isNull();
    if (sourceIsNull && !underlay_.isObject() && !defaults_.isObject()) {
      return RawValue{*runtime_, std::move(value)};
    }
  } else if (mode_ == Mode::Dynamic && dynamic_.isObject()) {
    auto value = dynamic_.find(name);
    if (value != dynamic_.items().end()) {
      if (!value->second.isNull()) {
        return RawValue{value->second};
      }
      sourceIsNull = true;
    }
  }
  if (underlay_.isObject()) {
    if (auto value = underlay_.find(name); value != underlay_.items().end()) {
      return RawValue{value->second};
    }
  }
  if (sourceIsNull) {
    if (defaults_.isObject()) {
      if (auto value = defaults_.find(name); value != defaults_.items().end()) {
        return RawValue{value->second};
      }
    }
    return RawValue{folly::dynamic(nullptr)};
  }
  return std::nullopt;
}

void RawProps::overlay(folly::dynamic values) noexcept {
  react_native_assert(parser_ == nullptr && "The props were already parsed.");
  if (!values.isObject() || values.empty()) {
    return;
  }
  if (!overlay_.isObject()) {
    overlay_ = std::move(values);
    return;
  }
  for (auto& [key, value] : values.items()) {
    overlay_[key] = std::move(value);
  }
}

void RawProps::style(
    folly::dynamic values,
    bool add,
    std::shared_ptr<folly::dynamic> shadowed) noexcept {
  react_native_assert(parser_ == nullptr && "The props were already parsed.");
  style_ = std::move(values);
  styleAdds_ = add;
  shadowed_ = std::move(shadowed);
}

bool RawProps::sourceHas(const char* name) const {
  if (mode_ == Mode::JSI) {
    return value_.asObject(*runtime_).hasProperty(*runtime_, name);
  }
  return mode_ == Mode::Dynamic && dynamic_.isObject() &&
      dynamic_.count(name) != 0;
}

void RawProps::defaults(folly::dynamic values) noexcept {
  react_native_assert(parser_ == nullptr && "The props were already parsed.");
  if (values.isObject() && !values.empty()) {
    defaults_ = std::move(values);
  }
}

void RawProps::underlay(folly::dynamic values) noexcept {
  react_native_assert(parser_ == nullptr && "The props were already parsed.");
  if (!values.isObject() || values.empty()) {
    return;
  }
  if (!underlay_.isObject()) {
    underlay_ = std::move(values);
    return;
  }
  for (auto& [key, value] : values.items()) {
    underlay_[key] = std::move(value);
  }
}

bool RawProps::hasOnly(const char* name) const {
  if (mode_ == Mode::JSI) {
    auto object = value_.asObject(*runtime_);
    auto names = object.getPropertyNames(*runtime_);
    return names.size(*runtime_) == 1 &&
        names.getValueAtIndex(*runtime_, 0)
            .getString(*runtime_)
            .utf8(*runtime_) == name;
  }
  return mode_ == Mode::Dynamic && dynamic_.isObject() &&
      dynamic_.size() == 1 && dynamic_.count(name) != 0;
}

bool RawProps::has(const char* name) const {
  if ((overlay_.isObject() && overlay_.count(name) != 0) ||
      (underlay_.isObject() && underlay_.count(name) != 0) ||
      (defaults_.isObject() && defaults_.count(name) != 0 && sourceHas(name)) ||
      (styleAdds_ && style_.isObject() && style_.count(name) != 0)) {
    return true;
  }
  return sourceHas(name);
}

/*
 * Returns a const unowning pointer to `RawValue` of a prop with a given name.
 * Returns `nullptr` if a prop with the given name does not exist.
 */
const RawValue* RawProps::at(RawPropName name) const noexcept {
  react_native_assert(
      parser_ &&
      "The object is not parsed. `parse` must be called before `at`.");
  return parser_->at(*this, name.view(), /* copyKey */ false);
}

const RawValue* RawProps::atRuntime(std::string_view name) const noexcept {
  react_native_assert(
      parser_ &&
      "The object is not parsed. `parse` must be called before `atRuntime`.");
  return parser_->at(*this, name, /* copyKey */ true);
}

const RawValue* RawProps::at(
    const char* name,
    const char* prefix,
    const char* suffix) const noexcept {
  if (prefix == nullptr && suffix == nullptr) {
    return atRuntime(name);
  }

  std::string concatenated;
  if (prefix != nullptr) {
    concatenated += prefix;
  }
  concatenated += name;
  if (suffix != nullptr) {
    concatenated += suffix;
  }
  return atRuntime(concatenated);
}

} // namespace facebook::react

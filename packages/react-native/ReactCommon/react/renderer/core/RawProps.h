/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <react/cxxstableapi/UmbrellaGuard.h>

#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

#include <folly/dynamic.h>
#include <jsi/JSIDynamic.h>
#include <jsi/jsi.h>
#include <react/renderer/core/PropsParserContext.h>
#include <react/renderer/core/RawPropsPrimitives.h>
#include <react/renderer/core/RawValue.h>
#include <vector>

namespace facebook::react {

class RawPropsParser;

// A classic prop name backed by a string literal or static constexpr array.
// Immediate construction rejects arrays whose addresses cannot escape constant
// evaluation and determines the length at the call site.
class RawPropName final {
 public:
  template <std::size_t Size>
  consteval RawPropName(const char (&name)[Size]) : name_(name, Size)
  {
    name_ = name_.substr(0, name_.find('\0'));
  }

  constexpr std::string_view view() const noexcept
  {
    return name_;
  }

 private:
  std::string_view name_;
};

/*
 * `RawProps` represents an untyped map of props comes from JavaScript side.
 * `RawProps` stores JSI (or `folly::dynamic`) primitives inside and abstract
 * them as `RawValue` objects.
 * `RawProps` is NOT a thread-safe type nor long-living type.
 * The caller must not store values of this type.
 * The class is practically a wrapper around a `jsi::Value and `jsi::Runtime`
 * pair (or folly::dynamic) preventing direct access to it and inefficient
 * misuse. Not copyable, not moveable.
 */
class RawProps final {
 public:
  /*
   * Mode
   * Represents the type of source data.
   */
  enum class Mode { Empty, JSI, Dynamic };

  /*
   * Creates empty RawProps objects.
   */
  RawProps() : mode_(Mode::Empty) {}

  /*
   * Creates an object with given `runtime` and `value`.
   */
  RawProps(jsi::Runtime &runtime, const jsi::Value &value) noexcept;

  explicit RawProps(const RawProps &other) noexcept;
  RawProps(RawProps &&other) noexcept = default;

  RawProps &operator=(const RawProps &other) noexcept = delete;
  RawProps &operator=(RawProps &&other) noexcept = delete;

  /*
   * Creates an object with given `folly::dynamic` object.
   * Deprecated. Do not use.
   * We need this temporary, only because we have a callsite that does not have
   * a `jsi::Runtime` behind the data.
   */
  explicit RawProps(folly::dynamic dynamic) noexcept;

  void parse(const RawPropsParser &parser) noexcept;

  /*
   * Deprecated. Do not use.
   * The support for explicit conversion to `folly::dynamic` is deprecated and
   * will be removed as soon Android implementation does not need it.
   */
  explicit operator folly::dynamic() const;

  /*
   * Deprecated. Do not use.
   * The support for explicit conversion to `folly::dynamic` is deprecated and
   * will be removed as soon Android implementation does not need it.
   */
  folly::dynamic toDynamic(const std::function<bool(const std::string &)> &filterObjectKeys = nullptr) const;

  // The pointer is valid while this RawProps owns its dynamic source.
  const folly::dynamic *getDynamic() const noexcept
  {
    return mode_ == Mode::Dynamic ? &dynamic_ : nullptr;
  }

  bool hasLayers() const noexcept
  {
    return overlay_.isObject() || underlay_.isObject() ||
        style_.isObject() || defaults_.isObject();
  }

  jsi::Runtime *getRuntime() const noexcept
  {
    return mode_ == Mode::JSI ? runtime_ : nullptr;
  }

  /*
   * Returns `true` if the object is empty.
   * Empty `RawProps` does not have any stored data.
   */
  bool isEmpty() const noexcept;

  // Reads one property as parsing would, through the layers, without a
  // component's parser
  std::optional<RawValue> findUnparsed(const char *name) const;

  /*
   * Sets values (an object) that parsing reads after the source's, each
   * replacing the source's value of the same name. The source object is not
   * changed. Only an unparsed `RawProps` takes them.
   */
  void overlay(folly::dynamic values) noexcept;

  /*
   * Sets a style's props (an object), which parsing reads over the source's:
   * each replaces the source's value of the same name and, when `add`, stands
   * where the source has none. When the props are parsed, the source's values
   * they replace go into `shadowed` (an object), by name. The overlay's values
   * win over them. Only an unparsed `RawProps` takes them.
   */
  void style(
      folly::dynamic values,
      bool add,
      std::shared_ptr<folly::dynamic> shadowed) noexcept;

  /*
   * Sets values (an object) that parsing reads where neither the source nor
   * the style has one of the same name, or the source's is null. The source
   * object is not changed. Only an unparsed `RawProps` takes them.
   */
  void underlay(folly::dynamic values) noexcept;

  /*
   * Sets values (an object) that parsing reads where the source's is null:
   * what a prop the source stops setting returns to. Only an unparsed
   * `RawProps` takes them.
   */
  void defaults(folly::dynamic values) noexcept;

  // Whether any of the layers has a value, `null` included, for `name`
  bool has(const char *name) const;

  // Whether `name` is the source's only prop, without parsing it
  bool hasOnly(const char *name) const;

  /*
   * Returns `true` if `parse()` encountered any key not registered with the
   * `RawPropsParser` (for example `aria-*`, `id`, or `tabIndex`).
   */
  bool hasUnparsedKeys() const noexcept
  {
    return hasUnparsedKeys_;
  }

  /*
   * Returns a const unowning pointer to `RawValue` of a prop with a given name.
   * Returns `nullptr` if a prop with the given name does not exist.
   */
  const RawValue *at(RawPropName name) const noexcept;

  // Looks up a name composed at runtime. The name must also be requested while
  // preparing the parser, which copies its bytes so they need only live through
  // the call.
  const RawValue *atRuntime(std::string_view name) const noexcept;

  // Compatibility for callers that still pass prefix and suffix separately.
  const RawValue *at(const char *name, const char *prefix, const char *suffix) const noexcept;

  /*
   * Iterates the underlying source object and invokes `fn(name, value)` for
   * each entry, in source order. Skips parsing — does NOT require a prior
   * `parse(parser)` call. For `Mode::JSI` this walks the JSI object in-place
   * (no `folly::dynamic` materialization). For `Mode::Dynamic` it walks
   * `dynamic_.items()`. For `Mode::Empty` it is a no-op.
   *
   * The callback signature is either `void(std::string_view name, const RawValue &value)`
   * or `bool(std::string_view name, const RawValue &value)` (returning `false` stops
   * iteration early). The view points into storage owned by `forEachItem` for the
   * duration of the call and is null-terminated (i.e. `name.data()` is a valid C string).
   */
  template <typename Fn>
  void forEachItem(Fn fn) const
  {
    auto visit = [&](std::string_view name, const RawValue &value) {
      if constexpr (std::is_same_v<std::invoke_result_t<Fn, std::string_view, const RawValue &>, bool>) {
        return fn(name, value);
      } else {
        fn(name, value);
        return true;
      }
    };
    // The underlay first, so the other layers' values of the same name win
    if (underlay_.isObject()) {
      for (const auto &pair : underlay_.items()) {
        if (!visit(std::string_view{pair.first.getString()}, RawValue{pair.second})) {
          return;
        }
      }
    }
    // The style's value in place of the source's, recording the source's;
    // a lower layer's in place of a source null
    auto find = [](const folly::dynamic &layer, std::string_view name) -> const folly::dynamic * {
      if (!layer.isObject()) {
        return nullptr;
      }
      auto found = layer.find(name);
      return found != layer.items().end() ? &found->second : nullptr;
    };
    auto replace = [&](std::string_view name, const RawValue &source, bool isNull) -> const folly::dynamic * {
      if (const auto *value = find(style_, name)) {
        if (shadowed_ != nullptr) {
          if (!shadowed_->isObject()) {
            *shadowed_ = folly::dynamic::object();
          }
          (*shadowed_)[name] = static_cast<folly::dynamic>(source);
        }
        return value;
      }
      if (isNull) {
        if (const auto *value = find(underlay_, name)) {
          return value;
        }
        return find(defaults_, name);
      }
      return nullptr;
    };
    switch (mode_) {
      case Mode::Empty:
        break;
      case Mode::JSI: {
        auto object = value_.asObject(*runtime_);
        auto names = object.getPropertyNames(*runtime_);
        auto count = names.size(*runtime_);
        for (size_t i = 0; i < count; ++i) {
          auto name = names.getValueAtIndex(*runtime_, i).getString(*runtime_);
          auto propValue = object.getProperty(*runtime_, name);
          auto nameUtf8 = name.utf8(*runtime_);
          RawValue source{*runtime_, std::move(propValue)};
          if (const auto *value = replace(nameUtf8, source, !source.hasValue())) {
            if (!visit(std::string_view{nameUtf8}, RawValue{*value})) {
              return;
            }
            continue;
          }
          if (!visit(std::string_view{nameUtf8}, source)) {
            return;
          }
        }
        break;
      }
      case Mode::Dynamic:
        for (const auto &pair : dynamic_.items()) {
          const auto *value = replace(pair.first.getString(), RawValue{pair.second}, pair.second.isNull());
          if (!visit(std::string_view{pair.first.getString()}, RawValue{value != nullptr ? *value : pair.second})) {
            return;
          }
        }
        break;
      default:
        break;
    }
    if (style_.isObject() && styleAdds_) {
      for (const auto &pair : style_.items()) {
        if (!sourceHas(pair.first.getString().c_str())) {
          if (!visit(std::string_view{pair.first.getString()}, RawValue{pair.second})) {
            return;
          }
        }
      }
    }
    if (overlay_.isObject()) {
      for (const auto &pair : overlay_.items()) {
        if (!visit(std::string_view{pair.first.getString()}, RawValue{pair.second})) {
          return;
        }
      }
    }
  }

 private:
  friend class RawPropsParser;

  folly::dynamic toSourceDynamic(const std::function<bool(const std::string &)> &filterObjectKeys) const;
  bool sourceHas(const char *name) const;

  mutable const RawPropsParser *parser_{nullptr};

  /*
   * Source artefacts:
   */

  // Mode
  Mode mode_;

  // Case 1: Source data is represented as `jsi::Object`.
  jsi::Runtime *runtime_{};
  jsi::Value value_;

  // Case 2: Source data is represented as `folly::dynamic`.
  folly::dynamic dynamic_;

  // Values parsed after the source's, an object or null
  folly::dynamic overlay_;
  // A style's props parsed over the source's, an object or null; whether they
  // also stand where the source has none; and where the source's values they
  // replace go
  folly::dynamic style_;
  bool styleAdds_{false};
  std::shared_ptr<folly::dynamic> shadowed_;
  // Values parsed where no other layer has one or the source's is null, and
  // values parsed only where the source's is null; objects or null
  folly::dynamic underlay_;
  folly::dynamic defaults_;

  /*
   * The index of a prop value that was evaluated on the previous iterations of
   * calling `at()`.
   */
  mutable int keyIndexCursor_{0};

  /*
   * Parsed artefacts:
   * To be used by `RawPropParser`.
   */
  mutable std::vector<RawPropsValueIndex> keyIndexToValueIndex_;
  mutable std::vector<RawValue> values_;
  mutable bool hasUnparsedKeys_{false};
};

/*
 * Once called, props will be filtered out during conversion to
 * folly::dynamic. folly::dynamic conversion is only used on Android and props
 * specific to Yoga do not need to be send over JNI to Android.
 * This is a performance optimisation to minimise traffic between C++ and
 * Java.
 */
template <typename T>
concept RawPropsFilterable = requires(RawProps &rawProps) {
  { T::filterRawProps(rawProps) } -> std::same_as<void>;
};

} // namespace facebook::react

/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "RawPropsParser.h"

#include <react/debug/react_native_assert.h>
#include <react/renderer/core/RawProps.h>

#include <glog/logging.h>

namespace facebook::react {

namespace {

// Same as `a == b`. Props constructors pass the same string literal for a key
// on every parse, so `a` usually points to the characters stored for that key
// when the parser was prepared; comparing the pointers first skips `memcmp`.
inline bool keysEqual(std::string_view a, std::string_view b) noexcept {
  return a.data() == b.data() ? a.size() == b.size() : a == b;
}

} // namespace

// During parser initialization, Props structs are used to parse
// "fake"/empty objects, and `at` is called repeatedly which tells us
// which props are accessed during parsing, and in which order.
const RawValue* RawPropsParser::at(
    const RawProps& rawProps,
    std::string_view key,
    bool copyKey) const noexcept {
  if (!ready_) [[unlikely]] {
    // Check against the same key being inserted more than once.
    // This happens commonly with nested Props structs, where the higher-level
    // struct may access all fields, and then the nested Props struct may
    // access fields a second (or third, etc) time.
    // Without this, multiple entries will be created for the same key, but
    // only the first access of the key will return a sensible value.
    // The complexity of this is (n + (n - 1) + (n - 2) + ... + (n - (n - 1) +
    // 1))) or n*n - (1/2)(n*(n+1)). If there are 100 props, this will result in
    // 4950 lookups and equality checks on initialization of the parser, which
    // happens exactly once per component.
    size_t size = keys_.size();
    for (size_t i = 0; i < size; i++) {
      if (keys_[i] == key) {
        return nullptr;
      }
    }
    // This is not thread-safe part; this happens only during initialization of
    // a `ComponentDescriptor` where it is actually safe.
    if (copyKey) {
      ownedKeys_.push_back(std::make_shared<const std::string>(key));
      key = *ownedKeys_.back();
    }
    keys_.push_back(key);
    react_native_assert(size < std::numeric_limits<RawPropsValueIndex>::max());
    nameToIndex_.insert(key, static_cast<RawPropsValueIndex>(size));
    return nullptr;
  }

  // Normally, keys are looked up in-order. For performance we can simply
  // increment this key counter, and if the key is equal to the key at the next
  // index, there's no need to do any lookups. However, it's possible for keys
  // to be accessed out-of-order or multiple times, in which case we find the
  // key's index in `nameToIndex_` and continue from there.
  rawProps.keyIndexCursor_++;

  if (static_cast<size_t>(rawProps.keyIndexCursor_) >= keys_.size())
      [[unlikely]] {
    if (keys_.empty()) {
      return nullptr;
    }
    rawProps.keyIndexCursor_ = 0;
  }

  if (!keysEqual(key, keys_[rawProps.keyIndexCursor_])) {
    auto keyIndex = nameToIndex_.at(key);

    if (keyIndex == kRawPropsValueIndexEmpty) [[unlikely]] {
#ifdef REACT_NATIVE_DEBUG
      LOG(ERROR)
          << "Looked up property name which was not seen when preparing: "
          << key;
#endif
      return nullptr;
    }

    rawProps.keyIndexCursor_ = keyIndex;
  }

  auto valueIndex = rawProps.keyIndexToValueIndex_[rawProps.keyIndexCursor_];
  return valueIndex == kRawPropsValueIndexEmpty ? nullptr
                                                : &rawProps.values_[valueIndex];
}

void RawPropsParser::postPrepare() noexcept {
  ready_ = true;
  nameToIndex_.reindex();
}

void RawPropsParser::preparse(const RawProps& rawProps) const noexcept {
  const size_t keyCount = keys_.size();
  rawProps.keyIndexToValueIndex_.resize(keyCount, kRawPropsValueIndexEmpty);
  rawProps.hasUnparsedKeys_ = false;

  // Resetting the cursor, the next increment will give `0`.
  rawProps.keyIndexCursor_ = static_cast<int>(keyCount - 1);

  // If the Props constructor doesn't use ::at at all, we might be
  // able to skip this entirely (in those cases, the Props struct probably
  // uses setProp instead).
  if (keyCount == 0) {
    return;
  }

  auto valueIndex = RawPropsValueIndex{0};
  switch (rawProps.mode_) {
    case RawProps::Mode::Empty:
      break;

    case RawProps::Mode::JSI: {
      auto& runtime = *rawProps.runtime_;
      if (!rawProps.value_.isObject()) {
        LOG(ERROR) << "Preparse props: rawProps value is not object";
      }
      react_native_assert(rawProps.value_.isObject());
      auto object = rawProps.value_.asObject(runtime);

      auto names = object.getPropertyNames(runtime);
      auto count = names.size(runtime);

      for (size_t i = 0; i < count; i++) {
        auto nameValue = names.getValueAtIndex(runtime, i).getString(runtime);
        auto name = nameValue.utf8(runtime);
        auto keyIndex = nameToIndex_.at(name);

        if (keyIndex == kRawPropsValueIndexEmpty) {
          rawProps.hasUnparsedKeys_ = true;
          continue;
        }

        rawProps.keyIndexToValueIndex_[keyIndex] = valueIndex;

        auto value = object.getProperty(runtime, nameValue);
        rawProps.values_.emplace_back(runtime, std::move(value));
        valueIndex++;
      }

      break;
    }

    case RawProps::Mode::Dynamic: {
      const auto& dynamic = rawProps.dynamic_;

      for (const auto& pair : dynamic.items()) {
        auto name = pair.first.getString();

        auto keyIndex = nameToIndex_.at(name);

        if (keyIndex == kRawPropsValueIndexEmpty) {
          rawProps.hasUnparsedKeys_ = true;
          continue;
        }

        rawProps.keyIndexToValueIndex_[keyIndex] = valueIndex;
        rawProps.values_.emplace_back(pair.second);
        valueIndex++;
      }
      break;
    }
  }

  // The style's values replace the source's, whose values go to `shadowed`,
  // and stand where the source has none when the style adds them
  if (rawProps.style_.isObject()) {
    for (const auto& pair : rawProps.style_.items()) {
      auto keyIndex = nameToIndex_.at(pair.first.getString());
      if (keyIndex == kRawPropsValueIndexEmpty) {
        rawProps.hasUnparsedKeys_ = true;
        continue;
      }
      auto& slot = rawProps.keyIndexToValueIndex_[keyIndex];
      if (slot != kRawPropsValueIndexEmpty) {
        if (rawProps.shadowed_ != nullptr) {
          if (!rawProps.shadowed_->isObject()) {
            *rawProps.shadowed_ = folly::dynamic::object();
          }
          (*rawProps.shadowed_)[pair.first] =
              static_cast<folly::dynamic>(rawProps.values_[slot]);
        }
        rawProps.values_[slot] = RawValue{pair.second};
        continue;
      }
      if (!rawProps.styleAdds_) {
        continue;
      }
      slot = valueIndex;
      rawProps.values_.emplace_back(pair.second);
      valueIndex++;
    }
  }

  // The defaults' values stand where the source's is null
  if (rawProps.defaults_.isObject()) {
    for (const auto& pair : rawProps.defaults_.items()) {
      auto keyIndex = nameToIndex_.at(pair.first.getString());
      if (keyIndex == kRawPropsValueIndexEmpty) {
        rawProps.hasUnparsedKeys_ = true;
        continue;
      }
      auto slot = rawProps.keyIndexToValueIndex_[keyIndex];
      if (slot != kRawPropsValueIndexEmpty &&
          !rawProps.values_[slot].hasValue()) {
        rawProps.values_[slot] = RawValue{pair.second};
      }
    }
  }

  // The underlay's values stand where no other layer has one, or the
  // source's is null; over the defaults'
  if (rawProps.underlay_.isObject()) {
    for (const auto& pair : rawProps.underlay_.items()) {
      auto keyIndex = nameToIndex_.at(pair.first.getString());
      if (keyIndex == kRawPropsValueIndexEmpty) {
        rawProps.hasUnparsedKeys_ = true;
        continue;
      }
      auto& slot = rawProps.keyIndexToValueIndex_[keyIndex];
      if (slot != kRawPropsValueIndexEmpty) {
        if (!rawProps.values_[slot].hasValue()) {
          rawProps.values_[slot] = RawValue{pair.second};
        }
        continue;
      }
      slot = valueIndex;
      rawProps.values_.emplace_back(pair.second);
      valueIndex++;
    }
  }

  // The overlay's values replace the source's of the same name
  if (rawProps.overlay_.isObject()) {
    for (const auto& pair : rawProps.overlay_.items()) {
      auto keyIndex = nameToIndex_.at(pair.first.getString());
      if (keyIndex == kRawPropsValueIndexEmpty) {
        rawProps.hasUnparsedKeys_ = true;
        continue;
      }
      auto& slot = rawProps.keyIndexToValueIndex_[keyIndex];
      if (slot != kRawPropsValueIndexEmpty) {
        rawProps.values_[slot] = RawValue{pair.second};
        continue;
      }
      slot = valueIndex;
      rawProps.values_.emplace_back(pair.second);
      valueIndex++;
    }
  }
}

} // namespace facebook::react

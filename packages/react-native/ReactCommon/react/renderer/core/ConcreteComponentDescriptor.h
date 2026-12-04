/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <react/cxxstableapi/UmbrellaGuard.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include <folly/container/F14Map.h>

#include <React/Debug.h>
#include <React/Graphics.h>
#include <react/featureflags/ReactNativePublicFeatureFlags.h>
#include <react/renderer/core/ComponentDescriptor.h>
#include <react/renderer/core/EventDispatcher.h>
#include <react/renderer/core/Props.h>
#include <react/renderer/core/PropsParserContext.h>
#include <react/renderer/core/ShadowNode.h>
#include <react/renderer/core/ShadowNodeFragment.h>
#include <react/renderer/core/State.h>

namespace facebook::react {

/*
 * Default template-based implementation of ComponentDescriptor.
 * Use your `ShadowNode` type as a template argument and override any methods
 * if necessary.
 */
template <typename ShadowNodeT>
class ConcreteComponentDescriptor : public ComponentDescriptor {
  static_assert(std::is_base_of<ShadowNode, ShadowNodeT>::value, "ShadowNodeT must be a descendant of ShadowNode");

  using SharedShadowNodeT = std::shared_ptr<const ShadowNodeT>;

 public:
  using ConcreteShadowNode = ShadowNodeT;
  using ConcreteProps = typename ShadowNodeT::ConcreteProps;
  using SharedConcreteProps = typename ShadowNodeT::SharedConcreteProps;
  using ConcreteEventEmitter = typename ShadowNodeT::ConcreteEventEmitter;
  using SharedConcreteEventEmitter = typename ShadowNodeT::SharedConcreteEventEmitter;
  using ConcreteState = typename ShadowNodeT::ConcreteState;
  using ConcreteStateData = typename ShadowNodeT::ConcreteState::Data;

  explicit ConcreteComponentDescriptor(
      const ComponentDescriptorParameters &parameters,
      RawPropsParser &&rawPropsParser = {})
      : ComponentDescriptor(parameters, std::move(rawPropsParser))
  {
    // The parser's `keys_` / `nameToIndex_` are only consumed by
    // `RawProps::at()`, which is reached exclusively through the classic
    // per-field `convertRawProp` path. When `ConcreteProps` opts into the
    // iterator-setter path and the runtime flag is on, `parse()` is never
    // called, so the O(n²) preparation here is wasted. Skip it.
    if constexpr (HasIteratorSetterCtor<ConcreteProps>) {
      if (!ReactNativeFeatureFlags_DO_NOT_USE::enableCppPropsIteratorSetter()) {
        rawPropsParser_.prepare<ConcreteProps>();
      }
    } else {
      rawPropsParser_.prepare<ConcreteProps>();
    }
  }

  ComponentHandle getComponentHandle() const override
  {
    return ShadowNodeT::Handle();
  }

  ComponentName getComponentName() const override
  {
    return ShadowNodeT::Name();
  }

  ShadowNodeTraits getTraits() const override
  {
    return ShadowNodeT::BaseTraits();
  }

  std::shared_ptr<ShadowNode> createShadowNode(
      const ShadowNodeFragment &fragment,
      const ShadowNodeFamily::Shared &family) const override
  {
    auto shadowNode = std::make_shared<ShadowNodeT>(fragment, family, getTraits());

    adopt(*shadowNode);

    return shadowNode;
  }

  std::shared_ptr<ShadowNode> cloneShadowNode(const ShadowNode &sourceShadowNode, const ShadowNodeFragment &fragment)
      const override
  {
    auto shadowNode = std::make_shared<ShadowNodeT>(sourceShadowNode, fragment);
    shadowNode->completeClone(sourceShadowNode, fragment);
    sourceShadowNode.transferRuntimeShadowNodeReference(shadowNode, fragment);

    adopt(*shadowNode);
    return shadowNode;
  }

  void appendChild(
      const std::shared_ptr<const ShadowNode> &parentShadowNode,
      const std::shared_ptr<const ShadowNode> &childShadowNode) const override
  {
    auto &concreteParentShadowNode = static_cast<const ShadowNodeT &>(*parentShadowNode);
    const_cast<ShadowNodeT &>(concreteParentShadowNode).appendChild(childShadowNode);
  }

  virtual Props::Shared cloneProps(const PropsParserContext &context, const Props::Shared &props, RawProps rawProps)
      const override
  {
    // Optimization:
    // Quite often nodes are constructed with default/empty props: the base
    // `props` object is `null` (there no base because it's not cloning) and the
    // `rawProps` is empty. In this case, we can return the default props object
    // of a concrete type entirely bypassing parsing.
    if (!props && rawProps.isEmpty()) {
      return ShadowNodeT::defaultSharedProps();
    }

    if constexpr (RawPropsFilterable<ShadowNodeT>) {
      ShadowNodeT::filterRawProps(rawProps);
    }

    // Two construction paths:
    //  - Iterator-setter (only available when `ConcreteProps` satisfies
    //    `HasIteratorSetterCtor` AND the runtime flag is on): copy-construct
    //    from sourceProps, then walk rawProps in-place via `forEachItem` and
    //    route each entry through `setProp`. Skips both
    //    `RawProps::parse(parser)` and the `folly::dynamic` materialization
    //    that the legacy path needed.
    //  - Classic (the fallback for any `ConcreteProps` that doesn't opt in,
    //    and the only path when the flag is off): parse + per-field
    //    `convertRawProp` via the 3-arg ctor.
    constexpr bool kSupportsIteratorSetter = HasIteratorSetterCtor<ConcreteProps>;
    const bool useIteratorSetter =
        kSupportsIteratorSetter && ReactNativeFeatureFlags_DO_NOT_USE::enableCppPropsIteratorSetter();

    // When creating fresh Props (no sourceProps), attempt to share an identical
    // immutable Props instance across nodes with the same primitive RawProps
    // payload and surfaceId. Small Props types (e.g. raw text leaves with
    // mostly unique payloads), objects, arrays, NaNs, and payloads exceeding
    // kMaxSharingKeyBytes skip sharing.
    constexpr bool kWorthSharing = sizeof(ConcreteProps) >= 256;
    constexpr size_t kMaxSharingKeyBytes = 512;
    constexpr size_t kMaxSharedPropsEntries = 4096;
    constexpr size_t kKeyHeaderSize = sizeof(SurfaceId) + sizeof(char);
    // Layered props can carry native style state and observable shadowed values.
    const bool tryShare = kWorthSharing && !props &&
        ReactNativeFeatureFlags_DO_NOT_USE::enableSharedIdenticalProps() &&
        !rawProps.hasLayers();

    thread_local std::string tlsKeyBuf;
    thread_local bool tlsKeyInUse = false;
    std::string localKeyBuf;
    const bool usingTls = tryShare && !tlsKeyInUse;
    if (usingTls) {
      tlsKeyInUse = true;
    }
    struct TlsKeyGuard {
      bool active;
      ~TlsKeyGuard()
      {
        if (active) {
          tlsKeyInUse = false;
        }
      }
    } tlsKeyGuard{usingTls};
    std::string &keyBuf = usingTls ? tlsKeyBuf : localKeyBuf;
    auto *runtime = tryShare ? rawProps.getRuntime() : nullptr;

    auto replayKeyToProps = [&](auto &targetProps, size_t endPos) {
      const char *data = keyBuf.data();
      size_t pos = kKeyHeaderSize;
      while (pos < endPos) {
        uint32_t nameLen = 0;
        std::memcpy(&nameLen, data + pos, sizeof(nameLen));
        pos += sizeof(nameLen);
        const char *namePtr = data + pos;
        std::string_view nameSv{namePtr, nameLen};
        pos += nameLen + 1;
        const char tag = data[pos++];
        switch (tag) {
          case 'N':
            targetProps.setProp(context, RAW_PROPS_KEY_HASH(nameSv), namePtr, RawValue{});
            break;
          case 'B': {
            const bool b = data[pos++] != '\0';
            targetProps.setProp(context, RAW_PROPS_KEY_HASH(nameSv), namePtr, RawValue{folly::dynamic(b)});
            break;
          }
          case 'D': {
            double d = 0.0;
            std::memcpy(&d, data + pos, sizeof(d));
            pos += sizeof(d);
            if (runtime != nullptr) {
              targetProps.setProp(context, RAW_PROPS_KEY_HASH(nameSv), namePtr, RawValue{*runtime, jsi::Value(d)});
            } else {
              targetProps.setProp(context, RAW_PROPS_KEY_HASH(nameSv), namePtr, RawValue{folly::dynamic(d)});
            }
            break;
          }
          case 'I': {
            int64_t integer = 0;
            std::memcpy(&integer, data + pos, sizeof(integer));
            pos += sizeof(integer);
            targetProps.setProp(context, RAW_PROPS_KEY_HASH(nameSv), namePtr, RawValue{folly::dynamic(integer)});
            break;
          }
          case 'S': {
            uint32_t strLen = 0;
            std::memcpy(&strLen, data + pos, sizeof(strLen));
            pos += sizeof(strLen);
            targetProps.setProp(
                context,
                RAW_PROPS_KEY_HASH(nameSv),
                namePtr,
                RawValue{folly::dynamic(std::string(data + pos, strLen))});
            pos += strLen;
            break;
          }
          default:
            break;
        }
      }
    };

    std::shared_ptr<ConcreteProps> shadowNodeProps;
    bool shareable = false;
    bool populatedDuringScan = false;
    if (tryShare) {
      keyBuf.clear();
      const SurfaceId surfaceId = context.surfaceId;
      keyBuf.append(reinterpret_cast<const char *>(&surfaceId), sizeof(surfaceId));
      keyBuf.push_back(runtime != nullptr ? 'J' : 'F');
      shareable = true;
      rawProps.forEachItem([&](std::string_view name, const RawValue &value) -> bool {
        if (!shareable) {
          if constexpr (kSupportsIteratorSetter) {
            shadowNodeProps->setProp(context, RAW_PROPS_KEY_HASH(name), name.data(), value);
          }
          return true;
        }

        const size_t entryStart = keyBuf.size();
        auto bailOut = [&]() -> bool {
          shareable = false;
          if constexpr (kSupportsIteratorSetter) {
            if (useIteratorSetter) {
              shadowNodeProps = ShadowNodeT::Props(props);
              replayKeyToProps(*shadowNodeProps, entryStart);
              shadowNodeProps->setProp(context, RAW_PROPS_KEY_HASH(name), name.data(), value);
              populatedDuringScan = true;
              return true;
            }
          }
          return false;
        };

        if (name.size() > kMaxSharingKeyBytes ||
            entryStart + sizeof(uint32_t) + name.size() + 2 > kMaxSharingKeyBytes) {
          return bailOut();
        }
        const auto nameLen = static_cast<uint32_t>(name.size());
        keyBuf.append(reinterpret_cast<const char *>(&nameLen), sizeof(nameLen));
        keyBuf.append(name.data(), name.size());
        keyBuf.push_back('\0');
        if (!value.hasValue()) {
          keyBuf.push_back('N');
          return true;
        }
        if (value.hasType<bool>()) {
          if (keyBuf.size() + 2 > kMaxSharingKeyBytes) {
            return bailOut();
          }
          keyBuf.push_back('B');
          keyBuf.push_back(static_cast<bool>(value) ? '\1' : '\0');
          return true;
        }
        if (value.hasType<double>()) {
          if (runtime == nullptr) {
            auto numeric = static_cast<folly::dynamic>(value);
            if (numeric.isInt()) {
              const int64_t integer = numeric.getInt();
              if (keyBuf.size() + 1 + sizeof(integer) > kMaxSharingKeyBytes) {
                return bailOut();
              }
              keyBuf.push_back('I');
              keyBuf.append(reinterpret_cast<const char *>(&integer), sizeof(integer));
              return true;
            }
          }
          const double d = static_cast<double>(value);
          if (std::isnan(d) || keyBuf.size() + 1 + sizeof(d) > kMaxSharingKeyBytes) {
            return bailOut();
          }
          keyBuf.push_back('D');
          keyBuf.append(reinterpret_cast<const char *>(&d), sizeof(d));
          return true;
        }
        if (value.hasType<std::string>()) {
          const auto str = static_cast<std::string>(value);
          if (str.size() > kMaxSharingKeyBytes ||
              keyBuf.size() + 1 + sizeof(uint32_t) + str.size() > kMaxSharingKeyBytes) {
            return bailOut();
          }
          const auto strLen = static_cast<uint32_t>(str.size());
          keyBuf.push_back('S');
          keyBuf.append(reinterpret_cast<const char *>(&strLen), sizeof(strLen));
          keyBuf.append(str.data(), str.size());
          return true;
        }
        return bailOut();
      });

      if (shareable) {
        if (keyBuf.size() == kKeyHeaderSize) {
          return ShadowNodeT::defaultSharedProps();
        }
        std::lock_guard<std::mutex> lock(sharedPropsMutex_);
        if (auto it = sharedProps_.find(keyBuf); it != sharedProps_.end()) {
          if (auto existing = it->second.lock()) {
            return existing;
          }
        }
      }
    }

    if (!populatedDuringScan) {
      if constexpr (kSupportsIteratorSetter) {
        if (useIteratorSetter) {
          shadowNodeProps = ShadowNodeT::Props(props);
        }
      }
      if (!useIteratorSetter) {
        rawProps.parse(rawPropsParser_);
        shadowNodeProps = ShadowNodeT::Props(context, rawProps, props);
      }
    }

#ifdef RN_SERIALIZABLE_STATE
    bool fallbackToDynamicRawPropsAccumulation = true;
    if (ReactNativeFeatureFlags_DO_NOT_USE::enableExclusivePropsUpdateAndroid() &&
        ReactNativeFeatureFlags_DO_NOT_USE::enableAccumulatedUpdatesInRawPropsAndroid()) {
      // When exclusive props update is enabled, we only apply Props 1.5 processing
      // (raw props merging) when Props 2.0 is not available.
      if (ReactNativeFeatureFlags_DO_NOT_USE::enablePropsUpdateReconciliationAndroid()) {
        // Cast to base Props reference to safely call virtual method
        const auto &baseProps = static_cast<const Props &>(*shadowNodeProps);
        if (strcmp(ShadowNodeT::Name(), baseProps.getDiffPropsImplementationTarget()) == 0) {
          // Props 2.0 supported for this component, Props 1.5 processing can be skipped
          fallbackToDynamicRawPropsAccumulation = false;
        }
      }
    }
    if (fallbackToDynamicRawPropsAccumulation) {
      ShadowNodeT::initializeDynamicProps(shadowNodeProps, rawProps, props);
    }
#endif

    if constexpr (kSupportsIteratorSetter) {
      if (useIteratorSetter && !populatedDuringScan) {
        if (shareable) {
          // Replay directly from the serialized key buffer so a cache miss
          // avoids walking the JSI object a second time.
          replayKeyToProps(*shadowNodeProps, keyBuf.size());
        } else {
          rawProps.forEachItem([&](std::string_view name, const RawValue &value) {
            shadowNodeProps->setProp(context, RAW_PROPS_KEY_HASH(name), name.data(), value);
          });
        }
      }
    }

    if (shareable) {
      std::lock_guard<std::mutex> lock(sharedPropsMutex_);
      if (auto it = sharedProps_.find(keyBuf); it != sharedProps_.end()) {
        if (auto existing = it->second.lock()) {
          return existing;
        }
        it->second = shadowNodeProps;
        return shadowNodeProps;
      }
      if (sharedProps_.size() >= kMaxSharedPropsEntries) {
        for (auto it = sharedProps_.begin(); it != sharedProps_.end();) {
          if (it->second.expired()) {
            it = sharedProps_.erase(it);
          } else {
            ++it;
          }
        }
        if (sharedProps_.size() >= kMaxSharedPropsEntries) {
          sharedProps_.clear();
        }
      }
      sharedProps_.emplace(keyBuf, shadowNodeProps);
    }
    return shadowNodeProps;
  };

  virtual State::Shared createInitialState(const Props::Shared &props, const ShadowNodeFamily::Shared &family)
      const override
  {
    if (std::is_same<ConcreteStateData, StateData>::value) {
      // Default case: Returning `null` for nodes that don't use `State`.
      return nullptr;
    }

    return std::make_shared<ConcreteState>(
        std::make_shared<const ConcreteStateData>(ConcreteShadowNode::initialStateData(props, family, *this)), family);
  }

  virtual State::Shared createState(const ShadowNodeFamily &family, const StateData::Shared &data) const override
  {
    if (std::is_same<ConcreteStateData, StateData>::value) {
      // Default case: Returning `null` for nodes that don't use `State`.
      return nullptr;
    }

    react_native_assert(data && "Provided `data` is nullptr.");

    return std::make_shared<const ConcreteState>(
        std::static_pointer_cast<const ConcreteStateData>(data), *family.getMostRecentState());
  }

  ShadowNodeFamily::Shared createFamily(const ShadowNodeFamilyFragment &fragment) const override
  {
    auto eventEmitter = std::make_shared<ConcreteEventEmitter>(
        std::make_shared<EventTarget>(fragment.instanceHandle, fragment.surfaceId), eventDispatcher_);
    auto family = std::make_shared<ShadowNodeFamily>(fragment, eventEmitter, eventDispatcher_, *this);
    eventEmitter->setShadowNodeFamily(family);
    return family;
  }

 protected:
  virtual void adopt(ShadowNode &shadowNode) const override
  {
    // Default implementation does nothing.
    react_native_assert(shadowNode.getComponentHandle() == getComponentHandle());
  }

 private:
  mutable std::mutex sharedPropsMutex_;
  mutable folly::F14FastMap<std::string, std::weak_ptr<const ConcreteProps>> sharedProps_;
};

template <typename TManager>
std::shared_ptr<TManager> getManagerByName(std::shared_ptr<const ContextContainer> &contextContainer, const char name[])
{
  if (contextContainer) {
    if (auto manager = contextContainer->find<std::shared_ptr<TManager>>(name); manager.has_value()) {
      return manager.value();
    }
  }
  return std::make_shared<TManager>(contextContainer);
}

} // namespace facebook::react

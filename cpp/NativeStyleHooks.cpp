/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

// How NativeStyle connects to React Native: as the UIManager's props hook, as
// a commit hook, and as a listener of events and native pointer input

#include "NativeStyle.h"

#include "NativeStyleRegistry.h"

#include <React/RendererCore.h>
#include <glog/logging.h>
#include <react/renderer/uimanager/UIManager.h>

namespace facebook::react {

namespace {

/*
 * A view's `nativeStyle` prop: a handle of a compiled style, or a payload.
 * `present` is false when React's props leave the prop out, which preserves
 * the previous one; an explicit null clears it.
 */
struct StyleProp {
  bool present{false};
  std::shared_ptr<const NativeStyleInput> input;
  std::shared_ptr<const CompiledStyle> compiled;
};

StyleProp readNativeStyle(
    const RawProps& props,
    NativeStyleRegistry& registry) {
  auto raw = props.findUnparsed("nativeStyle");
  if (!raw) {
    return {};
  }
  auto value = static_cast<folly::dynamic>(*raw);
  // A handle, or a handle and the values of its dynamic styles' slots
  const bool withValues =
      value.isArray() && !value.empty() && value[0].isNumber();
  if (value.isNumber() || withValues) {
    const auto& first = withValues ? value[0] : value;
    auto handle = first.isInt() ? first.asInt()
                                : static_cast<int64_t>(first.asDouble());
    auto compiled = registry.find(handle);
    if (compiled == nullptr) {
      LOG(ERROR) << "StyleX: no style registered as " << handle;
      return {.present = true};
    }
    if (withValues) {
      folly::dynamic values = folly::dynamic::array();
      for (size_t i = 1; i < value.size(); i++) {
        values.push_back(value[i]);
      }
      return {
          .present = true,
          .input = compiled->inputWith(values),
          .compiled = compiled};
    }
    return {.present = true, .input = compiled->input, .compiled = compiled};
  }
  // Namespaces that travel whole: dynamic styles JavaScript compiled
  if (value.isObject() && value.count("ns") != 0 && value["ns"].isArray()) {
    auto compiled = registry.transient(value);
    if (compiled == nullptr) {
      return {.present = true};
    }
    const auto* values = value.get_ptr("v");
    return {
        .present = true,
        .input = values != nullptr ? compiled->inputWith(*values)
                                   : compiled->input,
        .compiled = compiled};
  }
  return {.present = true, .input = NativeStyle::parse(value)};
}

/*
 * The values React gave the props `input`'s references set, by prop, over the
 * ones `base` holds: what a prop returns to when a predicted value for it
 * goes. A prop is there only when that value is known: React's raw props name
 * it, `base` knows it, or `creating` (all props are in a creation's raw
 * props). Null stands for a prop React set none for. A prop no reference or
 * prediction sets any more is dropped: React may change it unseen.
 */
folly::dynamic authoredValuesOf(
    const NativeStyleInput* input,
    const folly::dynamic& injected,
    const RawProps& rawProps,
    const folly::dynamic& base,
    bool creating) {
  const auto* refs =
      input != nullptr ? &NativeStyle::references(*input) : nullptr;
  folly::dynamic values = folly::dynamic::object();
  auto read = [&](const folly::dynamic& key) {
    if (values.count(key) != 0) {
      return;
    }
    const auto& name = key.getString();
    if (auto value = rawProps.findUnparsed(name.c_str())) {
      values[key] = static_cast<folly::dynamic>(*value);
    } else if (base.isObject() && base.count(key) != 0) {
      values[key] = base[key];
    } else if (creating) {
      values[key] = nullptr;
    }
  };
  if (refs != nullptr && refs->isObject()) {
    for (const auto& [key, value] : refs->items()) {
      read(key);
    }
  }
  if (injected.isObject()) {
    for (const auto& [key, value] : injected.items()) {
      read(key);
    }
  }
  return values.empty() ? folly::dynamic{nullptr} : std::move(values);
}

} // namespace

/*
 * What `willMakeProps` leaves for `didMakeNode`: the payload to record for the
 * node, and the compiled style its props come from with the values of React's
 * that style replaced.
 */
struct NativeStyle::Made {
  // The node's payload, which the commit resolves, with the values a
  // prediction merged into its props and React's values of the props its
  // references set
  std::shared_ptr<const NativeStyleInput> input;
  folly::dynamic injected;
  folly::dynamic authoredValues;
  // Whether the source node carried a payload, which the new one drops when
  // `input` is null
  bool sourceStyled{false};
  // `setNativeProps`: the node is in a commit, inside the registry's visit
  bool imperative{false};
  // The compiled style the props come from, and React's values it replaces
  std::shared_ptr<const CompiledStyle> compiled;
  folly::dynamic reactValues;
  // Filled while React's props parse: the values of React's the style's
  // layer replaced, which join `reactValues`
  std::shared_ptr<folly::dynamic> replaced;
  bool creating{false};
};

std::shared_ptr<NativeStyle> NativeStyle::install(
    UIManager& uiManager,
    RuntimeExecutor runtimeExecutor) {
  if (auto existing = uiManager.getPropsHook()) {
    // Installed before, from another runtime of this UIManager, or another
    // library's hook
    return std::dynamic_pointer_cast<NativeStyle>(existing);
  }
  auto nativeStyle =
      std::make_shared<NativeStyle>(uiManager, std::move(runtimeExecutor));
  std::weak_ptr<NativeStyle> weak = nativeStyle;
  // The UIManager owns the props hook; the other hooks hold it weakly
  if (!uiManager.setPropsHook(nativeStyle)) {
    return std::dynamic_pointer_cast<NativeStyle>(uiManager.getPropsHook());
  }
  uiManager.registerCommitHook(*nativeStyle);
  uiManager.registerMountHook(*nativeStyle);
  // Pointer and focus state is recorded for every view, so a style attached
  // later reads the state its view is in
  uiManager.addEventListener(std::make_shared<const EventListener>(
      [weak](const RawEvent& event) {
        if (auto self = weak.lock()) {
          self->handleEvent(event);
        }
        return false;
      }));
  uiManager.addNativePointerListener(
      [weak](const UIManager::NativePointerEvent& event) {
        if (auto self = weak.lock()) {
          self->handleAndroidPointer(
              event.surfaceId,
              std::string(event.type),
              event.pointerId,
              event.directTouch,
              event.path);
        }
      });
  uiManager.addOnSurfaceStartCallback([weak](const ShadowTree& shadowTree) {
    if (auto self = weak.lock()) {
      self->startSurface(shadowTree.getSurfaceId());
    }
  });
  // Surfaces that started before: they run until they stop
  uiManager.getShadowTreeRegistry().enumerate(
      [&](const ShadowTree& shadowTree, bool& /*stop*/) {
        nativeStyle->startSurface(shadowTree.getSurfaceId());
      });
  return nativeStyle;
}

#pragma mark - UIManagerPropsHook

UIManagerPropsHook::Plan NativeStyle::willMakeProps(
    const Request& request) noexcept {
  auto& registry = *registry_;
  const auto* source = request.source;
  const auto& componentDescriptor = request.componentDescriptor;
  const auto& context = request.context;
  auto& rawProps = request.rawProps;
  Plan plan;

  if (request.operation == Operation::Create || source == nullptr) {
    auto style = readNativeStyle(rawProps, registry);
    if (style.input == nullptr && style.compiled == nullptr) {
      return plan;
    }
    auto made = std::make_shared<Made>();
    made->creating = true;
    made->input = style.input;
    made->compiled = style.compiled;
    if (style.input != nullptr) {
      made->authoredValues = authoredValuesOf(
          style.input.get(), nullptr, rawProps, nullptr, true);
    }
    // Views share the props a handle parses to, and the records NativeStyle
    // keeps by props: not views whose dynamic styles give each its own input
    if (style.compiled != nullptr && style.compiled->cacheable &&
        style.input == style.compiled->input && rawProps.hasOnly("nativeStyle")) {
      // A view styled by its handle alone takes the props the handle's style
      // parsed to once, without parsing
      plan.props = style.compiled->parsedFor(componentDescriptor, context);
    } else if (style.compiled != nullptr) {
      // The style's props win over React's `style`, as a variant's do; the
      // values of React's they replace are kept for when the style goes. An
      // element's base sits beneath React's props.
      made->replaced = std::make_shared<folly::dynamic>(nullptr);
      rawProps.style(style.compiled->props, true, made->replaced);
      rawProps.underlay(style.compiled->base);
    }
    plan.state = std::move(made);
    return plan;
  }

  const bool styled =
      source->getTraits().check(ShadowNodeTraits::Trait::PropsHook);

  if (request.operation == Operation::Write) {
    // A styled view's imperative props go on its authored props, with its
    // payload, so the commit resolves it again. The payload is the node's the
    // commit clones; without authored props, the write parses over the props
    // `setNativeProps` read.
    NativeStyleSource styleSource;
    auto base = request.base;
    if (styled) {
      styleSource = sourceFor(*source);
      if (styleSource.authored) {
        base = styleSource.authored;
        plan.base = styleSource.authored;
      }
    }
    // The written props come from the same style as the props they are
    // written over
    auto origin = registry.originOf(base.get());
    if (!origin && styleSource.input == nullptr) {
      return plan;
    }
    auto made = std::make_shared<Made>();
    made->imperative = true;
    made->sourceStyled = styled;
    if (origin) {
      made->compiled = origin->compiled;
      made->reactValues = origin->shadowed;
    }
    if (styleSource.input != nullptr) {
      // A prop the write sets no longer holds a predicted value; the written
      // one is its authored value
      auto injected = styleSource.injected;
      if (injected.isObject()) {
        folly::dynamic kept = folly::dynamic::object();
        for (const auto& [key, value] : injected.items()) {
          if (!rawProps.has(key.getString().c_str())) {
            kept[key] = value;
          }
        }
        injected = kept.empty() ? folly::dynamic{nullptr} : kept;
      }
      made->authoredValues = authoredValuesOf(
          styleSource.input.get(),
          styleSource.injected,
          rawProps,
          styleSource.authoredValues,
          false);
      made->input = std::move(styleSource.input);
      made->injected = std::move(injected);
    }
    plan.state = std::move(made);
    return plan;
  }

  auto nextStyle = readNativeStyle(rawProps, registry);
  auto authored = request.base;
  std::shared_ptr<const NativeStyleInput> styleInput;
  folly::dynamic baseInjected;
  folly::dynamic baseAuthoredValues;
  if (styled) {
    auto styleSource = sourceFor(*source);
    if (styleSource.authored) {
      authored = std::move(styleSource.authored);
    }
    styleInput = std::move(styleSource.input);
    baseInjected = std::move(styleSource.injected);
    baseAuthoredValues = std::move(styleSource.authoredValues);
  }
  if (nextStyle.present) {
    styleInput = nextStyle.input;
  }
  // The style the view's props came from, with the values of React's it
  // replaced, and the style React's update leaves it with
  auto origin = registry.originOf(authored.get());
  if (!styled && !nextStyle.present && !origin) {
    // Nothing of this view's props is a style's
    return plan;
  }
  std::shared_ptr<const CompiledStyle> previous =
      origin ? origin->compiled : nullptr;
  folly::dynamic reactValues = origin ? origin->shadowed : folly::dynamic();
  std::shared_ptr<const CompiledStyle> current =
      nextStyle.present ? nextStyle.compiled : previous;
  auto made = std::make_shared<Made>();
  made->sourceStyled = styled;
  made->authoredValues = authoredValuesOf(
      styleInput.get(),
      baseInjected,
      rawProps,
      std::move(baseAuthoredValues),
      false);
  const auto& authoredValues = made->authoredValues;
  folly::dynamic overlay = folly::dynamic::object();
  if (styleInput != nullptr && styled) {
    // The values the node's references resolved to, parsed with React's
    // update instead of after it. A name React's update sets keeps React's
    // value, which the commit then resolves over.
    // A prop whose value without the prediction is not known is left to the
    // commit: a reference added after creation may stand over a value of
    // React's that nothing recorded
    auto predicted = predict(*source, styleInput);
    if (predicted.isObject()) {
      made->injected = folly::dynamic::object();
      for (const auto& [key, value] : predicted.items()) {
        bool known = authoredValues.isObject() && authoredValues.count(key) != 0;
        if (known && !rawProps.has(key.getString().c_str())) {
          made->injected[key] = value;
          overlay[key] = value;
        }
      }
    }
  }
  // A value an earlier prediction put into the base props that nothing
  // predicts now returns to what the style in effect sets, React's value, or
  // the element's base, else to its default
  if (baseInjected.isObject()) {
    for (const auto& [key, value] : baseInjected.items()) {
      if (overlay.count(key) != 0 || rawProps.has(key.getString().c_str()) ||
          (current != nullptr && current->props.count(key) != 0)) {
        continue;
      }
      const auto* react =
          authoredValues.isObject() ? authoredValues.get_ptr(key) : nullptr;
      const auto* base =
          current != nullptr ? current->base.get_ptr(key) : nullptr;
      overlay[key] = react != nullptr && !react->isNull()
          ? *react
          : (base != nullptr ? *base : folly::dynamic(nullptr));
    }
  }
  made->input = std::move(styleInput);
  made->compiled = current;
  if (nextStyle.compiled != nullptr && nextStyle.compiled->cacheable &&
      nextStyle.input == nextStyle.compiled->input && previous != nullptr &&
      previous->parses(authored.get()) && rawProps.hasOnly("nativeStyle")) {
    // A view styled by its handle alone moves to the props the new handle's
    // style parsed to once, with the same predicted values, without parsing
    plan.props = nextStyle.compiled->parsedFor(
        componentDescriptor, context, overlay);
    made->reactValues = std::move(reactValues);
    plan.state = std::move(made);
    return plan;
  }
  auto replaced = std::make_shared<folly::dynamic>(nullptr);
  if (nextStyle.present) {
    if (current != nullptr) {
      rawProps.style(current->props, true, replaced);
    }
    // The props only the previous style set return to the values React gave
    // them where React's update leaves them, or to the base, or to their
    // defaults
    if (previous != nullptr && previous != current) {
      folly::dynamic under = folly::dynamic::object();
      for (const auto& [key, value] : previous->props.items()) {
        if (current != nullptr && current->props.count(key) != 0) {
          continue;
        }
        const auto* react =
            reactValues.isObject() ? reactValues.get_ptr(key) : nullptr;
        const auto* base =
            current != nullptr ? current->base.get_ptr(key) : nullptr;
        if (react != nullptr && !rawProps.has(key.getString().c_str())) {
          under[key] = *react;
        } else {
          under[key] = base != nullptr ? *base : folly::dynamic(nullptr);
        }
      }
      rawProps.underlay(std::move(under));
    }
  } else if (current != nullptr) {
    // React's update may set props the style sets, whose values stand
    rawProps.style(current->props, false, replaced);
  }
  if (current != nullptr) {
    // A prop React's update stops setting returns to the element's base
    rawProps.defaults(current->base);
  }
  rawProps.overlay(std::move(overlay));
  if (authored != request.base) {
    plan.base = std::move(authored);
  }
  made->reactValues = std::move(reactValues);
  made->replaced = std::move(replaced);
  plan.state = std::move(made);
  return plan;
}

bool NativeStyle::didMakeNode(
    const ShadowNode& node,
    const State& state) noexcept {
  if (state == nullptr) {
    return false;
  }
  auto& made = *std::static_pointer_cast<Made>(state);
  if (made.compiled != nullptr) {
    auto reactValues = std::move(made.reactValues);
    if (made.creating) {
      reactValues = made.replaced != nullptr ? std::move(*made.replaced)
                                             : folly::dynamic(nullptr);
    } else if (made.replaced != nullptr) {
      // React's values the style replaces: the ones it still replaces, with
      // the ones React's update just gave
      folly::dynamic kept = folly::dynamic::object();
      if (reactValues.isObject()) {
        for (const auto& [key, value] : reactValues.items()) {
          if (made.compiled->props.count(key) != 0) {
            kept[key] = value;
          }
        }
      }
      if (made.replaced->isObject()) {
        for (const auto& [key, value] : made.replaced->items()) {
          if (value.isNull()) {
            kept.erase(key);
          } else {
            kept[key] = value;
          }
        }
      }
      reactValues = kept.empty() ? folly::dynamic(nullptr) : std::move(kept);
    }
    registry_->remember(node.getProps(), made.compiled, std::move(reactValues));
  }
  if (made.input == nullptr) {
    if (made.sourceStyled && !made.imperative) {
      untrack(node);
    }
    return made.imperative && made.sourceStyled;
  }
  if (made.imperative) {
    // The write's commit holds the registry: the surface is there
    track(
        node,
        std::move(made.input),
        std::move(made.injected),
        std::move(made.authoredValues));
    return true;
  }
  // Only the nodes of a registered surface are recorded
  bool tracked = false;
  uiManager_.getShadowTreeRegistry().visit(
      node.getSurfaceId(), [&](const ShadowTree& shadowTree) {
        track(
            node,
            std::move(made.input),
            std::move(made.injected),
            std::move(made.authoredValues),
            &shadowTree);
        tracked = true;
      });
  return tracked;
}

#pragma mark - UIManagerCommitHook

void NativeStyle::commitHookWasRegistered(
    const UIManager& /*uiManager*/) noexcept {}

void NativeStyle::commitHookWasUnregistered(
    const UIManager& /*uiManager*/) noexcept {}

RootShadowNode::Unshared NativeStyle::shadowTreeWillCommit(
    const ShadowTree& shadowTree,
    const RootShadowNode::Shared& oldRootShadowNode,
    const RootShadowNode::Unshared& newRootShadowNode,
    const ShadowTreeCommitOptions& commitOptions) noexcept {
  // A hook before this one cancelled the commit
  if (newRootShadowNode == nullptr) {
    return newRootShadowNode;
  }
  if (isRestyleCommit(newRootShadowNode.get())) {
    // `restyle` resolved the tree in its transaction and noted its walk
    return newRootShadowNode;
  }
  return willCommit(
      shadowTree,
      oldRootShadowNode,
      newRootShadowNode,
      commitOptions.source);
}

void NativeStyle::shadowTreeDidCommit(
    const ShadowTree& shadowTree,
    const RootShadowNode::Shared& /*rootShadowNode*/,
    const std::vector<const LayoutableShadowNode*>& affectedLayoutableNodes)
    noexcept {
  didCommit(shadowTree, shadowTree.getSurfaceId(), affectedLayoutableNodes);
}

#pragma mark - UIManagerMountHook

void NativeStyle::shadowTreeDidMount(
    const RootShadowNode::Shared& /*rootShadowNode*/,
    HighResTimeStamp /*mountTime*/) noexcept {}

void NativeStyle::shadowTreeDidUnmount(
    SurfaceId surfaceId,
    HighResTimeStamp /*unmountTime*/) noexcept {
  auto owner = owner_.lock();
  if (owned_ && owner == nullptr) {
    return;
  }
  // The mount hook runs outside any registry visit and commit hook, so the
  // registry is read here, before the resolver's lock
  if (!uiManager_.getShadowTreeRegistry().visit(
          surfaceId, [](const ShadowTree& /*shadowTree*/) {})) {
    stopSurface(surfaceId);
  }
}

} // namespace facebook::react

/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

// The functions the StyleX runtime calls in JavaScript

#include "NativeStyle.h"

#include "NativeStyleRegistry.h"

#include <jsi/JSIDynamic.h>

#include <string>
#include <utility>

namespace facebook::react {

namespace {

using HostFunction = std::function<
    jsi::Value(jsi::Runtime& runtime, const jsi::Value* arguments)>;

// Sets `object[name]` to a function of `argumentCount` arguments, which
// throws when it gets fewer
void define(
    jsi::Runtime& runtime,
    jsi::Object& object,
    const char* name,
    unsigned int argumentCount,
    HostFunction function) {
  auto id = jsi::PropNameID::forAscii(runtime, name);
  object.setProperty(
      runtime,
      id,
      jsi::Function::createFromHostFunction(
          runtime,
          id,
          argumentCount,
          [name = std::string(name),
           argumentCount,
           function = std::move(function)](
              jsi::Runtime& runtime,
              const jsi::Value& /*thisValue*/,
              const jsi::Value* arguments,
              size_t count) -> jsi::Value {
            if (count < argumentCount) {
              throw jsi::JSError(
                  runtime,
                  "StyleX: " + name + " takes " +
                      std::to_string(argumentCount) + " arguments; it got " +
                      std::to_string(count) +
                      ". The JavaScript runtime and the native module are " +
                      "from different versions of the package: rebuild the " +
                      "app.");
            }
            return function(runtime, arguments);
          }));
}

int64_t handleOf(const jsi::Value& value) {
  return static_cast<int64_t>(value.asNumber());
}

// The display a style sets, as JavaScript needs it to pick a host component
folly::dynamic displayOf(const CompiledStyle& style) {
  const auto* display = style.props.get_ptr("display");
  return display != nullptr && display->isString() ? *display
                                                   : folly::dynamic(nullptr);
}

} // namespace

jsi::Object NativeStyle::createBinding(
    jsi::Runtime& runtime,
    const std::shared_ptr<NativeStyle>& nativeStyle) {
  jsi::Object binding(runtime);

  // Registers compiled namespaces, `[[id, keys, entries], ...]`: a module's in
  // one call
  define(
      runtime,
      binding,
      "registerStyles",
      1,
      [nativeStyle](jsi::Runtime& runtime, const jsi::Value* arguments) {
        nativeStyle->registry().add(
            jsi::dynamicFromValue(runtime, arguments[0]));
        return jsi::Value::undefined();
      });

  // The handle of a combination of registered namespaces, given by their IDs
  // in order, compiled once: the handle, or an object with the handle and
  // what the element needs besides it
  define(
      runtime,
      binding,
      "combineStyles",
      1,
      [nativeStyle](jsi::Runtime& runtime, const jsi::Value* arguments) {
        return jsi::valueFromDynamic(
            runtime,
            nativeStyle->registry().combine(
                jsi::dynamicFromValue(runtime, arguments[0])));
      });

  // Registers the static props an element type's styles go over: `initial`
  // under the props of the handles, in order. Returns its ID.
  define(
      runtime,
      binding,
      "registerStyleBase",
      2,
      [nativeStyle](jsi::Runtime& runtime, const jsi::Value* arguments) {
        return jsi::Value(
            static_cast<double>(nativeStyle->registry().addBase(
                jsi::dynamicFromValue(runtime, arguments[0]),
                jsi::dynamicFromValue(runtime, arguments[1]))));
      });

  // The handle of a style over an element base, compiled once, as
  // `combineStyles` returns it
  define(
      runtime,
      binding,
      "elementStyle",
      2,
      [nativeStyle](jsi::Runtime& runtime, const jsi::Value* arguments) {
        return jsi::valueFromDynamic(
            runtime,
            nativeStyle->registry().element(
                handleOf(arguments[0]), handleOf(arguments[1])));
      });

  // The props a handle's style sets unconditionally, as the prop parsers read
  // them (colors as packed integers), for JavaScript that reads style values;
  // null for an unknown handle
  define(
      runtime,
      binding,
      "styleProps",
      1,
      [nativeStyle](jsi::Runtime& runtime, const jsi::Value* arguments) {
        auto compiled = nativeStyle->registry().find(handleOf(arguments[0]));
        return compiled != nullptr
            ? jsi::valueFromDynamic(runtime, compiled->props)
            : jsi::Value::null();
      });

  define(
      runtime,
      binding,
      "styleAnswersPress",
      2,
      [nativeStyle](jsi::Runtime& runtime, const jsi::Value* arguments) {
        auto& registry = nativeStyle->registry();
        const auto value = jsi::dynamicFromValue(runtime, arguments[0]);
        auto compiled = value.isObject()
            ? registry.transient(value)
            : registry.find(handleOf(arguments[0]));
        compiled = registry.without(
            std::move(compiled), jsi::dynamicFromValue(runtime, arguments[1]));
        return jsi::Value(compiled != nullptr && compiled->answersPress());
      });

  define(
      runtime,
      binding,
      "styleProperties",
      1,
      [nativeStyle](jsi::Runtime& runtime, const jsi::Value* arguments) {
        auto compiled = nativeStyle->registry().find(handleOf(arguments[0]));
        folly::dynamic properties = folly::dynamic::object();
        if (compiled != nullptr) {
          for (const auto& [key, value] : compiled->props.items()) {
            properties[key] = true;
          }
          if (const auto* refs = compiled->payload.isObject()
                  ? compiled->payload.get_ptr("r")
                  : nullptr;
              refs != nullptr && refs->isObject()) {
            for (const auto& [key, value] : refs->items()) {
              properties[key] = true;
            }
          }
        }
        return jsi::valueFromDynamic(runtime, properties);
      });

  // Compiles namespaces that travel with a view's props (dynamic styles
  // JavaScript compiled) and returns what the element needs besides them, as
  // `combineStyles` does, with the displays of the style and its boxes, which
  // JavaScript has nowhere else for such styles; null when they do not
  // compile
  define(
      runtime,
      binding,
      "transientStyle",
      1,
      [nativeStyle](jsi::Runtime& runtime, const jsi::Value* arguments) {
        auto compiled = nativeStyle->registry().transient(
            jsi::dynamicFromValue(runtime, arguments[0]));
        if (compiled == nullptr) {
          return jsi::Value::null();
        }
        folly::dynamic descriptor = compiled->javaScript.isObject()
            ? compiled->javaScript
            : folly::dynamic::object("h", compiled->handle);
        descriptor["display"] = displayOf(*compiled);
        for (const auto& [which, box] : compiled->boxes) {
          if (auto* entry = descriptor.get_ptr(which);
              entry != nullptr && entry->isObject()) {
            (*entry)["display"] = displayOf(*box);
          }
        }
        return jsi::valueFromDynamic(runtime, descriptor);
      });

  // How many namespaces and compiled styles the registry holds, for tests of
  // its bounds
  define(
      runtime,
      binding,
      "styleRegistryStats",
      0,
      [nativeStyle](jsi::Runtime& runtime, const jsi::Value* /*arguments*/) {
        return jsi::valueFromDynamic(runtime, nativeStyle->registry().stats());
      });

  // The defaults of custom properties (`defineVars`), which views use where no
  // ancestor overrides them
  define(
      runtime,
      binding,
      "setRootTokens",
      1,
      [nativeStyle](jsi::Runtime& runtime, const jsi::Value* arguments) {
        nativeStyle->setRootTokens(
            jsi::dynamicFromValue(runtime, arguments[0]));
        return jsi::Value::undefined();
      });

  // The media features JavaScript knows
  define(
      runtime,
      binding,
      "setEnvironment",
      1,
      [nativeStyle](jsi::Runtime& runtime, const jsi::Value* arguments) {
        nativeStyle->setEnvironment(
            jsi::dynamicFromValue(runtime, arguments[0]));
        return jsi::Value::undefined();
      });

  return binding;
}

} // namespace facebook::react

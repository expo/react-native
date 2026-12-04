/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <folly/dynamic.h>
#include <React/RendererCore.h>

#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace facebook::react {

struct NativeStyleInput;

/*
 * What a view whose `nativeStyle` prop is a handle gets, compiled once per
 * handle.
 */
struct CompiledStyle {
  CompiledStyle();
  ~CompiledStyle();
  CompiledStyle(const CompiledStyle&) = delete;
  CompiledStyle& operator=(const CompiledStyle&) = delete;

  // How many compiled styles exist, for tests of what the registry keeps
  static size_t live();
  bool answersPress() const;

  int64_t handle{0};
  // Whether views share the props `parsedFor` makes: not for a transient
  // style, whose props live and die with its views
  bool cacheable{true};
  // A transient style's pseudo-element boxes, by `before` and `after`, which
  // live as long as it does
  std::unordered_map<std::string, std::shared_ptr<const CompiledStyle>> boxes;
  // The props that hold unconditionally, as Fabric's prop parsers read them,
  // which win over React's `style` as a variant's do
  folly::dynamic props = folly::dynamic::object();
  // An element's base (its user-agent style, initial values and defaults),
  // beneath React's props: an object, empty but for element styles
  folly::dynamic base = folly::dynamic::object();
  // The parsed payload (variants, references, declarations, markers), or null
  std::shared_ptr<const NativeStyleInput> input;
  // What JavaScript gets for the handle: the handle, or
  // `{h, before: {h, content}, after: {h, content}, press: true, display,
  // baseDisplay}` when the element needs more than the handle to render.
  // `display` is the style's, which wins over React's, and `baseDisplay` the
  // element base's, beneath React's.
  folly::dynamic javaScript;

  // The payload `input` was parsed from, an object or null
  folly::dynamic payload;
  // The dynamic styles' templates in the combination, in order, with how many
  // values each one's slots take
  std::vector<std::pair<int64_t, size_t>> slots;

  // The payload with the custom properties of the templates' slots declared
  // with `values`, the values a view's `nativeStyle` carries beside the handle
  std::shared_ptr<const NativeStyleInput> inputWith(
      const folly::dynamic& values) const;

  // `base` and `props` parsed alone for the descriptor's component, with
  // `overlay` (the values a prediction gives the style's references) over
  // them, made once per component, surface and overlay: the props of a view
  // whose only prop is the handle
  Props::Shared parsedFor(
      const ComponentDescriptor& componentDescriptor,
      const PropsParserContext& context,
      const folly::dynamic& overlay = nullptr) const;
  // Whether `props` is one `parsedFor` made
  bool parses(const Props* props) const;

 private:
  mutable std::mutex mutex_;
  struct Parsed {
    ComponentHandle component;
    SurfaceId surface;
    folly::dynamic overlay;
    Props::Shared props;
  };
  // Most recent last; bounded past the props without an overlay
  mutable std::vector<Parsed> parsed_;
  // The last values `inputWith` declared, and what it made of them
  mutable folly::dynamic lastValues_;
  mutable std::shared_ptr<const NativeStyleInput> lastInput_;
};

/*
 * StyleX's compiled styles as JavaScript registers them: namespaces by ID,
 * each module's in one call, and the combinations `stylex.props()` merges,
 * each compiled once for the app's lifetime. A combination's handle is a hash
 * of its namespace IDs, which the compiler computes too, so a static
 * `props()` call compiles to its handle.
 */
class NativeStyleRegistry {
 public:
  // Namespaces as `[[id, keys, entries], ...]` (compile.js
  // `compileNamespace`), or a module's table as JSON text,
  // `{"n": namespaces, "c": [[handle, [id, ...]], ...]}`, whose static
  // combinations compile when a view first carries their handles
  void add(folly::dynamic table);

  // The combination of the namespaces `ids` names, in order, as JavaScript
  // gets it (`CompiledStyle::javaScript`)
  folly::dynamic combine(const folly::dynamic& ids);

  // An element base: static props (`initial`) under the static props of the
  // handles in `handles`, in order. Returns the base's ID.
  int64_t addBase(const folly::dynamic& initial, const folly::dynamic& handles);

  // The style `handle` gives an element over the base `base` (`addBase`),
  // with the `medium` widths of styled border sides the base and the style
  // leave unset, as JavaScript gets it
  folly::dynamic element(int64_t handle, int64_t base);

  std::shared_ptr<const CompiledStyle> find(int64_t handle);

  // Exclude properties owned by a higher cascade layer or a host adapter.
  std::shared_ptr<const CompiledStyle> without(
      std::shared_ptr<const CompiledStyle> source,
      const folly::dynamic& names);

  // The style of namespaces that travel with a view's props, `{ns: [id or
  // [keys, entries], ...], b: base, p: "before" or "after"}`: dynamic styles
  // JavaScript compiled, which never join the registry, with an element base
  // and a pseudo-element box when given. Compiled into a bounded cache by
  // content; the views that use a style keep it alive.
  std::shared_ptr<const CompiledStyle> transient(const folly::dynamic& payload);

  // What props built from a handle came from: its compiled style, and the
  // values React gave the props the style's replace (an object or null), so a
  // clone that changes the handle can return the props only the old one set
  struct Origin {
    std::shared_ptr<const CompiledStyle> compiled;
    folly::dynamic shadowed;
  };
  void remember(
      const Props::Shared& props,
      std::shared_ptr<const CompiledStyle> compiled,
      folly::dynamic shadowed = nullptr);
  std::optional<Origin> originOf(const Props* props);

  // How many namespaces, compiled styles and transient styles the registry
  // holds, and how many compiled styles exist, as `{namespaces, styles,
  // transient, live}`, after dropping the records of props that died
  folly::dynamic stats();

  // The 52-bit FNV-1a hash handles and the compiler's IDs use
  static int64_t hash(std::string_view text);

 private:
  // Takes the namespaces' contents out of `namespaces`
  void addNamespacesLocked(folly::dynamic& namespaces);
  std::shared_ptr<const CompiledStyle> findLocked(int64_t handle);
  std::shared_ptr<const CompiledStyle> combineLocked(
      int64_t handle,
      const std::vector<int64_t>& ids);
  std::shared_ptr<const CompiledStyle> compileLocked(
      int64_t handle,
      folly::dynamic merged,
      std::vector<std::pair<int64_t, size_t>> slots = {},
      bool store = true);
  // An element style's props over a base: the medium widths of border sides
  // the base and the style leave unset go with the style's props, and the
  // displays of both layers go to JavaScript
  void applyBaseLocked(CompiledStyle& compiled, const folly::dynamic& base) const;
  std::shared_ptr<CompiledStyle> overBaseLocked(
      const CompiledStyle& source,
      int64_t handle,
      const folly::dynamic& base) const;

  std::mutex mutex_;
  std::unordered_map<int64_t, folly::dynamic> namespaces_;
  // How many values the slots of each dynamic style's template take
  std::unordered_map<int64_t, size_t> slotCounts_;
  std::unordered_map<int64_t, std::shared_ptr<const CompiledStyle>> styles_;
  std::unordered_map<int64_t, folly::dynamic> bases_;
  // Static combinations not compiled yet, and the combination each of their
  // pseudo-element boxes belongs to
  std::unordered_map<int64_t, std::vector<int64_t>> combinations_;
  std::unordered_map<int64_t, int64_t> boxes_;
  // The transient styles, most recently used first
  std::list<std::pair<int64_t, std::shared_ptr<const CompiledStyle>>> transient_;
  std::unordered_map<int64_t, decltype(transient_)::iterator> transientIndex_;

  struct Remembered {
    std::weak_ptr<const Props> props;
    Origin origin;
  };
  std::unordered_map<const Props*, Remembered> remembered_;
  size_t sweepAt_{1024};
};

} // namespace facebook::react

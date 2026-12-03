/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "NativeStyle.h"

#include "NativeStyleRegistry.h"
#include "NativeStyleValues.h"

#include <cxxreact/TraceSection.h>
#include <folly/ScopeGuard.h>
#include <glog/logging.h>
#include <react/renderer/uimanager/UIManager.h>
#include <react/renderer/components/root/RootShadowNode.h>
#include <React/Graphics.h>
#include <React/RendererCore.h>
#include <React/View.h>
#include <react/renderer/core/DynamicPointerEvent.h>
#ifndef RN_STRICT_API
#include <react/featureflags/ReactNativeFeatureFlags.h>
#endif

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <optional>

namespace facebook::react {

namespace {

// The view's own state, as conditions.js encodes it
constexpr uint32_t kHover = 1u << 0;
constexpr uint32_t kActive = 1u << 1;
constexpr uint32_t kFocus = 1u << 2;
constexpr uint32_t kFocusVisible = 1u << 3;
constexpr uint32_t kFocusWithin = 1u << 4;
constexpr uint32_t kHasFocus = 1u << 5;
constexpr uint32_t kHasFocusVisible = 1u << 6;
constexpr uint32_t kHasHover = 1u << 7;
constexpr uint32_t kHasActive = 1u << 8;
constexpr uint32_t kDisabled = 1u << 9;
constexpr uint32_t kChecked = 1u << 10;
constexpr uint32_t kFirstChild = 1u << 11;
constexpr uint32_t kLastChild = 1u << 12;
constexpr uint32_t kOnlyChild = 1u << 13;
constexpr uint32_t kEmpty = 1u << 14;
constexpr uint32_t kFirstOfType = 1u << 15;
constexpr uint32_t kLastOfType = 1u << 16;
constexpr uint32_t kOnlyOfType = 1u << 17;
constexpr uint32_t kRtl = 1u << 18;

constexpr uint32_t kPointerStates = kHover | kActive;
constexpr uint32_t kFocusStates = kFocus | kFocusVisible;
constexpr uint32_t kWithinStates =
    kFocusWithin | kHasFocus | kHasFocusVisible | kHasHover | kHasActive;
constexpr uint32_t kPropsStates = kDisabled | kChecked;
constexpr uint32_t kStructureStates = kFirstChild | kLastChild | kOnlyChild |
    kEmpty | kFirstOfType | kLastOfType | kOnlyOfType;

constexpr uint8_t kNthFromEnd = 1;
constexpr uint8_t kNthOfType = 2;
constexpr uint8_t kNthNegated = 4;

// A focus that follows a pointer press this closely is the press's, which
// does not make `:focus-visible` match
constexpr auto kPointerFocusWindow = std::chrono::milliseconds(1000);

enum class RelationKind : uint8_t {
  Ancestor = 0,
  Descendant = 1,
  SiblingBefore = 2,
  SiblingAfter = 3,
  AnySibling = 4,
};

enum class Op : uint8_t {
  Equal,
  NotEqual,
  AtLeast,
  AtMost,
  Greater,
  Less,
  Truthy,
  Falsy,
};

// The operators a feature test can use, for validation
bool isOp(const std::string& op) {
  return op == "=" || op == "!=" || op == ">=" || op == "<=" || op == ">" ||
      op == "<" || op == "?" || op == "!?";
}

Op parseOp(const std::string& op) {
  if (op == "!=") {
    return Op::NotEqual;
  }
  if (op == ">=") {
    return Op::AtLeast;
  }
  if (op == "<=") {
    return Op::AtMost;
  }
  if (op == ">") {
    return Op::Greater;
  }
  if (op == "<") {
    return Op::Less;
  }
  if (op == "?") {
    return Op::Truthy;
  }
  if (op == "!?") {
    return Op::Falsy;
  }
  return Op::Equal;
}

} // namespace

struct NativeStyleInput {
  struct RelationTest {
    RelationKind kind;
    std::string marker;
    uint32_t require;
    uint32_t forbid;
  };

  struct FeatureTest {
    std::string container;
    // For `@container`: the at-rule the test belongs to, which reads one
    // container, and whether it reads the block axis anywhere
    std::string query;
    bool blockAxis{false};
    std::string feature;
    Op op{Op::Equal};
    double number{0};
    std::string keyword;
  };

  struct NthTest {
    int a;
    int b;
    uint8_t flags;
  };

  struct Condition {
    uint32_t require{0};
    uint32_t forbid{0};
    std::vector<RelationTest> relations;
    std::vector<FeatureTest> media;
    std::vector<NthTest> nth;
    std::vector<FeatureTest> container;
  };

  struct Variant {
    Condition condition;
    folly::dynamic patch;
    bool resolve{false};
    // A container type or names the variant sets (`$containerType`,
    // `$containerName`)
    std::optional<std::string> containerType;
    std::optional<std::vector<std::string>> containerNames;
  };

  struct Token {
    std::string name;
    // The alternatives in ascending priority; a missing condition always holds
    std::vector<std::pair<std::optional<Condition>, std::string>> alternatives;
  };

  std::vector<Variant> variants;
  folly::dynamic refs{nullptr};
  std::vector<Token> tokens;
  std::vector<std::string> markers;
  // The `color-scheme` the view declares, empty when it declares none
  std::string colorScheme;
  // A query container (`container-type` other than `normal`), its type and
  // its names
  bool container{false};
  std::string containerType;
  std::vector<std::string> containerNames;

  // Bits of the view's own state its conditions read
  uint32_t ownStates{0};
  bool readsMedia{false};
  bool readsStructure{false};
  bool readsRelations{false};
  bool readsSiblingRelations{false};
  bool readsContainer{false};
  bool interactionSource{false};
  // Whether a variant declares custom properties
  bool variantTokens{false};
  // A box the JSX runtime generates for `::before` or `::after`, which is not
  // an element for selectors
  bool generated{false};
};

namespace {

using Input = NativeStyleInput;

std::optional<Input::Condition> parseCondition(const folly::dynamic& encoded) {
  if (!encoded.isArray() || encoded.size() < 2 || !encoded[0].isNumber() ||
      !encoded[1].isNumber()) {
    return std::nullopt;
  }
  Input::Condition condition;
  condition.require = static_cast<uint32_t>(encoded[0].asInt());
  condition.forbid = static_cast<uint32_t>(encoded[1].asInt());
  // A feature test: a feature name, an operator, and a number or keyword
  bool valid = true;
  auto feature = [&](const folly::dynamic& test, size_t offset) {
    Input::FeatureTest result;
    const auto& name = test[offset];
    const auto& op = test[offset + 1];
    const auto& value = test[offset + 2];
    if (!name.isString() || !op.isString() || !isOp(op.getString()) ||
        !(value.isNumber() || value.isString())) {
      valid = false;
      return result;
    }
    // A size is compared with a number, any other feature with a keyword;
    // a Boolean test reads no operand
    const auto& feature = name.getString();
    bool numeric = feature == "width" || feature == "height" ||
        feature == "aspect-ratio" || feature == "resolution";
    bool boolean = op.getString() == "?" || op.getString() == "!?";
    if (!boolean && numeric != value.isNumber()) {
      valid = false;
      return result;
    }
    result.feature = name.getString();
    result.op = parseOp(op.getString());
    if (value.isNumber()) {
      result.number = value.asDouble();
    } else {
      result.keyword = value.getString();
    }
    return result;
  };

  // A part of another shape fails the whole condition: a test the parser
  // skipped would make the condition hold where it should not. Optional
  // parts are absent or null.
  for (size_t slot = 2; slot < encoded.size(); ++slot) {
    if (!encoded[slot].isNull() && !encoded[slot].isArray()) {
      return std::nullopt;
    }
  }
  if (encoded.size() > 6) {
    return std::nullopt;
  }
  if (encoded.size() > 2 && encoded[2].isArray()) {
    for (const auto& relation : encoded[2]) {
      if (!relation.isArray() || relation.size() != 4) {
        return std::nullopt;
      }
      condition.relations.push_back(
          {static_cast<RelationKind>(relation[0].asInt()),
           relation[1].asString(),
           static_cast<uint32_t>(relation[2].asInt()),
           static_cast<uint32_t>(relation[3].asInt())});
    }
  }
  if (encoded.size() > 3 && encoded[3].isArray()) {
    for (const auto& test : encoded[3]) {
      if (!test.isArray() || test.size() != 3) {
        return std::nullopt;
      }
      condition.media.push_back(feature(test, 0));
    }
  }
  if (encoded.size() > 4 && encoded[4].isArray()) {
    for (const auto& test : encoded[4]) {
      if (!test.isArray() || test.size() != 3) {
        return std::nullopt;
      }
      condition.nth.push_back(
          {static_cast<int>(test[0].asInt()),
           static_cast<int>(test[1].asInt()),
           static_cast<uint8_t>(test[2].asInt())});
    }
  }
  if (encoded.size() > 5 && encoded[5].isArray()) {
    for (const auto& test : encoded[5]) {
      if (!test.isArray() || test.size() != 6) {
        return std::nullopt;
      }
      if (!test[4].isString() || !test[5].isBool()) {
        return std::nullopt;
      }
      auto parsed = feature(test, 1);
      parsed.container = test[0].isString() ? test[0].getString() : "";
      parsed.query = test[4].getString();
      parsed.blockAxis = test[5].getBool();
      condition.container.push_back(std::move(parsed));
    }
  }
  if (!valid) {
    return std::nullopt;
  }
  return condition;
}

bool patchNeedsResolution(const folly::dynamic& patch) {
  for (const auto& [key, value] : patch.items()) {
    if (value.isString() &&
        nativestyle::needsResolution(value.getString())) {
      return true;
    }
  }
  return false;
}

void noteCondition(Input& input, const Input::Condition& condition) {
  input.ownStates |= condition.require | condition.forbid;
  input.readsMedia |= !condition.media.empty();
  input.readsStructure |= !condition.nth.empty();
  input.readsRelations |= !condition.relations.empty();
  for (const auto& relation : condition.relations) {
    input.readsSiblingRelations |= relation.kind == RelationKind::SiblingBefore ||
        relation.kind == RelationKind::SiblingAfter ||
        relation.kind == RelationKind::AnySibling;
  }
  input.readsContainer |= !condition.container.empty();
}

// --- Media features ----------------------------------------------------------

struct Environment {
  bool dark{false};
  bool reducedMotion{false};
  bool rtl{false};
  // Keywords, always one of the literals `keyword()` returns, so the record
  // copies without allocating
  std::string_view contrast{"no-preference"};
  std::string_view hover{"none"};
  std::string_view pointer{"coarse"};
  std::string_view anyHover{"none"};
  std::string_view anyPointer{"coarse"};
};

struct Viewport {
  float width{0};
  float height{0};
  float scale{1};
};

bool compare(Op op, double actual, double expected) {
  switch (op) {
    case Op::Equal:
      return std::abs(actual - expected) < 1e-6;
    case Op::NotEqual:
      return std::abs(actual - expected) >= 1e-6;
    case Op::AtLeast:
      return actual >= expected - 1e-6;
    case Op::AtMost:
      return actual <= expected + 1e-6;
    case Op::Greater:
      return actual > expected;
    case Op::Less:
      return actual < expected;
    case Op::Truthy:
      return actual != 0;
    case Op::Falsy:
      return actual == 0;
  }
  return false;
}

bool compareKeyword(
    Op op,
    std::string_view actual,
    const std::string& expected,
    bool truthy) {
  switch (op) {
    case Op::Equal:
      return actual == expected;
    case Op::NotEqual:
      return actual != expected;
    case Op::Truthy:
      return truthy;
    case Op::Falsy:
      return !truthy;
    default:
      return false;
  }
}

bool evaluateMedia(
    const Input::FeatureTest& test,
    const Environment& environment,
    const Viewport& viewport) {
  const auto& feature = test.feature;
  if (feature == "width") {
    return compare(test.op, viewport.width, test.number);
  }
  if (feature == "height") {
    return compare(test.op, viewport.height, test.number);
  }
  if (feature == "aspect-ratio") {
    return viewport.height > 0 &&
        compare(test.op, viewport.width / viewport.height, test.number);
  }
  if (feature == "resolution") {
    return compare(test.op, viewport.scale, test.number);
  }
  if (feature == "orientation") {
    std::string actual =
        viewport.height >= viewport.width ? "portrait" : "landscape";
    return compareKeyword(test.op, actual, test.keyword, true);
  }
  if (feature == "prefers-color-scheme") {
    return compareKeyword(
        test.op, environment.dark ? "dark" : "light", test.keyword, true);
  }
  if (feature == "prefers-reduced-motion") {
    return compareKeyword(
        test.op,
        environment.reducedMotion ? "reduce" : "no-preference",
        test.keyword,
        environment.reducedMotion);
  }
  if (feature == "prefers-contrast") {
    return compareKeyword(
        test.op,
        environment.contrast,
        test.keyword,
        environment.contrast != "no-preference");
  }
  if (feature == "forced-colors") {
    return compareKeyword(test.op, "none", test.keyword, false);
  }
  if (feature == "hover" || feature == "any-hover") {
    const auto& actual =
        feature == "hover" ? environment.hover : environment.anyHover;
    return compareKeyword(test.op, actual, test.keyword, actual != "none");
  }
  if (feature == "pointer" || feature == "any-pointer") {
    const auto& actual =
        feature == "pointer" ? environment.pointer : environment.anyPointer;
    return compareKeyword(test.op, actual, test.keyword, actual != "none");
  }
  return false;
}

bool evaluateNth(const Input::NthTest& test, size_t position) {
  bool matches;
  auto p = static_cast<int>(position);
  if (test.a == 0) {
    matches = p == test.b;
  } else {
    int n = (p - test.b) / test.a;
    matches = n >= 0 && test.a * n + test.b == p;
  }
  return (test.flags & kNthNegated) != 0 ? !matches : matches;
}

// --- Custom property scopes --------------------------------------------------

// A declaration without a value is invalid at computed-value time: it shadows
// what its name would inherit, and a reader's fallback applies
using Declarations = std::unordered_map<std::string, std::optional<std::string>>;

struct Scope {
  std::shared_ptr<const Scope> parent;
  Tag provider{0};
  Declarations values;
};

const std::optional<std::string>* findInScope(
    const Scope* scope,
    std::string_view name,
    Tag& provider) {
  for (; scope != nullptr; scope = scope->parent.get()) {
    auto found = scope->values.find(std::string{name});
    if (found != scope->values.end()) {
      provider = scope->provider;
      return &found->second;
    }
  }
  return nullptr;
}

/*
 * Substitutes the `var()` references among one scope's declarations (`raw`),
 * reading names it does not declare through `inherited`. A declaration in a
 * reference cycle, or one whose reference fails without a fallback, has no
 * value (css-variables-1 §2.3 and §3).
 */
Declarations resolveDeclarations(
    const std::unordered_map<std::string, std::string>& raw,
    nativestyle::ValueContext base,
    const std::function<std::optional<std::string>(std::string_view)>& inherited) {
  Declarations done;
  std::vector<std::string> stack;
  std::unordered_set<std::string> cyclic;
  std::function<std::optional<std::string>(const std::string&)> resolve;
  resolve = [&](const std::string& name) -> std::optional<std::string> {
    if (auto found = done.find(name); found != done.end()) {
      return found->second;
    }
    if (auto active = std::find(stack.begin(), stack.end(), name);
        active != stack.end()) {
      cyclic.insert(active, stack.end());
      return std::nullopt;
    }
    stack.push_back(name);
    auto context = base;
    context.lookup = [&](std::string_view inner) -> std::optional<std::string> {
      std::string key{inner};
      return raw.contains(key) ? resolve(key) : inherited(inner);
    };
    auto value = nativestyle::substituteVariables(raw.at(name), context);
    stack.pop_back();
    if (cyclic.contains(name)) {
      value.reset();
    }
    done[name] = value;
    return value;
  };
  for (const auto& [name, text] : raw) {
    resolve(name);
  }
  return done;
}

} // namespace

// --- Per-surface state ---------------------------------------------------------

// How many patched props a surface shares before it starts over
constexpr size_t kSharedPatchLimit = 512;

struct NativeStyle::Surface {
  struct PropsEntry {
    std::weak_ptr<const Props> props;
    std::shared_ptr<const Input> input;
    // For props this class produced, the authored props they patch
    Props::Shared authored;
    // For props React produced, the resolved values `predict` merged in,
    // and the values React itself gave the props references set, which a
    // value no longer predicted returns to
    folly::dynamic injected;
    folly::dynamic authoredValues;
  };

  // Patched props by the authored props they patch and the patch, shared by
  // every view of the surface: the views a handle styles alone share
  // authored props, so readers of one value share the props it patches in.
  // The entries hold the authored props, so their addresses stay theirs.
  struct SharedPatch {
    Props::Shared authored;
    folly::dynamic patch;
    Props::Shared props;
  };
  std::unordered_map<const Props*, std::vector<SharedPatch>> sharedPatches;
  size_t sharedPatchCount{0};

  struct Record {
    std::weak_ptr<const ShadowNodeFamily> family;
    Props::Shared authored;
    std::shared_ptr<const Input> input;
    // Patched props for `authored` by patch, most recent last
    std::vector<std::pair<folly::dynamic, Props::Shared>> cache;
    // The custom properties the view declares, resolved, for its subtree
    std::shared_ptr<const Scope> scope;
    // The view's state the last time it was resolved
    uint32_t state{0};
    // The values its references resolved to, for `predict`
    folly::dynamic refs;
    // Whether the committed props differ from the ones React holds, whether
    // the view reads its position or its relatives, and the parent whose
    // children it reads
    bool modified{false};
    bool readsSiblings{false};
    std::optional<Tag> siblingParent;
    // The `color-scheme` and the container declaration in effect, from its
    // input or a variant that holds; the type is null for no container
    const std::string* scheme{nullptr};
    const std::string* containerType{nullptr};
    const std::vector<std::string>* containerNames{nullptr};
    // Where the last resolution registered this view as a reader
    std::vector<Tag> sources;
    std::vector<Tag> providers;
    std::vector<Tag> containers;
  };

  struct Pointer {
    std::unordered_set<Tag> hovered;
    std::unordered_set<Tag> pressed;
    Tag hoverTarget{0};
    Tag pressTarget{0};
  };

  std::unordered_map<const Props*, PropsEntry> props;
  size_t propsAtLastPrune{0};
  std::unordered_map<Tag, Record> records;

  /*
   * What decides whether a React commit can skip the walk: payloads React
   * attached or removed since its last commit that walked, committed views
   * whose props React does not hold, and views that read their position,
   * their relatives or an inherited value, which a React change can affect
   * without React cloning them. Only a React commit's walk clears `pending`:
   * React clones views for its next commit while native restyles commit.
   */
  size_t pending{0};
  size_t modified{0};
  size_t siblingReaders{0};
  // The parents whose children read their positions or their siblings, with
  // how many of their children do
  std::unordered_map<Tag, size_t> siblingParents;

  /*
   * Whether the records describe the committed tree. A walk updates them for
   * the tree it produces, which may never mount: its commit can fail on a
   * concurrent commit, or a later hook can cancel it. A walk counts once
   * `didCommit` sees its commit land with no walk run since; until then the
   * next walk starts over from the whole tree.
   */
  bool confirmed{true};
  uint64_t walks{0};

  // The container sizes each follow-up read since the last commit or input
  // that did not come from one, as hashes: a container whose size follows
  // its queries' results can keep resizing, as React Native has no size
  // containment, and the chain stops when it comes back to sizes it saw
  std::vector<size_t> followUps;

  // Container readers whose follow-up restyle could not run, for the next walk
  std::unordered_set<Tag> deferred;

  void setModified(Record& record, bool modified) {
    if (record.modified != modified) {
      record.modified = modified;
      modified ? ++this->modified : --this->modified;
    }
  }

  void setStructureReader(
      Record& record,
      bool reads,
      std::optional<Tag> siblingParent) {
    if (record.readsSiblings != reads) {
      record.readsSiblings = reads;
      reads ? ++siblingReaders : --siblingReaders;
    }
    if (record.siblingParent != siblingParent) {
      if (record.siblingParent) {
        auto found = siblingParents.find(*record.siblingParent);
        if (--found->second == 0) {
          siblingParents.erase(found);
        }
      }
      record.siblingParent = siblingParent;
      if (siblingParent) {
        ++siblingParents[*siblingParent];
      }
    }
  }

  void forget(Tag tag, Record& record) {
    unregister(tag, record);
    setModified(record, false);
    setStructureReader(record, false, std::nullopt);
    interactionSources.erase(tag);
  }

  // Drops what earlier walks derived, before a walk over the whole tree
  void resetDerived() {
    for (auto& [tag, record] : records) {
      forget(tag, record);
      record.scope.reset();
      record.state = 0;
      record.refs = nullptr;
      record.scheme = nullptr;
      record.containerType = nullptr;
      record.containerNames = nullptr;
    }
    readersBySource.clear();
    tokenReaders.clear();
    environmentReaders.clear();
    withinReaders.clear();
    descendantReaders.clear();
    containerReaders.clear();
    containerReadersBySource.clear();
    inheritedReaders.clear();
    ancestorReaders.clear();
    interactionSources.clear();
  }

  // Interaction state
  std::unordered_map<int, Pointer> pointers;
  std::unordered_map<Tag, std::array<size_t, 2>> pointerCounts;
  Tag focused{0};
  bool focusVisible{false};
  std::unordered_set<Tag> focusPath;
  std::chrono::steady_clock::time_point lastPointerDown{};

  // Readers of each kind of input
  std::unordered_map<Tag, std::unordered_set<Tag>> readersBySource;
  std::unordered_map<Tag, std::unordered_set<Tag>> tokenReaders;
  std::unordered_set<Tag> environmentReaders;
  std::unordered_set<Tag> withinReaders;
  std::unordered_set<Tag> descendantReaders;
  std::unordered_set<Tag> containerReaders;
  // Query containers to the views whose conditions read their size
  std::unordered_map<Tag, std::unordered_set<Tag>> containerReadersBySource;
  // Views whose values read an inherited color, font size or color scheme
  std::unordered_set<Tag> inheritedReaders;
  // Views whose conditions read a marked ancestor, matched or not
  std::unordered_set<Tag> ancestorReaders;
  std::unordered_set<Tag> interactionSources;

  Viewport viewport;
  // The root scope for this surface's viewport, and the version it was built at
  std::shared_ptr<const Scope> rootScope;
  uint64_t rootScopeVersion{0};
  Viewport rootScopeViewport;

  uint32_t interactionBits(Tag tag) const {
    uint32_t bits = 0;
    if (tag == focused && tag != 0) {
      bits |= kFocus | (focusVisible ? kFocusVisible : 0);
    }
    if (focusPath.contains(tag)) {
      bits |= kFocusWithin;
      if (tag != focused) {
        bits |= kHasFocus | (focusVisible ? kHasFocusVisible : 0);
      }
    }
    if (auto found = pointerCounts.find(tag); found != pointerCounts.end()) {
      if (found->second[0] != 0) {
        bits |= kHover;
      }
      if (found->second[1] != 0) {
        bits |= kActive;
      }
      for (const auto& [id, pointer] : pointers) {
        if (pointer.hovered.contains(tag) && pointer.hoverTarget != tag) {
          bits |= kHasHover;
        }
        if (pointer.pressed.contains(tag) && pointer.pressTarget != tag) {
          bits |= kHasActive;
        }
      }
    }
    return bits;
  }

  void unregister(Tag tag, Record& record) {
    for (auto source : record.sources) {
      if (auto found = readersBySource.find(source);
          found != readersBySource.end()) {
        found->second.erase(tag);
        if (found->second.empty()) {
          readersBySource.erase(found);
        }
      }
    }
    for (auto provider : record.providers) {
      if (auto found = tokenReaders.find(provider); found != tokenReaders.end()) {
        found->second.erase(tag);
        if (found->second.empty()) {
          tokenReaders.erase(found);
        }
      }
    }
    for (auto container : record.containers) {
      if (auto found = containerReadersBySource.find(container);
          found != containerReadersBySource.end()) {
        found->second.erase(tag);
        if (found->second.empty()) {
          containerReadersBySource.erase(found);
        }
      }
    }
    record.sources.clear();
    record.providers.clear();
    record.containers.clear();
    environmentReaders.erase(tag);
    withinReaders.erase(tag);
    descendantReaders.erase(tag);
    containerReaders.erase(tag);
    inheritedReaders.erase(tag);
    ancestorReaders.erase(tag);
  }

  void prune() {
    if (props.size() < 2 * propsAtLastPrune + 64) {
      return;
    }
    std::erase_if(props, [](const auto& entry) {
      return entry.second.props.expired();
    });
    for (auto it = records.begin(); it != records.end();) {
      if (it->second.family.expired()) {
        forget(it->first, it->second);
        it = records.erase(it);
      } else {
        ++it;
      }
    }
    propsAtLastPrune = props.size();
  }
};

// The state of one resolution pass over a tree
struct NativeStyle::Pass {
  Surface& surface;
  const PropsParserContext& parserContext;
  const Environment& environment;
  const std::shared_ptr<const Scope>& rootScope;
  // Views to re-resolve, and the views on the paths to them
  std::unordered_set<Tag> dirty;
  std::unordered_set<Tag> visit;
  // Whether the pass resolves every view, from no earlier state
  bool full{false};
  // The variants of the view being resolved that hold, reused across views
  std::vector<const NativeStyleInput::Variant*> holding;
};

// What a view inherits from the path above it
struct NativeStyle::Context {
  std::shared_ptr<const Scope> scope;
  // Marked ancestors with their parents and positions, nearest last
  struct Marked {
    const std::string* marker;
    const ShadowNode* node;
    const ShadowNode* parent;
    size_t index;
  };
  std::vector<Marked> markers;
  // Query containers, nearest last
  struct Container {
    const ShadowNode* node;
    const std::string* type;
    const std::vector<std::string>* names;
  };
  std::vector<Container> containers;
  // The font size the view inherits, which `em` resolves against
  std::optional<float> fontSize;
  // The nearest `color-scheme` declaration, which `light-dark()` follows
  const std::string* colorScheme{nullptr};
  // The nearest `color`, packed ARGB, which `currentcolor` takes
  std::optional<int32_t> color;
};

namespace {

// Process-wide inputs: `defineVars` defaults and the environment
struct Globals {
  std::mutex mutex;
  folly::dynamic rootTokens = folly::dynamic::object();
  Environment environment;
  // Bumped when the tokens or the environment change, so each surface
  // rebuilds its root scope
  uint64_t version{1};
};

Globals& globals() {
  static Globals instance;
  return instance;
}

std::shared_ptr<const Scope> buildRootScope(
    const folly::dynamic& tokens,
    const Environment& environment,
    const Viewport& viewport) {
  // Root values may refer to one another; each resolves in the root scope
  std::unordered_map<std::string, std::string> raw;
  for (const auto& [key, value] : tokens.items()) {
    if (!key.isString()) {
      continue;
    }
    if (value.isString()) {
      raw[key.getString()] = value.getString();
    } else if (value.isArray()) {
      // Conditional defaults: the last alternative whose media condition holds
      std::string picked;
      for (const auto& alternative : value) {
        if (!alternative.isArray() || alternative.size() != 2 ||
            !alternative[1].isString()) {
          continue;
        }
        if (alternative[0].isNull()) {
          picked = alternative[1].getString();
          continue;
        }
        auto condition = parseCondition(alternative[0]);
        if (!condition) {
          continue;
        }
        bool holds = condition->require == 0 && condition->forbid == 0 &&
            condition->relations.empty() && condition->nth.empty();
        for (const auto& test : condition->media) {
          holds = holds && evaluateMedia(test, environment, viewport);
        }
        if (holds) {
          picked = alternative[1].getString();
        }
      }
      raw[key.getString()] = picked;
    }
  }
  auto scope = std::make_shared<Scope>();
  scope->values = resolveDeclarations(
      raw, nativestyle::ValueContext{}, [](std::string_view) {
        return std::optional<std::string>{};
      });
  return scope;
}

} // namespace

// --- Parsing -----------------------------------------------------------------

std::shared_ptr<const NativeStyleInput> NativeStyle::parse(
    const folly::dynamic& payload) {
  if (!payload.isObject()) {
    return nullptr;
  }
  auto input = std::make_shared<Input>();
  if (auto variants = payload.get_ptr("v"); variants && variants->isArray()) {
    for (const auto& entry : *variants) {
      if (!entry.isArray() || entry.size() != 2 || !entry[1].isObject()) {
        continue;
      }
      auto condition = parseCondition(entry[0]);
      if (!condition) {
        continue;
      }
      noteCondition(*input, *condition);
      Input::Variant variant;
      variant.condition = std::move(*condition);
      variant.patch = entry[1];
      variant.resolve = patchNeedsResolution(variant.patch);
      for (const auto& [key, value] : variant.patch.items()) {
        input->variantTokens |=
            key.isString() && key.getString().starts_with("--");
      }
      if (auto type = variant.patch.get_ptr("$containerType");
          type != nullptr && type->isString()) {
        variant.containerType = type->getString();
      }
      if (auto names = variant.patch.get_ptr("$containerName");
          names != nullptr && names->isString()) {
        variant.containerNames.emplace();
        std::string text = names->getString();
        size_t start = 0;
        while (start < text.size()) {
          auto end = text.find(' ', start);
          end = end == std::string::npos ? text.size() : end;
          if (end > start && text.substr(start, end - start) != "none") {
            variant.containerNames->push_back(text.substr(start, end - start));
          }
          start = end + 1;
        }
      }
      input->readsMedia |= variant.resolve;
      input->variants.push_back(std::move(variant));
    }
  }
  if (auto refs = payload.get_ptr("r"); refs && refs->isObject()) {
    input->refs = *refs;
    input->readsMedia = true;
  }
  if (auto tokens = payload.get_ptr("t"); tokens && tokens->isObject()) {
    for (const auto& [key, value] : tokens->items()) {
      Input::Token token;
      token.name = key.asString();
      if (value.isString()) {
        token.alternatives.emplace_back(std::nullopt, value.getString());
      } else if (value.isNumber()) {
        token.alternatives.emplace_back(std::nullopt, value.asString());
      } else if (value.isArray()) {
        for (const auto& alternative : value) {
          if (!alternative.isArray() || alternative.size() != 2) {
            continue;
          }
          auto text = alternative[1].isString() ? alternative[1].getString()
                                                : alternative[1].asString();
          if (alternative[0].isNull()) {
            token.alternatives.emplace_back(std::nullopt, text);
          } else if (auto condition = parseCondition(alternative[0])) {
            noteCondition(*input, *condition);
            token.alternatives.emplace_back(std::move(*condition), text);
          }
        }
      }
      input->tokens.push_back(std::move(token));
    }
  }
  if (auto scheme = payload.get_ptr("s"); scheme && scheme->isString()) {
    input->colorScheme = scheme->getString();
    input->readsMedia = true;
  }
  if (auto container = payload.get_ptr("c"); container && container->isObject()) {
    input->container = true;
    if (auto type = container->get_ptr("t"); type && type->isString()) {
      input->containerType = type->getString();
    }
    if (auto names = container->get_ptr("n"); names && names->isArray()) {
      for (const auto& name : *names) {
        if (name.isString()) {
          input->containerNames.push_back(name.getString());
        }
      }
    }
  }
  if (auto generated = payload.get_ptr("g"); generated && generated->isBool()) {
    input->generated = generated->getBool();
  }
  if (auto markers = payload.get_ptr("m"); markers && markers->isArray()) {
    for (const auto& marker : *markers) {
      if (marker.isString()) {
        input->markers.push_back(marker.getString());
      }
    }
  }
  input->readsStructure |= (input->ownStates & kStructureStates) != 0;
  input->interactionSource = !input->markers.empty() ||
      (input->ownStates & (kPointerStates | kFocusStates | kHasHover | kHasActive)) != 0;
  return input;
}

const folly::dynamic& NativeStyle::references(const NativeStyleInput& input) {
  return input.refs;
}

// --- Tracking ------------------------------------------------------------------

NativeStyle::NativeStyle(
    const UIManager& uiManager,
    RuntimeExecutor runtimeExecutor)
    : uiManager_(uiManager),
      runtimeExecutor_(std::move(runtimeExecutor)),
      owner_(uiManager.weak_from_this()),
      owned_(!owner_.expired()),
      registry_(std::make_unique<NativeStyleRegistry>()) {}

NativeStyleRegistry& NativeStyle::registry() const {
  return *registry_;
}

void NativeStyle::restyleLater(
    const std::weak_ptr<NativeStyle>& weak,
    SurfaceId surfaceId,
    std::unordered_set<Tag> dirty) {
  auto self = weak.lock();
  if (self == nullptr) {
    return;
  }
  // The UIManager stays alive while the restyle uses its registry
  auto owner = self->owner_.lock();
  if (self->owned_ && owner == nullptr) {
    return;
  }
  self->restyle(surfaceId, std::move(dirty));
}

NativeStyle::~NativeStyle() = default;

void NativeStyle::track(
    const ShadowNode& node,
    std::shared_ptr<const NativeStyleInput> input,
    folly::dynamic injected,
    folly::dynamic authoredValues,
    const ShadowTree* tree) {
  auto lock = std::scoped_lock{mutex_};
  auto surfaceId = node.getSurfaceId();
  // A node of a tree the registry holds that is not the surface's
  // registration: the surface started again, and what the earlier one
  // recorded is not its own
  if (tree != nullptr) {
    registerLocked(surfaceId, *tree);
  }
  auto& surface = surfaces_[surfaceId];
  if (!surface) {
    surface = std::make_unique<Surface>();
  }
  const auto& props = node.getProps();
  surface->props[props.get()] = Surface::PropsEntry{
      .props = props,
      .input = std::move(input),
      .authored = nullptr,
      .injected = std::move(injected),
      .authoredValues = std::move(authoredValues)};
  ++surface->pending;
  surface->prune();
}

folly::dynamic NativeStyle::predict(
    const ShadowNode& node,
    const std::shared_ptr<const NativeStyleInput>& input) {
  if (input == nullptr || !input->refs.isObject()) {
    return nullptr;
  }
  auto lock = std::scoped_lock{mutex_};
  auto surface = surfaces_.find(node.getSurfaceId());
  if (surface == surfaces_.end()) {
    return nullptr;
  }
  auto record = surface->second->records.find(node.getTag());
  if (record == surface->second->records.end() ||
      !record->second.refs.isObject() || record->second.input == nullptr ||
      (record->second.input != input &&
       record->second.input->refs != input->refs)) {
    return nullptr;
  }
  return record->second.refs;
}

void NativeStyle::untrack(const ShadowNode& node) {
  auto lock = std::scoped_lock{mutex_};
  if (auto surface = surfaces_.find(node.getSurfaceId());
      surface != surfaces_.end()) {
    ++surface->second->pending;
  }
}

NativeStyleSource NativeStyle::sourceFor(const ShadowNode& node) {
  auto lock = std::scoped_lock{mutex_};
  auto surface = surfaces_.find(node.getSurfaceId());
  if (surface == surfaces_.end()) {
    return {};
  }
  auto& entries = surface->second->props;
  const auto& props = node.getProps();
  auto entry = entries.find(props.get());
  if (entry == entries.end() || entry->second.props.lock() != props) {
    return {};
  }
  NativeStyleSource source{
      .input = entry->second.input, .authored = entry->second.authored};
  // The prediction the props a clone starts from hold, and the values React
  // gave the referenced props: the authored props' for props this class
  // produced
  if (source.authored == nullptr) {
    source.injected = entry->second.injected;
    source.authoredValues = entry->second.authoredValues;
  } else if (auto base = entries.find(source.authored.get());
             base != entries.end() &&
             base->second.props.lock() == source.authored) {
    source.injected = base->second.injected;
    source.authoredValues = base->second.authoredValues;
  }
  return source;
}

void NativeStyle::startSurface(const ShadowTree& tree) {
  auto surfaceId = tree.getSurfaceId();
  auto lock = std::scoped_lock{mutex_};
  // A surface started again under its ID starts from no state
  registerLocked(surfaceId, tree);
  surfaces_.erase(surfaceId);
  running_.insert(surfaceId);
}

bool NativeStyle::registerLocked(SurfaceId surfaceId, const ShadowTree& tree) {
  auto& registration = registrations_[surfaceId];
  if (registration.tree == &tree && !registration.retired) {
    return false;
  }
  // The registry holds `tree`: it is no retired tree, whatever its address
  registration = Registration{
      .tree = &tree,
      .retiredBefore = registration.retired ? registration.tree
                                            : registration.retiredBefore};
  if (registration.retiredBefore == &tree) {
    registration.retiredBefore = nullptr;
  }
  surfaces_.erase(surfaceId);
  return true;
}

bool NativeStyle::ownsLocked(
    SurfaceId surfaceId,
    const ShadowTree& tree,
    bool views) {
  auto registration = registrations_.find(surfaceId);
  if (registration == registrations_.end()) {
    // The first tree to commit under an ID whose start was not reported
    registrations_[surfaceId] = Registration{.tree = &tree};
    return true;
  }
  if (registration->second.tree == &tree) {
    // A retired tree's commits, its last empty one included, whatever a
    // commit hook made of them
    return !registration->second.retired;
  }
  if (registration->second.retiredBefore == &tree) {
    // The tree retired before the surface's registration
    return false;
  }
  // A tree that commits after the retired one, or that commits views while
  // the registration's tree has stopped but not yet been retired, is the
  // surface started again under its ID: the registry holds one tree per ID,
  // and a stopped tree commits only through `SurfaceHandler::stop`, which
  // retires it first
  if (registration->second.retired || views) {
    registration->second = Registration{
        .tree = &tree,
        .retiredBefore = registration->second.retired
            ? registration->second.tree
            : registration->second.retiredBefore};
    surfaces_.erase(surfaceId);
    return true;
  }
  return false;
}

bool NativeStyle::isRunning(SurfaceId surfaceId) {
  auto lock = std::scoped_lock{mutex_};
  return running_.contains(surfaceId);
}

void NativeStyle::stopSurface(SurfaceId surfaceId) {
  auto lock = std::scoped_lock{mutex_};
  surfaces_.erase(surfaceId);
  running_.erase(surfaceId);
  registrations_.erase(surfaceId);
}

void NativeStyle::retireSurface(const ShadowTree& tree) {
  auto surfaceId = tree.getSurfaceId();
  auto lock = std::scoped_lock{mutex_};
  auto registration = registrations_.find(surfaceId);
  if (registration != registrations_.end() &&
      registration->second.tree != &tree && !registration->second.retired) {
    // A surface started again under the ID holds it
    return;
  }
  surfaces_.erase(surfaceId);
  running_.erase(surfaceId);
  // The retired tree stays known, so its last commits are told apart from a
  // surface started again under the ID
  registrations_[surfaceId] = Registration{.tree = &tree, .retired = true};
}



// --- Resolution ------------------------------------------------------------------

namespace {

using Surface = NativeStyle::Surface;
using Pass = NativeStyle::Pass;
using Context = NativeStyle::Context;

// Marks `tag` for re-resolution, and it and the path to it for the pass to
// visit
void markDirty(Pass& pass, Tag tag) {
  if (!pass.dirty.insert(tag).second) {
    return;
  }
  pass.visit.insert(tag);
  auto record = pass.surface.records.find(tag);
  if (record == pass.surface.records.end()) {
    return;
  }
  auto family = record->second.family.lock();
  for (auto parent = family ? family->getParent().lock() : nullptr;
       parent != nullptr;
       parent = parent->getParent().lock()) {
    if (!pass.visit.insert(parent->getTag()).second) {
      break;
    }
  }
}

// The text color a view's props set, packed ARGB
std::optional<int32_t> colorOf(const Props& props) {
  auto view = dynamic_cast<const BaseViewProps*>(&props);
  if (view == nullptr || !view->inheritedColor) {
    return std::nullopt;
  }
  auto components = colorComponentsFromColor(view->inheritedColor);
  auto channel = [](float value) {
    return static_cast<uint32_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255));
  };
  uint32_t argb = (channel(components.alpha) << 24) |
      (channel(components.red) << 16) | (channel(components.green) << 8) |
      channel(components.blue);
  return std::bit_cast<int32_t>(argb);
}

// The font size a view's props set, NaN when they set none
float ownFontSizeOf(const Props& props) {
  auto view = dynamic_cast<const BaseViewProps*>(&props);
  return view != nullptr ? view->inheritedFontSize
                         : std::numeric_limits<float>::quiet_NaN();
}

// The font size a view inherits: the resolved one of its nearest ancestor
// that sets one, else React Native's default
float inheritedFontSizeOf(const Context& context) {
  return context.fontSize.value_or(14);
}

// Whether the view `tag` is a descendant of the view `ancestor`, by the
// parents its family last had
bool isBelow(const Surface& surface, Tag tag, Tag ancestor) {
  auto record = surface.records.find(tag);
  if (record == surface.records.end()) {
    return false;
  }
  auto family = record->second.family.lock();
  for (auto parent = family ? family->getParent().lock() : nullptr;
       parent != nullptr;
       parent = parent->getParent().lock()) {
    if (parent->getTag() == ancestor) {
      return true;
    }
  }
  return false;
}

// Marks the views of `readers` below `ancestor` for re-resolution
void invalidateBelow(
    Pass& pass,
    const std::unordered_set<Tag>& readers,
    Tag ancestor) {
  std::vector<Tag> below;
  for (auto reader : readers) {
    if (reader != ancestor && isBelow(pass.surface, reader, ancestor)) {
      below.push_back(reader);
    }
  }
  for (auto reader : below) {
    markDirty(pass, reader);
  }
}

uint32_t propsBits(const Props& props) {
  auto accessibility = dynamic_cast<const AccessibilityProps*>(&props);
  if (accessibility == nullptr || !accessibility->accessibilityState) {
    return 0;
  }
  const auto& state = *accessibility->accessibilityState;
  return (state.disabled ? kDisabled : 0) |
      (state.checked == AccessibilityState::Checked ? kChecked : 0);
}

const Surface::PropsEntry* entryFor(Surface& surface, const ShadowNode& node) {
  const auto& props = node.getProps();
  auto entry = surface.props.find(props.get());
  if (entry == surface.props.end() || entry->second.props.lock() != props) {
    return nullptr;
  }
  return &entry->second;
}

// Whether a child is a box the JSX runtime generated for a pseudo-element
bool isGenerated(Surface& surface, const ShadowNode& node) {
  if (!node.getTraits().check(ShadowNodeTraits::Trait::PropsHook)) {
    return false;
  }
  const auto* entry = entryFor(surface, node);
  return entry != nullptr && entry->input->generated;
}

uint32_t structureBits(
    Surface& surface,
    const ShadowNode* parent,
    size_t index,
    const ShadowNode& node) {
  bool empty = true;
  for (const auto& child : node.getChildren()) {
    empty = empty && isGenerated(surface, *child);
  }
  uint32_t bits = empty ? kEmpty : 0;
  if (parent == nullptr) {
    return bits | kFirstChild | kLastChild | kOnlyChild | kFirstOfType |
        kLastOfType | kOnlyOfType;
  }
  const auto& siblings = parent->getChildren();
  const auto* name = node.getComponentName();
  bool first = true;
  bool last = true;
  bool before = false;
  bool after = false;
  for (size_t i = 0; i < siblings.size(); ++i) {
    if (i == index || isGenerated(surface, *siblings[i])) {
      continue;
    }
    (i < index ? first : last) = false;
    if (siblings[i]->getComponentName() == name) {
      (i < index ? before : after) = true;
    }
  }
  if (first) {
    bits |= kFirstChild;
  }
  if (last) {
    bits |= kLastChild;
  }
  if (first && last) {
    bits |= kOnlyChild;
  }
  if (!before) {
    bits |= kFirstOfType;
  }
  if (!after) {
    bits |= kLastOfType;
  }
  if (!before && !after) {
    bits |= kOnlyOfType;
  }
  return bits;
}

size_t nthPosition(
    Surface& surface,
    const ShadowNode* parent,
    size_t index,
    const ShadowNode& node,
    uint8_t flags) {
  if (parent == nullptr) {
    return 1;
  }
  const auto& siblings = parent->getChildren();
  const auto* name = node.getComponentName();
  auto counts = [&](size_t i) {
    return ((flags & kNthOfType) == 0 || siblings[i]->getComponentName() == name) &&
        !isGenerated(surface, *siblings[i]);
  };
  size_t position = 1;
  if ((flags & kNthFromEnd) != 0) {
    for (size_t i = index + 1; i < siblings.size(); ++i) {
      position += counts(i) ? 1 : 0;
    }
  } else {
    for (size_t i = 0; i < index; ++i) {
      position += counts(i) ? 1 : 0;
    }
  }
  return position;
}


bool hasMarker(const Input& input, const std::string& marker) {
  return std::find(input.markers.begin(), input.markers.end(), marker) !=
      input.markers.end();
}

class Resolver {
 public:
  Resolver(Pass& pass, Context& context) : pass_(pass), context_(context) {}

  // The props `node` should commit with, or null to keep its own. `existed`
  // tells whether the view was in the committed tree.
  Props::Shared resolve(
      const ShadowNode& node,
      const ShadowNode* parent,
      size_t index,
      bool existed) {
    auto& surface = pass_.surface;
    const auto* entry = entryFor(surface, node);
    if (entry == nullptr) {
      return nullptr;
    }
    auto input = entry->input;
    auto authored = entry->authored ? entry->authored : node.getProps();
    auto tag = node.getTag();
    auto& record = surface.records[tag];
    record.family = node.getFamilyShared();
    surface.unregister(tag, record);
    tag_ = tag;
    record_ = &record;
    existed_ = existed;
    node_ = &node;
    parent_ = parent;
    index_ = index;
    readsInherited_ = false;

    uint32_t state = surface.interactionBits(tag) | propsBits(*authored) |
        (pass_.environment.rtl ? kRtl : 0);
    if (input->readsStructure) {
      state |= structureBits(surface, parent, index, node);
    }
    // Relatives that read the view's accessibility state follow it; React
    // re-renders the view, not them
    if (existed && ((record.state ^ state) & kPropsStates) != 0) {
      invalidateSources(tag);
    }
    state_ = state;
    record.state = state;

    if (input->interactionSource) {
      surface.interactionSources.insert(tag);
    }
    if ((input->ownStates & (kPointerStates | kFocusStates)) != 0) {
      registerSource(tag);
    }
    if ((input->ownStates & kWithinStates) != 0) {
      surface.withinReaders.insert(tag);
    }
    if (input->readsMedia) {
      surface.environmentReaders.insert(tag);
    }
    // Markers that change change what the ancestor relations below match; a
    // view's first payload changes them from none
    static const std::vector<std::string> kNone;
    if (existed &&
        (record.input != nullptr ? record.input->markers : kNone) != input->markers) {
      invalidateBelow(pass_, surface.ancestorReaders, tag);
    }

    declareTokens(*input);
    for (const auto& marker : input->markers) {
      context_.markers.push_back({&marker, &node, parent, index});
    }

    pass_.holding.clear();
    for (const auto& variant : input->variants) {
      if (holds(variant.condition)) {
        pass_.holding.push_back(&variant);
      }
    }

    // The container declaration in effect: the last holding variant's type
    // and names, else the view's own. One that changes changes what the
    // container queries below match.
    const std::string* containerType = input->container ? &input->containerType : nullptr;
    const std::vector<std::string>* containerNames = &input->containerNames;
    for (const auto* variant : pass_.holding) {
      if (variant->containerType) {
        containerType = &*variant->containerType;
      }
      if (variant->containerNames) {
        containerNames = &*variant->containerNames;
      }
    }
    if (containerType != nullptr && *containerType == "normal") {
      containerType = nullptr;
    }
    if (existed) {
      auto describe = [](const std::string* type, const std::vector<std::string>* names) {
        return type == nullptr ? std::pair<std::string, std::vector<std::string>>{}
                               : std::pair{*type, *names};
      };
      if (describe(record.containerType, record.containerNames) !=
          describe(containerType, containerNames)) {
        invalidateBelow(pass_, surface.containerReaders, tag);
      }
    }
    record.containerType = containerType;
    record.containerNames = containerNames;
    if (containerType != nullptr) {
      context_.containers.push_back({&node, containerType, containerNames});
    }

    // The color scheme in effect, which `light-dark()` here and below reads:
    // the last holding variant's, else the view's own
    const std::string* scheme =
        input->colorScheme.empty() ? nullptr : &input->colorScheme;
    for (const auto* variant : pass_.holding) {
      if (auto value = variant->patch.get_ptr("$colorScheme");
          value != nullptr && value->isString()) {
        scheme = &value->getString();
      }
    }
    if (existed && (record.scheme == nullptr ? std::string_view{} : *record.scheme) !=
            (scheme == nullptr ? std::string_view{} : *scheme)) {
      invalidateBelow(pass_, surface.inheritedReaders, tag);
    }
    record.scheme = scheme;
    if (scheme != nullptr) {
      context_.colorScheme = scheme;
    }

    // The view's own font size and color first: its `em` lengths and
    // unitless line height take the one, its `currentcolor` the other. The
    // last variant that holds and sets one wins over the base.
    folly::dynamic refs = folly::dynamic::object();
    const auto* refFontSize =
        input->refs.isObject() ? input->refs.get_ptr("fontSize") : nullptr;
    const auto* refColor =
        input->refs.isObject() ? input->refs.get_ptr("color") : nullptr;
    const folly::dynamic* variantFontSize = nullptr;
    const folly::dynamic* variantColor = nullptr;
    bool resolveVariantFontSize = false;
    bool resolveVariantColor = false;
    for (const auto* variant : pass_.holding) {
      if (auto value = variant->patch.get_ptr("fontSize")) {
        variantFontSize = value;
        resolveVariantFontSize = variant->resolve;
      }
      if (auto value = variant->patch.get_ptr("color")) {
        variantColor = value;
        resolveVariantColor = variant->resolve;
      }
    }
    ownColor_ = colorOf(*authored);
    ownFontSize_.reset();
    if (refFontSize != nullptr) {
      refs["fontSize"] = resolveValue("fontSize", *refFontSize);
    }
    if (refColor != nullptr) {
      refs["color"] = resolveValue("color", *refColor);
    }
    auto fontSize = variantFontSize != nullptr
        ? (resolveVariantFontSize ? resolveValue("fontSize", *variantFontSize)
                                  : *variantFontSize)
        : (refFontSize != nullptr ? refs["fontSize"] : folly::dynamic{nullptr});
    // Without one, the authored font size: the committed props a restyle
    // walks through hold the last resolution's
    if (fontSize.isNumber()) {
      ownFontSize_ = static_cast<float>(fontSize.asDouble());
    } else if (auto authoredSize = ownFontSizeOf(*authored); !std::isnan(authoredSize)) {
      ownFontSize_ = authoredSize;
    }
    auto color = variantColor != nullptr
        ? (resolveVariantColor ? resolveValue("color", *variantColor)
                               : *variantColor)
        : (refColor != nullptr ? refs["color"] : folly::dynamic{nullptr});
    if (color.isInt()) {
      ownColor_ = static_cast<int32_t>(color.asInt());
    }
    if (input->refs.isObject()) {
      for (const auto& [key, value] : input->refs.items()) {
        if (key != "color" && key != "fontSize") {
          refs[key] = resolveValue(key.getString(), value);
        }
      }
    }
    // Props React built with predicted values already hold those values; a
    // prediction that missed is corrected, and a value it no longer sets
    // returns to what React gave the prop, or to its default
    folly::dynamic patch = folly::dynamic::object();
    if (entry->injected.isObject()) {
      if (entry->injected != refs) {
        patch = refs;
        for (const auto& [key, value] : entry->injected.items()) {
          if (refs.find(key) == refs.items().end()) {
            const auto* authoredValue = entry->authoredValues.isObject()
                ? entry->authoredValues.get_ptr(key)
                : nullptr;
            patch[key] = authoredValue != nullptr ? *authoredValue : nullptr;
          }
        }
      }
    } else {
      patch = refs;
    }
    record.refs = std::move(refs);
    for (const auto* variant : pass_.holding) {
      for (const auto& [key, value] : variant->patch.items()) {
        const auto& name = key.getString();
        // Custom properties and the cascade's own values (`$colorScheme`) are
        // not props
        if (name.starts_with("--") || name.starts_with("$")) {
          continue;
        }
        patch[key] = variant->resolve ? resolveValue(name, value) : value;
      }
    }

    auto result = patched(node, record, authored, std::move(patch));
    record.authored = authored;
    record.input = input;
    surface.setModified(record, result != authored);
    surface.setStructureReader(
        record,
        input->readsStructure || input->readsRelations,
        (input->readsStructure || input->readsSiblingRelations) &&
                parent != nullptr
            ? std::optional<Tag>{parent->getTag()}
            : std::nullopt);
    if (readsInherited_) {
      surface.inheritedReaders.insert(tag);
    }
    if (result != authored) {
      auto& entry = surface.props[result.get()];
      if (entry.props.lock() != result) {
        entry = Surface::PropsEntry{
            .props = result, .input = input, .authored = authored};
      }
    }
    return result == node.getProps() ? nullptr : result;
  }

  // Pushes what an unchanged view gives its subtree
  void enter(const ShadowNode& node, const ShadowNode* parent, size_t index) {
    auto& surface = pass_.surface;
    auto record = surface.records.find(node.getTag());
    const auto* entry = entryFor(surface, node);
    if (entry == nullptr) {
      return;
    }
    if (record != surface.records.end() && record->second.scope) {
      context_.scope = record->second.scope;
    }
    for (const auto& marker : entry->input->markers) {
      context_.markers.push_back({&marker, &node, parent, index});
    }
    if (record != surface.records.end() && record->second.containerType != nullptr) {
      context_.containers.push_back(
          {&node, record->second.containerType, record->second.containerNames});
    }
    if (record != surface.records.end() && record->second.scheme != nullptr) {
      context_.colorScheme = record->second.scheme;
    } else if (!entry->input->colorScheme.empty()) {
      context_.colorScheme = &entry->input->colorScheme;
    }
  }

 private:
  Props::Shared patched(
      const ShadowNode& node,
      Surface::Record& record,
      const Props::Shared& authored,
      folly::dynamic patch) {
    if (record.authored != authored) {
      record.cache.clear();
    }
    if (patch.empty()) {
      return authored;
    }
    for (const auto& [cachedPatch, props] : record.cache) {
      if (cachedPatch == patch) {
        return props;
      }
    }
    auto& surface = pass_.surface;
    auto& shared = surface.sharedPatches[authored.get()];
    Props::Shared props;
    for (const auto& entry : shared) {
      if (entry.patch == patch) {
        props = entry.props;
        break;
      }
    }
    if (props == nullptr) {
      props = node.getComponentDescriptor().cloneProps(
          pass_.parserContext, authored, RawProps(folly::dynamic{patch}));
      // Bounded: past the limit the surface starts over
      if (surface.sharedPatchCount >= kSharedPatchLimit) {
        surface.sharedPatches.clear();
        surface.sharedPatchCount = 0;
        surface.sharedPatches[authored.get()].push_back({authored, patch, props});
      } else {
        shared.push_back({authored, patch, props});
      }
      surface.sharedPatchCount++;
    }
    if (record.cache.size() >= 4) {
      record.cache.erase(record.cache.begin());
    }
    record.cache.emplace_back(std::move(patch), props);
    return props;
  }

  void registerSource(Tag source) {
    pass_.surface.readersBySource[source].insert(tag_);
    record_->sources.push_back(source);
  }

  void registerProvider(Tag provider) {
    auto& readers = pass_.surface.tokenReaders[provider];
    if (readers.insert(tag_).second) {
      record_->providers.push_back(provider);
    }
  }

  // Marks every view that read `source`'s state for re-resolution
  void invalidateSources(Tag source) {
    auto readers = pass_.surface.readersBySource.find(source);
    if (readers == pass_.surface.readersBySource.end()) {
      return;
    }
    std::vector<Tag> dependents(readers->second.begin(), readers->second.end());
    for (auto reader : dependents) {
      if (reader != tag_) {
        markDirty(pass_, reader);
      }
    }
  }

  // Notes whether CSS text depends on what the view inherits: `light-dark()`
  // the color scheme, `em` the font size. Over-noting costs a re-resolution.
  void noteInherited(std::string_view text) {
    if (text.find("light-dark(") != std::string_view::npos ||
        (!ownFontSize_ && text.find("em") != std::string_view::npos)) {
      readsInherited_ = true;
    }
  }

  // `fontSize` resolves `em` against the font size the view inherits; other
  // properties against the view's own
  nativestyle::ValueContext valueContext(bool forFontSize = false) {
    nativestyle::ValueContext context;
    context.dark = usesDark();
    context.viewportWidth = pass_.surface.viewport.width;
    context.viewportHeight = pass_.surface.viewport.height;
    context.fontSize = forFontSize
        ? inheritedFontSizeOf(context_)
        : ownFontSize_.value_or(inheritedFontSizeOf(context_));
    context.lookup = [this](std::string_view name) -> std::optional<std::string> {
      Tag provider = 0;
      const auto* value = findInScope(context_.scope.get(), name, provider);
      if (value == nullptr) {
        value = findInScope(pass_.rootScope.get(), name, provider);
        provider = 0;
      }
      // A miss reads from the root too: a declaration added above the view
      // later invalidates the root's readers below it
      if (provider != tag_) {
        registerProvider(provider);
      }
      if (value == nullptr || !value->has_value()) {
        return std::nullopt;
      }
      noteInherited(**value);
      return **value;
    };
    return context;
  }

  folly::dynamic resolveValue(const std::string& property, const folly::dynamic& value) {
    if (!value.isString()) {
      return value;
    }
    const auto& text = value.getString();
    if (text == "currentcolor") {
      return currentColor(property);
    }
    if (property == "fontSize" && text.find("em") != std::string::npos) {
      readsInherited_ = true;
    }
    noteInherited(text);
    auto context = valueContext(property == "fontSize");
    auto substituted = nativestyle::substitute(text, context);
    if (!substituted) {
      return nullptr;
    }
    // `currentcolor` a variable or a color function carries
    if (replaceCurrentColor(*substituted, property)) {
      if (*substituted == "currentcolor") {
        return currentColor(property);
      }
    }
    return nativestyle::convert(property, *substituted, context);
  }

  // The color `currentcolor` names for `property`: the view's own color, else
  // the one it inherits, else black; for `color` itself, the inherited one
  int32_t currentColor(const std::string& property) {
    auto own = property == "color" ? std::nullopt : ownColor_;
    if (!own) {
      readsInherited_ = true;
    }
    return own.value_or(context_.color.value_or(
        static_cast<int32_t>(std::bit_cast<int32_t>(0xFF000000u))));
  }

  // Writes the current color into `text` for each `currentcolor` keyword, or
  // leaves a lone keyword for the caller; whether there was one
  bool replaceCurrentColor(std::string& text, const std::string& property) {
    static constexpr std::string_view kKeyword = "currentcolor";
    auto lower = [](char c) {
      return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    };
    auto find = [&](size_t from) {
      auto it = std::search(
          text.begin() + static_cast<std::ptrdiff_t>(from),
          text.end(),
          kKeyword.begin(),
          kKeyword.end(),
          [&](char a, char b) { return lower(a) == b; });
      return it == text.end() ? std::string::npos
                              : static_cast<size_t>(it - text.begin());
    };
    auto at = find(0);
    if (at == std::string::npos) {
      return false;
    }
    if (at == 0 && text.size() == kKeyword.size()) {
      text = "currentcolor";
      return true;
    }
    auto argb = std::bit_cast<uint32_t>(currentColor(property));
    auto replacement = "rgba(" + std::to_string((argb >> 16) & 0xFF) + ", " +
        std::to_string((argb >> 8) & 0xFF) + ", " + std::to_string(argb & 0xFF) +
        ", " + std::to_string(((argb >> 24) & 0xFF) / 255.0) + ")";
    while (at != std::string::npos) {
      text.replace(at, kKeyword.size(), replacement);
      at = find(at + replacement.size());
    }
    return true;
  }

  // Resolves the custom properties the view declares, in its own scope, and
  // re-resolves their readers when they change
  void declareTokens(const Input& input) {
    if (input.tokens.empty() && !input.variantTokens) {
      if (record_->scope) {
        record_->scope.reset();
        invalidateReaders(context_.scope.get());
      }
      return;
    }
    auto inherited = context_.scope;
    // The raw text of each declaration that applies
    std::unordered_map<std::string, std::string> raw;
    for (const auto& token : input.tokens) {
      for (const auto& [condition, text] : token.alternatives) {
        if (!condition || holds(*condition)) {
          raw[token.name] = text;
        }
      }
    }
    for (const auto& variant : input.variants) {
      if (!holds(variant.condition)) {
        continue;
      }
      for (const auto& [key, value] : variant.patch.items()) {
        if (key.isString() && key.getString().starts_with("--")) {
          raw[key.getString()] = value.isString() ? value.getString() : value.asString();
        }
      }
    }
    auto scope = std::make_shared<Scope>();
    scope->parent = context_.scope;
    scope->provider = tag_;
    // A declaration's var() sees the view's other declarations, then what the
    // view inherits
    auto context = valueContext();
    scope->values = resolveDeclarations(raw, context, context.lookup);
    // Keep the scope while its values and parent stay, so the views below see
    // it unchanged. New values re-resolve the readers; a new parent alone
    // does not, as names found above are registered with their providers.
    if (record_->scope && record_->scope->values == scope->values) {
      if (record_->scope->parent == inherited) {
        context_.scope = record_->scope;
        return;
      }
      record_->scope = scope;
      context_.scope = scope;
      return;
    }
    record_->scope = scope;
    context_.scope = scope;
    invalidateReaders(inherited.get());
  }

  /*
   * Re-resolves the readers below this view after its declarations change:
   * the ones that read from it, and the ones that read a name from an ancestor
   * or the root and may now find it here. A view that was not in the committed
   * tree has only new descendants, which are resolved anyway.
   */
  void invalidateReaders(const Scope* inherited) {
    auto& surface = pass_.surface;
    auto invalidate = [&](Tag provider, bool onlyBelow) {
      auto readers = surface.tokenReaders.find(provider);
      if (readers == surface.tokenReaders.end()) {
        return;
      }
      std::vector<Tag> dependents;
      for (auto reader : readers->second) {
        if (reader != tag_ && (!onlyBelow || isBelow(surface, reader, tag_))) {
          dependents.push_back(reader);
        }
      }
      for (auto reader : dependents) {
        markDirty(pass_, reader);
      }
    };
    invalidate(tag_, false);
    if (!existed_) {
      return;
    }
    for (const auto* scope = inherited; scope != nullptr; scope = scope->parent.get()) {
      invalidate(scope->provider, true);
    }
    invalidate(0, true);
  }

  // The color scheme `light-dark()` picks (css-color-adjust-1 §2.1): the
  // preference when the nearest declaration allows both, the one it names
  // when it allows one, and light where nothing declares one
  bool usesDark() const {
    const auto* scheme = context_.colorScheme;
    if (scheme == nullptr) {
      return false;
    }
    bool light = scheme->find("light") != std::string::npos;
    bool dark = scheme->find("dark") != std::string::npos;
    if (dark && light) {
      return pass_.environment.dark;
    }
    return dark;
  }

  bool holds(const Input::Condition& condition) {
    if ((state_ & condition.require) != condition.require ||
        (state_ & condition.forbid) != 0) {
      return false;
    }
    for (const auto& test : condition.media) {
      if (!evaluateMedia(test, pass_.environment, pass_.surface.viewport)) {
        return false;
      }
    }
    for (const auto& test : condition.nth) {
      if (!evaluateNth(test, nthPosition(pass_.surface, parent_, index_, *node_, test.flags))) {
        return false;
      }
    }
    for (const auto& relation : condition.relations) {
      if (!holds(relation)) {
        return false;
      }
    }
    if (!condition.container.empty()) {
      pass_.surface.containerReaders.insert(tag_);
      if (!holdsContainer(condition.container)) {
        return false;
      }
    }
    return true;
  }

  // A relative's state, read from the tree being resolved, so the order the
  // walk resolves views in does not matter
  uint32_t stateOf(
      const ShadowNode* parent,
      size_t index,
      const ShadowNode& node,
      const Input::RelationTest& relation) {
    uint32_t bits = pass_.surface.interactionBits(node.getTag()) |
        propsBits(*node.getProps());
    if (((relation.require | relation.forbid) & kStructureStates) != 0) {
      bits |= structureBits(pass_.surface, parent, index, node);
    }
    return bits;
  }

  static bool matches(uint32_t state, uint32_t require, uint32_t forbid) {
    return (state & require) == require && (state & forbid) == 0;
  }

  bool holds(const Input::RelationTest& relation) {
    auto& surface = pass_.surface;
    switch (relation.kind) {
      case RelationKind::Ancestor: {
        // Any marked ancestor in the state, as `.marker:hover &` matches
        surface.ancestorReaders.insert(tag_);
        bool result = false;
        for (const auto& marked : context_.markers) {
          if (marked.node == node_ || *marked.marker != relation.marker) {
            continue;
          }
          registerSource(marked.node->getTag());
          if (matches(
                  stateOf(marked.parent, marked.index, *marked.node, relation),
                  relation.require,
                  relation.forbid)) {
            result = true;
          }
        }
        return result;
      }
      case RelationKind::SiblingBefore:
      case RelationKind::SiblingAfter:
      case RelationKind::AnySibling: {
        if (parent_ == nullptr) {
          return false;
        }
        const auto& siblings = parent_->getChildren();
        bool result = false;
        for (size_t i = 0; i < siblings.size(); ++i) {
          if (i == index_ ||
              (relation.kind == RelationKind::SiblingBefore && i > index_) ||
              (relation.kind == RelationKind::SiblingAfter && i < index_)) {
            continue;
          }
          const auto& sibling = *siblings[i];
          if (!sibling.getTraits().check(ShadowNodeTraits::Trait::PropsHook)) {
            continue;
          }
          const auto* entry = entryFor(surface, sibling);
          if (entry == nullptr || !hasMarker(*entry->input, relation.marker)) {
            continue;
          }
          registerSource(sibling.getTag());
          surface.interactionSources.insert(sibling.getTag());
          if (matches(
                  stateOf(parent_, i, sibling, relation),
                  relation.require,
                  relation.forbid)) {
            result = true;
          }
        }
        return result;
      }
      case RelationKind::Descendant: {
        surface.descendantReaders.insert(tag_);
        return anyDescendant(*node_, relation);
      }
    }
    return false;
  }

  bool anyDescendant(const ShadowNode& node, const Input::RelationTest& relation) {
    const auto& children = node.getChildren();
    for (size_t i = 0; i < children.size(); ++i) {
      const auto& child = *children[i];
      if (child.getTraits().check(ShadowNodeTraits::Trait::PropsHook)) {
        const auto* entry = entryFor(pass_.surface, child);
        if (entry != nullptr && hasMarker(*entry->input, relation.marker)) {
          pass_.surface.interactionSources.insert(child.getTag());
          if (matches(
                  stateOf(&node, i, child, relation),
                  relation.require,
                  relation.forbid)) {
            return true;
          }
        }
      }
      if (anyDescendant(child, relation)) {
        return true;
      }
    }
    return false;
  }

  /*
   * `@container` tests, grouped by the at-rule they come from. Each at-rule
   * reads one container: the nearest ancestor with its name whose type can
   * answer every feature of the at-rule (css-contain-3 §6.1), an
   * `inline-size` container answering only for its inline axis. A query
   * reads the container's content box.
   */
  bool holdsContainer(const std::vector<Input::FeatureTest>& tests) {
    std::vector<const Input::FeatureTest*> queries;
    for (const auto& test : tests) {
      if (std::none_of(queries.begin(), queries.end(), [&](const auto* query) {
            return query->query == test.query;
          })) {
        queries.push_back(&test);
      }
    }
    for (const auto* query : queries) {
      const ShadowNode* container = nullptr;
      for (auto it = context_.containers.rbegin(); it != context_.containers.rend(); ++it) {
        if (it->node == node_) {
          continue;
        }
        bool named = query->container.empty() ||
            std::find(it->names->begin(), it->names->end(), query->container) !=
                it->names->end();
        bool eligible = *it->type == "size" ||
            (*it->type == "inline-size" && !query->blockAxis);
        if (named && eligible) {
          container = it->node;
          break;
        }
      }
      if (container == nullptr) {
        return false;
      }
      auto& readers = pass_.surface.containerReadersBySource[container->getTag()];
      if (readers.insert(tag_).second) {
        record_->containers.push_back(container->getTag());
      }
      auto layoutable = dynamic_cast<const LayoutableShadowNode*>(container);
      if (layoutable == nullptr) {
        return false;
      }
      const auto& metrics = layoutable->getLayoutMetrics();
      const auto& insets = metrics.contentInsets;
      // `Float` is a double on Apple platforms
      Viewport viewport{
          static_cast<float>(
              metrics.frame.size.width - insets.left - insets.right),
          static_cast<float>(
              metrics.frame.size.height - insets.top - insets.bottom),
          1};
      for (const auto& test : tests) {
        if (test.query == query->query &&
            !evaluateMedia(test, pass_.environment, viewport)) {
          return false;
        }
      }
    }
    return true;
  }

  Pass& pass_;
  Context& context_;
  Tag tag_{0};
  Surface::Record* record_{nullptr};
  const ShadowNode* node_{nullptr};
  const ShadowNode* parent_{nullptr};
  size_t index_{0};
  uint32_t state_{0};
  bool existed_{false};
  bool readsInherited_{false};
  std::optional<int32_t> ownColor_;
  std::optional<float> ownFontSize_;
};

using Shared = std::shared_ptr<const ShadowNode>;

// Whether a view passes its descendants a different color or font size than
// the committed one did
bool inheritedChanged(
    const ShadowNode& oldNode,
    const ShadowNode& node,
    const Props::Shared& props) {
  const auto& before = *oldNode.getProps();
  const auto& after = props != nullptr ? *props : *node.getProps();
  auto sizeBefore = ownFontSizeOf(before);
  auto sizeAfter = ownFontSizeOf(after);
  // A changed color scheme is found where the view resolves
  return colorOf(before) != colorOf(after) ||
      !(sizeBefore == sizeAfter || (std::isnan(sizeBefore) && std::isnan(sizeAfter)));
}

/*
 * Resolves the views of `node`'s subtree that need it: every view React
 * changed (it differs from `oldNode`), and the views in `pass.dirty`, which
 * `pass.visit` leads to. Returns `node`, the old node when the result is the
 * same as it, or a clone with the resolved props and children.
 */
Shared visit(
    const Shared& oldNode,
    const Shared& node,
    const ShadowNode* parent,
    size_t index,
    Context& context,
    Pass& pass) {
  bool changed = oldNode.get() != node.get();
  auto tag = node->getTag();
  bool styled = node->getTraits().check(ShadowNodeTraits::Trait::PropsHook);
  auto scope = context.scope;
  auto markerCount = context.markers.size();
  auto containerCount = context.containers.size();
  const auto* colorScheme = context.colorScheme;
  auto color = context.color;
  auto fontSize = context.fontSize;

  Props::Shared props;
  if (styled) {
    Resolver resolver{pass, context};
    auto record = pass.surface.records.find(tag);
    // A provider whose inherited scope changed declares its own again
    bool staleScope = record != pass.surface.records.end() &&
        record->second.scope != nullptr &&
        record->second.scope->parent != context.scope;
    if (changed || staleScope || record == pass.surface.records.end() ||
        pass.dirty.contains(tag)) {
      props = resolver.resolve(*node, parent, index, oldNode != nullptr);
    } else {
      resolver.enter(*node, parent, index);
    }
  } else if (oldNode != nullptr && changed &&
             oldNode->getTraits().check(ShadowNodeTraits::Trait::PropsHook)) {
    // The view no longer carries a payload: what read its declarations, its
    // markers or its container reads from elsewhere now
    if (auto record = pass.surface.records.find(tag);
        record != pass.surface.records.end()) {
      for (auto* readers : {&pass.surface.tokenReaders, &pass.surface.readersBySource}) {
        if (auto found = readers->find(tag); found != readers->end()) {
          auto dependents = std::move(found->second);
          readers->erase(found);
          for (auto reader : dependents) {
            if (reader != tag) {
              markDirty(pass, reader);
            }
          }
        }
      }
      if (record->second.containerType != nullptr) {
        invalidateBelow(pass, pass.surface.containerReaders, tag);
      }
      if (record->second.input != nullptr && !record->second.input->markers.empty()) {
        invalidateBelow(pass, pass.surface.ancestorReaders, tag);
      }
      if (record->second.scheme != nullptr) {
        invalidateBelow(pass, pass.surface.inheritedReaders, tag);
      }
      pass.surface.forget(tag, record->second);
      pass.surface.records.erase(record);
    }
  }
  // The view's color, font size or color scheme changed: re-resolve the
  // views below that inherit it
  if (oldNode != nullptr && (changed || props != nullptr) &&
      !pass.surface.inheritedReaders.empty() &&
      inheritedChanged(*oldNode, *node, props)) {
    invalidateBelow(pass, pass.surface.inheritedReaders, tag);
  }

  std::shared_ptr<std::vector<std::shared_ptr<const ShadowNode>>> children;
  const auto& newChildren = node->getChildren();
  if ((changed || pass.visit.contains(tag)) && !newChildren.empty()) {
    const auto& finalProps = props ? *props : *node->getProps();
    if (auto own = colorOf(finalProps)) {
      context.color = own;
    }
    if (auto own = ownFontSizeOf(finalProps); !std::isnan(own)) {
      context.fontSize = own;
    }
    const std::vector<std::shared_ptr<const ShadowNode>>* oldChildren =
        oldNode != nullptr ? &oldNode->getChildren() : nullptr;
    bool sameList = oldChildren == &newChildren;
    std::unordered_map<Tag, size_t> oldIndex;
    // Children changed: re-resolve the ones that read their siblings, which
    // React does not clone for a sibling's change; when the children moved,
    // the ones that read their positions, and the readers of a marked child,
    // whose position its relations may test
    bool siblingReaders = pass.surface.siblingParents.contains(tag);
    if (!sameList && oldChildren != nullptr &&
        (siblingReaders || !pass.surface.readersBySource.empty())) {
      bool moved = oldChildren->size() != newChildren.size() ||
          !std::equal(
              oldChildren->begin(),
              oldChildren->end(),
              newChildren.begin(),
              [](const auto& a, const auto& b) {
                return a->getTag() == b->getTag();
              });
      for (const auto& child : newChildren) {
        if (!child->getTraits().check(ShadowNodeTraits::Trait::PropsHook)) {
          continue;
        }
        const auto* entry = entryFor(pass.surface, *child);
        if (entry == nullptr) {
          continue;
        }
        if (siblingReaders &&
            (entry->input->readsSiblingRelations ||
             (moved && entry->input->readsStructure))) {
          pass.dirty.insert(child->getTag());
          pass.visit.insert(child->getTag());
        }
        if (moved && !entry->input->markers.empty()) {
          if (auto readers = pass.surface.readersBySource.find(child->getTag());
              readers != pass.surface.readersBySource.end()) {
            std::vector<Tag> dependents(readers->second.begin(), readers->second.end());
            for (auto reader : dependents) {
              markDirty(pass, reader);
            }
          }
        }
      }
    }
    static const Shared none;
    for (size_t i = 0; i < newChildren.size(); ++i) {
      const auto& child = newChildren[i];
      const Shared* oldChild = &none;
      if (oldChildren != nullptr) {
        if (i < oldChildren->size() &&
            (*oldChildren)[i]->getTag() == child->getTag()) {
          oldChild = &(*oldChildren)[i];
        } else {
          if (oldIndex.empty()) {
            for (size_t j = 0; j < oldChildren->size(); ++j) {
              oldIndex.emplace((*oldChildren)[j]->getTag(), j);
            }
          }
          if (auto found = oldIndex.find(child->getTag()); found != oldIndex.end()) {
            oldChild = &(*oldChildren)[found->second];
          }
        }
      }
      if (*oldChild != child || pass.visit.contains(child->getTag())) {
        auto result = visit(*oldChild, child, node.get(), i, context, pass);
        if (result != child) {
          if (!children) {
            children = std::make_shared<std::vector<std::shared_ptr<const ShadowNode>>>(newChildren);
          }
          (*children)[i] = result;
        }
      }
    }
  }

  context.markers.resize(markerCount);
  context.containers.resize(containerCount);
  context.colorScheme = colorScheme;
  context.color = color;
  context.fontSize = fontSize;
  context.scope = scope;

  if (!props && !children) {
    return node;
  }
  // The same as what is committed: keep the committed node, so the mounting
  // layer sees nothing to do. A root is always new.
  if (oldNode != nullptr && parent != nullptr &&
      oldNode->getState() == node->getState()) {
    const auto& finalProps = props ? props : node->getProps();
    const auto& finalChildren = children ? *children : newChildren;
    if (oldNode->getProps() == finalProps &&
        oldNode->getChildren().size() == finalChildren.size() &&
        std::equal(
            finalChildren.begin(),
            finalChildren.end(),
            oldNode->getChildren().begin())) {
      return oldNode;
    }
  }
  return node->clone({
      .props = props ? props : ShadowNodeFragment::propsPlaceholder(),
      .children = children ? children : ShadowNodeFragment::childrenPlaceholder(),
  });
}

// How often a chain of container follow-ups may see the same container
// sizes, and how long it may run at most
constexpr long kMaxRepeats = 3;
constexpr size_t kMaxFollowUps = 256;

// The walk each surface's current commit on this thread ran, for
// `didCommit` to confirm: a commit runs its hooks and lands on one thread
thread_local std::vector<std::pair<SurfaceId, uint64_t>> tWalks;

/*
 * Whether React's commits go to a branch of their own, merged into the mounted
 * tree later. Feature flags are private under React Native's stable C++ API
 * (`RN_STRICT_API`): there the resolver takes branching's default, off.
 */
bool commitBranching() {
#ifndef RN_STRICT_API
  return ReactNativeFeatureFlags::enableFabricCommitBranching();
#else
  return false;
#endif
}

// How deep this thread is in `didCommit`, to tell a follow-up an executor
// runs inline apart from one it schedules
thread_local int tDidCommitDepth = 0;

// The root of the commit `restyle` makes on this thread, which the commit
// hook passes through: the restyle resolved it in its transaction. By the
// root, so a commit another tree makes inside this one is resolved; a restyle
// nested in another puts the outer one's root back when it ends.
thread_local const RootShadowNode* tRestyleRoot = nullptr;

uint64_t takeWalk(SurfaceId surfaceId) {
  for (auto it = tWalks.begin(); it != tWalks.end(); ++it) {
    if (it->first == surfaceId) {
      auto walk = it->second;
      tWalks.erase(it);
      return walk;
    }
  }
  return 0;
}

/*
 * Starts a walk for this thread's commit. The walk resolves the whole tree
 * when the records may describe a tree that never landed, and under commit
 * branching, where React's branch and the mounted tree differ.
 */
void beginWalk(Pass& pass, SurfaceId surfaceId, bool react) {
  auto& surface = pass.surface;
  pass.full = !surface.confirmed || commitBranching();
  surface.confirmed = false;
  takeWalk(surfaceId);
  tWalks.emplace_back(surfaceId, ++surface.walks);
  if (react) {
    surface.pending = 0;
  }
  if (pass.full) {
    surface.resetDerived();
    pass.dirty.clear();
  } else {
    pass.dirty.insert(surface.deferred.begin(), surface.deferred.end());
  }
  surface.deferred.clear();
}

void computeVisit(Pass& pass) {
  auto dirty = std::move(pass.dirty);
  pass.dirty.clear();
  for (auto tag : dirty) {
    markDirty(pass, tag);
  }
}

Viewport viewportOf(const RootShadowNode& root) {
  const auto& props = root.getConcreteProps();
  return Viewport{
      static_cast<float>(props.layoutConstraints.maximumSize.width),
      static_cast<float>(props.layoutConstraints.maximumSize.height),
      static_cast<float>(props.layoutContext.pointScaleFactor)};
}

} // namespace

namespace {

// The environment, with the surface's root scope rebuilt when the tokens,
// the environment or the viewport changed since it was built
Environment prepareRootScope(NativeStyle::Surface& surface) {
  auto& global = globals();
  std::scoped_lock lock{global.mutex};
  if (surface.rootScope == nullptr || surface.rootScopeVersion != global.version ||
      surface.rootScopeViewport.width != surface.viewport.width ||
      surface.rootScopeViewport.height != surface.viewport.height) {
    surface.rootScope =
        buildRootScope(global.rootTokens, global.environment, surface.viewport);
    surface.rootScopeVersion = global.version;
    surface.rootScopeViewport = surface.viewport;
  }
  return global.environment;
}

} // namespace

bool NativeStyle::isRestyleCommit(const RootShadowNode* root) {
  return root != nullptr && root == tRestyleRoot;
}

RootShadowNode::Unshared NativeStyle::willCommit(
    const ShadowTree& tree,
    const RootShadowNode::Shared& oldRoot,
    RootShadowNode::Unshared newRoot,
    ShadowTree::CommitSource source) {
  auto lock = std::scoped_lock{mutex_};
  auto surfaceId = newRoot->getSurfaceId();
  // A walk an earlier commit on this thread noted and never landed
  takeWalk(surfaceId);
  // A surface that commits views runs, whether or not its start was
  // reported; a stopped tree's last commit, which is empty, leaves it stopped
  const bool views = !newRoot->getChildren().empty();
  // Only the surface's registration resolves; a retired tree's commits, and
  // another tree's under the same ID, leave it alone
  if (!ownsLocked(surfaceId, tree, views)) {
    return newRoot;
  }
  if (views) {
    running_.insert(surfaceId);
  }
  auto found = surfaces_.find(surfaceId);
  if (found == surfaces_.end()) {
    return newRoot;
  }
  auto& surface = *found->second;
  TraceSection trace("NativeStyle::willCommit");
  surface.followUps.clear();
  bool resized = false;
  const auto& rootProps = newRoot->getConcreteProps();
  if (rootProps.layoutConstraints.maximumSize.width != surface.viewport.width ||
      rootProps.layoutConstraints.maximumSize.height != surface.viewport.height ||
      rootProps.layoutContext.pointScaleFactor != surface.viewport.scale) {
    surface.viewport = viewportOf(*newRoot);
    resized = true;
  }
  // React changed no payload, holds every committed view's props, and no
  // view reads what React can change without cloning it
  if (!resized && source == ShadowTree::CommitSource::React &&
      surface.confirmed && surface.pending == 0 && surface.modified == 0 &&
      surface.siblingReaders == 0 && surface.inheritedReaders.empty() &&
      surface.deferred.empty() &&
      !commitBranching()) {
    return newRoot;
  }
  auto environment = prepareRootScope(surface);

  PropsParserContext parserContext{
      newRoot->getSurfaceId(), *uiManager_.getContextContainer()};
  Pass pass{
      .surface = surface,
      .parserContext = parserContext,
      .environment = environment,
      .rootScope = surface.rootScope};
  beginWalk(pass, surfaceId, source == ShadowTree::CommitSource::React);
  if (resized && !pass.full) {
    pass.dirty.insert(
        surface.environmentReaders.begin(), surface.environmentReaders.end());
    if (auto readers = surface.tokenReaders.find(0);
        readers != surface.tokenReaders.end()) {
      pass.dirty.insert(readers->second.begin(), readers->second.end());
    }
  }
  computeVisit(pass);
  Context context;
  Shared newRootShared = newRoot;
  static const Shared none;
  auto result = visit(
      pass.full ? none : Shared{oldRoot}, newRootShared, nullptr, 0, context, pass);
  if (result == newRootShared) {
    return newRoot;
  }
  return std::static_pointer_cast<RootShadowNode>(
      std::const_pointer_cast<ShadowNode>(result));
}

void NativeStyle::restyle(SurfaceId surfaceId, std::unordered_set<Tag> dirty) {
  // A few rounds at most: a round's commit can defer the readers of a
  // container it resized, when the runtime executor runs inline
  for (int round = 0;; ++round) {
    if (!restyleOnce(surfaceId, std::move(dirty)) || round == 3) {
      // Readers still deferred stay for the next walk
      return;
    }
    auto lock = std::scoped_lock{mutex_};
    auto found = surfaces_.find(surfaceId);
    if (found == surfaces_.end() || found->second->deferred.empty()) {
      return;
    }
    dirty = std::move(found->second->deferred);
    found->second->deferred.clear();
  }
}

bool NativeStyle::restyleOnce(
    SurfaceId surfaceId,
    std::unordered_set<Tag> dirty,
    bool retry) {
  if (dirty.empty()) {
    // Records a rejected commit left unconfirmed need the walk that
    // rebuilds them even when no reader is known to need one
    auto lock = std::scoped_lock{mutex_};
    auto found = surfaces_.find(surfaceId);
    if (found == surfaces_.end() || found->second->confirmed) {
      return false;
    }
  }
  bool visited = false;
  bool stale = false;
  const RootShadowNode* noOpRoot = nullptr;
  uint64_t noOpWalk = 0;
  uiManager_.getShadowTreeRegistry().visit(surfaceId, [&](const ShadowTree& tree) {
    visited = true;
    auto restyleCommit = folly::makeGuard(
        [outer = tRestyleRoot] { tRestyleRoot = outer; });
    tree.commit(
        [&](const RootShadowNode& oldRoot) -> RootShadowNode::Unshared {
          auto lock = std::scoped_lock{mutex_};
          auto found = surfaces_.find(surfaceId);
          if (found == surfaces_.end()) {
            return nullptr;
          }
          TraceSection trace("NativeStyle::restyle");
          auto& surface = *found->second;
          // The committed tree's viewport: a cancelled resize may have left
          // another one here
          auto viewport = viewportOf(oldRoot);
          bool resized = viewport.width != surface.viewport.width ||
              viewport.height != surface.viewport.height ||
              viewport.scale != surface.viewport.scale;
          surface.viewport = viewport;
          auto environment = prepareRootScope(surface);
          PropsParserContext parserContext{
              surfaceId, *uiManager_.getContextContainer()};
          Pass pass{
              .surface = surface,
              .parserContext = parserContext,
              .environment = environment,
              .rootScope = surface.rootScope,
              .dirty = dirty};
          beginWalk(pass, surfaceId, false);
          if (resized && !pass.full) {
            pass.dirty.insert(
                surface.environmentReaders.begin(), surface.environmentReaders.end());
            if (auto readers = surface.tokenReaders.find(0);
                readers != surface.tokenReaders.end()) {
              pass.dirty.insert(readers->second.begin(), readers->second.end());
            }
          }
          computeVisit(pass);
          auto root = std::make_shared<RootShadowNode>(oldRoot, ShadowNodeFragment{});
          Shared rootShared = root;
          // The committed root, not owned here: only compared against
          const Shared committed{Shared{}, &oldRoot};
          static const Shared none;
          Context context;
          auto result = visit(
              pass.full ? none : committed, rootShared, nullptr, 0, context, pass);
          if (result == rootShared) {
            // Nothing to commit. The records describe the walked tree; once
            // the commit returns, outside this lock, they are confirmed if
            // that tree is still the tree's revision and no walk ran since
            noOpRoot = &oldRoot;
            noOpWalk = takeWalk(surfaceId);
            return nullptr;
          }
          auto resolved = std::static_pointer_cast<RootShadowNode>(
              std::const_pointer_cast<ShadowNode>(result));
          tRestyleRoot = resolved.get();
          return resolved;
        },
        {.enableStateReconciliation = false,
         .mountSynchronously = true,
         .source = ShadowTree::CommitSource::Unknown});
    if (noOpRoot != nullptr) {
      // A newer revision means a commit landed since Fabric read the tree:
      // the walk runs again on it. The revision lock is taken without
      // NativeStyle's, as Fabric takes them in the other order.
      bool current = tree.getCurrentRevision().rootShadowNode.get() == noOpRoot;
      auto lock = std::scoped_lock{mutex_};
      auto found = surfaces_.find(surfaceId);
      if (current && found != surfaces_.end() &&
          found->second->walks == noOpWalk) {
        found->second->confirmed = true;
      } else {
        stale = true;
      }
    }
  });
  if (stale && retry) {
    // The records are unconfirmed now, so this walk is a full one
    return restyleOnce(surfaceId, {}, false);
  }
  return visited;
}

void NativeStyle::didCommit(
    const ShadowTree& tree,
    SurfaceId surfaceId,
    const std::vector<const LayoutableShadowNode*>& affected) {
  std::unordered_set<Tag> dirty;
  {
    auto lock = std::scoped_lock{mutex_};
    auto walk = takeWalk(surfaceId);
    auto registration = registrations_.find(surfaceId);
    if (registration != registrations_.end() &&
        (registration->second.tree != &tree || registration->second.retired)) {
      return;
    }
    auto found = surfaces_.find(surfaceId);
    if (found == surfaces_.end()) {
      return;
    }
    auto& surface = *found->second;
    // The records describe the tree that landed unless a walk ran since. A
    // walk that ran since may also have replaced the container readers this
    // tree's layout needs: then a full walk follows, which reads them anew.
    bool interfered = walk != 0 && walk != surface.walks;
    if (walk != 0) {
      surface.confirmed = !interfered;
    }
    // The readers of each container laid out anew, and the content boxes they
    // read: a chain whose containers come back to sizes it saw before is not
    // converging; one whose sizes keep changing may be, up to a bound
    const auto& bySource = surface.containerReadersBySource;
    size_t hash = 0;
    for (const auto* node : affected) {
      if (bySource.empty()) {
        break;
      }
      auto readers = bySource.find(node->getTag());
      if (readers == bySource.end()) {
        continue;
      }
      dirty.insert(readers->second.begin(), readers->second.end());
      const auto& metrics = node->getLayoutMetrics();
      auto mix = [&](size_t value) { hash = hash * 1000003 ^ value; };
      mix(static_cast<size_t>(node->getTag()));
      mix(std::hash<float>{}(
          metrics.frame.size.width - metrics.contentInsets.left -
          metrics.contentInsets.right));
      mix(std::hash<float>{}(
          metrics.frame.size.height - metrics.contentInsets.top -
          metrics.contentInsets.bottom));
    }
    if (dirty.empty() && !interfered) {
      return;
    }
    auto repeats = std::count(surface.followUps.begin(), surface.followUps.end(), hash);
    if (repeats >= kMaxRepeats || surface.followUps.size() >= kMaxFollowUps) {
      if (!surface.followUps.empty() && surface.followUps.back() != 0) {
        surface.followUps.push_back(0);
        LOG(WARNING) << "StyleX: the container queries of surface " << surfaceId
                     << " kept changing the size of their containers, and the "
                        "native side stopped restyling them. Give the containers "
                        "a size that does not depend on their content.";
      }
      return;
    }
    surface.followUps.push_back(hash);
  }
  if (!runtimeExecutor_) {
    return;
  }
  ++tDidCommitDepth;
  runtimeExecutor_([weak = weak_from_this(), surfaceId, dirty = std::move(dirty)](
                       jsi::Runtime&) mutable {
    auto self = weak.lock();
    if (self == nullptr) {
      return;
    }
    if (tDidCommitDepth > 0) {
      // The executor ran this inline, inside the commit, which holds the
      // shadow tree registry: the next walk restyles the readers
      auto lock = std::scoped_lock{self->mutex_};
      if (auto found = self->surfaces_.find(surfaceId);
          found != self->surfaces_.end()) {
        found->second->deferred.insert(dirty.begin(), dirty.end());
      }
      return;
    }
    restyleLater(self, surfaceId, std::move(dirty));
  });
  --tDidCommitDepth;
}

// --- Process-wide inputs -----------------------------------------------------------

namespace {

// The media feature keywords the environment takes, as static literals
std::string_view keyword(const std::string& value) {
  for (std::string_view known :
       {"none", "hover", "coarse", "fine", "no-preference", "more", "less",
        "custom"}) {
    if (value == known) {
      return known;
    }
  }
  return "none";
}

} // namespace

void NativeStyle::setRootTokens(const folly::dynamic& tokens) {
  if (!tokens.isObject()) {
    return;
  }
  auto& global = globals();
  {
    std::scoped_lock lock{global.mutex};
    if (global.rootTokens == tokens) {
      return;
    }
    global.rootTokens = tokens;
    ++global.version;
  }
  restyleAll(true);
}

void NativeStyle::setEnvironment(const folly::dynamic& environment) {
  if (!environment.isObject()) {
    return;
  }
  auto& global = globals();
  {
    std::scoped_lock lock{global.mutex};
    auto next = global.environment;
    auto text = [&](const char* key, std::string_view& field) {
      if (auto value = environment.get_ptr(key); value && value->isString()) {
        field = keyword(value->getString());
      }
    };
    auto flag = [&](const char* key, bool& field) {
      if (auto value = environment.get_ptr(key); value && value->isBool()) {
        field = value->getBool();
      }
    };
    if (auto scheme = environment.get_ptr("colorScheme"); scheme && scheme->isString()) {
      next.dark = scheme->getString() == "dark";
    }
    flag("reducedMotion", next.reducedMotion);
    flag("rtl", next.rtl);
    text("contrast", next.contrast);
    if (auto touch = environment.get_ptr("touch"); touch && touch->isBool()) {
      next.hover = next.anyHover = touch->getBool() ? "none" : "hover";
      next.pointer = next.anyPointer = touch->getBool() ? "coarse" : "fine";
    }
    text("hover", next.hover);
    text("pointer", next.pointer);
    text("anyHover", next.anyHover);
    text("anyPointer", next.anyPointer);
    auto& current = global.environment;
    if (next.dark == current.dark && next.reducedMotion == current.reducedMotion &&
        next.rtl == current.rtl && next.contrast == current.contrast &&
        next.hover == current.hover && next.pointer == current.pointer &&
        next.anyHover == current.anyHover && next.anyPointer == current.anyPointer) {
      return;
    }
    global.environment = next;
    ++global.version;
  }
  restyleAll(true);
}

void NativeStyle::restyleAll(bool tokensChanged) {
  // The UIManager stays alive while the restyles use its registry
  auto owner = owner_.lock();
  if (owned_ && owner == nullptr) {
    return;
  }
  std::vector<std::pair<SurfaceId, std::unordered_set<Tag>>> work;
  {
    auto lock = std::scoped_lock{mutex_};
    for (const auto& [surfaceId, surface] : surfaces_) {
      surface->followUps.clear();
      auto dirty = surface->environmentReaders;
      if (tokensChanged) {
        if (auto readers = surface->tokenReaders.find(0);
            readers != surface->tokenReaders.end()) {
          dirty.insert(readers->second.begin(), readers->second.end());
        }
      }
      if (!dirty.empty() || !surface->confirmed) {
        work.emplace_back(surfaceId, std::move(dirty));
      }
    }
  }
  for (auto& [surfaceId, dirty] : work) {
    restyle(surfaceId, std::move(dirty));
  }
}

// --- Native input -------------------------------------------------------------------

void NativeStyle::handleEvent(const RawEvent& event) {
  const auto& type = event.type;
  if (type == "topFocus" || type == "topBlur") {
    if (const auto& target = event.eventTarget) {
      auto family = event.shadowNodeFamily.lock();
      pointer(
          target->getSurfaceId(),
          target->getTag(),
          family.get(),
          type,
          0,
          false,
          false);
    }
    return;
  }
  if (type != "topPointerEnter" && type != "topPointerLeave" &&
      type != "topPointerMove" && type != "topPointerDown" &&
      type != "topPointerUp" && type != "topPointerCancel") {
    return;
  }
#ifndef __ANDROID__
  auto family = event.shadowNodeFamily.lock();
  if (family == nullptr || event.eventPayload == nullptr) {
    return;
  }
  if (event.eventPayload->getType() == EventPayloadType::PointerEvent) {
    const auto& payload = static_cast<const PointerEvent&>(*event.eventPayload);
    pointer(
        family->getSurfaceId(),
        family->getTag(),
        family.get(),
        type,
        payload.pointerId,
        true,
        payload.pointerType == "touch");
  } else if (
      auto* payload =
          dynamic_cast<const DynamicPointerEvent*>(event.eventPayload.get())) {
    if (auto pointerId = payload->extractValue({"pointerId"})) {
      pointer(
          family->getSurfaceId(),
          family->getTag(),
          family.get(),
          type,
          static_cast<int>(*pointerId),
          false,
          payload->isDirectTouch());
    }
  }
#endif
}

void NativeStyle::handleAndroidPointer(
    SurfaceId surfaceId,
    const std::string& type,
    int pointerId,
    bool directTouch,
    std::span<const Tag> path) {
  auto target = path.empty() ? kNoTag : path.front();
  pointer(surfaceId, target, nullptr, type, pointerId, true, directTouch, path);
}

namespace {

// The tags of `family` and its ancestors, nearest first
std::vector<Tag> ancestry(const ShadowNodeFamily* family) {
  std::vector<Tag> tags;
  if (family == nullptr) {
    return tags;
  }
  tags.push_back(family->getTag());
  for (auto parent = family->getParent().lock(); parent != nullptr;
       parent = parent->getParent().lock()) {
    tags.push_back(parent->getTag());
  }
  return tags;
}

} // namespace

void NativeStyle::pointer(
    SurfaceId surfaceId,
    Tag targetTag,
    const ShadowNodeFamily* target,
    const std::string& type,
    int pointerId,
    bool pathBased,
    bool directTouch,
    std::span<const Tag> nativePath) {
  const bool down = type == "topPointerDown";
  const bool move = type == "topPointerMove";
  const bool leave = type == "topPointerLeave";
  const bool enter = type == "topPointerEnter";
  const bool cancel = type == "topPointerCancel";
  const bool release = type == "topPointerUp" || cancel;
  const bool focus = type == "topFocus";
  const bool blur = type == "topBlur";
  if (move && !pathBased) {
    return;
  }

  // A surface without payloads yet records the pointer too, so a payload React
  // attaches later reads the state its view is in; a surface that is not
  // running records nothing. The registry is not visited: an event can
  // arrive during a commit, which holds it.
  std::unordered_set<Tag> dirty;
  {
    auto lock = std::scoped_lock{mutex_};
    if (!running_.contains(surfaceId)) {
      return;
    }
    auto& slot = surfaces_[surfaceId];
    if (!slot) {
      slot = std::make_unique<Surface>();
    }
    auto& surface = *slot;
    surface.followUps.clear();
    // Each changed tag with its bits before the change
    std::unordered_map<Tag, uint32_t> changed;
    auto note = [&](Tag tag) { changed.try_emplace(tag, surface.interactionBits(tag)); };

    if (focus || blur) {
      // The focused view's path, which `:focus-within` and `:has(:focus)`
      // read; computed from the event's family, so the tree is not searched
      std::vector<Tag> path = focus && target != nullptr
          ? ancestry(target)
          : std::vector<Tag>{targetTag};
      if (focus || (blur && surface.focused == targetTag)) {
        // Every view whose bits may change, noted before anything changes
        if (surface.focused != 0) {
          note(surface.focused);
        }
        for (auto tag : surface.focusPath) {
          note(tag);
        }
        if (focus) {
          for (auto tag : path) {
            note(tag);
          }
        }
        auto now = std::chrono::steady_clock::now();
        surface.focusVisible = focus &&
            !(surface.lastPointerDown.time_since_epoch().count() != 0 &&
              now - surface.lastPointerDown < kPointerFocusWindow);
        surface.lastPointerDown = {};
        surface.focused = focus ? targetTag : 0;
        surface.focusPath.clear();
        if (focus) {
          surface.focusPath.insert(path.begin(), path.end());
        }
      }
    } else {
      auto& pointer = surface.pointers[pointerId];
      auto set = [&](Tag tag, size_t bit, bool enabled) {
        auto& members = bit == 0 ? pointer.hovered : pointer.pressed;
        if (members.contains(tag) == enabled) {
          return;
        }
        note(tag);
        if (enabled) {
          members.insert(tag);
          ++surface.pointerCounts[tag][bit];
        } else {
          members.erase(tag);
          auto count = surface.pointerCounts.find(tag);
          --count->second[bit];
          if (count->second[0] == 0 && count->second[1] == 0) {
            surface.pointerCounts.erase(count);
          }
        }
      };
      if (down) {
        surface.lastPointerDown = std::chrono::steady_clock::now();
      }
      // A path-based event names the whole path under the pointer; a
      // per-element event names only its target. Every view the pointer is
      // over is recorded, whether or not a style reads it yet: a payload
      // React attaches later reads the state it is in.
      const bool leavingSurface = pathBased && (leave || cancel);
      const bool updateHoverPath = pathBased && !directTouch &&
          (move || down || (release && !cancel)) &&
          pointer.hoverTarget != targetTag;
      const bool checkPressPath = pathBased && move && !pointer.pressed.empty();
      std::unordered_set<Tag> path;
      if (updateHoverPath || down || checkPressPath) {
        if (target == nullptr && pathBased) {
          path.insert(nativePath.begin(), nativePath.end());
        } else if (target != nullptr) {
          auto tags = ancestry(target);
          path.insert(tags.begin(), tags.end());
        } else {
          path.insert(targetTag);
        }
      }
      if (leavingSurface || updateHoverPath) {
        for (auto it = pointer.hovered.begin(); it != pointer.hovered.end();) {
          Tag tag = *it++;
          if (!path.contains(tag)) {
            set(tag, 0, false);
            set(tag, 1, false);
          }
        }
        for (auto tag : path) {
          set(tag, 0, true);
        }
        auto hoverTarget = leavingSurface ? 0 : targetTag;
        note(pointer.hoverTarget);
        note(hoverTarget);
        pointer.hoverTarget = hoverTarget;
      } else if (enter && !directTouch) {
        set(targetTag, 0, true);
      } else if (leave) {
        set(targetTag, 0, false);
        set(targetTag, 1, false);
      }
      if (checkPressPath) {
        for (auto it = pointer.pressed.begin(); it != pointer.pressed.end();) {
          Tag tag = *it++;
          if (!path.contains(tag)) {
            set(tag, 1, false);
          }
        }
      }
      if (down) {
        for (auto tag : path) {
          set(tag, 1, true);
        }
        note(pointer.pressTarget);
        note(targetTag);
        pointer.pressTarget = targetTag;
      }
      if (release) {
        while (!pointer.pressed.empty()) {
          set(*pointer.pressed.begin(), 1, false);
        }
        note(pointer.pressTarget);
        pointer.pressTarget = 0;
      }
      if (pointer.pressed.empty() && pointer.hovered.empty() &&
          pointer.hoverTarget == 0) {
        surface.pointers.erase(pointerId);
      }
    }

    for (const auto& [tag, before] : changed) {
      auto after = surface.interactionBits(tag);
      if (before == after) {
        continue;
      }
      if (auto readers = surface.readersBySource.find(tag);
          readers != surface.readersBySource.end()) {
        dirty.insert(readers->second.begin(), readers->second.end());
      }
      if (surface.withinReaders.contains(tag)) {
        dirty.insert(tag);
      }
    }
    // `when.descendant()` readers above a changed marked view
    if (!surface.descendantReaders.empty()) {
      for (const auto& [tag, before] : changed) {
        if (before == surface.interactionBits(tag)) {
          continue;
        }
        auto record = surface.records.find(tag);
        if (record == surface.records.end()) {
          continue;
        }
        auto family = record->second.family.lock();
        for (auto ancestor : ancestry(family.get())) {
          if (ancestor != tag && surface.descendantReaders.contains(ancestor)) {
            dirty.insert(ancestor);
          }
        }
      }
    }
  }
  // An event can come from inside a commit, which holds the shadow tree
  // registry that the restyle visits: then the restyle runs once the commit
  // has released it
  ShadowTreeRegistry::afterVisit(
      [weak = weak_from_this(), surfaceId, dirty = std::move(dirty)]() {
        restyleLater(weak, surfaceId, dirty);
      });
}

} // namespace facebook::react

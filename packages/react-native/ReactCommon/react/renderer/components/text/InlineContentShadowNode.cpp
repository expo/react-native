/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "InlineContentShadowNode.h"

#include <string_view>
#include <unordered_set>

#include <react/debug/react_native_assert.h>
#include <react/renderer/components/view/AccessibilityProps.h>
#include <react/renderer/components/view/accessibilityPropsConversions.h>

#include <react/renderer/dom/NodeNameProvider.h>

#include <react/renderer/mounting/ShadowView.h>

#include <react/renderer/components/text/InlineElementMetrics.h>
#include <react/renderer/components/text/TextProps.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

#include <react/renderer/attributedstring/AttributedStringBox.h>
#include <react/renderer/attributedstring/ParagraphAttributes.h>
#include <react/renderer/components/text/BaseTextProps.h>
#include <react/renderer/components/text/BaseTextShadowNode.h>
#include <react/renderer/components/text/TextMinContent.h>
#include <react/renderer/components/text/TextShadowNode.h>
#include <react/renderer/components/text/WhiteSpaceConstraints.h>
#include <react/renderer/components/view/YogaStylableProps.h>
#include <react/renderer/core/LayoutConstraints.h>
#include <react/renderer/core/LayoutContext.h>
#include <react/renderer/core/LayoutableShadowNode.h>
#include <react/renderer/dom/NodeNameProvider.h>
#include <react/renderer/mounting/ShadowView.h>
#include <react/renderer/textlayoutmanager/TextLayoutContext.h>
#include <react/renderer/textlayoutmanager/TextLayoutManagerExtended.h>

namespace facebook::react {

namespace {

struct AccessibilityCandidate {
  Tag tag{0};
  const AccessibilityProps* props{nullptr};
  EventEmitter::Shared eventEmitter{};
  std::string defaultRole{};
  std::unordered_set<Tag> subtreeTags{};
};

std::string defaultRoleForNode(const ShadowNode& node) {
  const auto* provider =
      dynamic_cast<const NodeNameProvider*>(node.getProps().get());
  const auto name = provider != nullptr && !provider->domNodeName().empty()
      ? provider->domNodeName()
      : std::string{node.getComponentName()};
  // Treat only an anchor with a destination as a link: HTML-AAM maps an `<a>`
  // without `href` to a generic role, and the `<a>` component likewise adds
  // its implicit `link` role only when `href` is set
  if (name == "a") {
    const auto* textProps =
        dynamic_cast<const BaseTextProps*>(node.getProps().get());
    return textProps != nullptr && !textProps->textAttributes.href.empty()
        ? "link"
        : std::string{};
  }
  if (name == "button") {
    return "button";
  }
  if (name == "img") {
    return "image";
  }
  return {};
}

bool hasAuthoredSemantics(
    const AccessibilityProps& props,
    const std::string& defaultRole) {
  return props.accessible || !defaultRole.empty() ||
      props.role.value_or(Role::None) != Role::None ||
      !props.accessibilityRole.empty() || !props.accessibilityLabel.empty() ||
      !props.accessibilityHint.empty() ||
      !props.accessibilityLanguage.empty() ||
      props.accessibilityState.has_value() ||
      props.accessibilityLiveRegion != AccessibilityLiveRegion::None ||
      props.accessibilityValue.min.has_value() ||
      props.accessibilityValue.max.has_value() ||
      props.accessibilityValue.now.has_value() ||
      props.accessibilityValue.text.has_value() ||
      !props.accessibilityActions.empty() || props.onAccessibilityTap ||
      props.onAccessibilityAction || props.accessibilityElementsHidden ||
      props.importantForAccessibility ==
      ImportantForAccessibility::NoHideDescendants;
}

// Whether a child flows its content into this run's string. Anything else is
// an attachment: one fragment of its own, with its content laid out in a run
// of its own, so its subtree has nothing to contribute here.
bool isInlineTextNode(const ShadowNode& node) {
  return dynamic_cast<const TextShadowNode*>(&node) != nullptr;
}

void collectSubtreeTags(const ShadowNode& node, std::unordered_set<Tag>& tags) {
  tags.insert(node.getFamily().getTag());
  if (!isInlineTextNode(node)) {
    return;
  }
  for (const auto& child : node.getChildren()) {
    collectSubtreeTags(*child, tags);
  }
}

void collectAccessibilityCandidates(
    const ShadowNode& node,
    std::vector<AccessibilityCandidate>& candidates) {
  for (const auto& child : node.getChildren()) {
    const auto* props =
        dynamic_cast<const AccessibilityProps*>(child->getProps().get());
    const auto defaultRole = defaultRoleForNode(*child);
    if (props != nullptr &&
        props->importantForAccessibility == ImportantForAccessibility::No) {
      if (isInlineTextNode(*child)) {
        collectAccessibilityCandidates(*child, candidates);
      }
      continue;
    }
    if (props != nullptr && hasAuthoredSemantics(*props, defaultRole)) {
      auto candidate = AccessibilityCandidate{
          .tag = child->getFamily().getTag(),
          .props = props,
          .eventEmitter = child->getEventEmitter(),
          .defaultRole = defaultRole};
      collectSubtreeTags(*child, candidate.subtreeTags);
      candidates.push_back(std::move(candidate));
      // Native accessibility leaves cannot contain independently focusable
      // virtual descendants. HTML forbids nested interactive content too; the
      // outer authored semantic boundary wins deterministically.
      continue;
    }
    if (isInlineTextNode(*child)) {
      collectAccessibilityCandidates(*child, candidates);
    }
  }
}

std::string resolvedRole(const AccessibilityCandidate& candidate) {
  if (candidate.props->role.value_or(Role::None) != Role::None) {
    return toString(*candidate.props->role);
  }
  if (!candidate.props->accessibilityRole.empty()) {
    return candidate.props->accessibilityRole;
  }
  return candidate.defaultRole;
}

} // namespace

// NOLINTNEXTLINE(facebook-hte-CArray, modernize-avoid-c-arrays)
const char InlineContentComponentName[] = "InlineContent";

namespace {

// SWAR (SIMD-within-a-register) helpers for the white-space fast path.
// Plain portable C — no intrinsics — so the identical code runs on physical
// iOS/Android arm64 devices, simulators, and x86 hosts; loads go through
// memcpy (unaligned-safe everywhere). Byte order does not matter for the
// masks below: adjacency and membership are position-symmetric, and the
// first/last byte checks read the string directly.
//
// swarEq marks each byte equal to `c` with 0x80 in that byte's lane
// (classic zero-byte detection over x ^ broadcast(c)).
static inline uint64_t swarEq(uint64_t x, char c) {
  const uint64_t ones = 0x0101010101010101ULL;
  const uint64_t highs = 0x8080808080808080ULL;
  const uint64_t t = x ^ (ones * static_cast<uint8_t>(c));
  return (t - ones) & ~t & highs;
}

// ASCII whitespace subject to CSS `white-space: normal` collapsing
// (css-text-3 §3). Matches the whitespace-only-run predicate in
// AnonymousTextContent.cpp.
//
// ENCODING CONTRACT: every byte-level scan in this pass — this predicate,
// the segment-break check, and the memchr-grade identity probes below — is
// only correct because `Fragment::string` is UTF-8 (Hermes converts JS
// strings via convertUTF16ToUTF8 before they reach the renderer). UTF-8 is
// self-synchronizing: bytes of multi-byte sequences are all >= 0x80, so an
// ASCII byte like 0x20 or 0x0A can never be a fragment of a larger
// character and byte scans cannot produce false positives. This would NOT
// hold for UCS-2/UTF-16 byte strings (U+2020 DAGGER encodes as 20 20 —
// two "spaces" to a byte scan) — never store UTF-16 bytes in a fragment.
bool isCollapsibleWhitespace(char character) {
  return character == ' ' || character == '\t' || character == '\n' ||
      character == '\r' || character == '\f';
}

// A segment break (css-text-3 §4.1): whitespace that ends a line where
// `white-space` preserves newlines, as opposed to a space or tab, which the
// same value may still collapse.
bool isSegmentBreak(char character) {
  return character == '\n' || character == '\r';
}

// Applies CSS `white-space: normal` processing to an anonymous IFC's attributed
// string (css-text-3 §3): collapse each run of collapsible whitespace to a
// single space and trim whitespace at the IFC's leading and trailing edges.
// Collapsing spans fragment boundaries — a space split across two text nodes,
// or around an inline element, collapses to one — mirroring how the web
// collapses across inline boxes. Attachment fragments (atomic inlines) are
// opaque, non-whitespace anchors. This runs only on anonymous
// IFCs (this class is created solely for text-children runs); explicit `<Text>`
// keeps RN's verbatim whitespace.
void collapseWhitespace(AttributedString& attributedString) {
  auto& fragments = attributedString.getFragments();

  // Collapse pass. `pendingCollapse` starts true so leading whitespace at the
  // IFC edge is dropped; it stays true while the last emitted character was a
  // (collapsed) space, so consecutive whitespace — even across fragments —
  // yields a single space.
  bool pendingCollapse = true;
  // Which fragment, if any, currently ends in a space this pass emitted.
  //
  // css-text-3 §4.1.1 removes a collapsible space next to a segment break, and
  // the break may arrive in a LATER fragment than the space — `a ` followed by
  // an inline element starting with a newline. The break can only take the
  // space back if it knows where it went, so the emitting fragment is recorded
  // here rather than being reachable only from inside the fragment that
  // emitted it.
  //
  // An index, not a pointer or iterator: fragments are erased at the end of
  // this function, and an index says plainly that nothing is inserted while
  // the loop runs.
  constexpr size_t kNoTrailingSpace = static_cast<size_t>(-1);
  size_t trailingSpaceFragment = kNoTrailingSpace;
  size_t fragmentIndex = 0;
  for (auto& fragment : fragments) {
    const size_t thisFragment = fragmentIndex++;
    if (fragment.isAttachment()) {
      // A replaced element is an opaque, non-whitespace box.
      pendingCollapse = false;
      trailingSpaceFragment = kNoTrailingSpace;
      continue;
    }
    auto whiteSpace =
        fragment.textAttributes.whiteSpace.value_or(WhiteSpace::Normal);
    if (preservesSpaces(whiteSpace) && preservesNewlines(whiteSpace)) {
      // `pre`, `pre-wrap`, `break-spaces` (css-text-3 §3): runs of spaces and
      // newlines are preserved verbatim, in what is rendered AND in what a copy
      // puts on the clipboard. Nothing here touches them, and `pendingCollapse`
      // is cleared so a following normal-whitespace run does not treat the
      // preserved text as if it had ended in a collapsed space.
      pendingCollapse = false;
      trailingSpaceFragment = kNoTrailingSpace;
      continue;
    }
    if (fragment.forcedBreak) {
      // A forced break from `<br>`. Its newline is content, not collapsible
      // whitespace, so it survives untouched — but whitespace FOLLOWING it
      // sits at the start of a new line and is dropped, which is what leaving
      // `pendingCollapse` set does.
      pendingCollapse = true;
      trailingSpaceFragment = kNoTrailingSpace;
      continue;
    }
    const bool keepNewlines = preservesNewlines(whiteSpace);
    const auto& source = fragment.string;
    const size_t size = source.size();
    const char* data = source.data();

    // Copy-on-write state machine, hand-inlined: `matched` counts characters
    // emitted while byte-identical to the source prefix; a fresh string is
    // materialized only at the first divergence, and pure prefix truncations
    // (dropped trailing white space) resize in place. Tidy content — the
    // overwhelmingly common case — runs the loop allocation-free.
    //
    // Once materialized, writing into a pre-sized buffer (`outLen <= index <=
    // size`, since collapsing never expands) lets the 8-byte SWAR fast path
    // stay active for the rest of the fragment instead of dropping to
    // per-byte `push_back` after the first newline or collapsed space.
    //
    // A per-byte loop rather than std::string::find probes: a space occurs
    // every few characters in prose, so probes anchored on it degrade into
    // many short memchr calls.
    std::string collapsed;
    char* out = nullptr;
    size_t outLen = 0;
    size_t matched = 0;
    bool materialized = false;
    size_t index = 0;
    auto materialize = [&]() {
      collapsed.resize(size);
      out = collapsed.data();
      if (matched > 0) {
        std::memcpy(out, data, matched);
      }
      outLen = matched;
      materialized = true;
    };
    while (index < size) {
      // SWAR fast path: classify 8 bytes at once. A block is benign when it
      // contains no always-transformed bytes (tab/CR/FF) and no two ADJACENT
      // space/newline bytes (an isolated space passes through unchanged; an
      // isolated newline passes through under `pre-line` and flips in-register
      // to `' '` under `normal`/`nowrap`). Cross-block adjacency and leading-
      // edge trims are covered by the `pendingCollapse` guard: a block whose
      // first byte is white space while a collapse is pending needs the slow
      // path. Before materializing, the pure-prefix guard (`matched == index`)
      // guarantees claiming the next 8 bytes in place does not skip an earlier
      // lazily-dropped byte.
      if ((materialized || matched == index) && size - index >= 8) {
        uint64_t word;
        std::memcpy(&word, data + index, 8);
        const uint64_t spaces = swarEq(word, ' ');
        const uint64_t newlines = swarEq(word, '\n');
        const uint64_t always =
            swarEq(word, '\t') | swarEq(word, '\r') | swarEq(word, '\f');
        const uint64_t whitespace = spaces | newlines;
        const uint64_t adjacent = whitespace & (whitespace >> 8);
        if (always == 0 && adjacent == 0 &&
            !(pendingCollapse && isCollapsibleWhitespace(data[index]))) {
          if (!materialized) {
            if (keepNewlines || newlines == 0) {
              matched += 8;
              index += 8;
              const char last = data[index - 1];
              pendingCollapse = last == ' ' || last == '\n';
              continue;
            }
            materialize();
          }
          // Each `newlines` lane is 0x80 for `'\n'` and 0x00 otherwise, so
          // shifting right by 7 and multiplying by `'\n' ^ ' '` (0x2A < 0x80)
          // translates every isolated newline to `' '` without cross-lane
          // carry.
          const uint64_t outWord = keepNewlines
              ? word
              : (word ^ ((newlines >> 7) * static_cast<uint64_t>('\n' ^ ' ')));
          std::memcpy(out + outLen, &outWord, 8);
          outLen += 8;
          index += 8;
          const char last = data[index - 1];
          pendingCollapse = last == ' ' || last == '\n';
          continue;
        }
      }
      const char character = data[index];
      index++;
      // `pre-line` is the one value that splits the two axes: a segment break
      // is content that ends the line, while spaces and tabs around it still
      // collapse. The space before the break is dropped (it would sit at the
      // end of a line) and `pendingCollapse` stays set afterwards so the ones
      // after it are dropped too (they would lead the next line).
      if (keepNewlines && isSegmentBreak(character)) {
        const bool emittedEmpty = materialized ? outLen == 0 : matched == 0;
        if (!emittedEmpty) {
          const char emittedBack =
              materialized ? out[outLen - 1] : data[matched - 1];
          if (emittedBack == ' ') {
            if (materialized) {
              outLen--;
            } else {
              matched--;
            }
          }
        } else if (trailingSpaceFragment != kNoTrailingSpace) {
          // The space is in an earlier fragment, already finalized. Taking it
          // from there is the same removal, reaching one fragment back.
          fragments[trailingSpaceFragment].string.pop_back();
          trailingSpaceFragment = kNoTrailingSpace;
        }
        // emit('\n')
        if (!materialized) {
          if (matched < size && data[matched] == '\n') {
            matched++;
          } else {
            materialize();
            out[outLen++] = '\n';
          }
        } else {
          out[outLen++] = '\n';
        }
        pendingCollapse = true;
        continue;
      }
      if (isCollapsibleWhitespace(character)) {
        if (!pendingCollapse) {
          // emit(' ')
          if (!materialized) {
            if (matched < size && data[matched] == ' ') {
              matched++;
            } else {
              materialize();
              out[outLen++] = ' ';
            }
          } else {
            out[outLen++] = ' ';
          }
          pendingCollapse = true;
        }
      } else {
        // emit(character)
        if (!materialized) {
          if (matched < size && data[matched] == character) {
            matched++;
          } else {
            materialize();
            out[outLen++] = character;
          }
        } else {
          out[outLen++] = character;
        }
        pendingCollapse = false;
      }
    }
    if (materialized) {
      collapsed.resize(outLen);
      fragment.string = std::move(collapsed);
    } else if (matched != size) {
      // Everything emitted matched the source prefix; only trailing
      // characters were dropped. Truncate in place — no allocation.
      fragment.string.resize(matched);
    }

    // Where a collapsed space ended up, for a segment break in a later
    // fragment to take back. `pendingCollapse` distinguishes a space this pass
    // emitted from one a preserving mode left alone; after a segment break it
    // is also set, which the character check excludes.
    trailingSpaceFragment = (pendingCollapse && !fragment.string.empty() &&
                             fragment.string.back() == ' ')
        ? thisFragment
        : kNoTrailingSpace;
  }

  // Trailing edge: at most one collapsed space can remain at the end; strip it
  // from the last text-bearing fragment (a trailing replaced element is not
  // whitespace, so stop there). Only COLLAPSIBLE white space is subject to
  // the trim (css-text-3 §4.1.3): under `pre`/`pre-wrap`/`break-spaces` a
  // trailing space is preserved content — WPT break-spaces-001 pins that it
  // still takes up space at the end of the line.
  for (auto it = fragments.rbegin(); it != fragments.rend(); ++it) {
    if (it->isAttachment()) {
      break;
    }
    if (it->string.empty()) {
      continue;
    }
    const auto lastWhiteSpace =
        it->textAttributes.whiteSpace.value_or(WhiteSpace::Normal);
    if (!preservesSpaces(lastWhiteSpace) && it->string.back() == ' ') {
      it->string.pop_back();
    }
    break;
  }

  // Drop fragments emptied by collapsing so the run stays canonical and
  // `isEmpty()` reports true for a run that reduced to nothing. An element
  // that was empty to begin with is not one of those: its fragment carries no
  // text on purpose, and it is the only record that the element has a box.
  std::erase_if(fragments, [](const AttributedString::Fragment& fragment) {
    return !fragment.isAttachment() && !fragment.isEmptyElement &&
        fragment.string.empty();
  });
}

// Reserves each atomic inline's box in the run by measuring the attachment
// shadow node and stamping its size onto the attachment fragment, so the run
// measures with the box included. Mirrors
// `ParagraphShadowNode::getContentWithMeasuredAttachments`. Runs before
// whitespace collapsing so the attachment fragment indices are still valid.
void measureAtomicInlines(
    AttributedString& attributedString,
    const BaseTextShadowNode::Attachments& attachments,
    const LayoutContext& layoutContext,
    const LayoutConstraints& layoutConstraints) {
  auto& fragments = attributedString.getFragments();
  auto baseConstraints = layoutConstraints;
  baseConstraints.minimumSize = Size{0, 0};
  for (const auto& attachment : attachments) {
    const auto* layoutable =
        dynamic_cast<const LayoutableShadowNode*>(attachment.shadowNode);
    if (layoutable == nullptr || attachment.fragmentIndex >= fragments.size()) {
      continue;
    }
    // A measurement root takes its min/max from the constraints, not from its
    // own style — see `constraintsHonoringOwnBounds` for the bug that is.
    auto size = layoutable->measure(
        layoutContext,
        constraintsHonoringOwnBounds(*attachment.shadowNode, baseConstraints));
    // Where this box's baseline sits, so the line layout can put that baseline
    // on the line's rather than dropping the box's bottom onto it. An
    // inline-flex box aligns by the first baseline its flex items export
    // (css-flexbox-1 §8.5); any other atomic inline, by its last line box
    // (CSS2 §10.8.1).
    const auto* boxProps = dynamic_cast<const YogaStylableProps*>(
        attachment.shadowNode->getProps().get());
    const bool isFlexContainer = boxProps != nullptr &&
        !boxProps->displayBlock &&
        boxProps->yogaStyle.display() == yoga::Display::Flex;
    fragments[attachment.fragmentIndex].atomicInlineBaseline = isFlexContainer
        ? layoutable->baseline(layoutContext, size)
        : layoutable->lastLineBaseline(layoutContext, size);

    // Where the box asked to sit on the line. Read here, with the box's props
    // in hand, and carried on the fragment because the engine that places it
    // sees only fragments.
    if (const auto* yogaStylable = dynamic_cast<const YogaStylableProps*>(
            attachment.shadowNode->getProps().get())) {
      fragments[attachment.fragmentIndex].atomicInlineVerticalAlign =
          static_cast<uint8_t>(yogaStylable->verticalAlign);
    }

    // An atomic inline box's inline-axis margins add to the advance it
    // occupies on the line (CSS2 §10.8): the reserved box is the MARGIN box,
    // not the border box `measure()` returns. Block-axis margins deliberately
    // do not grow the line box — on the web they have no effect on line
    // height for an inline-level box.
    const auto& attachmentProps = *attachment.shadowNode->getProps();
    if (const auto* yogaProps =
            dynamic_cast<const YogaStylableProps*>(&attachmentProps)) {
      const auto& style = yogaProps->yogaStyle;
      const auto inlineMargins =
          style.computeMarginForAxis(yoga::FlexDirection::Row, 0.0f);
      if (!std::isnan(inlineMargins)) {
        size.width += inlineMargins;
      }
    }

    fragments[attachment.fragmentIndex]
        .parentShadowView.layoutMetrics.frame.size = size;
  }
}

// The list marker's text in the list's own direction (css-lists-3 §3.1 gives
// a marker the list item's `direction`). Without the mark, a marker's
// direction would come from its first strong letter, so Hebrew numbering
// would read right to left, with its period and gap on the wrong side.
std::string markerInListDirection(
    const std::string& marker,
    const TextAttributes& textAttributes) {
  const auto* mark =
      textAttributes.layoutDirection == LayoutDirection::RightToLeft
      ? reinterpret_cast<const char*>(u8"\u200F") // RIGHT-TO-LEFT MARK
      : reinterpret_cast<const char*>(u8"\u200E"); // LEFT-TO-RIGHT MARK
  return mark + marker;
}

} // namespace

bool InlineContentShadowNode::preservesVerbatimWhitespace() const {
  return getChildren().size() == 1 &&
      std::string_view{getChildren()[0]->getComponentName()} == "Text";
}

void InlineContentShadowNode::collapseWhitespaceIfNeeded(
    AttributedString& attributedString) const {
  if (!preservesVerbatimWhitespace()) {
    collapseWhitespace(attributedString);
  }
}

void InlineContentShadowNode::initFromVirtualTextChild() {
  if (!preservesVerbatimWhitespace()) {
    return;
  }
  const auto* textProps =
      dynamic_cast<const TextProps*>(getChildren()[0]->getProps().get());
  if (textProps == nullptr) {
    return;
  }
  isSelectable_ = textProps->isSelectable;
  if (textProps->maximumNumberOfLines > 0) {
    paragraphAttributes_.maximumNumberOfLines = textProps->maximumNumberOfLines;
    paragraphAttributes_.ellipsizeMode = textProps->ellipsizeMode;
  }
}

ParagraphAttributes InlineContentShadowNode::resolveParagraphAttributes(
    const ParagraphAttributes& containerAttributes) const {
  if (containerAttributes.maximumNumberOfLines > 0 ||
      !preservesVerbatimWhitespace()) {
    return containerAttributes;
  }
  const auto* textProps =
      dynamic_cast<const TextProps*>(getChildren()[0]->getProps().get());
  if (textProps == nullptr || textProps->maximumNumberOfLines <= 0) {
    return containerAttributes;
  }
  auto resolved = containerAttributes;
  resolved.maximumNumberOfLines = textProps->maximumNumberOfLines;
  resolved.ellipsizeMode = textProps->ellipsizeMode;
  return resolved;
}

void InlineContentShadowNode::appendListMarkerIfNeeded(
    AttributedString& attributedString,
    const TextAttributes& textAttributes) const {
  // The marker leads the content, so it is MEASURED with it and the first line
  // starts after it. Every builder in this file has to run it — measurement
  // builds its own attributed string separately from painting, and a marker in
  // only one of them would overlap the text instead of displacing it.
  //
  // We have neither `::marker` nor generated content, so it is an ordinary
  // fragment of this box's inline flow and inherits the element's font and
  // colour the way a real marker does.
  if (listMarker_.text.empty() || listMarker_.outside) {
    return;
  }
  auto marker = AttributedString::Fragment{};
  marker.textAttributes = textAttributes;
  if (listMarker_.symbolic) {
    // A geometric glyph at the item's full size dwarfs the browsers' painted
    // markers; the scale puts its ink where theirs measures, and the
    // baseline shift centres that ink on the x-height midpoint the way
    // browsers place theirs — a scaled glyph seated ON the baseline reads
    // visibly low. See kSymbolicMarkerFontScale/-BaselineShiftEm.
    Float base = !std::isnan(marker.textAttributes.fontSize)
        ? marker.textAttributes.fontSize
        : TextAttributes::initialFontSize();
    marker.string = listMarker_.text;
    marker.textAttributes.fontSize = base * kSymbolicMarkerFontScale;
    marker.textAttributes.baselineShift = base * kSymbolicMarkerBaselineShiftEm;
    attributedString.appendFragment(std::move(marker));
    // The gap in the ITEM's font, not the marker's reduced one — scaled
    // down with the glyph, it would be about 0.1em and the marker would read
    // as glued to the text. No-break spaces survive white-space collapsing.
    auto gap = AttributedString::Fragment{};
    gap.textAttributes = textAttributes;
    for (int i = 0; i < kSymbolicMarkerGapSpaces; i++) {
      gap.string += reinterpret_cast<const char*>(u8"\u00A0");
    }
    attributedString.appendFragment(std::move(gap));
    return;
  }
  // The gap after the marker is a no-break space, so it survives the
  // white-space collapsing a plain space would not.
  marker.string = markerInListDirection(listMarker_.text, textAttributes) +
      reinterpret_cast<const char*>(u8"\u00A0");
  // No `parentShadowView`: the marker is not any element's content, so it is
  // treated as bare text and never stamped with an element box.
  attributedString.appendFragment(std::move(marker));
}

void InlineContentShadowNode::setListMarker(ListMarker listMarker) {
  // The marker is folded into the built content; invalidate the memo.
  cachedContent_ = nullptr;
  ensureUnsealed();
  listMarker_ = std::move(listMarker);
}

void InlineContentShadowNode::setTextLayoutManager(
    std::shared_ptr<const TextLayoutManager> textLayoutManager) {
  ensureUnsealed();
  textLayoutManager_ = std::move(textLayoutManager);
}

InlineContentShadowNode::OutsideMarker
InlineContentShadowNode::getOutsideMarker() const {
  // Only `outside` markers are painted separately; an `inside` one is already
  // part of the measured content.
  if (listMarker_.text.empty() || !listMarker_.outside ||
      textLayoutManager_ == nullptr) {
    return {};
  }

  auto markerString = AttributedString{};
  auto fragment = AttributedString::Fragment{};
  fragment.textAttributes = baseTextAttributes();
  if (listMarker_.symbolic) {
    // Same scale, shift and item-sized gap as the inside path — see
    // kSymbolicMarkerFontScale/-BaselineShiftEm/-GapSpaces. The gap is
    // measured as part of the marker, which is what sets the marker's start
    // once the caller right-aligns the whole thing to the content edge.
    Float base = !std::isnan(fragment.textAttributes.fontSize)
        ? fragment.textAttributes.fontSize
        : TextAttributes::initialFontSize();
    fragment.string = listMarker_.text;
    auto gap = AttributedString::Fragment{};
    gap.textAttributes = fragment.textAttributes;
    fragment.textAttributes.fontSize = base * kSymbolicMarkerFontScale;
    fragment.textAttributes.baselineShift =
        base * kSymbolicMarkerBaselineShiftEm;
    // A fragment reaching the paint path needs a real `parentShadowView`:
    // the text-effect machinery walks it, and a default-constructed one
    // segfaults.
    fragment.parentShadowView = ShadowView{*this};
    markerString.appendFragment(std::move(fragment));
    for (int i = 0; i < kSymbolicMarkerGapSpaces; i++) {
      gap.string += reinterpret_cast<const char*>(u8"\u00A0");
    }
    gap.parentShadowView = ShadowView{*this};
    markerString.appendFragment(std::move(gap));
  } else {
    // The trailing no-break space is the gap between the marker and the
    // content, measured as part of the marker so the right-alignment to the
    // content edge places the text where it should start.
    fragment.string =
        markerInListDirection(listMarker_.text, fragment.textAttributes) +
        reinterpret_cast<const char*>(u8"\u00A0");
    fragment.parentShadowView = ShadowView{*this};
    markerString.appendFragment(std::move(fragment));
  }

  const auto measurement = textLayoutManager_->measure(
      AttributedStringBox{markerString},
      ParagraphAttributes{},
      TextLayoutContext{
          .pointScaleFactor = getLayoutMetrics().pointScaleFactor,
          .surfaceId = getSurfaceId()},
      LayoutConstraints{});

  // The marker's own baseline, so the caller can align it with the content's
  // first line rather than the box top — the same bottom-minus-descender
  // formulation baseline() uses, for the same reason.
  Float markerBaseline = 0;
  if constexpr (TextLayoutManagerExtended::supportsLineMeasurement()) {
    auto lines = TextLayoutManagerExtended(*textLayoutManager_)
                     .measureLines(
                         AttributedStringBox{markerString},
                         ParagraphAttributes{},
                         measurement.size);
    if (!lines.empty()) {
      const auto& line = lines[0];
      markerBaseline = line.frame.origin.y + line.frame.size.height -
          std::abs(line.descender);
    }
  }

  return OutsideMarker{
      .attributedString = std::move(markerString),
      .size = measurement.size,
      .baseline = markerBaseline,
      .present = true};
}

Float InlineContentShadowNode::baseline(
    const LayoutContext& layoutContext,
    Size size) const {
  return lineBaseline(layoutContext, size, /* lastLine */ false);
}

Float InlineContentShadowNode::lastLineBaseline(
    const LayoutContext& layoutContext,
    Size size) const {
  return lineBaseline(layoutContext, size, /* lastLine */ true);
}

Float InlineContentShadowNode::lineBaseline(
    const LayoutContext& layoutContext,
    Size size,
    bool lastLine) const {
  if (textLayoutManager_ == nullptr) {
    return 0;
  }
  auto attributedString = AttributedString{};
  auto attachments = BaseTextShadowNode::Attachments{};
  const auto textAttributes = baseTextAttributes();
  appendListMarkerIfNeeded(attributedString, textAttributes);
  BaseTextShadowNode::buildAttributedString(
      textAttributes,
      *this,
      attributedString,
      attachments,
      *defaultCascadeTextAttributes());
  if (attributedString.isEmpty()) {
    return 0;
  }
  // The boxes on the first line decide where its baseline sits, so they are
  // measured first, exactly as `measureContent` does.
  measureAtomicInlines(
      attributedString,
      attachments,
      layoutContext,
      LayoutConstraints{.minimumSize = {0, 0}, .maximumSize = size});
  collapseWhitespaceIfNeeded(attributedString);
  attributedString.setBaseTextAttributes(textAttributes);

  if constexpr (TextLayoutManagerExtended::supportsLineMeasurement()) {
    auto lines = TextLayoutManagerExtended(*textLayoutManager_)
                     .measureLines(
                         AttributedStringBox{attributedString},
                         paragraphAttributes_,
                         size);
    if (lines.empty()) {
      return 0;
    }
    // Derived from the line's BOTTOM rather than its ascender: the ascender is
    // a font metric and overshoots the real distance from the content's top to
    // the baseline whenever the line box is not exactly ascent+descent tall.
    // The bottom minus the descender is where the line's baseline actually is.
    const auto& line = lastLine ? lines.back() : lines.front();
    // Plus the box's baseline-shift reserve: the first line sits that far
    // below the box top (measureContent).
    return attributedString.baselineShiftInkOverflow().top +
        line.frame.origin.y + line.frame.size.height - std::abs(line.descender);
  }
  return 0;
}

AttributedString InlineContentShadowNode::getContentAttributedString(
    Float fontSizeMultiplier) const {
  if (cachedContent_ != nullptr && !cachedContent_->hasAttachments &&
      cachedContent_->attributedString != nullptr &&
      cachedContentMatches(fontSizeMultiplier, resolvedLayoutDirection())) {
    return *cachedContent_->attributedString;
  }
  auto textAttributes = baseTextAttributes();
  // Mirror `measureContent`: the published string must be the SAME value
  // measurement produced — multiplier included — or the platform layout
  // caches keyed by content can never hit.
  textAttributes.fontSizeMultiplier = fontSizeMultiplier;
  auto attributedString = AttributedString{};
  auto attachments = BaseTextShadowNode::Attachments{};

  appendListMarkerIfNeeded(attributedString, textAttributes);
  BaseTextShadowNode::buildAttributedString(
      textAttributes,
      *this,
      attributedString,
      attachments,
      *defaultCascadeTextAttributes());
  // Reserve each atomic inline's box so the painted run offsets the
  // surrounding glyphs past it, matching the measured layout. The boxes are
  // never Yoga-laid-out in place (their owning View lays out clones), so their
  // own layout metrics are zero here — they are measured instead, exactly as
  // `measureContent` does, using the box's own pixel scale. The inline axis is
  // bounded by the run's own final width: layout is done on this path.
  auto layoutContext = LayoutContext{};
  layoutContext.pointScaleFactor = getLayoutMetrics().pointScaleFactor;
  const auto runWidth = getLayoutMetrics().frame.size.width;
  measureAtomicInlines(
      attributedString,
      attachments,
      layoutContext,
      LayoutConstraints{
          .minimumSize = {0, 0},
          .maximumSize = {
              runWidth > 0 ? runWidth : std::numeric_limits<Float>::infinity(),
              std::numeric_limits<Float>::infinity()}});
  collapseWhitespaceIfNeeded(attributedString);
  attributedString.setBaseTextAttributes(textAttributes);
  const bool hasAttachments = !attachments.empty();
  const bool stampable =
      facebook::react::hasStampableInlineElements(*this, attributedString);
  if (hasAttachments) {
    memoize(textAttributes, nullptr, true, stampable, {}, {});
    return attributedString;
  }
  auto sharedString =
      std::make_shared<const AttributedString>(std::move(attributedString));
  memoize(textAttributes, sharedString, false, stampable, {}, {});
  return *sharedString;
}

#ifdef REACT_NATIVE_DEBUG
/*
 * Asserts that each accessibility leaf speaks the text it covers, which is the
 * text the run draws.
 *
 * The two are one fact: what a screen reader announces for a run and what the
 * run paints must not drift apart. So every drawn fragment belongs to at most
 * one leaf, and a leaf the author has not named carries exactly the text of its
 * fragments (attachments excluded, since they are not text).
 *
 * Attachments are drawn by mounted views rather than by the run, and the same
 * holds for them: a leaf presents exactly the attachments among its fragments,
 * in order, and an `Attachment` leaf is exactly one of them, its own. Static
 * text is never empty, so every leaf is something to say.
 */
static void assertLeavesSpeakTheDrawnText(
    const InlineAccessibilityContent& content,
    const AttributedString::Fragments& fragments,
    const std::vector<bool>& labelIsAuthored) {
  auto covered = std::vector<bool>(fragments.size(), false);
  auto attachmentTags = std::vector<Tag>{};
  for (const auto& fragment : fragments) {
    if (fragment.isAttachment()) {
      attachmentTags.push_back(fragment.parentShadowView.tag);
    }
  }
  react_native_assert(content.attachmentTags == attachmentTags);
  for (size_t i = 0; i < content.elements.size(); i++) {
    const auto& element = content.elements[i];
    auto drawn = std::string{};
    auto presented = std::vector<Tag>{};
    for (auto index : element.fragmentIndices) {
      react_native_assert(index < fragments.size() && !covered[index]);
      covered[index] = true;
      if (fragments[index].isAttachment()) {
        presented.push_back(fragments[index].parentShadowView.tag);
      } else {
        drawn += fragments[index].string;
      }
    }
    react_native_assert(labelIsAuthored[i] || element.label == drawn);
    react_native_assert(element.attachmentTags == presented);
    react_native_assert(
        element.kind != InlineAccessibilityElement::Kind::Attachment ||
        (presented.size() == 1 && presented.front() == element.tag));
    react_native_assert(
        element.kind != InlineAccessibilityElement::Kind::StaticText ||
        !element.label.empty());
  }
}
#endif

InlineAccessibilityContent
InlineContentShadowNode::getInlineAccessibilityContent(
    const AttributedString& attributedString) const {
  auto candidates = std::vector<AccessibilityCandidate>{};
  collectAccessibilityCandidates(*this, candidates);

  const auto& fragments = attributedString.getFragments();
  auto ownerByFragment = std::vector<int>(fragments.size(), -1);
  for (size_t candidateIndex = 0; candidateIndex < candidates.size();
       candidateIndex++) {
    for (size_t fragmentIndex = 0; fragmentIndex < fragments.size();
         fragmentIndex++) {
      if (candidates[candidateIndex].subtreeTags.contains(
              fragments[fragmentIndex].parentShadowView.tag)) {
        ownerByFragment[fragmentIndex] = static_cast<int>(candidateIndex);
      }
    }
  }

  auto result = InlineAccessibilityContent{};
  // Parallel to `result.elements`: whether a leaf's label is the author's
  // rather than its text
  auto labelIsAuthored = std::vector<bool>{};
  auto emittedCandidates = std::unordered_set<int>{};
  for (size_t fragmentIndex = 0; fragmentIndex < fragments.size();
       fragmentIndex++) {
    const auto& fragment = fragments[fragmentIndex];
    if (fragment.isAttachment()) {
      result.attachmentTags.push_back(fragment.parentShadowView.tag);
    }
    const auto owner = ownerByFragment[fragmentIndex];
    if (owner >= 0) {
      if (!emittedCandidates.insert(owner).second) {
        continue;
      }
      const auto& candidate = candidates[owner];
      if (candidate.props->accessibilityElementsHidden ||
          candidate.props->importantForAccessibility ==
              ImportantForAccessibility::NoHideDescendants) {
        continue;
      }
      auto element = InlineAccessibilityElement{};
      // An attachment that is itself the authored element (an inline-block
      // `<button>`, an `<img>`) is a mounted view; an element that merely
      // wraps one (`<a href><img></a>`) is not, and stays an element
      element.kind = fragment.isAttachment() &&
              fragment.parentShadowView.tag == candidate.tag
          ? InlineAccessibilityElement::Kind::Attachment
          : InlineAccessibilityElement::Kind::Element;
      element.tag = candidate.tag;
      element.role = resolvedRole(candidate);
      element.hint = candidate.props->accessibilityHint;
      element.language = candidate.props->accessibilityLanguage;
      element.traits = candidate.props->accessibilityTraits;
      element.state =
          candidate.props->accessibilityState.value_or(AccessibilityState{});
      element.value = candidate.props->accessibilityValue;
      element.liveRegion = candidate.props->accessibilityLiveRegion;
      element.actions = candidate.props->accessibilityActions;
      element.disabled = element.state.disabled;
      element.onAccessibilityTap = candidate.props->onAccessibilityTap;
      element.onAccessibilityAction = candidate.props->onAccessibilityAction;
      element.eventEmitter = candidate.eventEmitter;
      for (size_t i = 0; i < fragments.size(); i++) {
        if (ownerByFragment[i] != owner) {
          continue;
        }
        element.fragmentIndices.push_back(i);
        if (fragments[i].isAttachment()) {
          element.attachmentTags.push_back(fragments[i].parentShadowView.tag);
        } else {
          element.label += fragments[i].string;
        }
      }
      if (!candidate.props->accessibilityLabel.empty()) {
        element.label = candidate.props->accessibilityLabel;
      }
      labelIsAuthored.push_back(!candidate.props->accessibilityLabel.empty());
      result.elements.push_back(std::move(element));
      continue;
    }

    if (fragment.isAttachment()) {
      auto element = InlineAccessibilityElement{};
      element.kind = InlineAccessibilityElement::Kind::Attachment;
      element.tag = fragment.parentShadowView.tag;
      element.role = "image";
      element.fragmentIndices.push_back(fragmentIndex);
      element.attachmentTags.push_back(element.tag);
      labelIsAuthored.push_back(false);
      result.elements.push_back(std::move(element));
      continue;
    }

    // Adjacent unowned fragments are one static-text leaf. Formatting-only
    // spans therefore do not manufacture extra accessibility stops.
    if (!result.elements.empty() &&
        result.elements.back().kind ==
            InlineAccessibilityElement::Kind::StaticText) {
      result.elements.back().label += fragment.string;
      result.elements.back().fragmentIndices.push_back(fragmentIndex);
    } else {
      auto element = InlineAccessibilityElement{};
      element.tag = fragment.parentShadowView.tag;
      element.label = fragment.string;
      element.role = "text";
      element.fragmentIndices.push_back(fragmentIndex);
      labelIsAuthored.push_back(false);
      result.elements.push_back(std::move(element));
    }
  }
  // Drop static text that is only whitespace, which draws nothing a reader
  // could say: the space between two inline boxes would otherwise be a blank
  // stop of its own
  for (size_t i = result.elements.size(); i-- > 0;) {
    const auto& element = result.elements[i];
    if (element.kind == InlineAccessibilityElement::Kind::StaticText &&
        std::all_of(
            element.label.begin(), element.label.end(), [](unsigned char c) {
              return std::isspace(c) != 0;
            })) {
      result.elements.erase(
          result.elements.begin() + static_cast<std::ptrdiff_t>(i));
      labelIsAuthored.erase(
          labelIsAuthored.begin() + static_cast<std::ptrdiff_t>(i));
    }
  }
#ifdef REACT_NATIVE_DEBUG
  assertLeavesSpeakTheDrawnText(result, fragments, labelIsAuthored);
#endif
  return result;
}

std::vector<InlineAttachmentPlacement>
InlineContentShadowNode::getInlineAttachmentPlacements(
    const LayoutContext& layoutContext) const {
  std::vector<InlineAttachmentPlacement> placements;
  if (textLayoutManager_ == nullptr) {
    return placements;
  }

  // Attachment presence is structural (it does not depend on the multiplier
  // or constraints): a prior build having found none means there is nothing
  // to place, and the whole content build below is skipped.
  if (cachedContent_ != nullptr && !cachedContent_->hasAttachments) {
    return placements;
  }

  auto textAttributes = baseTextAttributes();
  textAttributes.fontSizeMultiplier = layoutContext.fontSizeMultiplier;

  auto attributedString = AttributedString{};
  auto attachments = BaseTextShadowNode::Attachments{};
  appendListMarkerIfNeeded(attributedString, textAttributes);
  BaseTextShadowNode::buildAttributedString(
      textAttributes,
      *this,
      attributedString,
      attachments,
      *defaultCascadeTextAttributes());
  if (attachments.empty()) {
    return placements;
  }

  // Reserve each box so the run lays out with the attachments included,
  // exactly as `measureContent` does. The boxes are not laid out yet at this
  // point (the owning View positions them right after), so they are measured
  // here rather than read from their (still-zero) layout metrics. The inline
  // axis is bounded by the run's own FINAL width — layout is done on this path
  // — so a shrink-to-fit atomic inline is placed at the same clamped size the
  // run measured with, instead of overflowing the container the layout
  // respected.
  const auto placementRunWidth = getLayoutMetrics().frame.size.width;
  measureAtomicInlines(
      attributedString,
      attachments,
      layoutContext,
      LayoutConstraints{
          .minimumSize = {0, 0},
          .maximumSize = {
              placementRunWidth > 0 ? placementRunWidth
                                    : std::numeric_limits<Float>::infinity(),
              std::numeric_limits<Float>::infinity()}});
  collapseWhitespaceIfNeeded(attributedString);
  attributedString.setBaseTextAttributes(textAttributes);
  if (attributedString.isEmpty()) {
    return placements;
  }

  // Lay the run out at the box's final size so the attachment frames reflect
  // wrapping and alignment as actually mounted.
  auto boxSize = getLayoutMetrics().frame.size;
  TextLayoutContext textLayoutContext{
      .pointScaleFactor = layoutContext.pointScaleFactor,
      .surfaceId = getSurfaceId(),
  };
  // Lay the run out under the same constraints it was measured with. This is
  // the pass that decides where each atomic inline lands, so laying it out
  // against the box's own width while the measure used an unbounded one would
  // wrap the elements of a `nowrap` run inside a container one line tall.
  auto measurement = textLayoutManager_->measure(
      AttributedStringBox{attributedString},
      paragraphAttributes_,
      textLayoutContext,
      constraintsForWhiteSpace(
          textAttributes.whiteSpace,
          LayoutConstraints{
              .minimumSize = boxSize,
              .maximumSize = boxSize,
              .floatExclusions = floatExclusions()}));

  // `measurement.attachments` is parallel to the attachment fragments in the
  // measured string, which preserves the order of `attachments`. The box
  // reserves baseline-shift ink at its top (measureContent), so everything
  // the text layout placed shifts down by that reserve.
  const auto placementShiftInk = attributedString.baselineShiftInkOverflow();
  /*
   * DOM-CSS-LIMITATION(rtl-inline-run-not-reordered): the frames come from the
   * platform text layout manager, which places the attachment characters in
   * logical order. Under `direction: 'rtl'` the run is right-aligned but its
   * boxes are not reversed, where css-writing-modes-4 §2 puts the first box
   * against the right edge and the next one to its left. In a 300pt container
   * with 40 and 60pt boxes, Safari places them at 260 and 200 and both
   * platforms at 200 and 240.
   *
   * The reorder belongs to the platform engine and would follow from setting
   * the paragraph's base writing direction on the attributed string. That is
   * the same string `<Text>` uses, so it changes the base writing direction of
   * every paragraph and cannot be made for inline runs alone.
   */
  auto count = std::min(attachments.size(), measurement.attachments.size());
  placements.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    auto frame = measurement.attachments[i].frame;
    frame.origin.y += placementShiftInk.top;
    placements.push_back({&attachments[i].shadowNode->getFamily(), frame});
  }
  return placements;
}

std::vector<PendingInlineElementMetrics>
InlineContentShadowNode::stampInlineElementMetrics(
    const LayoutContext& layoutContext,
    Point contentOrigin,
    const LayoutMetrics& ownerLayoutMetrics) const {
  if (textLayoutManager_ == nullptr) {
    return {};
  }

  // The memo already holds the finished string — folded, attachment-measured,
  // whitespace-collapsed and based — and it is the string the run measured
  // and painted, which is exactly the one the rects have to come from. Only
  // attachment-free content is memoized, so the rebuild below still runs for
  // a run containing an <img>.
  if (cachedContent_ != nullptr && !cachedContent_->hasAttachments &&
      cachedContentMatches(
          layoutContext.fontSizeMultiplier, resolvedLayoutDirection())) {
    if (!cachedContent_->hasStampableInlineElements ||
        cachedContent_->attributedString == nullptr ||
        cachedContent_->attributedString->isEmpty()) {
      return {};
    }
    return stampFromString(
        *cachedContent_->attributedString,
        layoutContext,
        contentOrigin,
        ownerLayoutMetrics);
  }

  auto textAttributes = baseTextAttributes();
  textAttributes.fontSizeMultiplier = layoutContext.fontSizeMultiplier;
  auto attributedString = AttributedString{};
  auto attachments = BaseTextShadowNode::Attachments{};
  appendListMarkerIfNeeded(attributedString, textAttributes);
  BaseTextShadowNode::buildAttributedString(
      textAttributes,
      *this,
      attributedString,
      attachments,
      *defaultCascadeTextAttributes());
  if (attributedString.isEmpty()) {
    return {};
  }

  // The rects have to come from the SAME string the run measured and painted,
  // or the elements are located in a layout nobody sees. Two steps make it so:
  //
  //  - `measureAtomicInlines` gives each atomic inline (an `<img>`, an
  //    `inline-block`, an `inline-flex`) its size. Without it the attachment
  //    character occupies no advance, so every element after one would report
  //    a box shifted left by that box's width.
  //  - `collapseWhitespace` changes the string, and therefore every character
  //    offset the rects are queried at.
  const auto boxSize = getLayoutMetrics().frame.size;
  auto attachmentLayoutContext = layoutContext;
  measureAtomicInlines(
      attributedString,
      attachments,
      attachmentLayoutContext,
      LayoutConstraints{.minimumSize = {0, 0}, .maximumSize = boxSize});
  collapseWhitespaceIfNeeded(attributedString);
  attributedString.setBaseTextAttributes(textAttributes);

  return stampFromString(
      attributedString, layoutContext, contentOrigin, ownerLayoutMetrics);
}

std::vector<PendingInlineElementMetrics>
InlineContentShadowNode::stampFromString(
    const AttributedString& attributedString,
    const LayoutContext& layoutContext,
    Point contentOrigin,
    const LayoutMetrics& ownerLayoutMetrics) const {
  // Skip the layout below when the run carries no inline element: the rects
  // cost a full text layout of the run, and their only consumer is the
  // per-element box built from them.
  if (!facebook::react::hasStampableInlineElements(*this, attributedString)) {
    return {};
  }

  // Lay the run out at the size it was actually given, so the rects reflect
  // the wrapping the user sees.
  const auto boxSize = getLayoutMetrics().frame.size;
  TextLayoutContext textLayoutContext{
      .pointScaleFactor = layoutContext.pointScaleFactor,
      .surfaceId = getSurfaceId(),
      .needsFragmentRects = true,
  };
  // Use the SAME constraints the measure pass used. `nowrap` and `pre` give
  // the line breaker unbounded width there (constraintsForWhiteSpace), and
  // placing the run against the box's own width instead would break it where
  // the measure did not, so the container would report one line while the
  // elements in it sat on several.
  const auto placementConstraints = constraintsForWhiteSpace(
      attributedString.getBaseTextAttributes().whiteSpace,
      LayoutConstraints{
          .minimumSize = boxSize,
          .maximumSize = boxSize,
          .floatExclusions = floatExclusions()});

  // Reuse the rects the measurement pass produced under that width, which is
  // what decides where fragments land, instead of laying the run out again
  std::vector<Rect> rects;
  if (cachedContent_ != nullptr && !cachedContent_->fragmentRects.empty() &&
      cachedContent_->rectsAvailableWidth ==
          placementConstraints.maximumSize.width &&
      cachedContentMatches(
          layoutContext.fontSizeMultiplier, resolvedLayoutDirection())) {
    rects = cachedContent_->fragmentRects;
  } else {
    rects = textLayoutManager_
                ->measure(
                    AttributedStringBox{attributedString},
                    paragraphAttributes_,
                    textLayoutContext,
                    placementConstraints)
                .fragmentRects;
  }

  // Fragment rects come from the text layout; the box's baseline-shift
  // reserve (measureContent) sits above them.
  auto shiftedRects = rects;
  const auto stampShiftInk = attributedString.baselineShiftInkOverflow();
  for (auto& rect : shiftedRects) {
    rect.origin.y += stampShiftInk.top;
  }
  return facebook::react::stampInlineElementMetrics(
      *this, attributedString, shiftedRects, contentOrigin, ownerLayoutMetrics);
}

void InlineContentShadowNode::memoize(
    const TextAttributes& textAttributes,
    std::shared_ptr<const AttributedString> attributedString,
    bool hasAttachments,
    bool hasStampableInlineElements,
    std::vector<Rect> fragmentRects,
    Float rectsAvailableWidth) const {
  cachedContent_ = std::make_shared<const CachedContent>(CachedContent{
      .fontSizeMultiplier = textAttributes.fontSizeMultiplier,
      .layoutDirection = textAttributes.layoutDirection,
      .hasAttachments = hasAttachments,
      .hasStampableInlineElements = hasStampableInlineElements,
      .rectsAvailableWidth = rectsAvailableWidth,
      .fragmentRects = std::move(fragmentRects),
      .attributedString =
          hasAttachments ? nullptr : std::move(attributedString)});
}

Size InlineContentShadowNode::measureContent(
    const LayoutContext& layoutContext,
    const LayoutConstraints& layoutConstraints) const {
  std::shared_ptr<const AttributedString> attributedStringPtr;
  bool rebuilt = false;
  bool rebuiltAttachments = false;
  bool stampable = false;
  const auto direction = resolvedLayoutDirection();
  if (cachedContent_ != nullptr && !cachedContent_->hasAttachments &&
      cachedContent_->attributedString != nullptr &&
      cachedContentMatches(layoutContext.fontSizeMultiplier, direction)) {
    attributedStringPtr = cachedContent_->attributedString;
    stampable = cachedContent_->hasStampableInlineElements;
  } else {
    auto textAttributes = baseTextAttributes();
    textAttributes.fontSizeMultiplier = layoutContext.fontSizeMultiplier;
    auto built = AttributedString{};
    auto attachments = BaseTextShadowNode::Attachments{};
    appendListMarkerIfNeeded(built, textAttributes);
    BaseTextShadowNode::buildAttributedString(
        textAttributes,
        *this,
        built,
        attachments,
        *defaultCascadeTextAttributes());
    measureAtomicInlines(built, attachments, layoutContext, layoutConstraints);
    collapseWhitespaceIfNeeded(built);
    built.setBaseTextAttributes(textAttributes);
    rebuiltAttachments = !attachments.empty();
    stampable = facebook::react::hasStampableInlineElements(*this, built);
    attributedStringPtr =
        std::make_shared<const AttributedString>(std::move(built));
    rebuilt = true;
  }

  const auto& attributedString = *attributedStringPtr;
  const auto& baseAttrs = attributedString.getBaseTextAttributes();

  if (attributedString.isEmpty()) {
    if (rebuilt) {
      memoize(
          baseAttrs,
          std::move(attributedStringPtr),
          rebuiltAttachments,
          stampable,
          {},
          {});
    }
    return layoutConstraints.clamp({0, 0});
  }

  TextLayoutContext textLayoutContext{
      .pointScaleFactor = layoutContext.pointScaleFactor,
      .surfaceId = getSurfaceId(),
      // Lets the platform park the layout it builds to measure this run for
      // reuse at mount. Only this site tags: the stamp and attachment measures
      // lay out variant strings that the mount-side content check would reject
      // anyway.
      .runTag = getTag(),
      // Inherited from the box's owner, so the element that wants its balloon
      // to hug says so in its own style.
      .hugsWrappedLines = baseAttrs.hugsWrappedLines.value_or(false),
  };

  // Ask for the per-fragment rects here when there is something to stamp. The
  // stamping pass needs them and would otherwise lay the whole run out a
  // second time; the platform can produce them from the layout it is building
  // anyway.
  textLayoutContext.needsFragmentRects = stampable;

  auto measureConstraints =
      constraintsForWhiteSpace(baseAttrs.whiteSpace, layoutConstraints);

  // Yoga's automatic-minimum probe asks for the run at width 0: its
  // min-content size, the widest word. The build above is kept for the next
  // measure; the probe's rects are not, since they describe no width the run
  // will be laid out at.
  if (measureConstraints.maximumSize.width <= 0) {
    if (auto minContent = measureTextMinContent(
            *textLayoutManager_,
            attributedString,
            ParagraphAttributes{},
            textLayoutContext,
            measureConstraints)) {
      const auto probeShiftInk = attributedString.baselineShiftInkOverflow();
      if (rebuilt) {
        memoize(
            baseAttrs,
            std::move(attributedStringPtr),
            rebuiltAttachments,
            stampable,
            {},
            std::numeric_limits<Float>::quiet_NaN());
      }
      minContent->height += probeShiftInk.top + probeShiftInk.bottom;
      return *minContent;
    }
  }

  // A run is as tall as its lines. The platform's text measure clamps its
  // answer to the constraint (React Native's own Text truncates to its box),
  // but a line box is never shorter than its line-height (CSS2 §10.8): in a
  // flex container with a definite cross size and `align-items: center`, a
  // 24-point line in a button whose padding leaves 16 keeps its 24 and
  // overflows 4 each way, which is what keeps the label centred. Clamped to
  // 16, the line was drawn from the box's top and the label sat 4 points low.
  // Only an "at most" constraint is relaxed: an exact height is a stretched
  // item, whose box the web also sizes to the line, text and all.
  if (measureConstraints.minimumSize.height <
      measureConstraints.maximumSize.height) {
    measureConstraints.maximumSize.height =
        std::numeric_limits<Float>::infinity();
  }
  auto measurement = textLayoutManager_->measure(
      AttributedStringBox{attributedStringPtr},
      paragraphAttributes_,
      textLayoutContext,
      measureConstraints);
  auto size = measurement.size;
  const auto shiftInk = attributedString.baselineShiftInkOverflow();

  // Memoized only now, so the rects the layout produced are stored with the
  // string they describe. Writing the string earlier and the rects later would
  // put them in two caches that can be invalidated apart.
  if (rebuilt) {
    memoize(
        baseAttrs,
        std::move(attributedStringPtr),
        rebuiltAttachments,
        stampable,
        std::move(measurement.fragmentRects),
        measureConstraints.maximumSize.width);
  }

  // Baseline-shifted ink (<sup>/<sub>) paints past the LINE box by design, to
  // keep the line rhythm, but it must not escape the RUN'S box, where ink past
  // the box's top would paint over whatever sits above the run. The box
  // reserves it at its edges; the paint and placement passes shift content
  // down by the same top share (they recompute it from the same string, so
  // the two sides cannot disagree).
  size.height += shiftInk.top + shiftInk.bottom;
  return size;
}

namespace {

struct LastDispatchedTextLayout {
  std::weak_ptr<const EventEmitter> emitter;
  LinesMeasurements lines;
};

// Deduplicates `onTextLayout` per virtual Text's EventEmitter across repeated
// inline-attachment layout passes and ShadowNode clones (matching
// `ParagraphEventEmitter::onTextLayout`).
bool shouldDispatchTextLayout(
    Tag tag,
    const std::shared_ptr<const EventEmitter>& emitter,
    const LinesMeasurements& lines) {
  static std::mutex mutex;
  static std::unordered_map<Tag, LastDispatchedTextLayout> lastByTag;
  std::scoped_lock lock(mutex);
  auto it = lastByTag.find(tag);
  if (it != lastByTag.end()) {
    auto existingEmitter = it->second.emitter.lock();
    if (existingEmitter == emitter && it->second.lines == lines) {
      return false;
    }
    it->second.emitter = emitter;
    it->second.lines = lines;
    return true;
  }
  if (lastByTag.size() >= 64) {
    for (auto entry = lastByTag.begin(); entry != lastByTag.end();) {
      if (entry->second.emitter.expired()) {
        entry = lastByTag.erase(entry);
      } else {
        ++entry;
      }
    }
  }
  lastByTag.emplace(tag, LastDispatchedTextLayout{emitter, lines});
  return true;
}

} // namespace

void InlineContentShadowNode::dispatchTextLayoutIfNeeded(
    const LayoutContext& layoutContext) const {
  if (!preservesVerbatimWhitespace() || textLayoutManager_ == nullptr) {
    return;
  }
  const auto& textChild = getChildren()[0];
  const auto* textProps =
      dynamic_cast<const TextProps*>(textChild->getProps().get());
  if (textProps == nullptr || !textProps->onTextLayout) {
    return;
  }
  if constexpr (TextLayoutManagerExtended::supportsLineMeasurement()) {
    const auto runSize = getLayoutMetrics().frame.size;
    auto attributedString = AttributedString{};
    if (cachedContent_ != nullptr && !cachedContent_->hasAttachments &&
        cachedContent_->attributedString != nullptr &&
        cachedContentMatches(
            layoutContext.fontSizeMultiplier, resolvedLayoutDirection())) {
      attributedString = *cachedContent_->attributedString;
    } else {
      auto textAttributes = baseTextAttributes();
      textAttributes.fontSizeMultiplier = layoutContext.fontSizeMultiplier;
      auto attachments = BaseTextShadowNode::Attachments{};
      appendListMarkerIfNeeded(attributedString, textAttributes);
      BaseTextShadowNode::buildAttributedString(
          textAttributes,
          *this,
          attributedString,
          attachments,
          *defaultCascadeTextAttributes());
      measureAtomicInlines(
          attributedString,
          attachments,
          layoutContext,
          LayoutConstraints{
              .minimumSize = Size{0, 0},
              .maximumSize = runSize,
              .layoutDirection = resolvedLayoutDirection(),
          });
      collapseWhitespaceIfNeeded(attributedString);
      attributedString.setBaseTextAttributes(textAttributes);
    }

    const auto lines = TextLayoutManagerExtended(*textLayoutManager_)
                           .measureLines(
                               AttributedStringBox{std::move(attributedString)},
                               paragraphAttributes_,
                               runSize);
    const auto emitter = textChild->getEventEmitter();
    if (!shouldDispatchTextLayout(textChild->getTag(), emitter, lines)) {
      return;
    }

    emitter->dispatchEvent("textLayout", [lines](jsi::Runtime& runtime) {
      auto payload = jsi::Object(runtime);
      auto jsiLines = jsi::Array(runtime, lines.size());
      for (size_t i = 0; i < lines.size(); ++i) {
        const auto& line = lines[i];
        auto jsiLine = jsi::Object(runtime);
        jsiLine.setProperty(runtime, "text", line.text);
        jsiLine.setProperty(runtime, "x", line.frame.origin.x);
        jsiLine.setProperty(runtime, "y", line.frame.origin.y);
        jsiLine.setProperty(runtime, "width", line.frame.size.width);
        jsiLine.setProperty(runtime, "height", line.frame.size.height);
        jsiLine.setProperty(runtime, "descender", line.descender);
        jsiLine.setProperty(runtime, "capHeight", line.capHeight);
        jsiLine.setProperty(runtime, "ascender", line.ascender);
        jsiLine.setProperty(runtime, "xHeight", line.xHeight);
        jsiLines.setValueAtIndex(runtime, i, jsiLine);
      }
      payload.setProperty(runtime, "lines", jsiLines);
      return payload;
    });
  }
}

} // namespace facebook::react

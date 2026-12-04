# The style engine

CSS for HTML elements, resolved in C++ while a tree is committed, as a browser
resolves it in its style engine. JavaScript hands each element its inputs —
tag, classes, attributes, StyleX and inline styles, interaction states — and
the engine gives each element the props that layout and drawing read.

The style pass resolves selectors, custom properties, inherited values and conditional rules before Fabric lays out the tree. Opt-in Views supply their authored tag, classes, attributes and inline declarations through the CSS style inputs in their view config.

## Design

```
JavaScript (render)                    C++ (commit, before layout)
-------------------                    ---------------------------
<div className=… data-x=…              StyleEngine (a commit hook)
     {...stylex.props(…)}>               sheets, StyleX styles, tokens
  → one host node with its inputs   →    style pass over the new tree
    cssClass, cssAttributes,               match → cascade → var() → values
    cssStyle, cssInline, cssStates         props for each element
                                         queries: computed style, matches()
```

**Inputs.** An HTML element is one host node. Its props carry what selectors
and the cascade read and nothing resolved: `cssEngine` (styled by the engine),
`cssClass`, `cssAttributes` (the attributes selectors can name), `cssStyle`
(the id of a registered StyleX style), `cssInline` (an inline `style`, as
ordered entries), `cssStates` (hover, active, focus, popover-open), and for
the runtime's own structures `cssTag`, `cssPresentational` (SVG's
presentation attributes) and `cssScroll` (a scroll container's parts), and
`cssStateful` for an element whose styles read its interaction states. They
are parsed into `ElementStyleInputs` with the element's props
(`ElementStyleInputsProvider`), so a pass reads them without JavaScript.

**Interaction states** (`handleEvent`). The engine keeps the hover, active
and focus states of a `cssStateful` element from its pointer and focus
events, as a browser keeps `:hover`, `:active` and `:focus`: it listens to
the renderer's events before they reach JavaScript, and a change commits the
surface again with the path to the element cloned, so the pass restyles that
element and what reads it, and React does not render. Pressing sets `:active`
on the target and its stateful ancestors, as `:active` reaches a pressed
element's ancestors on the web; a disabled element has no interaction states.
The element's view reports the events because it has handlers for them, which
the runtime gives it and which do nothing.

**Registration.** `globalThis.__cssEngine` takes sheets (`addStyleSheet`,
`replaceStyleSheet`, `removeStyleSheet`), StyleX styles (`registerStyle`, as
ordered entries with conditional values and blocks), tokens (`registerTokens`,
the root's custom properties under every sheet's), keyframes and the
environment media queries read (`setEnvironment`). Each change builds a new
immutable `Snapshot`, so a pass on any thread reads one consistent set. A
change does not commit by itself: the commit that comes with it styles the
tree, and `flush()` commits the surfaces no pass has styled since.

**The cascade** (`resolveElement`). The sheets' rules under StyleX's layer
(`astryx-base`), the StyleX style, the rules above that layer, the inline
style, then important declarations with layers reversed. Then custom
properties (each declaration's own `var()`s resolved where it is declared),
`var()` with fallbacks, `light-dark()` by the used `color-scheme`, `oklch()`,
`color-mix()`, `currentColor`, `calc()`/`min()`/`max()`/`clamp()` and units
(one with a percentage goes to layout in `px` and `%`, and Yoga resolves it
as it resolves a percentage), shorthands into longhands, and longhands into
React Native's props. Font size, colour, direction, container names and
custom properties go into the element's `StyleContext` for its descendants.

**The style pass** (`StyleEngine::Pass`). Registered before the transitions
hook, so transitions see computed values. It walks the new tree, styles each
element and clones it with its props; React keeps its own, unstyled nodes
(the clones do not take React's runtime reference), and a per-family cache
maps the node React committed to the one the pass produced. What it skips:

- a subtree whose root is the node the last pass was given or produced,
  under the same parent context and snapshot generation;
- an element whose React props and parent context are unchanged (its props
  and context are kept);
- the descendants of an element whose context changed only in what no
  selector reads of an ancestor (`AncestorFeatures`: classes, attributes,
  states and positions that non-subject compounds name): they keep the
  earlier context;
- everything inside a `display: none` element, which nothing draws.

A keyframes registration, or tokens and an environment that say nothing new,
keep the generation; a sheet change starts a new one only when it can change
matching (style rules, or a newly named layer).

**Outputs.** The pass writes the props React Native's views already read
(lengths as points, colours as packed integers, transforms and shadows in
their processed forms) over React's props through `RawProps`, so iOS and
Android receive them as any props update. React's props carry the element's
user-agent style, which the engine's author-level props override.

**Queries.** `computedStyle`, `customProperty` and `matches` answer from the
last pass; `matches` places the element among its siblings in the committed
tree. `explain` reports an element's declarations in cascade order, the
longhands they came to and its own custom properties. `hints` tells the
runtime, before an element is styled, whether its styles may give it a box,
scroll, or read its interaction state.

**Instrumentation.** `stats()` reports passes and their time, the nodes
visited and kept, the elements resolved and why (new, props, parent,
siblings, generation, interaction states), the props parsed and the nodes
cloned, the time in matching, registrations and hints, and the events that
changed an element's state and the commits that followed; `resetStats()`
starts over. The pass and rebuilds are trace sections (`StyleEngine::pass`,
`StyleEngine::rebuild`, `StyleEngine::restyleAll`,
`StyleEngine::restyleElements`).

## Fabric integration

The scheduler installs `globalThis.__cssEngine` before the JS bundle runs. A View that sets `cssEngine` to true can supply `cssTag`, `cssClass`, `cssAttributes` and `cssInline`. The style pass writes the computed values to the existing Fabric component props, so each property uses the host renderer and Yoga features available in this checkout.

Viewport units and media-query dimensions come from the current Fabric surface. An application that owns the surface's safe area can pass its measured insets to `__cssEngine.setSafeAreaInsets` with a mounted view's native element reference, then call `flush()`. Pass `null` to restore the surface's native layout environment. Without published insets, `env()` uses its authored fallback.

Portal placement, platform scroll containers and form behavior are the responsibility of the app. HTML-specific layout, anonymous text boxes and CSS-driven animation require the matching host features. The style engine resolves the stylesheet across the tree independently of those hosts.

## Tests

`react_renderer_cssengine_tests` exercises stylesheet parser recovery, layer order and selector structure. The Fantom `NativeCSSStyle-itest.js` renders opt-in Views and checks layout as a compound selector starts matching.

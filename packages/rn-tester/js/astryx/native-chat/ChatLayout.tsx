// Copyright (c) Meta Platforms, Inc. and affiliates.

'use client';

/**
 * @file ChatLayout.tsx — the React Native version (Metro resolves the vendored
 *   `Chat/ChatLayout` here): the screen's scroll view holds the transcript
 *   and the composer rides the keyboard as a native keyboard accessory
 * @input Uses React, StyleX, theme tokens, useChatStreamScroll, useChatNewMessages
 * @output Exports ChatLayout component and ChatLayoutProps
 * @position Layout shell for full chat interfaces — messages in page flow, composer fixed to bottom
 *
 * Structural layout only — scroll behavior is delegated to hooks.
 * Provides the scroll container ref and content ref, renders the
 * scroll-to-bottom button, frosted glass dock, and message area.
 *
 * Layout contract: the root is a flex column. The message area flexes
 * (grow 1, shrink 0) to fill the space the dock doesn't need; the sticky
 * dock keeps its natural height in flow. Short content therefore fills
 * exactly 100% with no overflow, and long content grows past the root so
 * self-scroll mode scrolls (#2573). In external-scrollRef mode the dock
 * is position: fixed (out of flow) and the message area fills the root.
 *
 * Density (compact/balanced/spacious) is controlled via a prop with
 * 'balanced' as the default. No JS measurement or ResizeObserver needed.
 * The container-type on root enables container queries in child components.
 *
 * SYNC: When modified, update these files to stay in sync:
 * - /packages/core/src/Chat/index.ts (exports)
 * - /apps/storybook/stories/ChatLayout.stories.tsx
 * - /packages/cli/assets/templates/blocks/components/ChatLayout/ (block examples)
 */

import {type ReactNode, useContext, useMemo, useRef} from 'react';
import * as stylex from '@stylexjs/stylex';
import {spacingVars} from '../vendor/theme/tokens.stylex';
import type {BaseProps} from '../vendor/BaseProps';
import {mergeProps} from '../vendor/utils';
import {useChatNewMessages} from '../vendor/Chat/useChatNewMessages';
import {ChatLayoutScrollButton} from '../vendor/Chat/ChatLayoutScrollButton';
import {ChatLayoutContext} from '../vendor/Chat/ChatContext';
import {themeProps} from '../vendor/utils/themeProps';
import {useTranslator} from '../vendor/i18n';

import {useMergedRefs} from '../vendor/hooks/useMergedRefs';
import NativeKeyboardAccessory from '../../../../expo-intrinsics/src/NativeKeyboardAccessory';
import env from '../../../../expo-intrinsics/src/env';
import {
  ScreenScrollContext,
  useScreenAccessory,
  useScreenScrollEnd,
} from './ScreenScroll';
import {Theme} from '../vendor/theme/Theme';
import {ThemeContext} from '../vendor/theme/useTheme';
import {Platform, PlatformColor} from 'react-native';

// The web's dock is a frosted layer the transcript fades into (a blurring
// backdrop masked from transparent at its top). On iOS the bar is the
// platform's chrome material, as the chat demo's composer bar is, with a fade
// as tall as the scroll button's row above the composer, so the transcript
// shows through that row and blurs under the composer. On the accessory itself,
// so it also fills the home indicator's strip, which the accessory's content
// does not reach. Android draws the page's background.
const DOCK_SURFACE =
  Platform.OS === 'ios'
    ? {
        appleVisualEffect: '-apple-system-blur-material-chrome',
        appleVisualEffectOpacity: 0.7,
        appleVisualEffectFade: 48,
      }
    : {style: {backgroundColor: PlatformColor('?android:attr/colorBackground')}};

// The scroll button's row passes touches through to the transcript, as the
// web's dock does (`pointer-events: none`, inherited); the button takes them
// while it is shown
const SCROLL_BUTTON_ROW = {
  position: 'absolute',
  bottom: '100%',
  left: 0,
  right: 0,
  paddingBottom: 4,
  pointerEvents: 'none',
} as const;
// =============================================================================
// Types
// =============================================================================

type Density = 'compact' | 'balanced' | 'spacious';

export interface ChatLayoutProps extends BaseProps<HTMLDivElement> {
  /** Ref forwarded to the root element. */
  ref?: React.Ref<HTMLDivElement>;

  /**
   * Message content — flows naturally in the page, scrolls with the page.
   * Typically ChatMessageList with ChatMessage children.
   */
  children: ReactNode;

  /**
   * Composer element — fixed to the bottom with a frosted glass dock.
   * Typically ChatComposer.
   */
  composer: ReactNode;

  /**
   * Content shown when children is empty.
   */
  emptyState?: ReactNode;

  /**
   * Scroll-to-bottom button rendered above the composer in the dock.
   * Defaults to ChatLayoutScrollButton with useChatStreamScroll.
   * Pass a custom ReactNode to override, or `null` to hide.
   */
  scrollButton?: ReactNode | null;

  /**
   * External scroll container ref. When provided, auto-scroll and
   * scroll-to-bottom target this element instead of the layout root.
   *
   * @example
   * ```
   * const scrollRef = useRef(document.documentElement);
   * <ChatLayout scrollRef={scrollRef} composer={...}>...</ChatLayout>
   * ```
   *
   * When omitted, the layout root itself is the scroll container.
   */
  scrollRef?: React.RefObject<HTMLElement | null>;

  /**
   * Layout density. Controls spacing, max-width, and blur layer sizing.
   *
   * @default 'balanced'
   */
  density?: Density;
}

// =============================================================================
// Styles
// =============================================================================

const styles = stylex.create({
  root: {
    position: 'relative',
    containerType: 'inline-size',
    minHeight: 0,
    flex: 1,
    // Flex column so the sticky dock's natural height is part of the 100%:
    // messageArea flexes to fill the leftover space instead of forcing
    // minHeight: 100% on its own. Without this, the in-flow sticky dock
    // adds its full height on top of the 100% message area and the root
    // always overflows by exactly the dock height (#2573).
    display: 'flex',
    flexDirection: 'column',
  },
  rootScrollable: {
    overflowY: 'auto',
    overflowX: 'hidden',
    // Hide scrollbar during programmatic scroll animation
    // to prevent flash. Restored when animation settles.
    scrollbarWidth: {
      default: null,
      ':is([data-astryx-scrolling])': 'none',
    },
  },

  messageArea: {
    display: 'flex',
    flexDirection: 'column',
    marginInline: 'auto',
    // Fill the space the dock doesn't need (grow), but never shrink below
    // content height — long content must overflow the root so it scrolls.
    flexGrow: 1,
    flexShrink: 0,
    flexBasis: 'auto',
    // The message list owns the gap above the native composer's obstruction.
    paddingBlockEnd: 0,
    width: '100%',
    maxWidth: '100%',
    paddingInline: 0,
  },

  emptyState: {
    display: 'flex',
    alignItems: 'center',
    justifyContent: 'center',
    flex: 1,
    minHeight: 200,
  },

  // --- Dock container ---
  dockContainer: {
    bottom: 0,
    insetInlineStart: 0,
    insetInlineEnd: 0,
    zIndex: 0,
    isolation: 'isolate',
    pointerEvents: 'none',
    // Keep the sticky dock at its natural height as a flex item.
    // (Inert in fixed mode — position: fixed takes it out of flex layout.)
    flexShrink: 0,
  },
  dockContainerFixed: {
    position: 'fixed',
  },
  dockContainerSticky: {
    position: 'sticky',
  },

  blurLayer: {
    position: 'absolute',
    bottom: 0,
    insetInlineStart: 0,
    insetInlineEnd: 0,
    pointerEvents: 'none',
    backdropFilter: 'blur(12px)',
    WebkitBackdropFilter: 'blur(12px)',
    height: 100,
    maskImage: 'linear-gradient(to bottom, transparent, black 36px)',
    WebkitMaskImage: 'linear-gradient(to bottom, transparent, black 36px)',
  },

  dock: {
    position: 'relative',
    zIndex: 1,
    pointerEvents: 'auto',
    paddingInline: spacingVars['--spacing-3'],
    paddingBlockEnd: spacingVars['--spacing-3'],
  },

  dockInner: {
    marginInline: 'auto',
    width: '100%',
    maxWidth: '100%',
  },

  // --- Forced density overrides (disable container queries) ---
  messageAreaCompact: {
    maxWidth: '100%',
    paddingInline: 0,
  },
  messageAreaBalanced: {
    maxWidth: '100%',
    paddingInline: 0,
  },
  messageAreaSpacious: {
    maxWidth: 800,
    paddingInline: spacingVars['--spacing-4'],
  },

  blurLayerCompact: {
    height: 80,
    maskImage: 'linear-gradient(to bottom, transparent, black 24px)',
    WebkitMaskImage: 'linear-gradient(to bottom, transparent, black 24px)',
  },
  blurLayerBalanced: {
    height: 100,
    maskImage: 'linear-gradient(to bottom, transparent, black 36px)',
    WebkitMaskImage: 'linear-gradient(to bottom, transparent, black 36px)',
  },
  blurLayerSpacious: {
    height: 120,
    maskImage: 'linear-gradient(to bottom, transparent, black 48px)',
    WebkitMaskImage: 'linear-gradient(to bottom, transparent, black 48px)',
  },

  dockCompact: {
    paddingInline: spacingVars['--spacing-2'],
    paddingBlockEnd: spacingVars['--spacing-2'],
  },
  dockBalanced: {
    paddingInline: spacingVars['--spacing-3'],
    paddingBlockEnd: spacingVars['--spacing-3'],
  },
  dockSpacious: {
    paddingInline: spacingVars['--spacing-4'],
    paddingBlockEnd: spacingVars['--spacing-3'],
  },

  dockInnerCompact: {
    maxWidth: '100%',
  },
  dockInnerBalanced: {
    maxWidth: '100%',
  },
  dockInnerSpacious: {
    maxWidth: 800,
  },
});

// =============================================================================
// Helpers
// =============================================================================

function hasVisibleContent(children: ReactNode): boolean {
  if (children == null || children === false) {
    return false;
  }
  if (Array.isArray(children) && children.length === 0) {
    return false;
  }
  return true;
}

// =============================================================================
// Component
// =============================================================================

/**
 * Layout shell for a full chat interface: messages in page flow, composer
 * docked to the bottom behind a frosted glass layer, with auto-scroll and a
 * scroll-to-bottom button wired in.
 *
 * @example
 * ```
 * <ChatLayout
 *   density="spacious"
 *   composer={<ChatComposer onSubmit={send} />}
 *   emptyState={<EmptyState title="No messages yet" />}>
 *   <ChatMessageList>
 *     <ChatMessage sender="assistant">
 *       <ChatMessageBubble>How can I help?</ChatMessageBubble>
 *     </ChatMessage>
 *   </ChatMessageList>
 * </ChatLayout>
 * ```
 */
export function ChatLayout({
  children,
  composer,
  density = 'balanced',
  emptyState,
  scrollButton,
  scrollRef: externalScrollRef,
  xstyle,
  className,
  style,
  'data-testid': testId,
  ref,
  ...rest
}: ChatLayoutProps) {
  const t = useTranslator();
  const rootRef = useRef<HTMLDivElement>(null);

  const scrollContainerRef = externalScrollRef ?? rootRef;

  // --- Scroll behavior: the screen's ---
  // The screen's scroll view holds the newest content while a reader is at it
  // and is asked to return to it; the layout itself does not scroll
  // (ScreenScroll.js)
  const scroll = useScreenScrollEnd();
  const newMsgs = useChatNewMessages({
    isLocked: scroll.atEnd,
    onResize: noop,
  });

  const showsScrollButton = !scroll.atEnd || newMsgs.hasNewMessages;
  const defaultScrollButton = (
    <ChatLayoutScrollButton
      isVisible={showsScrollButton}
      label={
        newMsgs.hasNewMessages ? t('@astryx.chatLayout.newMessages') : undefined
      }
      onClick={() => {
        newMsgs.dismiss();
        scroll.scrollToEnd(true);
      }}
    />
  );

  // --- Layout context ---
  const layoutContext = useMemo(
    () => ({scrollContainerRef, contentRef: newMsgs.contentRef}),
    [scrollContainerRef, newMsgs.contentRef],
  );

  // --- Derived styles ---
  const showEmpty = !hasVisibleContent(children);

  const densityStyles = {
    compact: {
      messageArea: styles.messageAreaCompact,
      blurLayer: styles.blurLayerCompact,
      dock: styles.dockCompact,
      dockInner: styles.dockInnerCompact,
    },
    balanced: {
      messageArea: styles.messageAreaBalanced,
      blurLayer: styles.blurLayerBalanced,
      dock: styles.dockBalanced,
      dockInner: styles.dockInnerBalanced,
    },
    spacious: {
      messageArea: styles.messageAreaSpacious,
      blurLayer: styles.blurLayerSpacious,
      dock: styles.dockSpacious,
      dockInner: styles.dockInnerSpacious,
    },
  } as const;

  const currentDensity = densityStyles[density];

  // Android keeps the native view where it is mounted. In the transcript it
  // would scroll away, and reserving its height would move the bar itself.
  // Retain the layout/theme context when the screen hosts it as a sibling of
  // the scroll view, as iOS already hosts its drawn accessory natively.
  const theme = useContext(ThemeContext);
  const hostInsets = useContext(ScreenScrollContext)?.hostSafeAreaInsets;
  // Paint across the accessory host; reserve its local sides inside the material.
  const dockContentStyle = useMemo(
    () => ({
      paddingLeft: hostInsets?.left ?? env('safe-area-inset-left'),
      paddingRight: hostInsets?.right ?? env('safe-area-inset-right'),
    }),
    [hostInsets?.left, hostInsets?.right],
  );
  const accessory = (
    <ChatLayoutContext value={layoutContext}>
      <NativeKeyboardAccessory {...DOCK_SURFACE}>
        <div style={dockContentStyle}>
          {(scrollButton === undefined ? defaultScrollButton : scrollButton) != null ? (
            <div style={SCROLL_BUTTON_ROW}>
              {scrollButton === undefined ? defaultScrollButton : scrollButton}
            </div>
          ) : null}
          <div {...stylex.props(styles.dock, currentDensity.dock)}>
            <div {...stylex.props(styles.dockInner, currentDensity.dockInner)}>
              {composer}
            </div>
          </div>
        </div>
      </NativeKeyboardAccessory>
    </ChatLayoutContext>
  );
  const inlineAccessory = useScreenAccessory(
    theme == null ? accessory : (
      <Theme theme={theme.theme} mode={theme.mode}>
        {accessory}
      </Theme>
    ),
  );

  return (
    <ChatLayoutContext value={layoutContext}>
      <div
        {...rest}
        ref={useMergedRefs(ref, rootRef)}
        data-testid={testId}
        {...mergeProps(
          themeProps('chat-layout', {density}),
          // `overflow-y: auto` as on the web: here a block-axis scroll
          // container grows to its content and the screen's scroll view
          // scrolls it (DOM-CSS-LIMITATION(no-nested-vertical-scroll))
          stylex.props(styles.root, styles.rootScrollable, xstyle),
          className,
          style,
        )}>
        {/* Message area */}
        <div {...stylex.props(styles.messageArea, currentDensity.messageArea)}>
          {showEmpty && emptyState ? (
            <div {...stylex.props(styles.emptyState)}>{emptyState}</div>
          ) : (
            children
          )}
        </div>

        {/* The composer is part of the keyboard: against the bottom of the
            screen when there is no keyboard, on top of it when there is
            (NativeKeyboardAccessory.md) */}
        {inlineAccessory}
      </div>
    </ChatLayoutContext>
  );
}

ChatLayout.displayName = 'ChatLayout';

function noop(): void {}

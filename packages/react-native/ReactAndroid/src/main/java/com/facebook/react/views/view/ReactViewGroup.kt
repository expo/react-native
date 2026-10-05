/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

@file:Suppress("DEPRECATION")

package com.facebook.react.views.view

import android.annotation.SuppressLint
import android.annotation.TargetApi
import android.content.Context
import android.content.res.Configuration
import android.graphics.BlendMode
import android.graphics.Canvas
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.Rect
import android.graphics.drawable.Drawable
import android.os.Build
import android.text.Layout
import android.text.Spanned
import android.text.TextUtils
import android.text.style.ClickableSpan
import android.util.TypedValue
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.view.ViewStructure
import android.view.accessibility.AccessibilityEvent
import android.view.accessibility.AccessibilityManager
import android.widget.TextView
import androidx.core.view.ViewCompat
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat
import androidx.customview.widget.ExploreByTouchHelper
import com.facebook.common.logging.FLog
import com.facebook.react.R
import com.facebook.react.bridge.ReactNoCrashSoftException
import com.facebook.react.bridge.ReactSoftExceptionLogger
import com.facebook.react.bridge.ReactSoftExceptionLogger.logSoftException
import com.facebook.react.bridge.ReadableMap
import com.facebook.react.bridge.UiThreadUtil.assertOnUiThread
import com.facebook.react.bridge.UiThreadUtil.runOnUiThread
import com.facebook.react.common.ReactConstants.TAG
import com.facebook.react.common.mapbuffer.MapBuffer
import com.facebook.react.config.ReactFeatureFlags
import com.facebook.react.internal.featureflags.ReactNativeFeatureFlags
import com.facebook.react.touch.OnInterceptTouchEventListener
import com.facebook.react.touch.ReactHitSlopView
import com.facebook.react.touch.ReactInterceptingViewGroup
import com.facebook.react.uimanager.BackgroundStyleApplicator.getPaddingBoxRect
import com.facebook.react.uimanager.BackgroundStyleApplicator.setBackgroundColor
import com.facebook.react.uimanager.BackgroundStyleApplicator.setBorderColor
import com.facebook.react.uimanager.BackgroundStyleApplicator.setBorderRadius
import com.facebook.react.uimanager.BackgroundStyleApplicator.setBorderStyle
import com.facebook.react.uimanager.BackgroundStyleApplicator.setBorderWidth
import com.facebook.react.uimanager.BackgroundStyleApplicator.setFeedbackOverlay
import com.facebook.react.uimanager.BackgroundStyleApplicator.setFeedbackUnderlay
import com.facebook.react.uimanager.BackgroundStyleApplicator.updatePaddingBoxClip
import com.facebook.react.uimanager.BlendModeHelper.needsIsolatedLayer
import com.facebook.react.uimanager.HasElevatedDescendantCache
import com.facebook.react.uimanager.LengthPercentage
import com.facebook.react.uimanager.LengthPercentageType
import com.facebook.react.uimanager.MeasureSpecAssertions.assertExplicitMeasureSpec
import com.facebook.react.uimanager.PixelUtil.toDIPFromPixel
import com.facebook.react.uimanager.PointerEvents
import com.facebook.react.uimanager.PointerEvents.Companion.canBeTouchTarget
import com.facebook.react.uimanager.PointerEvents.Companion.canChildrenBeTouchTarget
import com.facebook.react.uimanager.ReactAxOrderHelper
import com.facebook.react.uimanager.ReactClippingProhibitedView
import com.facebook.react.uimanager.ReactClippingViewGroup
import com.facebook.react.uimanager.ReactClippingViewGroupHelper.calculateClippingRect
import com.facebook.react.uimanager.ReactCompoundViewGroup
import com.facebook.react.uimanager.ReactOverflowViewWithInset
import com.facebook.react.uimanager.ReactPointerEventsView
import com.facebook.react.uimanager.TouchTargetHelper
import com.facebook.react.uimanager.style.BorderRadiusProp
import com.facebook.react.uimanager.style.BorderStyle
import com.facebook.react.uimanager.style.LogicalEdge
import com.facebook.react.uimanager.style.Overflow
import com.facebook.react.views.text.DefaultStyleValuesUtil
import com.facebook.react.views.text.internal.span.CanvasEffectSpan
import com.facebook.react.views.text.internal.span.ReactTagSpan
import com.facebook.react.views.text.internal.span.TextInlineViewPlaceholderSpan
import com.facebook.react.views.view.CanvasUtil.enableZ
import java.util.ArrayList
import kotlin.concurrent.Volatile
import kotlin.math.max

/**
 * Backing for a React View. Has support for borders, but since borders aren't common, lazy
 * initializes most of the storage needed for them.
 *
 * @param context A [Context] instance. It's Nullable to not break compatibility with OSS users
 *   (could be made non-null in the future but requires proper comms).
 */
public open class ReactViewGroup public constructor(context: Context?) :
    ViewGroup(context),
    ReactInterceptingViewGroup,
    ReactClippingViewGroup,
    ReactPointerEventsView,
    ReactHitSlopView,
    ReactCompoundViewGroup,
    ReactOverflowViewWithInset,
    HasElevatedDescendantCache {

  public override val overflowInset: Rect = Rect()

  /**
   * This listener will be set for child views when `removeClippedSubview` property is enabled. When
   * children layout is updated, it will call [updateSubviewClipStatus] to notify parent view about
   * that fact so that view can be attached/detached if necessary.
   *
   * TODO(7728005): Attach/detach views in batch - once per frame in case when multiple children
   *   update their layout.
   */
  private class ChildrenLayoutChangeListener(private var parent: ReactViewGroup?) :
      OnLayoutChangeListener {
    override fun onLayoutChange(
        v: View,
        left: Int,
        top: Int,
        right: Int,
        bottom: Int,
        oldLeft: Int,
        oldTop: Int,
        oldRight: Int,
        oldBottom: Int,
    ) {
      if (parent?.removeClippedSubviews == true) {
        parent?.updateSubviewClipStatus(v)
      }
    }

    fun shutdown() {
      parent = null
    }
  }

  private var recycleCount = 0

  /**
   * Following properties are here to support the option [removeClippedSubviews]. This is a
   * temporary optimization/hack that is mainly applicable to the large list of images. The way it's
   * implemented is that we store an additional array of children in view node. We selectively
   * remove some of the views (detach) from it while still storing them in that additional array. We
   * override all possible add methods for [ViewGroup] so that we can control this process whenever
   * the option is set. We also override [ViewGroup#getChildAt] and [ViewGroup#getChildCount] so
   * those methods may return views that are not attached. This is risky but allows us to perform a
   * correct cleanup.
   */
  internal var _removeClippedSubviews = false

  @Volatile private var inSubviewClippingLoop = false
  private var allChildren: Array<View?>? = null
  internal var allChildrenCount: Int = 0
    private set

  internal var clippingRect: Rect? = null

  public override var hitSlopRect: Rect? = null
  public override var pointerEvents: PointerEvents = PointerEvents.AUTO
    set(value) {
      field = value
      ImportantForInteractionHelper.setImportantForInteraction(this, value, _overflow)
    }

  public var axOrderList: MutableList<String>? = null

  private var childrenLayoutChangeListener: ChildrenLayoutChangeListener? = null
  private var onInterceptTouchEventListener: OnInterceptTouchEventListener? = null
  private var needsOffscreenAlphaCompositing = false
  private var backfaceOpacity = 0f
  private var backfaceVisible = false
  private var childrenRemovedWhileTransitioning: MutableSet<Int>? = null
  private var accessibilityStateChangeListener:
      AccessibilityManager.AccessibilityStateChangeListener? =
      null
  private var focusOnAttach = false
  // Receives the HOVER_EXIT that pairs with the last accessibility HOVER_ENTER.
  private var accessibilityHoverSource: View? = null

  internal var nativeBackgroundMap: ReadableMap? = null
  internal var nativeForegroundMap: ReadableMap? = null

  // Cached result of the descendant-elevation scan so the per-draw [hasOverlappingRendering]
  // callback reads an O(1) value instead of walking the subtree each time. null means invalid
  // (recomputed lazily on the next query); true/false is the memoized answer. Marked stale from the
  // logical mount/unmount and elevation hooks via [HasElevatedDescendantCache.invalidateAncestors]
  // -- never from the subview-clipping/scroll path. Declared before init { initView() } so
  // initView()'s reset is not overwritten by the field initializer.
  private var hasElevatedDescendantCache: Boolean? = null

  init {
    initView()
  }

  /**
   * Set all default values here as opposed to in the constructor or field defaults. It is important
   * that these properties are set during the constructor, but also on-demand whenever an existing
   * ReactViewGroup is recycled.
   */
  private fun initView() {
    clipChildren = false

    _removeClippedSubviews = false
    inSubviewClippingLoop = false
    allChildren = null
    allChildrenCount = 0
    clippingRect = null
    hitSlopRect = null
    axOrderList = null
    // pointerEvents setter reads _overflow, so _overflow must be assigned first.
    _overflow = Overflow.VISIBLE
    pointerEvents = PointerEvents.AUTO
    childrenLayoutChangeListener = null
    onInterceptTouchEventListener = null
    needsOffscreenAlphaCompositing = false
    hasElevatedDescendantCache = null
    backfaceOpacity = 1f
    backfaceVisible = true
    childrenRemovedWhileTransitioning = null
    accessibilityHoverSource = null
    nativeBackgroundMap = null
    nativeForegroundMap = null
    // A recycled view must not paint (or dedupe against) the previous
    // occupant's text runs.
    textRunLayouts = null
    mountedTextRunsState = null
  }

  internal open fun recycleView() {
    recycleCount++

    // Remove dangling listeners
    val allChildren = allChildren
    if (allChildren != null && childrenLayoutChangeListener != null) {
      childrenLayoutChangeListener?.shutdown()
      for (i in 0..<allChildrenCount) {
        allChildren[i]?.removeOnLayoutChangeListener(childrenLayoutChangeListener)
      }
    }

    sendPendingAccessibilityHoverExit()
    clearSelectableTextRunHosts()

    // Set default field values
    initView()
    overflowInset.setEmpty()

    // Remove any children
    removeAllViews()

    // If the view is still attached to a parent, we need to remove it from the parent
    // before we can recycle it.
    if (parent != null) {
      // Detaching via ViewGroup.removeView bypasses the ViewManager hooks, so invalidate the
      // ancestor caches here.
      HasElevatedDescendantCache.invalidateAncestors(parent)
      (parent as ViewGroup).removeView(this)
    }

    // Reset background, borders
    updateBackgroundDrawable(null)

    resetPointerEvents()

    // In case a focus was attempted but the view never attached, reset to false
    focusOnAttach = false
  }

  override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
    assertExplicitMeasureSpec(widthMeasureSpec, heightMeasureSpec)

    setMeasuredDimension(
        MeasureSpec.getSize(widthMeasureSpec),
        MeasureSpec.getSize(heightMeasureSpec),
    )
  }

  override fun onLayout(changed: Boolean, left: Int, top: Int, right: Int, bottom: Int) {
    // UIManager lays out React children. The accessibility and selectable-text hosts are private to
    // this ViewGroup, so they follow the owner's bounds here.
    inlineTextAccessibilityHosts.forEach { it.layout(0, 0, right - left, bottom - top) }
    selectableTextRunHosts.forEach { (run, host) -> layoutSelectableTextRunHost(host, run) }
  }

  @SuppressLint("MissingSuperCall")
  override fun requestLayout() {
    // No-op, terminate `requestLayout` here, UIManager handles laying out children and
    // `layout` is called on all RN-managed views by the UIManager
  }

  @TargetApi(23)
  override fun dispatchProvideStructure(structure: ViewStructure) {
    try {
      super.dispatchProvideStructure(structure)
    } catch (e: NullPointerException) {
      FLog.e(TAG, "NullPointerException when executing dispatchProvideStructure", e)
    }
  }

  override fun setBackgroundColor(color: Int) {
    setBackgroundColor(this, color)
  }

  @Deprecated(
      "setTranslucentBackgroundDrawable is deprecated since React Native 0.76.0 and will be removed in a future version",
  )
  public fun setTranslucentBackgroundDrawable(background: Drawable?) {
    setFeedbackUnderlay(this, background)
  }

  public override fun setOnInterceptTouchEventListener(listener: OnInterceptTouchEventListener) {
    onInterceptTouchEventListener = listener
  }

  override fun onInterceptTouchEvent(event: MotionEvent): Boolean {
    if (onInterceptTouchEventListener?.onInterceptTouchEvent(this, event) == true) {
      return true
    }
    // We intercept the touch event if the children are not supposed to receive it.
    if (!canChildrenBeTouchTarget(pointerEvents)) {
      return true
    }
    return super.onInterceptTouchEvent(event)
  }

  override fun onTouchEvent(event: MotionEvent): Boolean {
    // We do not accept the touch event if this view is not supposed to receive it.
    if (!canBeTouchTarget(pointerEvents)) {
      return false
    }
    updatePressedLinkForTouch(event)
    // The root view always assumes any view that was tapped wants the touch
    // and sends the event to JS as such.
    // We don't need to do bubbling in native (it's already happening in JS).
    // For an explanation of bubbling and capturing, see
    // http://javascript.info/tutorial/bubbling-and-capturing#capturing
    return true
  }

  override fun onHoverEvent(event: MotionEvent): Boolean {
    @Suppress("DEPRECATION")
    if (ReactFeatureFlags.dispatchPointerEvents) {
      // Match the logic from onTouchEvent if pointer events are enabled
      val canBeTarget = canBeTouchTarget(pointerEvents)
      if (canBeTarget || accessibilityHoverSource != null) {
        updateAccessibilityHoverState(event)
      }
      return canBeTarget
    }
    return super.onHoverEvent(event)
  }

  /**
   * Sends the accessibility hover events that [View.onHoverEvent] would send, which hover-based
   * screen readers rely on. [View.onHoverEvent] can't be used here because it skips them while any
   * child is under the pointer, including children that pointer events exclude from hit testing.
   */
  private fun updateAccessibilityHoverState(event: MotionEvent) {
    val x = event.x
    val y = event.y
    val isHovered =
        event.actionMasked != MotionEvent.ACTION_HOVER_EXIT &&
            x >= 0 &&
            y >= 0 &&
            x < width &&
            y < height &&
            !hasHoverTargetChildAt(this, x, y)
    if (accessibilityHoverSource != null) {
      if (!isHovered) {
        sendPendingAccessibilityHoverExit()
      }
      return
    }
    if (!isHovered) {
      return
    }
    var source: View? = this
    while (source != null && !source.isImportantForAccessibility) {
      source = source.parent as? View
    }
    if (source != null) {
      accessibilityHoverSource = source
      source.sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_HOVER_ENTER)
    }
  }

  private fun sendPendingAccessibilityHoverExit() {
    val hoverSource = accessibilityHoverSource ?: return
    accessibilityHoverSource = null
    hoverSource.sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_HOVER_EXIT)
  }

  private fun hasHoverTargetChildAt(parent: ViewGroup, x: Float, y: Float): Boolean {
    for (i in parent.childCount - 1 downTo 0) {
      val child = parent.getChildAt(i)
      if (child.visibility != VISIBLE) {
        continue
      }
      val point = floatArrayOf(x + parent.scrollX - child.left, y + parent.scrollY - child.top)
      if (!child.matrix.isIdentity) {
        val inverse = Matrix()
        child.matrix.invert(inverse)
        inverse.mapPoints(point)
      }
      if (point[0] < 0 || point[1] < 0 || point[0] >= child.width || point[1] >= child.height) {
        continue
      }
      when ((child as? ReactPointerEventsView)?.pointerEvents ?: PointerEvents.AUTO) {
        PointerEvents.NONE -> continue
        PointerEvents.BOX_NONE ->
            if (child is ViewGroup && hasHoverTargetChildAt(child, point[0], point[1])) {
              return true
            }
        else -> return true
      }
    }
    return false
  }

  override fun dispatchGenericMotionEvent(ev: MotionEvent): Boolean {
    // We do not dispatch the motion event if its children are not supposed to receive it
    if (!canChildrenBeTouchTarget(pointerEvents)) {
      return false
    }

    return super.dispatchGenericMotionEvent(ev)
  }

  /**
   * We override this to allow developers to determine whether they need offscreen alpha compositing
   * or not. See the documentation of needsOffscreenAlphaCompositing in View.js.
   *
   * We also report overlapping rendering for a view drawn with reduced alpha that contains a
   * descendant with elevation, so the framework composites the subtree offscreen before applying
   * the alpha and the elevation shadow fades uniformly instead of rendering as banded per-primitive
   * alpha (see https://github.com/facebook/react-native/issues/23090). We report this whenever an
   * elevated descendant is present -- not only while currently faded -- so the decision is baked
   * into the RenderNode at record time; alpha applied later (static, JS-driven, or a native-driver
   * opacity animation that sets alpha directly on the RenderNode) then composites through the layer
   * uniformly. A layer is only allocated when alpha < 1, so full opacity is unaffected.
   */
  override fun hasOverlappingRendering(): Boolean {
    if (needsOffscreenAlphaCompositing) {
      return true
    }
    // Report overlapping rendering whenever an elevated descendant is present -- not only while
    // currently faded -- so the decision is baked into the RenderNode at record time. Alpha applied
    // later, including native-driver opacity animations that set alpha directly on the RenderNode
    // without re-recording, then composites through that layer and the shadow fades uniformly. A
    // layer is only actually allocated when alpha < 1, so this costs nothing at full opacity.
    return hasElevatedDescendant()
  }

  internal fun hasElevatedDescendant(): Boolean =
      hasElevatedDescendantCache
          ?: anyDescendantHasElevation(this).also { hasElevatedDescendantCache = it }

  private fun anyDescendantHasElevation(parent: ViewGroup): Boolean {
    // For a clipping ReactViewGroup, scan the logical child list (allChildren) so an elevated
    // descendant that is currently clipped out -- detached, present only in allChildren -- is still
    // counted; otherwise re-attaching it during scroll would not refresh the cache and it would
    // band.
    val clipped = (parent as? ReactViewGroup)?.takeIf { it.removeClippedSubviews }
    val count = clipped?.allChildrenCount ?: parent.childCount
    for (i in 0 until count) {
      val child =
          (if (clipped != null) clipped.getChildAtWithSubviewClippingEnabled(i)
          else parent.getChildAt(i)) ?: continue
      if (child.elevation > 0f) {
        return true
      }
      // Reuse a child ReactViewGroup's own memoized result instead of re-descending its subtree, so
      // the scan is bounded at cached boundaries rather than O(subtree) on every recompute. A
      // cached
      // child that reports false must NOT fall through to a full re-descent below.
      val cachedChild = child as? ReactViewGroup
      if (cachedChild != null) {
        if (cachedChild.hasElevatedDescendant()) {
          return true
        }
      } else if (child is ViewGroup && anyDescendantHasElevation(child)) {
        return true
      }
    }
    return false
  }

  override fun invalidateElevatedDescendantCache(): Boolean {
    // Already stale: report so an ancestor walk can stop -- its ancestors were invalidated already.
    if (hasElevatedDescendantCache == null) {
      return false
    }
    // Only clear the value; the subtree is rescanned lazily on the next [hasElevatedDescendant]
    // query, keeping mount/unmount O(1) instead of rescanning on every child change.
    hasElevatedDescendantCache = null
    return true
  }

  /** See the documentation of needsOffscreenAlphaCompositing in View.js. */
  public fun setNeedsOffscreenAlphaCompositing(needsOffscreenAlphaCompositing: Boolean) {
    this.needsOffscreenAlphaCompositing = needsOffscreenAlphaCompositing
  }

  public fun setBorderWidth(position: Int, width: Float) {
    setBorderWidth(this, LogicalEdge.entries[position], toDIPFromPixel(width))
  }

  public fun setBorderColor(position: Int, color: Int?) {
    setBorderColor(this, LogicalEdge.entries[position], color)
  }

  @Deprecated(
      message = "setBorderRadius(Float) is deprecated and will be removed in the future.",
      replaceWith = ReplaceWith("setBorderRadius(Float,LengthPercentage)"),
  )
  public fun setBorderRadius(borderRadius: Float) {
    val radius =
        if (borderRadius.isNaN()) null
        else LengthPercentage(borderRadius, LengthPercentageType.POINT)
    setBorderRadius(this, BorderRadiusProp.BORDER_RADIUS, radius)
  }

  @Deprecated(
      message = "setBorderRadius(Float) is deprecated and will be removed in the future.",
      replaceWith = ReplaceWith("setBorderRadius(Float,LengthPercentage)"),
  )
  public fun setBorderRadius(borderRadius: Float, position: Int) {
    val radius =
        if (borderRadius.isNaN()) null
        else LengthPercentage(borderRadius, LengthPercentageType.POINT)
    setBorderRadius(this, BorderRadiusProp.entries[position], radius)
  }

  public fun setBorderRadius(property: BorderRadiusProp, borderRadius: LengthPercentage?) {
    setBorderRadius(this, property, borderRadius)
  }

  public fun setBorderStyle(style: String?) {
    setBorderStyle(this, style?.let { BorderStyle.fromString(it) })
  }

  override var removeClippedSubviews: Boolean
    get() = _removeClippedSubviews
    set(newValue) {
      if (newValue == _removeClippedSubviews) {
        return
      }
      _removeClippedSubviews = newValue
      childrenRemovedWhileTransitioning = null
      if (newValue) {
        // The anonymous-text accessibility hosts are platform implementation
        // children, not React children. Keep them out of the clipping child
        // array, whose indices are part of ViewGroupManager's React contract.
        detachInlineTextAccessibilityHosts()
        detachSelectableTextRunHosts()
        val clippingRect = Rect()
        calculateClippingRect(this, clippingRect)
        this.clippingRect = clippingRect

        allChildrenCount = childCount
        val allChildren = arrayOfNulls<View?>(max(12, allChildrenCount))
        childrenLayoutChangeListener = ChildrenLayoutChangeListener(this)
        for (i in 0..<allChildrenCount) {
          val child = getChildAt(i)
          allChildren[i] = child
          child.addOnLayoutChangeListener(childrenLayoutChangeListener)
          setViewClipped(child, false)
        }
        this.allChildren = allChildren
        updateClippingRect()
        attachInlineTextAccessibilityHosts()
        attachSelectableTextRunHosts()
      } else {
        // Add all clipped views back, deallocate additional arrays, remove layoutChangeListener
        val childArray = checkNotNull(allChildren)
        checkNotNull(childrenLayoutChangeListener)
        for (i in 0..<allChildrenCount) {
          childArray[i]?.removeOnLayoutChangeListener(childrenLayoutChangeListener)
        }
        val clippingRect = checkNotNull(clippingRect)
        getDrawingRect(clippingRect)
        updateClippingToRect(clippingRect)
        this.allChildren = null
        this.clippingRect = null
        allChildrenCount = 0
        childrenLayoutChangeListener = null
      }
    }

  override fun getClippingRect(outClippingRect: Rect) {
    outClippingRect.set(checkNotNull(clippingRect))
  }

  override fun updateClippingRect() {
    updateClippingRect(null)
  }

  override fun updateClippingRect(excludedViews: Set<Int>?) {
    if (!_removeClippedSubviews) {
      return
    }

    val clippingRect = checkNotNull(clippingRect)
    calculateClippingRect(this, clippingRect)
    updateClippingToRect(clippingRect, excludedViews)
  }

  internal fun requestFocusFromJS() {
    if (isAttachedToWindow) {
      super.requestFocus(FOCUS_DOWN, null)
    } else {
      focusOnAttach = true
    }
  }

  internal fun clearFocusFromJS() {
    focusOnAttach = false
    super.clearFocus()
  }

  override fun endViewTransition(view: View) {
    super.endViewTransition(view)
    childrenRemovedWhileTransitioning?.remove(view.id)
  }

  private fun trackChildViewTransition(childId: Int) {
    if (childrenRemovedWhileTransitioning == null) {
      childrenRemovedWhileTransitioning = mutableSetOf()
    }
    childrenRemovedWhileTransitioning?.add(childId)
  }

  private fun isChildRemovedWhileTransitioning(child: View): Boolean =
      childrenRemovedWhileTransitioning?.contains(child.id) == true

  internal fun updateClippingToRect(clippingRect: Rect, excludedViewsSet: Set<Int>? = null) {
    val childArray = checkNotNull(allChildren)
    inSubviewClippingLoop = true
    var clippedSoFar = 0
    for (i in 0..<allChildrenCount) {
      try {
        updateSubviewClipStatus(clippingRect, i, clippedSoFar, excludedViewsSet)
      } catch (ex: IndexOutOfBoundsException) {
        var realClippedSoFar = 0
        val uniqueViews: MutableSet<View?> = HashSet()
        var j = 0
        while (j < i) {
          realClippedSoFar += if (isViewClipped(childArray[j], j)) 1 else 0
          uniqueViews.add(childArray[j])
          j++
        }

        throw IllegalStateException(
            "Invalid clipping state. i=$i clippedSoFar=$clippedSoFar count=$childCount allChildrenCount=$allChildrenCount recycleCount=$recycleCount realClippedSoFar=$realClippedSoFar uniqueViewsCount=${uniqueViews.size} excludedViews=${excludedViewsSet?.size ?: 0}",
            ex,
        )
      }
      if (isViewClipped(childArray[i], i)) {
        clippedSoFar++
      }
      if (i - clippedSoFar > childCount) {
        throw IllegalStateException(
            "Invalid clipping state. i=$i clippedSoFar=$clippedSoFar count=$childCount allChildrenCount=$allChildrenCount recycleCount=$recycleCount  excludedViews=${excludedViewsSet?.size ?: 0}",
        )
      }
    }
    inSubviewClippingLoop = false
  }

  private fun updateSubviewClipStatus(
      clippingRect: Rect,
      idx: Int,
      clippedSoFar: Int,
      excludedViewsSet: Set<Int>? = null,
  ) {
    assertOnUiThread()

    val child = checkNotNull(allChildren?.get(idx))
    val intersects = clippingRect.intersects(child.left, child.top, child.right, child.bottom)
    var needUpdateClippingRecursive = false

    // We never want to clip children that are being animated, as this can easily break layout :
    // when layout animation changes size and/or position of views contained inside a listview that
    // clips offscreen children, we need to ensure that, when view exits the viewport, final size
    // and position is set prior to removing the view from its listview parent.
    // Otherwise, when view gets re-attached again, i.e when it re-enters the viewport after scroll,
    // it won't be size and located properly.
    val isAnimating = child.animation?.hasEnded() == false

    val shouldSkipView = excludedViewsSet?.contains(child.id) == true
    if (excludedViewsSet != null) {
      needUpdateClippingRecursive = true
    }
    // We don't want to clip a view that is currently focused at that might break focus navigation
    if (
        !intersects &&
            !isViewClipped(child, idx) &&
            !isAnimating &&
            child !== focusedChild &&
            !shouldSkipView
    ) {
      setViewClipped(child, true)
      // We can try saving on invalidate call here as the view that we remove is out of visible area
      // therefore invalidation is not necessary.
      removeViewInLayout(child)
      needUpdateClippingRecursive = true
    } else if ((shouldSkipView || intersects) && isViewClipped(child, idx)) {
      val adjustedIdx = idx - clippedSoFar
      check(adjustedIdx >= 0)
      setViewClipped(child, false)
      addViewInLayout(child, adjustedIdx, defaultLayoutParam, true)
      invalidate()
      needUpdateClippingRecursive = true
    } else if (intersects) {
      // If there is any intersection we need to inform the child to update its clipping rect
      needUpdateClippingRecursive = true
    }

    if (needUpdateClippingRecursive) {
      if ((child as? ReactClippingViewGroup)?.removeClippedSubviews == true) {
        child.updateClippingRect(excludedViewsSet)
      }
    }
  }

  private fun updateSubviewClipStatus(subview: View) {
    if (!_removeClippedSubviews || parent == null) {
      return
    }

    val clippingRect = checkNotNull(clippingRect)
    val allChildren = checkNotNull(allChildren)

    // do fast check whether intersect state changed
    val intersects =
        clippingRect.intersects(subview.left, subview.top, subview.right, subview.bottom)

    // If it was intersecting before, should be attached to the parent
    val oldIntersects = !isViewClipped(subview, null)

    if (intersects != oldIntersects) {
      inSubviewClippingLoop = true
      var clippedSoFar = 0
      for (i in 0..<allChildrenCount) {
        if (allChildren[i] === subview) {
          updateSubviewClipStatus(clippingRect, i, clippedSoFar)
          break
        }
        if (isViewClipped(allChildren[i], i)) {
          clippedSoFar++
        }
      }
      inSubviewClippingLoop = false
    }
  }

  override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
    super.onSizeChanged(w, h, oldw, oldh)
    if (_removeClippedSubviews) {
      updateClippingRect()
    }
  }

  override fun onAttachedToWindow() {
    super.onAttachedToWindow()
    if (_removeClippedSubviews) {
      updateClippingRect()
    }

    if (focusOnAttach) {
      requestFocusFromJS()
      focusOnAttach = false
    }
  }

  override fun onDetachedFromWindow() {
    sendPendingAccessibilityHoverExit()
    super.onDetachedFromWindow()
  }

  override fun onConfigurationChanged(newConfig: Configuration) {
    super.onConfigurationChanged(newConfig)
    if (nativeBackgroundMap != null) {
      applyNativeBackground(nativeBackgroundMap)
    }
    if (nativeForegroundMap != null) {
      applyNativeForeground(nativeForegroundMap)
    }
    // Resolve the text color again, since a light/dark switch changes it
    canvasTextColor = null
    if (textRunLayouts != null) {
      invalidate()
    }
  }

  internal fun applyNativeBackground(map: ReadableMap?) {
    nativeBackgroundMap = map
    setFeedbackUnderlay(
        this,
        map?.let { ReactDrawableHelper.createDrawableFromJSDescription(context, it) },
    )
  }

  internal fun applyNativeForeground(map: ReadableMap?) {
    nativeForegroundMap = map
    setFeedbackOverlay(
        this,
        map?.let { ReactDrawableHelper.createDrawableFromJSDescription(context, it) },
    )
  }

  override fun onViewAdded(child: View) {
    assertOnUiThread()
    checkViewClippingTag(child, false)
    super.onViewAdded(child)
  }

  override fun onViewRemoved(child: View) {
    assertOnUiThread()
    checkViewClippingTag(child, true)

    // The parent might not be null in case the child is transitioning.
    if (child.parent != null) {
      trackChildViewTransition(child.id)
    }

    super.onViewRemoved(child)
  }

  private fun checkViewClippingTag(child: View, expectedTag: Boolean) {
    if (inSubviewClippingLoop) {
      val tag = child.getTag(R.id.view_clipped)
      if (expectedTag != tag) {
        logSoftException(
            ReactSoftExceptionLogger.Categories.RVG_ON_VIEW_REMOVED,
            ReactNoCrashSoftException("View clipping tag mismatch: tag=$tag expected=$expectedTag"),
        )
      }
    }
    if (_removeClippedSubviews) {
      child.setTag(R.id.view_clipped, expectedTag)
    } else {
      child.setTag(R.id.view_clipped, null)
    }
  }

  override fun shouldDelayChildPressedState(): Boolean = false

  override fun dispatchSetPressed(pressed: Boolean) {
    // Prevents the ViewGroup from dispatching the pressed state
    // to it's children.
  }

  private fun resetPointerEvents() {
    pointerEvents = PointerEvents.AUTO
  }

  internal fun getChildAtWithSubviewClippingEnabled(index: Int): View? =
      if (index in 0..<allChildrenCount) checkNotNull(allChildren)[index] else null

  internal fun addViewWithSubviewClippingEnabled(
      child: View,
      index: Int,
  ) {
    check(_removeClippedSubviews)
    setViewClipped(child, true) // the view has not been added, so it is "clipped"
    addInArray(child, index)

    // we add view as "clipped" and then run {@link #updateSubviewClipStatus} to conditionally
    // attach it
    val clippingRect = checkNotNull(clippingRect)
    val allChildren = checkNotNull(allChildren)
    inSubviewClippingLoop = true
    var clippedSoFar = 0
    for (i in 0..<index) {
      if (isViewClipped(allChildren[i], i)) {
        clippedSoFar++
      }
    }
    updateSubviewClipStatus(clippingRect, index, clippedSoFar)
    inSubviewClippingLoop = false
    child.addOnLayoutChangeListener(childrenLayoutChangeListener)

    if (child is ReactClippingProhibitedView) {
      runOnUiThread(
          object : Runnable {
            override fun run() {
              if (!child.isShown) {
                logSoftException(
                    ReactSoftExceptionLogger.Categories.CLIPPING_PROHIBITED_VIEW,
                    ReactNoCrashSoftException(
                        "Child view has been added to Parent view in which it is clipped and not visible. This is not legal for this particular child view. Child: [${child.id}] $child Parent: [$id] ${toString()}",
                    ),
                )
              }
            }
          },
      )
    }
  }

  internal fun removeViewWithSubviewClippingEnabled(view: View) {
    assertOnUiThread()

    check(_removeClippedSubviews)
    val allChildren = checkNotNull(allChildren)
    view.removeOnLayoutChangeListener(childrenLayoutChangeListener)
    val index = indexOfChildInAllChildren(view)
    if (!isViewClipped(allChildren[index], index)) {
      var clippedSoFar = 0
      for (i in 0..<index) {
        if (isViewClipped(allChildren[i], i)) {
          clippedSoFar++
        }
      }
      removeViewsInLayout(index - clippedSoFar, 1)
      invalidate()
    }
    removeFromArray(index)
  }

  internal fun removeAllViewsWithSubviewClippingEnabled() {
    check(_removeClippedSubviews)
    detachInlineTextAccessibilityHosts()
    detachSelectableTextRunHosts()
    val allChildren = checkNotNull(allChildren)
    for (i in 0..<allChildrenCount) {
      allChildren[i]?.removeOnLayoutChangeListener(childrenLayoutChangeListener)
    }
    removeAllViewsInLayout()
    allChildrenCount = 0
    attachInlineTextAccessibilityHosts()
    attachSelectableTextRunHosts()
  }

  /**
   * @param index For logging - index of the view in `allChildren`, or `null` to skip logging.
   * @return `true` if the view has been removed from the ViewGroup.
   */
  private fun isViewClipped(view: View?, index: Int?): Boolean {
    val view = checkNotNull(view)
    val tag = view.getTag(R.id.view_clipped)
    if (tag != null) {
      return tag as Boolean
    }

    val parent = view.parent
    val transitioning = isChildRemovedWhileTransitioning(view)
    if (index != null) {
      logSoftException(
          ReactSoftExceptionLogger.Categories.RVG_IS_VIEW_CLIPPED,
          ReactNoCrashSoftException(
              "View missing clipping tag: index=$index parentNull=${parent == null} parentThis=${parent === this} transitioning=$transitioning",
          ),
      )
    }
    // fallback - should be transitioning or have no parent if the view was removed
    if (parent == null || transitioning) {
      return true
    } else {
      check(parent === this)
      return false
    }
  }

  private fun indexOfChildInAllChildren(child: View): Int {
    val count = allChildrenCount
    val childArray = checkNotNull(allChildren)
    for (i in 0..<count) {
      if (childArray[i] === child) {
        return i
      }
    }
    return -1
  }

  private fun addInArray(child: View, index: Int) {
    var childArray = checkNotNull(allChildren)
    val count = allChildrenCount
    val size = childArray.size
    if (index == count) {
      if (size == count) {
        val allChildren = arrayOfNulls<View?>(size + ARRAY_CAPACITY_INCREMENT)
        System.arraycopy(childArray, 0, allChildren, 0, size)
        childArray = allChildren
        this.allChildren = childArray
      }
      childArray[allChildrenCount++] = child
    } else if (index < count) {
      if (size == count) {
        val allChildren = arrayOfNulls<View?>(size + ARRAY_CAPACITY_INCREMENT)
        System.arraycopy(childArray, 0, allChildren, 0, index)
        System.arraycopy(childArray, index, allChildren, index + 1, count - index)
        childArray = allChildren
        this.allChildren = childArray
      } else {
        System.arraycopy(childArray, index, childArray, index + 1, count - index)
      }
      childArray[index] = child
      allChildrenCount++
    } else {
      throw IndexOutOfBoundsException("index=$index count=$count")
    }
  }

  private fun removeFromArray(index: Int) {
    val childArray = checkNotNull(allChildren)
    val count = allChildrenCount
    when (index) {
      count - 1 -> childArray[--allChildrenCount] = null
      in 0..<count -> {
        System.arraycopy(childArray, index + 1, childArray, index, count - index - 1)
        childArray[--allChildrenCount] = null
      }
      else -> throw IndexOutOfBoundsException()
    }
  }

  private var _overflow: Overflow = Overflow.VISIBLE
  override var overflow: String?
    get() =
        when (_overflow) {
          Overflow.HIDDEN -> "hidden"
          Overflow.SCROLL -> "scroll"
          Overflow.VISIBLE -> "visible"
        }
    set(overflow) {
      _overflow = Overflow.fromString(overflow)
      ImportantForInteractionHelper.setImportantForInteraction(this, pointerEvents, _overflow)
      invalidate()
    }

  /**
   * Returns the clip bounds for this view based on the overflow property.
   *
   * When overflow is hidden or scroll, returns the padding box rect (the area inside the borders)
   * so that systems querying [View.getClipBounds] can determine the view's clipping region. Returns
   * null when overflow is visible (no clipping).
   */
  override fun getClipBounds(): Rect? {
    if (
        ReactNativeFeatureFlags.syncAndroidClipBoundsWithOverflow() && _overflow != Overflow.VISIBLE
    ) {
      val rect = Rect()
      getPaddingBoxRect(this, rect)
      return rect
    }
    return super.getClipBounds()
  }

  /** See [getClipBounds]. */
  override fun getClipBounds(outRect: Rect): Boolean {
    if (
        ReactNativeFeatureFlags.syncAndroidClipBoundsWithOverflow() && _overflow != Overflow.VISIBLE
    ) {
      getPaddingBoxRect(this, outRect)
      return true
    }
    return super.getClipBounds(outRect)
  }

  override fun setOverflowInset(left: Int, top: Int, right: Int, bottom: Int) {
    if (
        needsIsolatedLayer(this) &&
            (overflowInset.left != left ||
                overflowInset.top != top ||
                overflowInset.right != right ||
                overflowInset.bottom != bottom)
    ) {
      invalidate()
    }
    overflowInset[left, top, right] = bottom
  }

  /**
   * Set the background for the view or remove the background. It calls [setBackground].
   *
   * @param drawable The [Drawable] to use as the background, or null to remove the background
   */
  private fun updateBackgroundDrawable(drawable: Drawable?) {
    super.setBackground(drawable)
  }

  override fun draw(canvas: Canvas) {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q && needsIsolatedLayer(this)) {
      // Check if the view is a stacking context and has children, if it does, do the rendering
      // offscreen and then composite back. This follows the idea of group isolation on blending
      // https://www.w3.org/TR/compositing-1/#isolationblending

      val overflowInset = overflowInset
      canvas.saveLayer(
          overflowInset.left.toFloat(),
          overflowInset.top.toFloat(),
          (width + -overflowInset.right).toFloat(),
          (height + -overflowInset.bottom).toFloat(),
          null,
      )
      super.draw(canvas)
      canvas.restore()
    } else {
      super.draw(canvas)
    }
  }

  override fun dispatchDraw(canvas: Canvas) {
    updatePaddingBoxClip(this, canvas, _overflow != Overflow.VISIBLE || getTag(R.id.filter) != null)
    // Interleave the text runs with the mounted child views by document order (CSS paint order): a
    // run paints right after the child it follows, so text before a box paints under it and text
    // after paints over it. Runs before any child (documentOrder 0) paint first (under all
    // children); drawChild paints the runs that follow each child as it is drawn.
    nextTextRunToDraw = 0
    nextSelectableTextRunToDraw = 0
    val drawingTime = getDrawingTime()
    drawTextRunsThrough(canvas, 0, drawingTime)
    super.dispatchDraw(canvas)
    // Runs after the last child, or after children that were not drawn, paint above everything
    drawTextRunsThrough(canvas, Int.MAX_VALUE, drawingTime)
    drawPressedLinkWash(canvas)
  }

  /** The link a finger is currently on, if any. */
  private var pressedLink: TextRunLink? = null

  private val pressedLinkPaint: Paint by
      lazy(LazyThreadSafetyMode.NONE) {
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
          // The theme's own press highlight — the colour every other pressable thing on this
          // device uses — rather than a grey chosen here, so it follows light and dark and any
          // theme the app sets. Falls back to a translucent black only if the theme has none.
          val typedValue = android.util.TypedValue()
          val themeContext = context
          color =
              if (
                  themeContext != null &&
                      themeContext.theme.resolveAttribute(
                          android.R.attr.colorControlHighlight,
                          typedValue,
                          true,
                      )
              ) {
                if (typedValue.resourceId != 0) {
                  androidx.core.content.ContextCompat.getColor(themeContext, typedValue.resourceId)
                } else {
                  typedValue.data
                }
              } else {
                0x2E000000
              }
        }
      }

  /**
   * `:active` for a link, drawn where the link is.
   *
   * A browser paints a translucent wash over a link's own glyphs while it is held — not the line,
   * not the paragraph. The anchor has no view of its own, so this is the only place that knows
   * which glyphs to cover, exactly as on iOS.
   */
  private fun drawPressedLinkWash(canvas: Canvas) {
    val link = pressedLink ?: return
    val radius = 3f * resources.displayMetrics.density
    val bounds = link.bounds
    canvas.drawRoundRect(
        bounds.left - 2f,
        bounds.top - 1f,
        bounds.right + 2f,
        bounds.bottom + 1f,
        radius,
        radius,
        pressedLinkPaint,
    )
  }

  private fun linkAt(x: Float, y: Float): TextRunLink? =
      textRunLinks.firstOrNull { it.bounds.contains(x.toInt(), y.toInt()) }

  /**
   * Press feedback for links, which is all this adds to touch handling.
   *
   * Deliberately does not consume anything or change what the view returns: the press is a *visual*
   * consequence of a touch that still belongs to whatever would otherwise have handled it — the
   * scroll container above, or React Native's own dispatch. That is what lets a scroll take the
   * gesture and the highlight disappear with it, rather than a link holding a gesture hostage.
   */
  private fun updatePressedLinkForTouch(event: MotionEvent) {
    if (textRunLinks.isEmpty()) {
      return
    }
    val next =
        when (event.actionMasked) {
          MotionEvent.ACTION_DOWN,
          MotionEvent.ACTION_MOVE -> linkAt(event.x, event.y)
          else -> null
        }
    if (next !== pressedLink) {
      pressedLink = next
      invalidate()
    }
  }

  /**
   * Private [TextView] host for a selectable anonymous text run, providing native Android range
   * selection with handles while staying excluded from React's child indices. Configured with the
   * same layout settings as [ReactViewManager]'s `StaticLayout.Builder` so line breaks match the
   * measured run.
   */
  private class SelectableTextRunHostView(context: Context) : TextView(context) {
    private var textRun: TextRunLayout? = null

    init {
      setTextIsSelectable(true)
      background = null
      setPadding(0, 0, 0, 0)
      includeFontPadding = true
      setLineSpacing(0f, 1f)
      letterSpacing = 0f
      breakStrategy = Layout.BREAK_STRATEGY_SIMPLE
      hyphenationFrequency = Layout.HYPHENATION_FREQUENCY_NONE
      textAlignment = View.TEXT_ALIGNMENT_GRAVITY
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
        isFallbackLineSpacing = true
      }
    }

    fun update(run: TextRunLayout) {
      textRun = run
      maxLines = if (run.maxLines > 0) run.maxLines else Int.MAX_VALUE
      ellipsize = if (run.maxLines > 0) run.ellipsize else null
      gravity =
          when (run.layout.alignment) {
            Layout.Alignment.ALIGN_CENTER -> Gravity.CENTER_HORIZONTAL
            Layout.Alignment.ALIGN_OPPOSITE -> Gravity.END
            else -> Gravity.START
          }
      textDirection =
          if (
              run.layout.lineCount > 0 &&
                  run.layout.getParagraphDirection(0) == Layout.DIR_RIGHT_TO_LEFT
          ) {
            View.TEXT_DIRECTION_RTL
          } else {
            View.TEXT_DIRECTION_LTR
          }
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
        justificationMode = run.justificationMode
      }
      setTextSize(TypedValue.COMPLEX_UNIT_PX, run.layout.paint.textSize)
      setTextColor(run.layout.paint.color)
      setText(run.layout.text, BufferType.SPANNABLE)
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
      val owner = parent as? ReactViewGroup
      val run = textRun
      if (event.actionMasked == MotionEvent.ACTION_DOWN && owner != null && run != null) {
        val x = event.x + left - owner.scrollX
        val y = event.y + top - owner.scrollY
        if (owner.shouldYieldTextRunTouch(run, x, y)) {
          return false
        }
      }
      return super.onTouchEvent(event)
    }
  }

  private val selectableTextRunHosts = ArrayList<Pair<TextRunLayout, SelectableTextRunHostView>>()

  private fun layoutSelectableTextRunHost(host: SelectableTextRunHostView, run: TextRunLayout) {
    val w = run.layout.width.coerceAtLeast(0)
    val h = run.layout.height.coerceAtLeast(0)
    host.measure(
        MeasureSpec.makeMeasureSpec(w, MeasureSpec.EXACTLY),
        MeasureSpec.makeMeasureSpec(h, MeasureSpec.EXACTLY),
    )
    val l = run.left.toInt()
    val t = run.top.toInt()
    host.layout(l, t, l + w, t + h)
  }

  private fun detachSelectableTextRunHosts() {
    selectableTextRunHosts.forEach { (_, host) ->
      if (host.parent === this) {
        removeViewInLayout(host)
      }
    }
  }

  private fun attachSelectableTextRunHosts() {
    selectableTextRunHosts.forEach { (run, host) ->
      if (host.parent !== this) {
        addViewInLayout(
            host,
            childCount,
            LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT),
            true,
        )
      }
      layoutSelectableTextRunHost(host, run)
    }
  }

  private fun clearSelectableTextRunHosts() {
    detachSelectableTextRunHosts()
    selectableTextRunHosts.clear()
  }

  private fun updateSelectableTextRunHosts(runs: List<TextRunLayout>?) {
    val selectableRuns = runs?.filter { it.isSelectable }.orEmpty()
    if (selectableRuns.isEmpty()) {
      clearSelectableTextRunHosts()
      return
    }
    while (selectableTextRunHosts.size > selectableRuns.size) {
      val (_, host) = selectableTextRunHosts.removeAt(selectableTextRunHosts.lastIndex)
      if (host.parent === this) {
        removeViewInLayout(host)
      }
    }
    for (index in selectableRuns.indices) {
      val run = selectableRuns[index]
      val host =
          if (index < selectableTextRunHosts.size) {
            selectableTextRunHosts[index].second
          } else {
            SelectableTextRunHostView(context)
          }
      host.update(run)
      if (index < selectableTextRunHosts.size) {
        selectableTextRunHosts[index] = run to host
      } else {
        selectableTextRunHosts.add(run to host)
      }
    }
    attachSelectableTextRunHosts()
  }

  /**
   * The laid-out text runs of this View's anonymous inline formatting contexts, computed natively
   * and delivered via `ViewState`. Interleaved with the View's child views by document order,
   * mirroring iOS's RCTViewComponentView text-run painting.
   */
  private var textRunLayouts: List<TextRunLayout>? = null
  private var nextTextRunToDraw = 0
  private var nextSelectableTextRunToDraw = 0

  /**
   * The serialized ViewState the current [textRunLayouts] were built from. Fabric can deliver the
   * same state more than once (initial mount plus the state-update mount item of the very commit
   * that computed the runs); comparing against this lets `updateState` keep the mounted layouts
   * instead of rebuilding identical ones on the UI thread.
   */
  @JvmField internal var mountedTextRunsState: MapBuffer? = null

  /**
   * The theme's primary text color, which text with no color of its own draws in (CSS's
   * CanvasText). Resolved at draw time and dropped on a configuration change, so switching between
   * light and dark appearance repaints the runs.
   */
  private var canvasTextColor: Int? = null

  /**
   * A single laid-out text run: an Android [Layout] positioned at [left]/[top] in pixels.
   * [documentOrder] is the number of mounted child views that precede the run, so it can be painted
   * in the correct z-order relative to those children. [accessibilityItems] are the run's authored
   * accessibility leaves (`InlineAccessibilityContent`), or null when the state carried no model;
   * an empty list is a model that exposes nothing, e.g. text that is entirely hidden.
   */
  public class TextRunLayout(
      @JvmField public val layout: android.text.Layout,
      @JvmField public val left: Float,
      @JvmField public val top: Float,
      @JvmField public val documentOrder: Int,
      @JvmField public val accessibilityItems: List<InlineAccessibilityItem>? = null,
      /**
       * Every inline attachment the run lays out (the model's `attachmentTags`). Those mounted
       * children belong to the run's place in the reading order, and are presented only where a
       * leaf in [accessibilityItems] presents them.
       */
      @JvmField public val accessibilityAttachmentTags: IntArray? = null,
      /**
       * Where each fragment of the run's attributed string starts in [layout]'s text, with the
       * text's length appended, so a leaf's fragment indices resolve to characters of this layout.
       */
      @JvmField public val fragmentOffsets: IntArray? = null,
  ) {
    @JvmField internal var isSelectable: Boolean = false
    @JvmField internal var maxLines: Int = 0
    @JvmField internal var ellipsize: TextUtils.TruncateAt? = null
    @JvmField internal var justificationMode: Int = Layout.JUSTIFICATION_MODE_NONE
  }

  /**
   * The content description this view derived from its own painted text, so an author-supplied one
   * is never clobbered.
   */
  private var textRunContentDescription: CharSequence? = null

  /**
   * The private children that expose the runs' authored accessibility leaves as virtual views, one
   * per segment of the reading order (the leaves between two inline attachments), in that order.
   *
   * Separate, childless views rather than a delegate on this one: [ExploreByTouchHelper] must not
   * be installed on a view that also owns real children, and this view owns React's. They are never
   * React children — see [reactChildCount] — they sit after all of them, and they draw nothing.
   * Where they are READ is decided by [addChildrenForAccessibility], not by their index.
   */
  private val inlineTextAccessibilityHosts = ArrayList<InlineTextAccessibilityHost>()

  /** The runs' reading order, by document order: each run with its stops. */
  private var textRunReadingOrder: List<Pair<TextRunLayout, List<InlineTextReadingStop>>> =
      emptyList()

  /** The number of children React manages, which excludes private host views. */
  internal val reactChildCount: Int
    get() =
        childCount -
            inlineTextAccessibilityHosts.count { it.parent === this } -
            selectableTextRunHosts.count { it.second.parent === this }

  internal fun removeAllReactChildren() {
    val count = reactChildCount
    if (count > 0) {
      removeViews(0, count)
    }
  }

  private fun detachInlineTextAccessibilityHosts() {
    inlineTextAccessibilityHosts.forEach {
      if (it.parent === this) {
        removeViewInLayout(it)
      }
    }
  }

  /** Appends the hosts after every React child, which leaves React's child indices untouched. */
  private fun attachInlineTextAccessibilityHosts() {
    inlineTextAccessibilityHosts.forEach { host ->
      if (host.parent !== this) {
        addViewInLayout(
            host,
            childCount,
            LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT),
            true,
        )
        host.layout(0, 0, width, height)
      }
    }
  }

  public fun setTextRunLayouts(runs: List<TextRunLayout>?) {
    textRunLayouts = runs
    val hasAccessibilityModel = runs?.any { it.accessibilityItems != null } == true
    updateInlineTextAccessibilityHosts(runs)
    updateSelectableTextRunHosts(runs)

    /*
     * Expose painted text to TalkBack. Text children are *drawn* by this view rather than mounted
     * as child views, so nothing in the view tree carries the string.
     *
     * With an accessibility model the host's leaves carry it. Its static text is unfocusable, so
     * TalkBack folds it into the name of a focusable box such as `<button>Save</button>`, the way
     * it names a `Pressable` around a `<Text>`, and reads it leaf by leaf in a plain box. A
     * description derived here as well would be read in addition to those leaves, and would expose
     * text the model hid. So the painted text only becomes the description when no model arrived.
     * The iOS counterpart of both paths is `RCTAnonymousTextRunView.accessibilityLabel`.
     */
    val painted =
        if (hasAccessibilityModel) null
        else
            runs
                ?.joinToString(" ") { it.layout.text.toString().trim() }
                ?.trim()
                ?.takeIf { it.isNotEmpty() }
    /*
     * By VALUE, not by identity.
     *
     * `View.setContentDescription` returns early when the new value EQUALS the old one, keeping the
     * object it already had — so after one re-layout that changed nothing (any re-render) the view
     * holds the first string while this class records the second, and an identity guard compares
     * two equal strings that are not the same object and is false for ever after. The name then
     * freezes at whatever was painted first, and only to a screen reader: the pixels are right.
     */
    val current = contentDescription
    if (current == null || current == textRunContentDescription) {
      contentDescription = painted
      textRunContentDescription = painted
    }

    // Links are always collected, for the press wash. Their virtual nodes come from the
    // accessibility model's own link leaves when there is one, so this helper only serves runs
    // without a model; see TextRunLinkAccessibilityHelper.
    textRunLinks = collectTextRunLinks(runs)
    accessibleTextRunLinks = if (hasAccessibilityModel) emptyList() else textRunLinks
    if (accessibleTextRunLinks.isNotEmpty() && textRunLinkHelper == null) {
      val helper = TextRunLinkAccessibilityHelper()
      textRunLinkHelper = helper
      ViewCompat.setAccessibilityDelegate(this, helper)
    }
    textRunLinkHelper?.invalidateRoot()

    invalidate()
  }

  /**
   * Keeps one accessibility host per segment of the runs' reading order, so a view of plain
   * unmodelled text or of hidden text gains no child at all, and records that order for
   * [addChildrenForAccessibility].
   */
  private fun updateInlineTextAccessibilityHosts(runs: List<TextRunLayout>?) {
    textRunReadingOrder =
        runs
            .orEmpty()
            .filter { it.accessibilityItems != null }
            .sortedBy { it.documentOrder }
            .map { it to inlineTextReadingOrder(it) }
    val segments =
        textRunReadingOrder.flatMap { (_, stops) ->
          stops.filterIsInstance<InlineTextReadingStop.Segment>()
        }
    while (inlineTextAccessibilityHosts.size > segments.size) {
      val host = inlineTextAccessibilityHosts.removeAt(inlineTextAccessibilityHosts.lastIndex)
      if (host.parent === this) {
        removeViewInLayout(host)
      }
    }
    while (inlineTextAccessibilityHosts.size < segments.size) {
      inlineTextAccessibilityHosts.add(InlineTextAccessibilityHost(context))
    }
    attachInlineTextAccessibilityHosts()
    segments.forEachIndexed { index, segment ->
      inlineTextAccessibilityHosts[index].update(segment.leaves)
    }
  }

  /**
   * Puts the children [super.addChildrenForAccessibility] listed from [from] onwards into the runs'
   * reading order, the way a sentence is read.
   *
   * Left to the platform, the hosts come after every React child, which reads an inline `<button>`
   * or `<img>`, a mounted child laid out inside the sentence, before the text around it and the
   * rest of the sentence after. The model lists each attachment where it stands, so the order is:
   * the block children before a run (its `documentOrder` counts them), then the run's stops — each
   * host, and each attachment view where its leaf presents it — then the block children after the
   * last run. An attachment view is listed there and nowhere else, which is also what keeps it from
   * being read twice; one the model presents nowhere is in a hidden subtree.
   *
   * Entries are regrouped by the direct child they belong to, so a child that is not itself
   * important for accessibility still contributes its descendants, in the place the child has.
   */
  private fun orderTextRunAccessibilityChildren(outChildren: ArrayList<View>, from: Int) {
    if (textRunReadingOrder.isEmpty() || from >= outChildren.size) {
      return
    }
    val added = outChildren.subList(from, outChildren.size)
    val entriesByChild = LinkedHashMap<View, MutableList<View>>()
    for (entry in added) {
      entriesByChild.getOrPut(directChildOf(entry) ?: entry) { ArrayList() }.add(entry)
    }
    val attachmentTags = HashSet<Int>()
    textRunReadingOrder.forEach { (run, _) ->
      run.accessibilityAttachmentTags?.forEach { attachmentTags.add(it) }
    }
    val reactChildren =
        if (_removeClippedSubviews) checkNotNull(allChildren).take(allChildrenCount).filterNotNull()
        else (0 until reactChildCount).map { getChildAt(it) }
    val blockChildren = reactChildren.filter { it.id !in attachmentTags }
    val attachmentsById = reactChildren.filter { it.id in attachmentTags }.associateBy { it.id }

    val ordered = ArrayList<View>(added.size)
    fun present(child: View?) {
      child?.let { entriesByChild.remove(it)?.let(ordered::addAll) }
    }
    var nextBlockChild = 0
    var nextSegment = 0
    for ((run, stops) in textRunReadingOrder) {
      while (nextBlockChild < blockChildren.size && nextBlockChild < run.documentOrder) {
        present(blockChildren[nextBlockChild++])
      }
      for (stop in stops) {
        when (stop) {
          is InlineTextReadingStop.Segment ->
              present(inlineTextAccessibilityHosts.getOrNull(nextSegment++))
          is InlineTextReadingStop.Attachment -> present(attachmentsById[stop.tag])
        }
      }
    }
    while (nextBlockChild < blockChildren.size) {
      present(blockChildren[nextBlockChild++])
    }
    // Anything else keeps its relative order at the end, except an attachment no leaf presents
    entriesByChild.forEach { (child, entries) ->
      if (child.id !in attachmentTags) {
        ordered.addAll(entries)
      }
    }
    added.clear()
    outChildren.addAll(ordered)
  }

  /** The child of this view that [view] is, or is inside of; null when it is not a descendant. */
  private fun directChildOf(view: View): View? {
    var current = view
    while (true) {
      val parent = current.parent ?: return null
      if (parent === this) {
        return current
      }
      current = parent as? View ?: return null
    }
  }

  /**
   * One focusable link inside the painted text: which run it is in, the glyph range, and the span
   * that activates it.
   */
  private class TextRunLink(
      val bounds: Rect,
      val text: CharSequence,
      val span: ClickableSpan,
  )

  private var textRunLinks: List<TextRunLink> = emptyList()

  /** The links [TextRunLinkAccessibilityHelper] exposes: none while an accessibility model does. */
  private var accessibleTextRunLinks: List<TextRunLink> = emptyList()

  /**
   * Makes links inside painted text reachable by TalkBack.
   *
   * Text children are *drawn* onto this view's canvas rather than mounted as child views, so an `<a
   * href>` in a sentence has no view of its own — it is a range of glyphs. The container's content
   * description (set in [setTextRunLayouts]) carries the words, which is right for text, but a link
   * is not text: it is focusable, announced as a link, and activated on its own. Without a node of
   * its own there is nothing for TalkBack to land on.
   *
   * [ExploreByTouchHelper] is the platform's answer for exactly this — virtual nodes for parts of a
   * view that are not views — and it is what `ReactTextView` uses for the same purpose inside a
   * normal `<Text>`. iOS reaches the same place through `accessibilityElements` on the run view.
   *
   * Installed only when there is a link to expose, so a view of plain text behaves exactly as
   * before. Runs that carry an accessibility model expose their links through
   * [InlineTextAccessibilityHost] instead, one node per authored link, so this helper exposes
   * nothing for them and no link is announced twice.
   */
  private inner class TextRunLinkAccessibilityHelper : ExploreByTouchHelper(this) {

    override fun getVirtualViewAt(x: Float, y: Float): Int {
      accessibleTextRunLinks.forEachIndexed { index, link ->
        if (link.bounds.contains(x.toInt(), y.toInt())) {
          return index
        }
      }
      return HOST_ID
    }

    override fun getVisibleVirtualViews(virtualViewIds: MutableList<Int>) {
      accessibleTextRunLinks.indices.forEach { virtualViewIds.add(it) }
    }

    override fun onPopulateNodeForVirtualView(
        virtualViewId: Int,
        node: AccessibilityNodeInfoCompat,
    ) {
      val link = accessibleTextRunLinks.getOrNull(virtualViewId)
      if (link == null) {
        // The helper can ask about a node that has gone away between updates; an empty node is
        // better than a crash, and the next update replaces it.
        node.contentDescription = ""
        node.setBoundsInParent(Rect())
        return
      }
      node.contentDescription = link.text
      // The same pair React Native uses for a link elsewhere: the generic view
      // class plus the "link" role description, which is what TalkBack reads
      // out. Not `Button` — that would announce it as the wrong control.
      node.className = "android.view.View"
      node.roleDescription = context.getString(R.string.link_description)
      node.isClickable = true
      node.isFocusable = true
      node.addAction(AccessibilityNodeInfoCompat.ACTION_CLICK)
      node.setBoundsInParent(link.bounds)
    }

    override fun onPerformActionForVirtualView(
        virtualViewId: Int,
        action: Int,
        arguments: android.os.Bundle?,
    ): Boolean {
      if (action != AccessibilityNodeInfoCompat.ACTION_CLICK) {
        return false
      }
      val link = accessibleTextRunLinks.getOrNull(virtualViewId) ?: return false
      // The span is the same one a touch would activate, so an assisted activation and a tap take
      // the identical path to JavaScript.
      link.span.onClick(this@ReactViewGroup)
      return true
    }
  }

  private var textRunLinkHelper: TextRunLinkAccessibilityHelper? = null

  /**
   * Finds the links in the painted runs and their on-screen rects.
   *
   * A link that wraps across lines is given the union of its line rects rather than one node per
   * line: TalkBack reads it as a single destination, which is what it is.
   */
  private fun collectTextRunLinks(runs: List<TextRunLayout>?): List<TextRunLink> {
    if (runs.isNullOrEmpty()) {
      return emptyList()
    }
    val links = mutableListOf<TextRunLink>()
    for (run in runs) {
      val spanned = run.layout.text as? Spanned ?: continue
      for (span in spanned.getSpans(0, spanned.length, ClickableSpan::class.java)) {
        val start = spanned.getSpanStart(span)
        val end = spanned.getSpanEnd(span)
        if (start < 0 || end <= start) {
          continue
        }
        val layout = run.layout
        val firstLine = layout.getLineForOffset(start)
        val lastLine = layout.getLineForOffset(end - 1)
        var left = Float.MAX_VALUE
        var right = Float.MIN_VALUE
        for (line in firstLine..lastLine) {
          val lineStart =
              if (line == firstLine) layout.getPrimaryHorizontal(start)
              else layout.getLineLeft(line)
          val lineEnd =
              if (line == lastLine) layout.getPrimaryHorizontal(end) else layout.getLineRight(line)
          left = minOf(left, minOf(lineStart, lineEnd))
          right = maxOf(right, maxOf(lineStart, lineEnd))
        }
        val bounds =
            Rect(
                (run.left + left).toInt(),
                (run.top + layout.getLineTop(firstLine)).toInt(),
                (run.left + right).toInt(),
                (run.top + layout.getLineBottom(lastLine)).toInt(),
            )
        if (bounds.isEmpty) {
          continue
        }
        links.add(TextRunLink(bounds, spanned.subSequence(start, end).toString(), span))
      }
    }
    return links
  }

  private fun drawTextRun(canvas: Canvas, run: TextRunLayout) {
    canvas.save()
    canvas.translate(run.left, run.top)
    val layout = run.layout
    val textColor =
        canvasTextColor
            ?: DefaultStyleValuesUtil.getTextColorPrimary(context)?.defaultColor?.also {
              canvasTextColor = it
            }
    if (textColor != null) {
      // A fragment that states a color carries it as a span over this
      layout.paint.color = textColor
    }
    // Text-decoration (underline/strikethrough) and text shadow are CanvasEffectSpans: they are not
    // drawn by Layout.draw but painted around it — onPreDraw before, onDraw after — exactly as
    // PreparedLayoutTextView does for a normal <Text>. Without this pass decorated text in a run
    // would show no decoration.
    val spanned = layout.text as? android.text.Spanned
    val effectSpans =
        spanned?.getSpans(0, spanned.length, CanvasEffectSpan::class.java) ?: emptyArray()
    if (spanned != null) {
      for (span in effectSpans) {
        span.onPreDraw(spanned.getSpanStart(span), spanned.getSpanEnd(span), canvas, layout)
      }
    }
    layout.draw(canvas)
    if (spanned != null) {
      for (span in effectSpans) {
        span.onDraw(spanned.getSpanStart(span), spanned.getSpanEnd(span), canvas, layout)
      }
    }
    canvas.restore()
  }

  /**
   * Draws the runs not drawn yet whose [TextRunLayout.documentOrder] is at most [documentOrder].
   * Runs arrive in document order, so their document orders never decrease.
   */
  private fun drawTextRunsThrough(canvas: Canvas, documentOrder: Int, drawingTime: Long) {
    val runs = textRunLayouts ?: return
    while (
        nextTextRunToDraw < runs.size && runs[nextTextRunToDraw].documentOrder <= documentOrder
    ) {
      val run = runs[nextTextRunToDraw++]
      if (run.isSelectable) {
        val host = selectableTextRunHosts[nextSelectableTextRunToDraw++].second
        if (host.parent === this) {
          super.drawChild(canvas, host, drawingTime)
        }
      } else {
        drawTextRun(canvas, run)
      }
    }
  }

  /**
   * The index of [child] among this view's mounted children, which is what a run's document order
   * counts. Counting drawn children instead would shift every later run past a child that is not
   * drawn, such as one that is invisible or clipped out.
   */
  private fun mountedIndexOf(child: View): Int {
    val allChildren = allChildren
    if (_removeClippedSubviews && allChildren != null) {
      for (i in 0..<allChildrenCount) {
        if (allChildren[i] === child) {
          return i
        }
      }
    }
    return indexOfChild(child)
  }

  private fun hasTouchTargetAboveRun(documentOrder: Int, x: Float, y: Float): Boolean {
    for (index in reactChildCount - 1 downTo 0) {
      val child = getChildAt(index)
      if (mountedIndexOf(child) < documentOrder) {
        break
      }
      if (TouchTargetHelper.hasTouchTargetInChild(this, child, x, y)) {
        return true
      }
    }
    return false
  }

  // ReactCompoundViewGroup: the painted text runs are not real child views, so touch targeting must
  // resolve a point inside a run to the react tag of the fragment under it — the same ReactTagSpan
  // lookup ReactTextView does.
  private fun reactTagForTextRunTouch(touchX: Float, touchY: Float): Int? {
    val runs = textRunLayouts ?: return null
    for (index in runs.indices.reversed()) {
      val run = runs[index]
      val tag = reactTagForRunTouch(run, touchX, touchY) ?: continue
      if (tag == NO_ID || hasTouchTargetAboveRun(run.documentOrder, touchX, touchY)) {
        return null
      }
      return tag
    }
    return null
  }

  private fun shouldYieldTextRunTouch(run: TextRunLayout, x: Float, y: Float): Boolean {
    val tag = reactTagForRunTouch(run, x, y)
    // A TextView covers the whole run width. In its blank space, let other
    // children and runs take the touch before falling back to native selection.
    if (tag == NO_ID || hasTouchTargetAboveRun(if (tag == null) 0 else run.documentOrder, x, y)) {
      return true
    }
    val runs = textRunLayouts ?: return false
    for (index in runs.indices.reversed()) {
      val candidate = runs[index]
      if (candidate === run) {
        if (tag != null) {
          return false
        }
      } else if (reactTagForRunTouch(candidate, x, y) != null) {
        return true
      }
    }
    return false
  }

  private fun reactTagForRunTouch(run: TextRunLayout, touchX: Float, touchY: Float): Int? {
    val layout = run.layout
    val localX = touchX - run.left
    val localY = touchY - run.top
    if (localX < 0f || localY < 0f || localY > layout.height.toFloat()) {
      return null
    }
    val text = layout.text
    if (text !is android.text.Spanned) {
      return null
    }
    val line = layout.getLineForVertical(localY.toInt())
    if (localX < layout.getLineLeft(line) || localX > layout.getLineRight(line)) {
      return null
    }
    val index =
        try {
          layout.getOffsetForHorizontal(line, localX)
        } catch (e: ArrayIndexOutOfBoundsException) {
          return null
        }
    // A cursor boundary can describe either the attachment or an adjacent
    // glyph. Yield only when the mounted attachment has a touch target there.
    val attachmentFrom = (index - 1).coerceAtLeast(0)
    val attachmentTo = (index + 1).coerceAtMost(text.length)
    if (
        attachmentFrom < attachmentTo &&
            text
                .getSpans(attachmentFrom, attachmentTo, TextInlineViewPlaceholderSpan::class.java)
                .any { span ->
                  val child = findViewById<View>(span.reactTag)
                  child != null &&
                      child.parent === this &&
                      TouchTargetHelper.hasTouchTargetInChild(this, child, touchX, touchY)
                }
    ) {
      return NO_ID
    }

    // Most-inner (shortest) ReactTagSpan at the offset is the innermost react element. Skip
    // non-positive tags: bare-text (#text) nodes carry no event emitter by design, so a click on
    // bare text must resolve to the nearest real ancestor element (the container View, `id`),
    // matching the web and iOS.
    var target = id
    var targetLen = text.length
    for (span in text.getSpans(index, index, ReactTagSpan::class.java)) {
      if (span.reactTag <= 0) {
        continue
      }
      val start = text.getSpanStart(span)
      val end = text.getSpanEnd(span)
      if (end >= index && (end - start) <= targetLen) {
        target = span.reactTag
        targetLen = end - start
      }
    }
    return target
  }

  override fun reactTagForTouch(touchX: Float, touchY: Float): Int =
      reactTagForTextRunTouch(touchX, touchY) ?: id

  override fun interceptsTouchEvent(touchX: Float, touchY: Float): Boolean =
      reactTagForTextRunTouch(touchX, touchY) != null

  override fun drawChild(canvas: Canvas, child: View, drawingTime: Long): Boolean {
    if (child is InlineTextAccessibilityHost) {
      return true
    }
    if (child is SelectableTextRunHostView) {
      return true // The corresponding run draws this host in document order.
    }
    val drawWithZ = child.elevation > 0

    if (drawWithZ) {
      enableZ(canvas, true)
    }

    var mixBlendMode: BlendMode? = null
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
      mixBlendMode = child.getTag(R.id.mix_blend_mode) as? BlendMode
      if (mixBlendMode != null) {
        val p = Paint()
        p.blendMode = mixBlendMode
        val overflowInset = overflowInset
        canvas.saveLayer(
            overflowInset.left.toFloat(),
            overflowInset.top.toFloat(),
            (width + -overflowInset.right).toFloat(),
            (height + -overflowInset.bottom).toFloat(),
            p,
        )
      }
    }

    val result = super.drawChild(canvas, child, drawingTime)

    if (mixBlendMode != null) {
      canvas.restore()
    }

    if (drawWithZ) {
      enableZ(canvas, false)
    }

    // Paint the text runs that follow this child in document order (see dispatchDraw).
    if (textRunLayouts != null) {
      drawTextRunsThrough(canvas, mountedIndexOf(child) + 1, drawingTime)
    }
    return result
  }

  public fun setOpacityIfPossible(opacity: Float) {
    backfaceOpacity = opacity
    setBackfaceVisibilityDependantOpacity()
  }

  public fun setBackfaceVisibility(backfaceVisibility: String) {
    backfaceVisible = "visible" == backfaceVisibility
    setBackfaceVisibilityDependantOpacity()
  }

  public fun setBackfaceVisibilityDependantOpacity() {
    if (backfaceVisible) {
      alpha = backfaceOpacity
      return
    }

    val rotationX = rotationX
    val rotationY = rotationY

    val isFrontfaceVisible =
        (rotationX >= -90f && rotationX < 90f) && (rotationY >= -90f && rotationY < 90f)

    if (isFrontfaceVisible) {
      alpha = backfaceOpacity
      return
    }

    alpha = 0f
  }

  override fun addChildrenForAccessibility(outChildren: ArrayList<View>) {
    val axOrderParent = getTag(R.id.accessibility_order_parent)
    var axOrderParentOrderList: MutableList<String>? = null
    if (axOrderParent is ReactViewGroup) {
      axOrderParentOrderList = (axOrderParent as ReactViewGroup?)?.axOrderList
    }

    val axOrder: MutableList<*>? = axOrderList
    if (axOrder != null) {

      val am: AccessibilityManager? =
          this.context.getSystemService(Context.ACCESSIBILITY_SERVICE) as AccessibilityManager?
      if (accessibilityStateChangeListener == null && am != null) {
        val newAccessibilityStateChangeListener =
            AccessibilityManager.AccessibilityStateChangeListener { enabled ->
              if (!enabled) {
                for (i in 0..<childCount) {
                  ReactAxOrderHelper.restoreFocusability(getChildAt(i))
                }
              }
            }

        am.addAccessibilityStateChangeListener(newAccessibilityStateChangeListener)
        accessibilityStateChangeListener = newAccessibilityStateChangeListener
      }

      val result = arrayOfNulls<View?>(axOrder.size)

      for (i in 0..<childCount) {
        ReactAxOrderHelper.buildAxOrderList(getChildAt(i), this, axOrder, result)
      }

      for (i in result.indices) {
        val view = result[i]
        if (view != null) {
          if (view.isFocusable) {
            outChildren.add(view)
          } else {
            view.addChildrenForAccessibility(outChildren)
          }
        }
      }
    } else if (axOrderParentOrderList != null) {
      // view is a container so add its children normally
      if (!isFocusable) {
        safeAddChildrenForAccessibility(outChildren)
        return

        // If this view can coopt, turn the focusability off its children but add them to the tree
      } else if (isFocusable && (contentDescription == null || contentDescription == "")) {
        safeAddChildrenForAccessibility(outChildren)
        for (i in 0..<childCount) {
          ReactAxOrderHelper.disableFocusForSubtree(getChildAt(i), axOrderParentOrderList)
        }
        // if this view is focusable and has a contentDescription then we don't care about its
        // descendants for accessibility
      } else if (isFocusable && !(contentDescription == null || contentDescription == "")) {
        return
      }
    } else {
      val from = outChildren.size
      safeAddChildrenForAccessibility(outChildren)
      orderTextRunAccessibilityChildren(outChildren, from)
    }
  }

  private fun safeAddChildrenForAccessibility(outChildren: ArrayList<View>) {
    try {
      super.addChildrenForAccessibility(outChildren)
    } catch (error: IllegalArgumentException) {
      // Android 16 can race while building accessibility child lists during fast re-parenting.
      if (error.message?.contains("descendant of this view") == true) {
        logSoftException(
            ReactSoftExceptionLogger.Categories.RVG_ADD_CHILDREN_FOR_ACCESSIBILITY,
            error,
        )
      } else {
        throw error
      }
    }
  }

  public fun cleanUpAxOrderListener() {
    val am = this.context.getSystemService(Context.ACCESSIBILITY_SERVICE) as? AccessibilityManager
    if (am != null) {
      accessibilityStateChangeListener?.let { am.removeAccessibilityStateChangeListener(it) }
    }
    accessibilityStateChangeListener = null
  }

  private companion object {
    private const val ARRAY_CAPACITY_INCREMENT = 12
    private val defaultLayoutParam = LayoutParams(0, 0)

    private fun setViewClipped(view: View, clipped: Boolean) {
      view.setTag(R.id.view_clipped, clipped)
    }
  }
}

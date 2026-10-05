/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

package com.facebook.react.views.view

import android.app.Activity
import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.text.SpannableString
import android.text.Spanned
import android.text.StaticLayout
import android.text.TextPaint
import android.text.style.ReplacementSpan
import android.view.MotionEvent
import android.view.View
import androidx.core.graphics.createBitmap
import androidx.core.graphics.get
import com.facebook.react.internal.featureflags.ReactNativeFeatureFlagsForTests
import com.facebook.react.uimanager.TouchTargetHelper
import com.facebook.react.views.text.internal.span.ReactTagSpan
import com.facebook.react.views.text.internal.span.TextInlineViewPlaceholderSpan
import org.assertj.core.api.Assertions.assertThat
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner

/**
 * Regression test for the text-children (expo-intrinsics) paint-order bug where a View's bare-text
 * runs were painted on top of ALL of its child views instead of interleaved by document order — so
 * text placed *before* an absolutely-positioned box showed through the box instead of being hidden
 * under it (the demo's "UNDER"/"OVER" case).
 *
 * Renders a [ReactViewGroup] with one opaque box child covering the whole area and one text run,
 * and asserts real pixels (Robolectric native graphics): a run with documentOrder 0 (before the
 * box) is occluded; a run with documentOrder 1 (after the box) is visible. The run paints a solid
 * black block via a [ReplacementSpan] so the assertion does not depend on font glyph rasterization.
 *
 * With the pre-fix behavior (all runs drawn after all children) the documentOrder-0 case would
 * incorrectly show the run, failing [textRunBeforeBlockChildIsPaintedUnderIt].
 */
@RunWith(RobolectricTestRunner::class)
class ReactViewGroupTextRunPaintOrderTest {

  private val size = 40
  private lateinit var context: Context

  @Before
  fun setUp() {
    ReactNativeFeatureFlagsForTests.setUp()
    context = Robolectric.buildActivity(Activity::class.java).create().get()
  }

  @Test
  fun textRunBeforeBlockChildIsPaintedUnderIt() {
    // documentOrder 0: the run paints before the box, which then occludes it -> no run ink.
    assertThat(hasRunInk(render(documentOrder = 0))).isFalse()
  }

  @Test
  fun textRunAfterBlockChildIsPaintedOverIt() {
    // documentOrder 1: the run paints after the box -> run ink is visible over it.
    assertThat(hasRunInk(render(documentOrder = 1))).isTrue()
  }

  @Test
  fun selectableTextRunPaintsOnTheCorrectSideOfBlockChild() {
    assertThat(hasRunInk(render(documentOrder = 0, selectable = true))).isFalse()
    assertThat(hasRunInk(render(documentOrder = 1, selectable = true))).isTrue()
  }

  @Test
  fun blockChildAboveOverlappingTextRunsReceivesTouches() {
    val view = ReactViewGroup(context).apply { id = 1 }
    var childReceivedTouch = false
    val child =
        View(context).apply {
          id = 2
          setOnTouchListener { _, _ ->
            childReceivedTouch = true
            true
          }
        }
    view.addView(child)
    measureAndLayout(child)
    view.setTextRunLayouts(
        listOf(
            ReactViewGroup.TextRunLayout(solidBlackRunLayout(), 0f, 0f, 0).apply {
              isSelectable = true
            },
            ReactViewGroup.TextRunLayout(solidBlackRunLayout(), 0f, 0f, 0),
        )
    )
    measureAndLayout(view)

    val targetTag = TouchTargetHelper.findTargetTagForTouch(5f, 5f, view)
    assertThat(targetTag).isEqualTo(child.id)
    val event = MotionEvent.obtain(0L, 0L, MotionEvent.ACTION_DOWN, 5f, 5f, 0)
    try {
      view.dispatchTouchEvent(event)
      assertThat(childReceivedTouch).isTrue()
    } finally {
      event.recycle()
    }
  }

  @Test
  fun accessibilityHostDoesNotChangeReactChildIndices() {
    val rvg = ReactViewGroup(context)
    val box = View(context)
    rvg.addView(box)
    val manager = ReactViewManager()

    rvg.setTextRunLayouts(
        listOf(
            ReactViewGroup.TextRunLayout(
                solidBlackRunLayout(),
                0f,
                0f,
                0,
                listOf(accessibilityItem()),
            )
        )
    )

    assertThat(rvg.childCount).isEqualTo(2) // React child + private host.
    assertThat(manager.getChildCount(rvg)).isEqualTo(1)
    assertThat(manager.getChildAt(rvg, 0)).isSameAs(box)

    rvg.setTextRunLayouts(null)
    assertThat(rvg.childCount).isEqualTo(1)
    assertThat(manager.getChildCount(rvg)).isEqualTo(1)
  }

  @Test
  fun legacyRunWithoutSemanticPayloadDoesNotCreateAccessibilityHost() {
    val rvg = ReactViewGroup(context)
    rvg.setTextRunLayouts(listOf(ReactViewGroup.TextRunLayout(solidBlackRunLayout(), 0f, 0f, 0)))

    assertThat(rvg.childCount).isZero()
  }

  @Test
  fun accessibilityHostStaysOutsideClippingChildManagement() {
    val rvg = ReactViewGroup(context)
    val box = View(context)
    rvg.addView(box)
    rvg.setTextRunLayouts(
        listOf(
            ReactViewGroup.TextRunLayout(
                solidBlackRunLayout(),
                0f,
                0f,
                0,
                listOf(accessibilityItem()),
            )
        )
    )
    val manager = ReactViewManager()

    manager.setRemoveClippedSubviews(rvg, true)
    assertThat(manager.getChildCount(rvg)).isEqualTo(1)
    assertThat(manager.getChildAt(rvg, 0)).isSameAs(box)

    manager.removeAllViews(rvg)
    assertThat(manager.getChildCount(rvg)).isZero()
    assertThat(rvg.childCount).isEqualTo(1) // Private accessibility host remains.
  }

  @Test
  fun frontmostOverlappingTextRunReceivesReactTouch() {
    val view = ReactViewGroup(context).apply { id = 1 }
    view.setTextRunLayouts(
        listOf(
            ReactViewGroup.TextRunLayout(solidBlackRunLayout(tag = 3), 0f, 0f, 0).apply {
              isSelectable = true
            },
            ReactViewGroup.TextRunLayout(solidBlackRunLayout(tag = 4), 0f, 0f, 0).apply {
              isSelectable = true
            },
        )
    )
    measureAndLayout(view)

    assertThat(TouchTargetHelper.findTargetTagForTouch(5f, 5f, view)).isEqualTo(4)
  }

  @Test
  fun selectableRunYieldsToTextBelowItsBlankSpace() {
    val view = ReactViewGroup(context).apply { id = 1 }
    val lowerTag = 3
    val upperTag = 4
    view.setTextRunLayouts(
        listOf(
            ReactViewGroup.TextRunLayout(solidBlackRunLayout(tag = lowerTag), 0f, 0f, 0).apply {
              isSelectable = true
            },
            ReactViewGroup.TextRunLayout(
                    solidBlackRunLayout(tag = upperTag, inkWidth = size / 2),
                    0f,
                    0f,
                    0,
                )
                .apply { isSelectable = true },
        )
    )
    measureAndLayout(view)
    var nativeTarget = View.NO_ID
    for ((index, tag) in listOf(lowerTag, upperTag).withIndex()) {
      view.getChildAt(index).setOnTouchListener { _, event ->
        if (event.actionMasked == MotionEvent.ACTION_UP) {
          nativeTarget = tag
        }
        false
      }
    }
    val x = size * 0.75f
    val y = 5f

    assertThat(TouchTargetHelper.findTargetTagForTouch(x, y, view)).isEqualTo(lowerTag)
    for (action in listOf(MotionEvent.ACTION_DOWN, MotionEvent.ACTION_UP)) {
      val event = MotionEvent.obtain(0L, 0L, action, x, y, 0)
      try {
        view.dispatchTouchEvent(event)
      } finally {
        event.recycle()
      }
    }
    assertThat(nativeTarget).isEqualTo(lowerTag)
  }

  @Test
  fun selectableTextBesideInlineAttachmentReceivesTouch() {
    val attachmentTag = 2
    val textTag = 3
    val text = SpannableString("MM￼MM")
    text.setSpan(
        TextInlineViewPlaceholderSpan(attachmentTag, 30, 20),
        2,
        3,
        Spanned.SPAN_EXCLUSIVE_EXCLUSIVE,
    )
    text.setSpan(ReactTagSpan(textTag), 0, text.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
    val width = 160
    val paint = TextPaint().apply { textSize = 20f }
    val layout = StaticLayout.Builder.obtain(text, 0, text.length, paint, width).build()
    val attachmentLeft = layout.getPrimaryHorizontal(2).toInt()
    val attachmentRight = layout.getPrimaryHorizontal(3).toInt()
    val view = ReactViewGroup(context).apply { id = 1 }
    var nativeTarget = View.NO_ID
    val attachment =
        View(context).apply {
          id = attachmentTag
          setOnTouchListener { _, event ->
            if (event.actionMasked == MotionEvent.ACTION_UP) {
              nativeTarget = attachmentTag
            }
            true
          }
        }
    view.addView(attachment)
    attachment.layout(attachmentLeft, 0, attachmentRight, size)
    view.setTextRunLayouts(
        listOf(ReactViewGroup.TextRunLayout(layout, 0f, 0f, 0).apply { isSelectable = true })
    )
    view.getChildAt(1).setOnTouchListener { _, event ->
      if (event.actionMasked == MotionEvent.ACTION_UP) {
        nativeTarget = textTag
      }
      false
    }
    measureAndLayout(view, width)

    for ((x, tag) in
        listOf(attachmentLeft + 10f to attachmentTag, attachmentRight + 2f to textTag)) {
      assertThat(TouchTargetHelper.findTargetTagForTouch(x, 5f, view)).isEqualTo(tag)
      for (action in listOf(MotionEvent.ACTION_DOWN, MotionEvent.ACTION_UP)) {
        val event = MotionEvent.obtain(0L, 0L, action, x, 5f, 0)
        try {
          view.dispatchTouchEvent(event)
        } finally {
          event.recycle()
        }
      }
      assertThat(nativeTarget).isEqualTo(tag)
    }
  }

  private fun render(documentOrder: Int, selectable: Boolean = false): Bitmap {
    val rvg = ReactViewGroup(context)

    val box = View(context)
    box.setBackgroundColor(Color.RED)
    rvg.addView(box)
    measureAndLayout(box)

    rvg.setTextRunLayouts(
        listOf(
            ReactViewGroup.TextRunLayout(solidBlackRunLayout(), 0f, 0f, documentOrder).apply {
              isSelectable = selectable
            }
        )
    )

    measureAndLayout(rvg)
    return createBitmap(size, size).also { rvg.draw(Canvas(it)) }
  }

  private fun measureAndLayout(view: View, width: Int = size) {
    val heightSpec = View.MeasureSpec.makeMeasureSpec(size, View.MeasureSpec.EXACTLY)
    val widthSpec = View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY)
    view.measure(widthSpec, heightSpec)
    view.layout(0, 0, width, size)
  }

  private fun solidBlackRunLayout(tag: Int? = null, inkWidth: Int = size): StaticLayout {
    val text = SpannableString("x")
    text.setSpan(SolidBlockSpan(inkWidth), 0, text.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
    if (tag != null) {
      text.setSpan(ReactTagSpan(tag), 0, text.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
    }
    return StaticLayout.Builder.obtain(text, 0, text.length, TextPaint(), size).build()
  }

  private fun accessibilityItem(): InlineAccessibilityItem =
      InlineAccessibilityItem(
          kind = 0,
          tag = 0,
          label = "hello",
          role = "text",
          hint = "",
          language = "",
          disabled = false,
          selected = false,
          checked = 3,
          fragmentIndices = intArrayOf(0),
          liveRegion = 0,
          busy = false,
          expanded = null,
          valueMin = null,
          valueMax = null,
          valueNow = null,
          valueText = null,
          actions = emptyList(),
      )

  /** True if any pixel is black-ish (the run) rather than red (the box) or transparent. */
  private fun hasRunInk(bitmap: Bitmap): Boolean {
    for (y in 0 until bitmap.height) {
      for (x in 0 until bitmap.width) {
        val color = bitmap[x, y]
        if (
            Color.alpha(color) != 0 &&
                Color.red(color) < 80 &&
                Color.green(color) < 80 &&
                Color.blue(color) < 80
        ) {
          return true
        }
      }
    }
    return false
  }

  /** A replacement glyph that paints a solid black [size]x[size] block, independent of any font. */
  private class SolidBlockSpan(private val size: Int) : ReplacementSpan() {
    override fun getSize(
        paint: Paint,
        text: CharSequence,
        start: Int,
        end: Int,
        fm: Paint.FontMetricsInt?,
    ): Int {
      fm?.ascent = -size
      fm?.top = -size
      fm?.descent = 0
      fm?.bottom = 0
      return size
    }

    override fun draw(
        canvas: Canvas,
        text: CharSequence,
        start: Int,
        end: Int,
        x: Float,
        top: Int,
        y: Int,
        bottom: Int,
        paint: Paint,
    ) {
      canvas.drawRect(
          x,
          top.toFloat(),
          x + size,
          bottom.toFloat(),
          Paint().apply { color = Color.BLACK },
      )
    }
  }
}

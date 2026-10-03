/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

package com.facebook.react.views.view

import android.app.Activity
import android.content.Context
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Typeface
import android.os.Build
import android.text.Layout
import android.text.SpannableStringBuilder
import android.text.Spanned
import android.text.StaticLayout
import android.text.TextPaint
import android.text.style.AbsoluteSizeSpan
import android.text.style.ForegroundColorSpan
import android.text.style.StyleSpan
import android.widget.TextView
import com.facebook.react.internal.featureflags.ReactNativeFeatureFlagsForTests
import com.facebook.react.uimanager.DisplayMetricsHolder
import org.assertj.core.api.Assertions.assertThat
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.GraphicsMode

@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
class SelectableTextRunHostTest {

  private lateinit var context: Context

  @Before
  fun setUp() {
    ReactNativeFeatureFlagsForTests.setUp()
    context = Robolectric.buildActivity(Activity::class.java).create().get()
    DisplayMetricsHolder.initDisplayMetrics(context)
  }

  @Test
  fun `selectable run host matches run StaticLayout line count and line ends`() {
    val text =
        SpannableStringBuilder("Alpha beta ").apply {
          val boldStart = length
          append("gamma delta epsilon ")
          setSpan(StyleSpan(Typeface.BOLD), boldStart, length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
          setSpan(
              ForegroundColorSpan(Color.RED),
              boldStart,
              length,
              Spanned.SPAN_EXCLUSIVE_EXCLUSIVE,
          )
          val bigStart = length
          append("zeta eta theta iota")
          setSpan(AbsoluteSizeSpan(20, false), bigStart, length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
        }

    val paint = TextPaint(Paint.ANTI_ALIAS_FLAG).apply { textSize = 14f }
    val runWidth = 90
    val builder =
        StaticLayout.Builder.obtain(text, 0, text.length, paint, runWidth)
            .setAlignment(Layout.Alignment.ALIGN_NORMAL)
            .setLineSpacing(0f, 1f)
            .setIncludePad(true)
            .setBreakStrategy(Layout.BREAK_STRATEGY_SIMPLE)
            .setHyphenationFrequency(Layout.HYPHENATION_FREQUENCY_NONE)
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
      builder.setUseLineSpacingFromFallbacks(true)
    }
    val runLayout = builder.build()

    val run = ReactViewGroup.TextRunLayout(runLayout, 4f, 6f, 0).apply { isSelectable = true }
    val view = ReactViewGroup(context)
    view.setTextRunLayouts(listOf(run))

    assertThat(view.reactChildCount).isEqualTo(0)
    assertThat(view.childCount).isEqualTo(1)

    val host = view.getChildAt(0) as TextView
    assertThat(host.isTextSelectable).isTrue()
    assertThat(host.breakStrategy).isEqualTo(Layout.BREAK_STRATEGY_SIMPLE)
    assertThat(host.hyphenationFrequency).isEqualTo(Layout.HYPHENATION_FREQUENCY_NONE)
    assertThat(host.includeFontPadding).isTrue()

    val hostLayout = host.layout
    assertThat(hostLayout).isNotNull()
    assertThat(runLayout.lineCount).isGreaterThan(1)
    assertThat(hostLayout.lineCount).isEqualTo(runLayout.lineCount)
    for (line in 0 until runLayout.lineCount) {
      assertThat(hostLayout.getLineEnd(line)).isEqualTo(runLayout.getLineEnd(line))
    }

    // Recycling removes the private host view cleanly.
    view.recycleView()
    assertThat(view.childCount).isEqualTo(0)
    assertThat(view.reactChildCount).isEqualTo(0)
  }
}

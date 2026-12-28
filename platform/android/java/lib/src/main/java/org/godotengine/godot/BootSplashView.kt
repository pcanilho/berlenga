/**************************************************************************/
/*  BootSplashView.kt                                                     */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                          https://berlenga.dev                          */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
/*                                                                        */
/* This Source Code Form is subject to the terms of the Mozilla Public    */
/* License, v. 2.0. If a copy of the MPL was not distributed with this    */
/* file, You can obtain one at https://mozilla.org/MPL/2.0/.              */
/**************************************************************************/

package org.godotengine.godot

import android.animation.Animator
import android.animation.AnimatorListenerAdapter
import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import android.os.SystemClock
import android.util.Log
import android.view.View
import android.view.ViewGroup
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.roundToInt
import kotlin.math.sin

/**
 * Berlenga: the engine's boot splash, drawn natively while the engine starts (loading the library, setting up the
 * renderer), in the engine's own pixels, so that when the engine's splash (scene/main/boot_splash.cpp) takes over it
 * carries on in the same place. The Android counterpart of the Web page's splash (misc/dist/html/full-size.html);
 * docs/ideas/boot-splash-progress.md, "Android".
 *
 * The default mark gets the progress ring with its breathing lamp head; a custom image gets the two-segment line.
 * The engine starts with `--boot-splash-from=0`: nothing is measured here, so the ring stays at its start and the
 * caption names the step.
 */
internal class BootSplashView private constructor(
	context: Context,
	private val bgColor: Int,
	private val stretchMode: Int,
	private val useFilter: Boolean,
	private val defaultMark: Boolean,
	private val image: Bitmap?,
) : View(context) {

	companion object {
		private val TAG = BootSplashView::class.java.simpleName

		/** Command line argument the export writes, followed by `<#rrggbb>,<stretch mode>,<filter 0|1>,<default mark 0|1>`. */
		const val CMDLINE_ARG = "--boot_splash_android"
		/** The splash image the export stores in the assets, as the engine's boot blit draws it. */
		private const val IMAGE_ASSET = "_bs_.png"

		private const val LINE_DELAY = 0.6f // Seconds before the line shows: shorter waits read as a flicker.
		private const val SHEEN_PERIOD = 1.6f
		private const val FADE_MS = 350L
		private const val CANVAS_WIDTH = 800f // The default splash's canvas; its image holds it at a multiple.
		private const val CANVAS_HEIGHT = 600f
		private const val REFERENCE_HEIGHT = 1080f
		private const val CAPTION_SIZE = 20f
		private const val FONT_ASCENT = 1.069f // The engine's font (Open Sans), so the baselines match whatever font draws here.
		private const val LINE_WIDTH = 440f
		private const val MARK_CENTER_X = 399.5f // The mark's centre and ring radius on that canvas.
		private const val MARK_CENTER_Y = 254.5f
		private const val MARK_RADIUS = 74.5f
		private val LINE_FILL = Color.rgb(224, 224, 230) // The silver of the mark.
		private const val STARTING = "STARTING ENGINE" // As the Web page names the same step.

		fun create(context: Context, spec: String): BootSplashView? {
			return try {
				val parts = spec.split(",")
				val bg = Color.parseColor(parts[0])
				val stretch = parts.getOrNull(1)?.toInt() ?: 1
				val filter = parts.getOrNull(2) != "0"
				val default = parts.getOrNull(3) == "1"
				val options = BitmapFactory.Options().apply { inScaled = false }
				val bitmap = context.assets.open(IMAGE_ASSET).use { BitmapFactory.decodeStream(it, null, options) }
				bitmap?.setHasMipMap(true) // The default image holds more pixels than most screens show.
				BootSplashView(context, bg, if (default) 0 else stretch, filter, default, bitmap)
			} catch (e: Exception) {
				Log.w(TAG, "No native boot splash: $e")
				null
			}
		}
	}

	private val start = SystemClock.uptimeMillis()
	private var removing = false
	private val imagePaint = Paint(Paint.ANTI_ALIAS_FLAG)
	private val strokePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
		style = Paint.Style.STROKE
		strokeCap = Paint.Cap.BUTT
	}
	private val fillPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.FILL }
	private val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
		typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL)
	}
	private val rect = RectF()

	init {
		imagePaint.isFilterBitmap = useFilter
		// Drawn in window pixels, as the engine draws its splash.
		layoutParams = ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT)
		// Input goes to the engine view under it (a tap skips the engine's mark sweep).
		isClickable = false
		isFocusable = false
	}

	/** The engine's splash is up underneath: fade across to it and remove this view. */
	fun handOver() {
		if (removing) {
			return
		}
		removing = true
		Log.v(TAG, "Handing over to the engine's boot splash after ${SystemClock.uptimeMillis() - start} ms")
		animate().alpha(0f).setDuration(FADE_MS).setListener(object : AnimatorListenerAdapter() {
			override fun onAnimationEnd(animation: Animator) {
				(parent as? ViewGroup)?.removeView(this@BootSplashView)
			}
		})
	}

	private fun towardWhite(t: Float, alpha: Float): Int {
		val r = Color.red(bgColor) + (255 - Color.red(bgColor)) * t
		val g = Color.green(bgColor) + (255 - Color.green(bgColor)) * t
		val b = Color.blue(bgColor) + (255 - Color.blue(bgColor)) * t
		return Color.argb((alpha * 255).roundToInt(), r.roundToInt(), g.roundToInt(), b.roundToInt())
	}

	// As BootSplash::get_ui_scale().
	private fun uiScale(ww: Float, wh: Float): Float {
		val density = resources.displayMetrics.densityDpi / 160f
		return min(max(min(ww, wh) / REFERENCE_HEIGHT, max(1f, density)), min(ww / CANVAS_WIDTH, wh / CANVAS_HEIGHT))
	}

	// As RenderingServerTypes::get_splash_stretched_screen_rect().
	private fun imageRect(iw: Float, ih: Float, ww: Float, wh: Float, out: RectF) {
		when (stretchMode) {
			0 -> {
				val x = floor((ww - iw) / 2)
				val y = floor((wh - ih) / 2)
				out.set(x, y, x + iw, y + ih)
			}
			1 -> if (ww > wh) {
				val w = iw * wh / ih
				out.set((ww - w) / 2, 0f, (ww + w) / 2, wh)
			} else {
				val h = ih * ww / iw
				out.set(0f, (wh - h) / 2, ww, (wh + h) / 2)
			}
			2 -> {
				val h = ih * ww / iw
				out.set(0f, (wh - h) / 2, ww, (wh + h) / 2)
			}
			3 -> {
				val w = iw * wh / ih
				out.set((ww - w) / 2, 0f, (ww + w) / 2, wh)
			}
			4 -> if (ww / wh > iw / ih) {
				val h = ih * ww / iw
				out.set(0f, (wh - h) / 2, ww, (wh + h) / 2)
			} else {
				val w = iw * wh / ih
				out.set((ww - w) / 2, 0f, (ww + w) / 2, wh)
			}
			else -> out.set(0f, 0f, ww, wh)
		}
	}

	private fun pill(canvas: Canvas, x0: Float, x1In: Float, y: Float, h: Float, color: Int) {
		val x1 = max(x1In, x0 + h)
		fillPaint.color = color
		rect.set(x0, y, x1, y + h)
		canvas.drawRoundRect(rect, h * 0.5f, h * 0.5f, fillPaint)
	}

	private fun drawTracked(canvas: Canvas, label: String, x: Float, baseline: Float, tracking: Float): Float {
		var cx = x
		for (ch in label) {
			val s = ch.toString()
			canvas.drawText(s, cx, baseline, textPaint)
			cx += textPaint.measureText(s) + tracking
		}
		return cx
	}

	override fun onDraw(canvas: Canvas) {
		val ww = width.toFloat()
		val wh = height.toFloat()
		canvas.drawColor(bgColor)
		if (ww < 1 || wh < 1) {
			return
		}
		val elapsed = (SystemClock.uptimeMillis() - start) / 1000f

		val s = uiScale(ww, wh)
		var hasRect = false
		if (image != null) {
			if (defaultMark) {
				imageRect(max(1f, (CANVAS_WIDTH * s).roundToInt().toFloat()), max(1f, (CANVAS_HEIGHT * s).roundToInt().toFloat()), ww, wh, rect)
			} else {
				imageRect(image.width.toFloat(), image.height.toFloat(), ww, wh, rect)
			}
			val imageRect = RectF(rect)
			canvas.drawBitmap(image, null, imageRect, imagePaint)
			rect.set(imageRect)
			hasRect = true
		}
		val imgX = rect.left
		val imgY = rect.top
		val imgH = rect.height()

		val alpha = min(1f, max(0f, (elapsed - LINE_DELAY) / 0.3f))
		val fontSize = max(1f, (CAPTION_SIZE * s).roundToInt().toFloat())
		val tracking = 0.14f * fontSize
		textPaint.textSize = fontSize
		textPaint.color = towardWhite(0.6f, alpha)
		val track = towardWhite(0.16f, alpha)

		if (!removing) {
			postInvalidateOnAnimation()
		}
		if (alpha <= 0f) {
			return
		}

		if (defaultMark && hasRect && image != null) {
			// The ring outside the mark, from the top clockwise; nothing measured yet, so its lamp head waits at the top.
			val k = imgH / CANVAS_HEIGHT
			val cx = (imgX + MARK_CENTER_X * k).roundToInt() + 0.5f
			val cy = (imgY + MARK_CENTER_Y * k).roundToInt() + 0.5f
			val radius = (MARK_RADIUS + 13.5f) * k
			strokePaint.strokeWidth = max(1.5f, 2f * s)
			strokePaint.color = track
			canvas.drawCircle(cx, cy, radius, strokePaint)
			val end = (-PI / 2).toFloat()
			val hx = cx + cos(end) * radius
			val hy = cy + sin(end) * radius
			val breath = 0.75f + 0.25f * sin(elapsed * 2f * PI.toFloat() / SHEEN_PERIOD)
			for (i in 0 until 4) {
				// A soft glow from stacked discs, widest and faintest first, as the engine draws it.
				fillPaint.color = Color.argb((0.09f * breath * alpha * 255).roundToInt(), 255, 255, 255)
				canvas.drawCircle(hx, hy, (11f - i * 2.5f) * s, fillPaint)
			}
			fillPaint.color = Color.argb((alpha * 255).roundToInt(), 255, 255, 255)
			canvas.drawCircle(hx, hy, 2.2f * s, fillPaint)

			// The caption, centred under the lockup (its lettering ends at 77% of the image).
			var labelW = 0f
			STARTING.forEachIndexed { i, ch -> labelW += textPaint.measureText(ch.toString()) + if (i + 1 < STARTING.length) tracking else 0f }
			val baseline = (imgY + imgH * 0.86f).roundToInt() + (FONT_ASCENT * fontSize).roundToInt()
			drawTracked(canvas, STARTING, ((ww - labelW) / 2).roundToInt().toFloat(), baseline.toFloat(), tracking)
			return
		}

		// Two segments, loading then shaders, both still empty.
		val lineW = (LINE_WIDTH * s).roundToInt().toFloat()
		val lineH = max(2f, (3f * s).roundToInt().toFloat())
		val lineY = (wh * 0.88f).roundToInt().toFloat()
		val lineX = ((ww - lineW) / 2).roundToInt().toFloat()
		val gap = (4f * s).roundToInt().toFloat()
		val segW = ((lineW - gap) / 2).roundToInt().toFloat()
		pill(canvas, lineX, lineX + segW, lineY, lineH, track)
		pill(canvas, lineX + lineW - segW, lineX + lineW, lineY, lineH, track)
		val baseline = lineY + lineH + (10f * s).roundToInt() + (FONT_ASCENT * fontSize).roundToInt()
		drawTracked(canvas, STARTING, lineX, baseline, tracking)
	}
}

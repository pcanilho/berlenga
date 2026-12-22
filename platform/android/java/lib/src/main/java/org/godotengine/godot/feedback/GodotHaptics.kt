/**************************************************************************/
/*  GodotHaptics.kt                                                       */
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
/*                                                                        */
/* Portions Copyright (c) 2014-present Godot Engine contributors (see     */
/* AUTHORS.md) and (c) 2007-2014 Juan Linietsky, Ariel Manzur, under the  */
/* MIT license in LICENSE.txt.                                            */
/**************************************************************************/

package org.godotengine.godot.feedback

import android.annotation.SuppressLint
import android.content.Context
import android.media.AudioAttributes
import android.os.Build
import android.os.PowerManager
import android.os.VibrationAttributes
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.util.Log
import android.view.HapticFeedbackConstants
import android.view.View
import androidx.annotation.RequiresApi

/**
 * Plays the vibration plans built by the native Haptics singleton (core/input/haptics.cpp): primitive compositions,
 * basic envelopes (API 36), and waveforms. The native side picks the plan from [deviceInfo]; this class only builds
 * the VibrationEffect and plays it with the right usage, so the user's per-category vibration settings apply.
 */
internal class GodotHaptics(private val context: Context, private val viewProvider: () -> View?) {

	companion object {
		private val TAG = GodotHaptics::class.java.simpleName

		// Must match HapticPattern::Usage.
		const val USAGE_GAMEPLAY = 0
		const val USAGE_INTERFACE = 1

		// Layout of [deviceInfo], read by OS_Android.
		const val INFO_HAS_VIBRATOR = 0
		const val INFO_AMPLITUDE = 1
		const val INFO_SDK = 2
		const val INFO_PRIMITIVE_MASK = 3
		const val INFO_PRIMITIVE_DURATIONS = 4 // 9 entries, by primitive id.
		const val INFO_ENVELOPES = 13
		const val INFO_ENVELOPE_MAX_POINTS = 14
		const val INFO_ENVELOPE_MIN_POINT_MS = 15
		const val INFO_ENVELOPE_MAX_POINT_MS = 16
		const val INFO_ENVELOPE_MAX_DURATION_MS = 17
		const val INFO_SIZE = 18

		private const val PRIMITIVE_COUNT = 9
	}

	private val vibrator: Vibrator? by lazy {
		if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
			(context.getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as? VibratorManager)?.defaultVibrator
		} else {
			@Suppress("DEPRECATION")
			context.getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
		}
	}

	private val powerManager: PowerManager? by lazy { context.getSystemService(Context.POWER_SERVICE) as? PowerManager }

	@Volatile
	private var currentId = 0

	fun deviceInfo(): IntArray {
		val info = IntArray(INFO_SIZE)
		val v = vibrator ?: return info
		if (!v.hasVibrator()) {
			return info
		}
		info[INFO_HAS_VIBRATOR] = 1
		info[INFO_SDK] = Build.VERSION.SDK_INT
		if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && v.hasAmplitudeControl()) {
			info[INFO_AMPLITUDE] = 1
		}
		// Per-primitive checks are reliable from API 31 (on API 30 every id reports as supported).
		if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
			val ids = IntArray(PRIMITIVE_COUNT - 1) { it + 1 }
			val supported = v.arePrimitivesSupported(*ids)
			val durations = v.getPrimitiveDurations(*ids)
			var mask = 0
			for (i in ids.indices) {
				if (supported[i]) {
					mask = mask or (1 shl ids[i])
					info[INFO_PRIMITIVE_DURATIONS + ids[i]] = durations[i]
				}
			}
			info[INFO_PRIMITIVE_MASK] = mask
		}
		if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.BAKLAVA && v.areEnvelopeEffectsSupported()) {
			val envelope = v.envelopeEffectInfo
			info[INFO_ENVELOPES] = 1
			info[INFO_ENVELOPE_MAX_POINTS] = envelope.maxSize
			info[INFO_ENVELOPE_MIN_POINT_MS] = envelope.minControlPointDurationMillis.toInt()
			info[INFO_ENVELOPE_MAX_POINT_MS] = envelope.maxControlPointDurationMillis.toInt()
			info[INFO_ENVELOPE_MAX_DURATION_MS] = envelope.maxDurationMillis.toInt()
		}
		return info
	}

	fun isPowerSaveMode(): Boolean = powerManager?.isPowerSaveMode == true

	fun playComposition(id: Int, primitives: IntArray, scales: FloatArray, delaysMs: IntArray, usage: Int): Boolean {
		if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) {
			return false
		}
		val composition = VibrationEffect.startComposition()
		for (i in primitives.indices) {
			composition.addPrimitive(primitives[i], scales[i].coerceIn(0f, 1f), delaysMs[i].coerceAtLeast(0))
		}
		return play(id, composition.compose(), usage)
	}

	fun playEnvelope(id: Int, initialSharpness: Float, intensities: FloatArray, sharpnesses: FloatArray, durationsMs: IntArray, usage: Int): Boolean {
		if (Build.VERSION.SDK_INT < Build.VERSION_CODES.BAKLAVA) {
			return false
		}
		val builder = VibrationEffect.BasicEnvelopeBuilder().setInitialSharpness(initialSharpness.coerceIn(0f, 1f))
		for (i in intensities.indices) {
			builder.addControlPoint(intensities[i].coerceIn(0f, 1f), sharpnesses[i].coerceIn(0f, 1f), durationsMs[i].toLong().coerceAtLeast(1L))
		}
		return play(id, builder.build(), usage)
	}

	fun playWaveform(id: Int, timingsMs: LongArray, amplitudes: IntArray, usage: Int): Boolean {
		if (timingsMs.isEmpty()) {
			return false
		}
		if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) {
			// No VibrationEffect before API 26: on/off timings only.
			return playLegacy(id, toLegacyPattern(timingsMs, amplitudes))
		}
		return play(id, VibrationEffect.createWaveform(timingsMs, amplitudes.map { it.coerceIn(0, 255) }.toIntArray(), -1), usage)
	}

	/**
	 * Presets below API 33, where VibrationAttributes are missing: View haptic feedback follows the user's touch
	 * feedback switch and needs no permission.
	 */
	fun performFeedback(preset: Int): Boolean {
		val view = viewProvider() ?: return false
		val constant = when (preset) {
			0 -> HapticFeedbackConstants.CLOCK_TICK // Selection.
			1 -> HapticFeedbackConstants.KEYBOARD_TAP // Light.
			2 -> HapticFeedbackConstants.VIRTUAL_KEY // Medium.
			3 -> HapticFeedbackConstants.LONG_PRESS // Heavy.
			4 -> HapticFeedbackConstants.CLOCK_TICK // Soft.
			5 -> HapticFeedbackConstants.CONTEXT_CLICK // Rigid.
			6 -> if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) HapticFeedbackConstants.CONFIRM else HapticFeedbackConstants.VIRTUAL_KEY
			7 -> HapticFeedbackConstants.LONG_PRESS // Warning.
			8 -> if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) HapticFeedbackConstants.REJECT else HapticFeedbackConstants.LONG_PRESS
			else -> return false
		}
		view.post { view.performHapticFeedback(constant) }
		return true
	}

	fun stop(id: Int) {
		if (id == currentId) {
			stopAll()
		}
	}

	fun stopAll() {
		currentId = 0
		try {
			vibrator?.cancel()
		} catch (e: SecurityException) {
			Log.w(TAG, "VIBRATE permission missing: ${e.message}")
		}
	}

	@SuppressLint("MissingPermission")
	@RequiresApi(Build.VERSION_CODES.O)
	private fun play(id: Int, effect: VibrationEffect, usage: Int): Boolean {
		val v = vibrator ?: return false
		return try {
			if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
				val attributesUsage = if (usage == USAGE_INTERFACE) VibrationAttributes.USAGE_TOUCH else VibrationAttributes.USAGE_MEDIA
				v.vibrate(effect, VibrationAttributes.createForUsage(attributesUsage))
			} else {
				val attributes = AudioAttributes.Builder()
					.setUsage(if (usage == USAGE_INTERFACE) AudioAttributes.USAGE_ASSISTANCE_SONIFICATION else AudioAttributes.USAGE_GAME)
					.setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
					.build()
				@Suppress("DEPRECATION")
				v.vibrate(effect, attributes)
			}
			currentId = id
			true
		} catch (e: SecurityException) {
			Log.w(TAG, "VIBRATE permission not found. Make sure it is declared in the manifest or enabled in the export preset.")
			false
		} catch (e: IllegalArgumentException) {
			Log.w(TAG, "Vibration rejected: ${e.message}")
			false
		}
	}

	@SuppressLint("MissingPermission")
	private fun playLegacy(id: Int, pattern: LongArray): Boolean {
		val v = vibrator ?: return false
		return try {
			@Suppress("DEPRECATION")
			v.vibrate(pattern, -1)
			currentId = id
			true
		} catch (e: SecurityException) {
			Log.w(TAG, "VIBRATE permission not found. Make sure it is declared in the manifest or enabled in the export preset.")
			false
		}
	}

	// Vibrator.vibrate(long[], int) alternates off and on, starting with off.
	private fun toLegacyPattern(timingsMs: LongArray, amplitudes: IntArray): LongArray {
		val out = ArrayList<Long>()
		for (i in timingsMs.indices) {
			val on = amplitudes[i] > 0
			val expectOn = out.size % 2 == 1
			if (on != expectOn) {
				out.add(0L)
			}
			out.add(timingsMs[i])
		}
		return out.toLongArray()
	}
}

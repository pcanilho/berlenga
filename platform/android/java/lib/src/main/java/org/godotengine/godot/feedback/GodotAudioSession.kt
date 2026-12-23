/**************************************************************************/
/*  GodotAudioSession.kt                                                  */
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

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.media.AudioAttributes
import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Log
import org.godotengine.godot.GodotLib

/**
 * Android side of the AudioSession singleton (servers/audio/audio_session.h): audio focus for the chosen category,
 * focus changes as interruptions, headphones being pulled (ACTION_AUDIO_BECOMING_NOISY) and output device changes.
 * See Android's "Manage audio focus" guide.
 */
internal class GodotAudioSession(private val context: Context) {

	companion object {
		private val TAG = GodotAudioSession::class.java.simpleName

		// Must match AudioSession::Category and CategoryOptions.
		private const val CATEGORY_AMBIENT = 0
		private const val CATEGORY_RECORD = 4
		private const val OPTION_DUCK_OTHERS = 1 shl 1

		// Must match AudioSession::Route.
		private const val ROUTE_UNKNOWN = 0
		private const val ROUTE_SPEAKER = 1
		private const val ROUTE_WIRED_HEADPHONES = 2
		private const val ROUTE_BLUETOOTH = 3
		private const val ROUTE_AIRPLAY_CAST = 4
		private const val ROUTE_USB = 5
		private const val ROUTE_HDMI = 6
		private const val ROUTE_RECEIVER = 7
		private const val ROUTE_OTHER = 8

		// Must match AudioSession::RouteChangeReason.
		private const val ROUTE_CHANGE_NEW_DEVICE = 1
		private const val ROUTE_CHANGE_OLD_DEVICE_UNAVAILABLE = 2
		private const val ROUTE_CHANGE_CATEGORY_CHANGE = 3
	}

	private val audioManager: AudioManager? by lazy { context.getSystemService(Context.AUDIO_SERVICE) as? AudioManager }
	private val handler = Handler(Looper.getMainLooper())

	private var category = CATEGORY_AMBIENT
	private var options = 0
	private var focusRequest: AudioFocusRequest? = null
	private var holdsFocus = false
	private var focusLost = false
	private var ducked = false
	private var started = false

	private val gameAttributes: AudioAttributes = AudioAttributes.Builder()
		.setUsage(AudioAttributes.USAGE_GAME)
		.setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
		.build()

	private val focusListener = AudioManager.OnAudioFocusChangeListener { change -> onFocusChange(change) }

	private val noisyReceiver = object : BroadcastReceiver() {
		override fun onReceive(context: Context, intent: Intent) {
			if (intent.action == AudioManager.ACTION_AUDIO_BECOMING_NOISY) {
				GodotLib.audioSessionRouteChanged(ROUTE_CHANGE_OLD_DEVICE_UNAVAILABLE)
			}
		}
	}

	private val deviceCallback = object : AudioDeviceCallback() {
		override fun onAudioDevicesAdded(addedDevices: Array<out AudioDeviceInfo>) {
			if (started && addedDevices.any { it.isSink }) {
				GodotLib.audioSessionRouteChanged(ROUTE_CHANGE_NEW_DEVICE)
			}
		}

		override fun onAudioDevicesRemoved(removedDevices: Array<out AudioDeviceInfo>) {
			// Headphones also send ACTION_AUDIO_BECOMING_NOISY; other sinks report here.
			if (started && removedDevices.any { it.isSink && !isHeadphones(it.type) }) {
				GodotLib.audioSessionRouteChanged(ROUTE_CHANGE_OLD_DEVICE_UNAVAILABLE)
			}
		}
	}

	/** Called once the engine is set up, with the startup category from the project settings. */
	fun start(startCategory: Int, startOptions: Int) {
		if (started) {
			return
		}
		started = true
		try {
			val filter = IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY)
			// A system broadcast: delivered to a not-exported receiver too.
			if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
				context.registerReceiver(noisyReceiver, filter, Context.RECEIVER_NOT_EXPORTED)
			} else {
				context.registerReceiver(noisyReceiver, filter)
			}
		} catch (e: RuntimeException) {
			Log.w(TAG, "Could not register for ACTION_AUDIO_BECOMING_NOISY: ${e.message}")
		}
		audioManager?.registerAudioDeviceCallback(deviceCallback, handler)
		setCategory(startCategory, startOptions)
	}

	fun stop() {
		if (!started) {
			return
		}
		started = false
		try {
			context.unregisterReceiver(noisyReceiver)
		} catch (e: IllegalArgumentException) {
			// Not registered.
		}
		audioManager?.unregisterAudioDeviceCallback(deviceCallback)
		abandonFocus()
	}

	fun setCategory(newCategory: Int, newOptions: Int) {
		val changed = newCategory != category || newOptions != options
		category = newCategory
		options = newOptions
		abandonFocus()
		requestFocus()
		if (focusGainType() == null && focusLost) {
			// Ambient takes no focus, so nothing interrupts it any more.
			focusLost = false
			GodotLib.audioSessionInterruption(false, true)
		}
		if (changed && started) {
			GodotLib.audioSessionRouteChanged(ROUTE_CHANGE_CATEGORY_CHANGE)
		}
	}

	/** Called when the app comes back to the foreground: apps targeting API 35+ can only request focus there. */
	fun onResume() {
		if (started && !holdsFocus) {
			requestFocus()
		}
	}

	fun isOtherAudioPlaying(): Boolean {
		if (holdsFocus || focusLost) {
			return focusLost || ducked
		}
		// Without focus, the platform only says whether music is active, which can include our own output.
		return audioManager?.isMusicActive == true
	}

	fun getOutputRoute(): Int {
		val am = audioManager ?: return ROUTE_UNKNOWN
		val device: AudioDeviceInfo? = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
			am.getAudioDevicesForAttributes(gameAttributes).firstOrNull()
		} else {
			// Before API 33 there is no routing query: pick the device media would most likely use.
			val outputs = am.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
			outputs.firstOrNull { isBluetooth(it.type) } ?: outputs.firstOrNull { isHeadphones(it.type) } ?: outputs.firstOrNull { it.type == AudioDeviceInfo.TYPE_USB_DEVICE || it.type == AudioDeviceInfo.TYPE_USB_HEADSET } ?: outputs.firstOrNull { it.type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER }
		}
		return when {
			device == null -> ROUTE_UNKNOWN
			device.type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER -> ROUTE_SPEAKER
			device.type == AudioDeviceInfo.TYPE_BUILTIN_EARPIECE -> ROUTE_RECEIVER
			isHeadphones(device.type) -> ROUTE_WIRED_HEADPHONES
			isBluetooth(device.type) -> ROUTE_BLUETOOTH
			device.type == AudioDeviceInfo.TYPE_USB_DEVICE || device.type == AudioDeviceInfo.TYPE_USB_HEADSET || device.type == AudioDeviceInfo.TYPE_USB_ACCESSORY -> ROUTE_USB
			device.type == AudioDeviceInfo.TYPE_HDMI || device.type == AudioDeviceInfo.TYPE_HDMI_ARC || device.type == AudioDeviceInfo.TYPE_HDMI_EARC -> ROUTE_HDMI
			device.type == AudioDeviceInfo.TYPE_REMOTE_SUBMIX -> ROUTE_AIRPLAY_CAST
			else -> ROUTE_OTHER
		}
	}

	private fun isHeadphones(type: Int) = type == AudioDeviceInfo.TYPE_WIRED_HEADPHONES || type == AudioDeviceInfo.TYPE_WIRED_HEADSET

	private fun isBluetooth(type: Int) = type == AudioDeviceInfo.TYPE_BLUETOOTH_A2DP || type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO ||
		type == AudioDeviceInfo.TYPE_BLE_HEADSET || type == AudioDeviceInfo.TYPE_BLE_SPEAKER || type == AudioDeviceInfo.TYPE_HEARING_AID

	private fun focusGainType(): Int? = when {
		// Ambient: mix with the user's music and take no focus, like the iOS Ambient category.
		category == CATEGORY_AMBIENT -> null
		category == CATEGORY_RECORD -> AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_EXCLUSIVE
		options and OPTION_DUCK_OTHERS != 0 -> AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK
		else -> AudioManager.AUDIOFOCUS_GAIN
	}

	private fun requestFocus() {
		val am = audioManager ?: return
		val gain = focusGainType() ?: return
		val result = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
			val request = AudioFocusRequest.Builder(gain)
				.setAudioAttributes(gameAttributes)
				.setAcceptsDelayedFocusGain(true)
				// Let the system duck us when another app asks for a short, duckable sound (API 26+).
				.setWillPauseWhenDucked(false)
				.setOnAudioFocusChangeListener(focusListener, handler)
				.build()
			focusRequest = request
			am.requestAudioFocus(request)
		} else {
			@Suppress("DEPRECATION")
			am.requestAudioFocus(focusListener, AudioManager.STREAM_MUSIC, gain)
		}
		holdsFocus = result == AudioManager.AUDIOFOCUS_REQUEST_GRANTED
		if (holdsFocus && focusLost) {
			// Focus is back after a permanent loss (asked again on resume or a category change).
			focusLost = false
			GodotLib.audioSessionInterruption(false, true)
		}
		if (result == AudioManager.AUDIOFOCUS_REQUEST_FAILED) {
			// API 35+: only the top app or a foreground service gets focus; retried in onResume().
			Log.d(TAG, "Audio focus request failed")
		}
	}

	private fun abandonFocus() {
		val am = audioManager ?: return
		if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
			focusRequest?.let { am.abandonAudioFocusRequest(it) }
		} else {
			@Suppress("DEPRECATION")
			am.abandonAudioFocus(focusListener)
		}
		focusRequest = null
		holdsFocus = false
		if (ducked) {
			ducked = false
			GodotLib.audioSessionSecondaryAudioHint(false)
		}
	}

	private fun onFocusChange(change: Int) {
		when (change) {
			AudioManager.AUDIOFOCUS_GAIN -> {
				holdsFocus = true
				if (ducked) {
					ducked = false
					GodotLib.audioSessionSecondaryAudioHint(false)
				}
				if (focusLost) {
					focusLost = false
					GodotLib.audioSessionInterruption(false, true)
				}
			}
			AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK -> {
				// The system ducks our output (API 26+); report it like iOS's secondary audio hint.
				ducked = true
				GodotLib.audioSessionSecondaryAudioHint(true)
			}
			AudioManager.AUDIOFOCUS_LOSS_TRANSIENT -> {
				focusLost = true
				GodotLib.audioSessionInterruption(true, false)
			}
			AudioManager.AUDIOFOCUS_LOSS -> {
				// Permanent: no GAIN will follow; focus is asked for again when the app resumes.
				holdsFocus = false
				focusLost = true
				GodotLib.audioSessionInterruption(true, false)
			}
		}
	}
}

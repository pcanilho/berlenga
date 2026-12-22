/**************************************************************************/
/*  apple_embedded.h                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

#include "core/object/object.h"

#import <CoreHaptics/CoreHaptics.h>
#import <UIKit/UIKit.h>

class HapticPattern;

class AppleEmbedded : public Object {
	GDCLASS(AppleEmbedded, Object);

	static void _bind_methods();

private:
	CHHapticEngine *haptic_engine = nil;
	bool haptic_engine_running = false;
	// Advanced players by Haptics id; removed when they finish, stop, or the engine stops or resets.
	NSMutableDictionary<NSNumber *, id<CHHapticAdvancedPatternPlayer>> *haptic_players = nil;
#ifdef IOS_ENABLED
	UIImpactFeedbackGenerator *impact_generators[5] = {};
	UISelectionFeedbackGenerator *selection_generator = nil;
	UINotificationFeedbackGenerator *notification_generator = nil;
	void _make_feedback_generators();
#endif

	CHHapticEngine *get_haptic_engine_instance();
	bool _ensure_haptic_engine_running();
	void start_haptic_engine();
	void stop_haptic_engine();

public:
	static void alert(const char *p_alert, const char *p_title);

	bool supports_haptic_engine();
	void vibrate_haptic_engine(float p_duration_seconds, float p_amplitude);

	// Haptics singleton backend (core/input/haptics.h).
	uint32_t haptics_get_capabilities();
	void haptics_prepare();
	bool haptics_play_preset(int p_preset, float p_scale);
	bool haptics_play_pattern(int p_id, const HapticPattern &p_pattern, float p_scale);
	void haptics_set_parameters(int p_id, float p_intensity_scale, float p_sharpness_offset);
	void haptics_stop(int p_id);
	void haptics_stop_all();
	bool is_low_power_mode() const;

	String get_model() const;
	String get_rate_url(int p_app_id) const;

	AppleEmbedded();
};

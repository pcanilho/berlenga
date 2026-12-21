/**************************************************************************/
/*  apple_embedded.mm                                                     */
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

#import "apple_embedded.h"

#include "core/input/haptic_pattern.h"
#include "core/input/haptics.h"
#include "core/object/class_db.h"
#import "drivers/apple_embedded/app_delegate_service.h"
#import "drivers/apple_embedded/godot_view_apple_embedded.h"
#import "drivers/apple_embedded/godot_view_controller.h"

#import <CoreHaptics/CoreHaptics.h>
#import <UIKit/UIKit.h>
#include <sys/sysctl.h>

void AppleEmbedded::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_rate_url", "app_id"), &AppleEmbedded::get_rate_url);
	ClassDB::bind_method(D_METHOD("supports_haptic_engine"), &AppleEmbedded::supports_haptic_engine);
	ClassDB::bind_method(D_METHOD("start_haptic_engine"), &AppleEmbedded::start_haptic_engine);
	ClassDB::bind_method(D_METHOD("stop_haptic_engine"), &AppleEmbedded::stop_haptic_engine);
}

bool AppleEmbedded::supports_haptic_engine() {
	return [CHHapticEngine capabilitiesForHardware].supportsHaptics;
}

CHHapticEngine *AppleEmbedded::get_haptic_engine_instance() {
	if (haptic_engine == nil && supports_haptic_engine()) {
		NSError *error = nil;
		CHHapticEngine *engine = [[CHHapticEngine alloc] initAndReturnError:&error];
		if (error || engine == nil) {
			NSLog(@"Could not initialize haptic engine: %@", error);
			return nil;
		}
		// Haptics only: the engine then does not depend on the game's audio session category.
		engine.playsHapticsOnly = YES;
		engine.autoShutdownEnabled = YES;
		haptic_players = [NSMutableDictionary dictionary];

		// Apple: after a stop for an external cause or a haptic server reset, players are invalid and the engine
		// must be started again. Both run on an internal queue; the engine's state is the main thread's.
		AppleEmbedded *self_ptr = this;
		engine.stoppedHandler = ^(CHHapticEngineStoppedReason reason) {
			dispatch_async(dispatch_get_main_queue(), ^{
				self_ptr->haptic_engine_running = false;
				[self_ptr->haptic_players removeAllObjects];
			});
		};
		engine.resetHandler = ^{
			dispatch_async(dispatch_get_main_queue(), ^{
				self_ptr->haptic_engine_running = false;
				[self_ptr->haptic_players removeAllObjects];
			});
		};
		haptic_engine = engine;
	}
	return haptic_engine;
}

bool AppleEmbedded::_ensure_haptic_engine_running() {
	CHHapticEngine *engine = get_haptic_engine_instance();
	if (engine == nil) {
		return false;
	}
	if (!haptic_engine_running) {
		NSError *error = nil;
		[engine startAndReturnError:&error];
		if (error) {
			// Expected while the app is in the background or the audio session is interrupted.
			print_verbose(vformat("Haptics: could not start the haptic engine: %s", String::utf8(error.localizedDescription.UTF8String)));
			return false;
		}
		haptic_engine_running = true;
	}
	return true;
}

void AppleEmbedded::vibrate_haptic_engine(float p_duration_seconds, float p_amplitude) {
	// Input.vibrate_handheld(): one continuous event, intensity only, as before.
	if (!_ensure_haptic_engine_running()) {
		return;
	}
	NSMutableArray<CHHapticEventParameter *> *params = [NSMutableArray array];
	if (p_amplitude >= 0.0f) {
		[params addObject:[[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:p_amplitude]];
	}
	CHHapticEvent *event = [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous parameters:params relativeTime:0 duration:p_duration_seconds];
	NSError *error = nil;
	CHHapticPattern *pattern = [[CHHapticPattern alloc] initWithEvents:@[ event ] parameters:@[] error:&error];
	id<CHHapticPatternPlayer> player = error ? nil : [haptic_engine createPlayerWithPattern:pattern error:&error];
	if (player) {
		[player startAtTime:CHHapticTimeImmediate error:&error];
	}
	if (error) {
		NSLog(@"Could not vibrate using haptic engine: %@", error);
	}
}

void AppleEmbedded::start_haptic_engine() {
	if (!supports_haptic_engine()) {
		return;
	}
	_ensure_haptic_engine_running();
}

void AppleEmbedded::stop_haptic_engine() {
	if (haptic_engine == nil) {
		return;
	}
	[haptic_players removeAllObjects];
	haptic_engine_running = false;
	[haptic_engine stopWithCompletionHandler:^(NSError *returnedError) {
		if (returnedError) {
			NSLog(@"Could not stop haptic engine: %@", returnedError);
		}
	}];
}

// Haptics backend.

uint32_t AppleEmbedded::haptics_get_capabilities() {
	if (!supports_haptic_engine()) {
		return 0;
	}
	return Haptics::CAPABILITY_VIBRATE | Haptics::CAPABILITY_AMPLITUDE | Haptics::CAPABILITY_TRANSIENTS | Haptics::CAPABILITY_SHARPNESS |
			Haptics::CAPABILITY_ENVELOPES | Haptics::CAPABILITY_PRESETS | Haptics::CAPABILITY_LIVE_PARAMETERS | Haptics::CAPABILITY_PATTERNS;
}

#ifdef IOS_ENABLED
void AppleEmbedded::_make_feedback_generators() {
	if (selection_generator != nil) {
		return;
	}
	const UIImpactFeedbackStyle styles[5] = { UIImpactFeedbackStyleLight, UIImpactFeedbackStyleMedium, UIImpactFeedbackStyleHeavy, UIImpactFeedbackStyleSoft, UIImpactFeedbackStyleRigid };
	UIView *view = GDTAppDelegateService.viewController.godotView;
	// init(style:) is deprecated in iOS 27; the view-based initialisers exist since iOS 17.5.
	if (@available(iOS 17.5, *)) {
		if (view) {
			for (int i = 0; i < 5; i++) {
				impact_generators[i] = [UIImpactFeedbackGenerator feedbackGeneratorWithStyle:styles[i] forView:view];
			}
			selection_generator = [UISelectionFeedbackGenerator feedbackGeneratorForView:view];
			notification_generator = [UINotificationFeedbackGenerator feedbackGeneratorForView:view];
			return;
		}
	}
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
	for (int i = 0; i < 5; i++) {
		impact_generators[i] = [[UIImpactFeedbackGenerator alloc] initWithStyle:styles[i]];
	}
	selection_generator = [[UISelectionFeedbackGenerator alloc] init];
	notification_generator = [[UINotificationFeedbackGenerator alloc] init];
#pragma clang diagnostic pop
}
#endif

void AppleEmbedded::haptics_prepare() {
#ifdef IOS_ENABLED
	_make_feedback_generators();
	for (int i = 0; i < 5; i++) {
		[impact_generators[i] prepare];
	}
	[selection_generator prepare];
	[notification_generator prepare];
#endif
	if (supports_haptic_engine()) {
		_ensure_haptic_engine_running();
	}
}

bool AppleEmbedded::haptics_play_preset(int p_preset, float p_scale) {
#ifdef IOS_ENABLED
	// UIKit's generators follow the user's System Haptics switch. Impacts take an intensity; selection and
	// notifications do not, so a scaled-down master intensity plays them as Core Haptics patterns instead.
	_make_feedback_generators();
	switch (p_preset) {
		case Haptics::PRESET_LIGHT:
		case Haptics::PRESET_MEDIUM:
		case Haptics::PRESET_HEAVY:
		case Haptics::PRESET_SOFT:
		case Haptics::PRESET_RIGID: {
			const int index = p_preset == Haptics::PRESET_SOFT ? 3 : (p_preset == Haptics::PRESET_RIGID ? 4 : p_preset - Haptics::PRESET_LIGHT);
			[impact_generators[index] impactOccurredWithIntensity:CLAMP(p_scale, 0.0f, 1.0f)];
			return true;
		}
		default:
			break;
	}
	if (p_scale >= 0.999f) {
		switch (p_preset) {
			case Haptics::PRESET_SELECTION:
				[selection_generator selectionChanged];
				return true;
			case Haptics::PRESET_SUCCESS:
				[notification_generator notificationOccurred:UINotificationFeedbackTypeSuccess];
				return true;
			case Haptics::PRESET_WARNING:
				[notification_generator notificationOccurred:UINotificationFeedbackTypeWarning];
				return true;
			case Haptics::PRESET_ERROR:
				[notification_generator notificationOccurred:UINotificationFeedbackTypeError];
				return true;
			default:
				break;
		}
	}
#endif
	Ref<HapticPattern> pattern = Haptics::get_singleton()->get_preset_pattern(Haptics::Preset(p_preset));
	return pattern.is_valid() && haptics_play_pattern(0, **pattern, p_scale);
}

static NSArray<CHHapticParameterCurve *> *_haptic_curves(CHHapticDynamicParameterID p_id, const PackedVector2Array &p_points) {
	// Split long curves into 16-point pieces that share their end points, the per-curve size Core Haptics
	// accepts in practice.
	NSMutableArray<CHHapticParameterCurve *> *curves = [NSMutableArray array];
	const int n = p_points.size();
	int start = 0;
	while (start < n) {
		const int end = MIN(n, start + 16);
		const float t0 = p_points[start].x;
		NSMutableArray<CHHapticParameterCurveControlPoint *> *pts = [NSMutableArray array];
		for (int i = start; i < end; i++) {
			[pts addObject:[[CHHapticParameterCurveControlPoint alloc] initWithRelativeTime:p_points[i].x - t0 value:p_points[i].y]];
		}
		[curves addObject:[[CHHapticParameterCurve alloc] initWithParameterID:p_id controlPoints:pts relativeTime:t0]];
		if (end == n) {
			break;
		}
		start = end - 1;
	}
	return curves;
}

bool AppleEmbedded::haptics_play_pattern(int p_id, const HapticPattern &p_pattern, float p_scale) {
	if (!_ensure_haptic_engine_running()) {
		return false;
	}
	NSMutableArray<CHHapticEvent *> *events = [NSMutableArray array];
	for (int i = 0; i < p_pattern.get_event_count(); i++) {
		const HapticPattern::Event &e = p_pattern.get_event(i);
		NSMutableArray<CHHapticEventParameter *> *params = [NSMutableArray array];
		[params addObject:[[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:CLAMP(e.intensity * p_scale, 0.0f, 1.0f)]];
		[params addObject:[[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticSharpness value:e.sharpness]];
		if (e.attack > 0.0f) {
			[params addObject:[[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDAttackTime value:e.attack]];
		}
		if (e.decay > 0.0f) {
			[params addObject:[[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDDecayTime value:e.decay]];
		}
		if (e.release > 0.0f) {
			[params addObject:[[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDReleaseTime value:e.release]];
		}
		if (!e.sustained) {
			[params addObject:[[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDSustained value:0.0f]];
		}
		if (e.type == HapticPattern::EVENT_TRANSIENT) {
			[events addObject:[[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticTransient parameters:params relativeTime:e.time]];
		} else {
			[events addObject:[[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous parameters:params relativeTime:e.time duration:e.duration]];
		}
	}
	NSMutableArray<CHHapticParameterCurve *> *curves = [NSMutableArray array];
	[curves addObjectsFromArray:_haptic_curves(CHHapticDynamicParameterIDHapticIntensityControl, p_pattern.get_intensity_curve())];
	[curves addObjectsFromArray:_haptic_curves(CHHapticDynamicParameterIDHapticSharpnessControl, p_pattern.get_sharpness_curve())];

	NSError *error = nil;
	CHHapticPattern *pattern = [[CHHapticPattern alloc] initWithEvents:events parameterCurves:curves error:&error];
	id<CHHapticAdvancedPatternPlayer> player = error ? nil : [haptic_engine createAdvancedPlayerWithPattern:pattern error:&error];
	if (player == nil || error) {
		ERR_PRINT(vformat("Haptics: could not build the pattern: %s", String::utf8(error.localizedDescription.UTF8String)));
		return false;
	}
	if (p_id > 0) {
		NSNumber *key = @(p_id);
		haptic_players[key] = player;
		NSMutableDictionary *players = haptic_players;
		player.completionHandler = ^(NSError *_Nullable completion_error) {
			dispatch_async(dispatch_get_main_queue(), ^{
				[players removeObjectForKey:key];
			});
		};
	}
	if (![player startAtTime:CHHapticTimeImmediate error:&error]) {
		if (p_id > 0) {
			[haptic_players removeObjectForKey:@(p_id)];
		}
		print_verbose(vformat("Haptics: could not start the pattern: %s", String::utf8(error.localizedDescription.UTF8String)));
		return false;
	}
	return true;
}

void AppleEmbedded::haptics_set_parameters(int p_id, float p_intensity_scale, float p_sharpness_offset) {
	id<CHHapticAdvancedPatternPlayer> player = haptic_players[@(p_id)];
	if (player == nil) {
		return;
	}
	NSArray<CHHapticDynamicParameter *> *params = @[
		[[CHHapticDynamicParameter alloc] initWithParameterID:CHHapticDynamicParameterIDHapticIntensityControl
														value:p_intensity_scale
												 relativeTime:0],
		[[CHHapticDynamicParameter alloc] initWithParameterID:CHHapticDynamicParameterIDHapticSharpnessControl
														value:p_sharpness_offset
												 relativeTime:0],
	];
	[player sendParameters:params atTime:CHHapticTimeImmediate error:nil];
}

void AppleEmbedded::haptics_stop(int p_id) {
	NSNumber *key = @(p_id);
	id<CHHapticAdvancedPatternPlayer> player = haptic_players[key];
	if (player != nil) {
		[player stopAtTime:CHHapticTimeImmediate error:nil];
		[haptic_players removeObjectForKey:key];
	}
}

void AppleEmbedded::haptics_stop_all() {
	for (id<CHHapticAdvancedPatternPlayer> player in haptic_players.allValues) {
		[player stopAtTime:CHHapticTimeImmediate error:nil];
	}
	[haptic_players removeAllObjects];
}

bool AppleEmbedded::is_low_power_mode() const {
	return [NSProcessInfo processInfo].lowPowerModeEnabled;
}

void AppleEmbedded::alert(const char *p_alert, const char *p_title) {
	NSString *title = [NSString stringWithUTF8String:p_title];
	NSString *message = [NSString stringWithUTF8String:p_alert];

	UIAlertController *alert = [UIAlertController alertControllerWithTitle:title message:message preferredStyle:UIAlertControllerStyleAlert];
	UIAlertAction *button = [UIAlertAction actionWithTitle:@"OK"
													 style:UIAlertActionStyleCancel
												   handler:^(id){
												   }];

	[alert addAction:button];

	[GDTAppDelegateService.viewController presentViewController:alert animated:YES completion:nil];
}

String AppleEmbedded::get_model() const {
	// [[UIDevice currentDevice] model] only returns "iPad" or "iPhone".
	size_t size;
	sysctlbyname("hw.machine", nullptr, &size, nullptr, 0);
	char *model = (char *)malloc(size);
	if (model == nullptr) {
		return "";
	}
	sysctlbyname("hw.machine", model, &size, nullptr, 0);
	NSString *platform = [NSString stringWithCString:model encoding:NSUTF8StringEncoding];
	free(model);
	const char *str = [platform UTF8String];
	return String::utf8(str != nullptr ? str : "");
}

String AppleEmbedded::get_rate_url(int p_app_id) const {
	String app_url_path = "itms-apps://itunes.apple.com/app/idAPP_ID";

	String ret = app_url_path.replace("APP_ID", String::num_int64(p_app_id));

	print_verbose(vformat("Returning rate url %s", ret));
	return ret;
}

AppleEmbedded::AppleEmbedded() {}

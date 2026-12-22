/**************************************************************************/
/*  app_delegate_service.mm                                               */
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

#import "app_delegate_service.h"

#include "core/config/project_settings.h"
#include "core/os/main_loop.h"
#include "core/os/os.h"
#import "drivers/apple_embedded/godot_view_apple_embedded.h"
#import "drivers/apple_embedded/godot_view_controller.h"
#import "drivers/apple_embedded/os_apple_embedded.h"
#import "drivers/coreaudio/audio_driver_coreaudio.h"
#include "main/main.h"
#include "servers/audio/audio_session.h"

#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioServices.h>

int gargc;
char **gargv;

extern int apple_embedded_main(int, char **);
extern void apple_embedded_finish();

@implementation GDTAppDelegateService

static GDTViewController *mainViewController = nil;

+ (GDTViewController *)viewController {
	return mainViewController;
}

+ (void)setViewController:(GDTViewController *)viewController {
	mainViewController = viewController;
}

- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)launchOptions {
	// TODO: might be required to make an early return, so app wouldn't crash because of timeout.
	// TODO: logo screen is not displayed while shaders are compiling
	// DummyViewController(Splash/LoadingViewController) -> setup -> GodotViewController

	// Fetch the command-line arguments from NSProcessInfo
	NSArray *arguments = [[NSProcessInfo processInfo] arguments];
	gargc = (int)[arguments count];
	gargv = (char **)malloc(sizeof(char *) * gargc);
	for (int i = 0; i < gargc; i++) {
		NSString *arg = arguments[i];
		gargv[i] = strdup([arg UTF8String]);
	}

	int err = apple_embedded_main(gargc, gargv);

	if (err != 0) {
		// bail, things did not go very well for us, should probably output a message on screen with our error code...
		exit(0);
		return NO;
	}

	NSNotificationCenter *center = [NSNotificationCenter defaultCenter];
	AVAudioSession *session = [AVAudioSession sharedInstance];
	BOOL lifecycle_notifications = NO;
#if defined(IOS_ENABLED) && defined(__IPHONE_27_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= __IPHONE_27_0
	// iOS 27 models interruptions as deactivation and resumption; the begin/end notification is deprecated
	// there because its end event can go missing (Apple, "Handling audio interruptions").
	if (@available(iOS 27.0, *)) {
		lifecycle_notifications = YES;
		[center addObserver:self selector:@selector(onAudioSessionDidBecomeInactive:) name:AVAudioSessionDidBecomeInactiveNotification object:session];
		[center addObserver:self selector:@selector(onAudioSessionResumptionRecommendation:) name:AVAudioSessionResumptionRecommendationNotification object:session];
	}
#endif
	if (!lifecycle_notifications) {
		[center addObserver:self selector:@selector(onAudioInterruption:) name:AVAudioSessionInterruptionNotification object:session];
	}
	[center addObserver:self selector:@selector(onAudioRouteChange:) name:AVAudioSessionRouteChangeNotification object:session];
	[center addObserver:self selector:@selector(onSilenceSecondaryAudioHint:) name:AVAudioSessionSilenceSecondaryAudioHintNotification object:session];
	[center addObserver:self selector:@selector(onMediaServicesReset:) name:AVAudioSessionMediaServicesWereResetNotification object:session];

	// Startup category from the project settings (AudioSession::Category has the same values).
	int sessionCategorySetting = GLOBAL_GET("audio/general/ios/session_category");
	uint32_t sessionOptions = bool(GLOBAL_GET("audio/general/ios/mix_with_others")) ? AudioSession::OPTION_MIX_WITH_OTHERS : 0;
	OS_AppleEmbedded::apply_audio_session_category(sessionCategorySetting, sessionOptions);
	if (AudioSession::get_singleton()) {
		AudioSession::get_singleton()->notify_category_applied(AudioSession::Category(CLAMP(sessionCategorySetting, 0, AudioSession::CATEGORY_MAX - 1)), sessionOptions);
		// The user's music may already be playing.
		if (session.secondaryAudioShouldBeSilencedHint) {
			AudioSession::get_singleton()->notify_secondary_audio_hint(true);
		}
	}

	return YES;
}

- (void)onAudioInterruption:(NSNotification *)notification {
	AudioSession *audio_session = AudioSession::get_singleton();
	const NSUInteger type = [notification.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue];
	if (type == AVAudioSessionInterruptionTypeBegan) {
		NSLog(@"Audio interruption began");
		OS_AppleEmbedded::get_singleton()->on_focus_out();
		if (audio_session) {
			audio_session->notify_interruption_began();
		}
	} else if (type == AVAudioSessionInterruptionTypeEnded) {
		NSLog(@"Audio interruption ended");
		const NSUInteger options = [notification.userInfo[AVAudioSessionInterruptionOptionKey] unsignedIntegerValue];
		OS_AppleEmbedded::get_singleton()->on_focus_in();
		if (audio_session) {
			audio_session->notify_interruption_ended((options & AVAudioSessionInterruptionOptionShouldResume) != 0);
		}
	}
}

#if defined(IOS_ENABLED) && defined(__IPHONE_27_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= __IPHONE_27_0
- (void)onAudioSessionDidBecomeInactive:(NSNotification *)notification API_AVAILABLE(ios(27.0)) {
	AVAudioSessionDeactivationContext *context = notification.userInfo[AVAudioSessionDeactivationContextKey];
	if (context == nil || context.source != AVAudioSessionDeactivationSourceSystem) {
		return; // The game deactivated its own session.
	}
	NSLog(@"Audio session deactivated by the system");
	OS_AppleEmbedded::get_singleton()->on_focus_out();
	if (AudioSession::get_singleton()) {
		AudioSession::get_singleton()->notify_interruption_began();
	}
}

- (void)onAudioSessionResumptionRecommendation:(NSNotification *)notification API_AVAILABLE(ios(27.0)) {
	AVAudioSessionResumptionContext *context = notification.userInfo[AVAudioSessionResumptionContextKey];
	const bool should_resume = context != nil && context.recommendation == AVAudioSessionResumptionRecommendationShouldResume;
	NSLog(@"Audio session resumption recommended: %d", should_resume);
	OS_AppleEmbedded::get_singleton()->on_focus_in();
	if (AudioSession::get_singleton()) {
		AudioSession::get_singleton()->notify_interruption_ended(should_resume);
	}
}
#endif

- (void)onAudioRouteChange:(NSNotification *)notification {
	AudioSession *audio_session = AudioSession::get_singleton();
	if (!audio_session) {
		return;
	}
	AudioSession::RouteChangeReason reason = AudioSession::ROUTE_CHANGE_OTHER;
	switch ([notification.userInfo[AVAudioSessionRouteChangeReasonKey] unsignedIntegerValue]) {
		case AVAudioSessionRouteChangeReasonNewDeviceAvailable:
			reason = AudioSession::ROUTE_CHANGE_NEW_DEVICE;
			break;
		case AVAudioSessionRouteChangeReasonOldDeviceUnavailable:
			reason = AudioSession::ROUTE_CHANGE_OLD_DEVICE_UNAVAILABLE;
			break;
		case AVAudioSessionRouteChangeReasonCategoryChange:
			reason = AudioSession::ROUTE_CHANGE_CATEGORY_CHANGE;
			break;
		case AVAudioSessionRouteChangeReasonOverride:
			reason = AudioSession::ROUTE_CHANGE_OVERRIDE;
			break;
		case AVAudioSessionRouteChangeReasonUnknown:
			reason = AudioSession::ROUTE_CHANGE_UNKNOWN;
			break;
		default:
			break;
	}
	audio_session->notify_route_changed(reason);
}

- (void)onSilenceSecondaryAudioHint:(NSNotification *)notification {
	if (AudioSession::get_singleton()) {
		const NSUInteger type = [notification.userInfo[AVAudioSessionSilenceSecondaryAudioHintTypeKey] unsignedIntegerValue];
		AudioSession::get_singleton()->notify_secondary_audio_hint(type == AVAudioSessionSilenceSecondaryAudioHintTypeBegin);
	}
}

- (void)onMediaServicesReset:(NSNotification *)notification {
	NSLog(@"Media services were reset");
	OS_AppleEmbedded::get_singleton()->on_media_services_reset();
}

- (void)applicationDidReceiveMemoryWarning:(UIApplication *)application {
	if (OS::get_singleton()->get_main_loop()) {
		OS::get_singleton()->get_main_loop()->notification(MainLoop::NOTIFICATION_OS_MEMORY_WARNING);
	}
}

- (void)applicationWillTerminate:(UIApplication *)application {
	apple_embedded_finish();
}

// When application goes to background (e.g. user switches to another app or presses Home),
// then applicationWillResignActive -> applicationDidEnterBackground are called.
// When user opens the inactive app again,
// applicationWillEnterForeground -> applicationDidBecomeActive are called.

// There are cases when applicationWillResignActive -> applicationDidBecomeActive
// sequence is called without the app going to background. For example, that happens
// if you open the app list without switching to another app or open/close the
// notification panel by swiping from the upper part of the screen.

- (void)sceneDidDisconnect:(UIScene *)scene API_AVAILABLE(ios(13.0), tvos(13.0), visionos(1.0)) {
	OS_AppleEmbedded::get_singleton()->on_focus_out();
}

- (void)sceneWillResignActive:(UIScene *)scene API_AVAILABLE(ios(13.0), tvos(13.0), visionos(1.0)) {
	OS_AppleEmbedded::get_singleton()->on_focus_out();
}

- (void)sceneDidBecomeActive:(UIScene *)scene API_AVAILABLE(ios(13.0), tvos(13.0), visionos(1.0)) {
	OS_AppleEmbedded::get_singleton()->on_focus_in();
}

- (void)sceneDidEnterBackground:(UIScene *)scene API_AVAILABLE(ios(13.0), tvos(13.0), visionos(1.0)) {
	OS_AppleEmbedded::get_singleton()->on_enter_background();
}

- (void)sceneWillEnterForeground:(UIScene *)scene API_AVAILABLE(ios(13.0), tvos(13.0), visionos(1.0)) {
	OS_AppleEmbedded::get_singleton()->on_exit_background();
}

- (void)applicationWillResignActive:(UIApplication *)application {
	OS_AppleEmbedded::get_singleton()->on_focus_out();
}

- (void)applicationDidBecomeActive:(UIApplication *)application {
	OS_AppleEmbedded::get_singleton()->on_focus_in();
}

- (void)applicationDidEnterBackground:(UIApplication *)application {
	OS_AppleEmbedded::get_singleton()->on_enter_background();
}

- (void)applicationWillEnterForeground:(UIApplication *)application {
	OS_AppleEmbedded::get_singleton()->on_exit_background();
}

- (void)dealloc {
	self.window = nil;
}

@end

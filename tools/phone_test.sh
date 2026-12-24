#!/usr/bin/env bash
# This file is part of Berlenga. Licensed under the Mozilla Public License 2.0 (see COPYRIGHT.txt).
#
# Runs a scene of docs/bench (SCENE, mobile_smoke by default) as an Android app, on a phone or on an emulator, or in the
# iPhone simulator, and brings its stills, its report (times, draws, triangles, memory) and its log back. Nothing in it
# belongs to one CI system.
#
#   tools/phone_test.sh export APK [scene arguments...]   the app, from an editor and an Android template
#   tools/phone_test.sh emulator [gpu mode]               makes and boots an emulator (needs /dev/kvm)
#   tools/phone_test.sh run APK OUT [seconds]             installs, runs and reads back from the one attached device
#   tools/phone_test.sh compare OUT SHOT...               the stills against this machine's, at the device's size
#   tools/phone_test.sh export-device DIR [scene arguments...]   app.apk and test.apk, for a lab's phones, which take a test
#                                                         app (misc/dist/phone_test/device) and no commands
#   tools/phone_test.sh run-device DIR OUT [seconds]      the same two on the one attached device
#   tools/phone_test.sh check OUT                         that a run ended well, by its log
#   tools/phone_test.sh export-ios DIR [scene arguments...]   an Xcode project (IOS_TEMPLATE: ios.zip)
#                                                         with a release template it is for a real iPhone and a person's
#                                                         hands: it says on the screen when it is done, and keeps its log
#   tools/phone_test.sh run-ios DIR OUT [seconds]         builds it and runs it in the iPhone simulator, on a Mac
#
# Environment: GODOT (the editor), ANDROID_TEMPLATE (android_debug.apk; for export-device android_release.apk), ANDROID_HOME (platform-tools,
# build-tools; emulator and IMAGE for "emulator"), JAVA_HOME.
# BAKE=1: the app carries its shaders, as a game should; needs a Vulkan driver (lavapipe does) and, without a screen, xvfb-run.
# A scene ends with "MOBILE_SMOKE done" or "PHONE_SCENE <name> PASS" (or FAIL or UNSUPPORTED, and why), saves user://<name>_<shot>.png and
# user://<name>_report.json, and prints no errors. <name> is its folder's, without "phone_".
# SCENE=phone_physx+phone_cloth: one app that plays them one after the other, for a lab that counts its tests.
# A scene that is not in docs/bench is a project of examples/ (SCENE=ship_harbour), as it ships and at its own speed;
# misc/dist/phone_test/example_times.gd, added to the app, times every stop of it and ends it. Scenes of docs/bench can
# follow it in the same app (SCENE=ship_harbour+phone_physx).
# --gpu-profile, --disable-vsync and --verbose among the scene arguments go to the engine: the GPU's time by pass
# (tools/phone_test_report.py), a GPU that has no reason to clock down between frames, and what the engine says of its choices.
# No --verbose on an emulator: it makes the engine name its Vulkan objects, and the Android 16 emulator's driver crashes on that
# (github.com/google/gfxstream/issues/199).
# The Mobile renderer through Metal, on an Apple Silicon Mac: tools/phone_test_mac.py.
# An emulator proves that the app starts, draws and fits in memory. Its times mean nothing.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
scene=${SCENE:-mobile_smoke}
app=dev.berlenga.phonetest
name=${scene#phone_}
[[ $scene != *+* ]] || name=${scene//phone_/}
IFS=+ read -ra scenes <<< "$scene"
IFS=+ read -ra names <<< "$name"
example=
[ -d "$root/docs/bench/${scenes[0]}" ] || [ ! -d "$root/examples/${scenes[0]}" ] || example=${scenes[0]}
# ends NAME: the line that ends a scene.
ends() {
	[ "$1" = mobile_smoke ] && echo "MOBILE_SMOKE done" || echo "PHONE_SCENE $1 (PASS|FAIL|UNSUPPORTED)"
}
end=$(ends "${name##*+}")
image=${IMAGE:-system-images;android-36;google_apis;x86_64}
adb=${ANDROID_HOME:-}/platform-tools/adb

die() {
	echo "phone_test: $*" >&2
	exit 1
}

full_path() {
	python3 -c 'import os, sys; print(os.path.abspath(sys.argv[1]))' "$1"
}

copy_example() {
	cp -r "$root/examples/$example/." "$1"
	cp "$root/misc/dist/phone_test/example_times.gd" "$1"
}

# join_scenes FOLDER: the scenes in folders of one project, with the first's settings. Each opens the next where it would
# quit. An example comes first, at the root, where its own paths hold.
join_scenes() {
	local i s next
	for i in "${!scenes[@]}"; do
		s=${scenes[$i]}
		next=${scenes[$((i + 1))]:-}
		if [ "$s" = "$example" ]; then
			copy_example "$1"
			sed -i.bak -E "s,get_tree\(\)\.quit\(.*\)\$,get_tree().change_scene_to_file(\"res://$next/main.tscn\")," "$1/example_times.gd"
			continue
		fi
		cp -r "$root/docs/bench/$s" "$1/$s"
		[ "$i" = 0 ] && sed "s,res://main.tscn,res://$s/main.tscn," "$1/$s/project.godot" > "$1/project.godot"
		# (Which physics engine: mobile_smoke, first in an app, names none.)
		if ! grep -q "^3d/physics_engine=" "$1/project.godot" && grep -q "^3d/physics_engine=" "$1/$s/project.godot"; then
			printf '\n[physics]\n\n%s\n' "$(grep "^3d/physics_engine=" "$1/$s/project.godot")" >> "$1/project.godot"
		fi
		rm "$1/$s/project.godot"
		sed -i.bak "s,\"res://,\"res://$s/," "$1/$s"/*.gd "$1/$s"/*.tscn
		[ -z "$next" ] || sed -i.bak -E "s,get_tree\(\)\.quit\(.*\)\$,get_tree().change_scene_to_file(\"res://$next/main.tscn\")," "$1/$s"/*.gd
		rm -f "$1/$s"/*.bak # (A Mac's sed only edits in place with one.)
	done
}

# do_project PLATFORM TEMPLATE FILE: exports the scene with GODOT, log in FILE.log. With KEYSTORE, a release build whose
# scene stops at its end where it would quit: the test app lives in its process.
do_project() {
	local platform=$1 template file work
	template=$(full_path "$2")
	file=$3
	shift 3
	mkdir -p "$(dirname "$file")"
	work=$(mktemp -d)
	if [ ${#scenes[@]} != 1 ]; then
		join_scenes "$work"
	elif [ -n "$example" ]; then
		copy_example "$work"
	else
		cp -r "$root/docs/bench/$scene/." "$work"
	fi
	cp "$root/misc/dist/phone_test/export_presets.cfg" "$work"
	cp "$root/main/app_icon.png" "$work/icon.png"
	[ -z "${KEYSTORE:-}" ] || find "$work" -name '*.gd' -exec sed -i.bak -E 's/get_tree\(\)\.quit\(.*\)$/get_tree().paused = true/' {} +
	if [ -n "${IOS_RELEASE:-}" ]; then
		find "$work" -name '*.gd' -exec sed -i.bak -E 's,get_tree\(\)\.quit\(.*\)$,get_tree().change_scene_to_file("res://phone_test_done.tscn"),' {} +
		cp "$root/misc/dist/phone_test/phone_test_done.tscn" "$work"
	fi
	python3 - "$work" "$platform" "$template" "$example" "${IOS_RELEASE:-}" "$*" <<-'EOF'
		import re, sys, zipfile
		work, platform, template, example, release, arguments = sys.argv[1:]
		for_engine = [a for a in arguments.split() if a in ("--gpu-profile", "--disable-vsync", "--verbose")]
		arguments = " ".join(([] if example else ["--fixed-fps 30"]) + for_engine + ["--"] + [a for a in arguments.split() if a not in for_engine])
		project = open(work + "/project.godot").read()
		project = project.replace("[application]\n", '[application]\n\nconfig/icon="res://icon.png"', 1)
		if "[rendering]\n" not in project:
		    project += "\n[rendering]\n"
		if "import_etc2_astc=true" not in project:
		    project = project.replace("[rendering]\n", "[rendering]\n\ntextures/vram_compression/import_etc2_astc=true\n", 1)
		if example:
		    project += '\n[autoload]\n\nExampleTimes="*res://example_times.gd"\n\n[phone_test]\n\nname="%s"\n' % example
		if release:
		    project += '\n[debug]\n\nfile_logging/enable_file_logging=true\n'
		open(work + "/project.godot", "w").write(project)
		options = {
		    "Android": '\n[preset.0.options]\n\ncustom_template/debug="%s"\ncustom_template/release="%s"\ncommand_line/extra_args="%s"\n' % (template, template, arguments),
		    "iOS": '\n[preset.1.options]\n\ncustom_template/%s="%s"\n' % ("release" if release else "debug", template),
		}[platform]
		header, options = options.strip("\n").split("\n\n", 1)
		presets = open(work + "/export_presets.cfg").read()
		if platform == "Android": # Only what the template has an engine for: a lab's has arm64, an emulator's x86_64.
		    engines = [f.split("/")[1] for f in zipfile.ZipFile(template).namelist() if f.endswith("/libgodot_android.so")]
		    presets = re.sub(r"(?m)^architectures/(\S+)=true$", lambda m: "architectures/%s=%s" % (m[1], "true" if m[1] in engines else "false"), presets)
		open(work + "/export_presets.cfg", "w").write(presets.replace(header + "\n", header + "\n\n" + options, 1))
	EOF
	local godot=("$GODOT" --headless)
	if [ -n "${BAKE:-}" ]; then
		# A headless editor bakes no shaders, and every shader a phone compiles makes its first launch slower. First each
		# scene plays for some frames, for the shaders that nodes and scripts write (--record-shaders).
		godot=("$GODOT" --audio-driver Dummy --rendering-driver vulkan --rendering-method mobile)
		[ -n "${DISPLAY:-}" ] || godot=(xvfb-run -a "${godot[@]}")
		"${godot[@]}" --path "$work" --import > "$file.record.log" 2>&1 || true
		local s
		for s in "${scenes[@]}"; do
			[ ${#scenes[@]} != 1 ] && [ "$s" != "$example" ] && s=res://$s/main.tscn || s=res://main.tscn
			timeout 600 "${godot[@]}" --path "$work" --resolution 320x180 --record-shaders --quit-after "${RECORD_FRAMES:-12}" "$s" >> "$file.record.log" 2>&1 || true
		done
		grep -E "^(Recorded|--record-shaders)" "$file.record.log" || echo "no shaders recorded: $file.record.log" >&2
	fi
	GODOT_ANDROID_KEYSTORE_RELEASE_PATH=${KEYSTORE:-} GODOT_ANDROID_KEYSTORE_RELEASE_USER=phone_test GODOT_ANDROID_KEYSTORE_RELEASE_PASSWORD=phone_test \
		"${godot[@]}" --path "$work" "--export-$([ -n "${KEYSTORE:-}${IOS_RELEASE:-}" ] && echo release || echo debug)" "$platform" "$file" > "$file.log" 2>&1 || true
	rm -rf "$work"
}

do_export() {
	local apk
	apk=$(full_path "$1")
	shift
	do_project Android "$ANDROID_TEMPLATE" "$apk" "$@"
	[ -s "$apk" ] || {
		tail -40 "$apk.log" >&2
		die "no app was exported"
	}
	echo "exported $apk ($(wc -c < "$apk") bytes)"
}

# (A lab installs both apps, and Android lets one into the other's process only with the same signature.)
do_export_device() {
	local dir test
	dir=$(full_path "$1")
	shift
	mkdir -p "$dir"
	KEYSTORE=$dir/phone_test.keystore
	rm -f "$KEYSTORE"
	keytool -genkeypair -keystore "$KEYSTORE" -alias phone_test -storepass phone_test -keypass phone_test -keyalg RSA \
		-keysize 2048 -validity 10000 -dname CN=phone_test 2> /dev/null
	do_export "$dir/app.apk" "$@"
	test=$root/misc/dist/phone_test/device
	"$root/platform/android/java/gradlew" -q -p "$test" assembleDebugAndroidTest > "$dir/test.log" 2>&1 || {
		tail -40 "$dir/test.log" >&2
		die "the test app was not built"
	}
	"$ANDROID_HOME/build-tools/36.1.0/apksigner" sign --ks "$KEYSTORE" --ks-pass pass:phone_test --out "$dir/test.apk" \
		"$test"/build/outputs/apk/androidTest/debug/*.apk
	rm -f "$KEYSTORE"
}

# The Xcode project, its scene arguments in Info.plist.
do_export_ios() {
	local dir
	dir=$(full_path "$1")
	shift
	unzip -l "$IOS_TEMPLATE" | grep -qE "libgodot\.ios\.debug\.xcframework/.*\.a$" || IOS_RELEASE=1
	do_project iOS "$IOS_TEMPLATE" "$dir/smoke.ipa"
	[ -d "$dir/smoke.xcodeproj" ] || {
		tail -40 "$dir/smoke.ipa.log" >&2
		die "no Xcode project was exported"
	}
	python3 - "$dir/smoke/smoke-Info.plist" "$example" "$@" <<-'EOF'
		import plistlib, sys
		path, example, arguments = sys.argv[1], sys.argv[2], sys.argv[3:]
		info = plistlib.load(open(path, "rb"))
		for_engine = [a for a in arguments if a in ("--gpu-profile", "--disable-vsync", "--verbose")]
		info["godot_cmdline"] = ([] if example else ["--fixed-fps", "30"]) + for_engine + ["--"] + [a for a in arguments if a not in for_engine]
		plistlib.dump(info, open(path, "wb"))
	EOF
	echo "exported $dir/smoke.xcodeproj"
}

# Builds the project, runs it in a new simulator and reads it back (needs a Mac with Xcode).
do_run_ios() {
	local dir=$1 out=$2 limit=${3:-900} phone data pid log memory finished=
	mkdir -p "$out"
	xcodebuild -project "$dir/smoke.xcodeproj" -scheme smoke -configuration Debug -sdk iphonesimulator \
		-destination "generic/platform=iOS Simulator" -derivedDataPath "$dir/build" ARCHS="$(uname -m)" \
		CODE_SIGNING_ALLOWED=NO > "$out/xcodebuild.log" 2>&1 || {
		grep -E "error:|Undefined|ld:" "$out/xcodebuild.log" | head -20 >&2
		die "Xcode did not build the app"
	}
	phone=$(xcrun simctl create phone_test "${IOS_DEVICE:-iPhone 17 Pro}")
	xcrun simctl boot "$phone"
	xcrun simctl bootstatus "$phone" > "$out/boot.log"
	xcrun simctl install "$phone" "$dir/build/Build/Products/Debug-iphonesimulator/smoke.app"
	# The engine writes to the system's log, and an iOS app does not end by itself: over when its report is written or
	# its last line is logged.
	xcrun simctl spawn "$phone" log stream --style compact --predicate 'process == "smoke"' > "$out/log.txt" 2>&1 &
	log=$!
	sleep 3
	xcrun simctl launch --console-pty "$phone" $app > "$out/console.txt" 2>&1 &
	pid=$!
	data=$(xcrun simctl get_app_container "$phone" $app data)
	SECONDS=0
	while [ $SECONDS -lt "$limit" ] && kill -0 $pid 2> /dev/null; do
		if [ -f "$data/Documents/${name}_report.json" ] || grep -qE "$end" "$out/log.txt"; then
			finished=1
			sleep 2
			break
		fi
		sleep 5
		memory=$(ps -axo rss=,comm= | awk '/smoke.app\/smoke/ && !n++ {print $1}')
		[ -z "$memory" ] || echo "$memory" >> "$out/memory.txt"
	done
	xcrun simctl io "$phone" screenshot "$out/screen.png" > /dev/null 2>&1 || true
	local seconds=$SECONDS
	kill $pid $log 2> /dev/null || true
	cp "$data"/Documents/"$name"_* "$out/" 2> /dev/null || true
	xcrun simctl delete "$phone" 2> /dev/null || true
	grep -E "MOBILE_SMOKE|PHONE_SCENE|ERROR|Metal|Vulkan" "$out/log.txt" | cut -c1-300 | head -60 || true
	[ ! -f "$out/memory.txt" ] || echo "most memory: $(sort -n "$out/memory.txt" | tail -1) KB"
	[ -n "$finished" ] || die "the app did not finish: stopped, or over $limit s"
	! grep -q "PHONE_SCENE $name FAIL" "$out/log.txt" || die "the scene failed"
	if grep -qE "(^|[ \]])(SHADER |SCRIPT |USER )?ERROR: " "$out/log.txt" "$out/console.txt"; then
		die "errors in the log"
	fi
	echo "finished in $seconds s"
}

do_emulator() {
	local gpu=${1:-swiftshader} tools
	export ANDROID_AVD_HOME=${ANDROID_AVD_HOME:-$HOME/.android/avd}
	mkdir -p "$ANDROID_AVD_HOME"
	tools=$(ls -d "$ANDROID_HOME"/cmdline-tools/*/bin | tail -1)
	echo no | "$tools/avdmanager" create avd --force --name phone_test --package "$image" --device pixel_6 > /dev/null
	# 640x360: every pixel is drawn by a processor here.
	cat >> "$ANDROID_AVD_HOME/phone_test.avd/config.ini" <<-EOF
		hw.lcd.width=360
		hw.lcd.height=640
		hw.lcd.density=160
		hw.ramSize=6144
		disk.dataPartition.size=4G
	EOF
	nohup "$ANDROID_HOME/emulator/emulator" -avd phone_test -no-window -no-audio -no-boot-anim -no-snapshot -no-metrics \
		-cores "$(nproc)" -gpu "$gpu" -verbose > "${EMULATOR_LOG:-emulator.log}" 2>&1 &
	timeout 600 "$adb" wait-for-device shell 'while [ "$(getprop sys.boot_completed)" != 1 ]; do sleep 2; done' ||
		die "the emulator did not boot"
	"$adb" shell settings put global window_animation_scale 0
	echo "booted: Android $("$adb" shell getprop ro.build.version.release), $("$adb" shell getprop ro.product.cpu.abilist)"
}

do_run() {
	local apk=$1 out=$2 limit=${3:-900} logger pid='' misses=0 f
	mkdir -p "$out"
	"$adb" uninstall $app > /dev/null 2>&1 || true
	"$adb" install -t "$apk" > "$out/install.log" 2>&1 || {
		cat "$out/install.log" >&2
		die "the app did not install"
	}
	"$adb" shell cmd gpu vkjson > "$out/vulkan.json" 2> /dev/null || true
	"$adb" logcat -c || true
	"$adb" logcat -v time > "$out/log.txt" &
	logger=$!
	"$adb" shell monkey -p $app -c android.intent.category.LAUNCHER 1 > /dev/null 2>&1
	SECONDS=0
	while [ $SECONDS -lt "$limit" ]; do
		sleep 5
		grep -qE "$end" "$out/log.txt" && break
		pid=$("$adb" shell pidof $app | tr -d '\r' || true)
		if [ -n "$pid" ]; then
			misses=0
			"$adb" shell dumpsys meminfo $app 2> /dev/null | grep -E "TOTAL PSS|TOTAL:" >> "$out/memory.txt" || true
		else
			misses=$((misses + 1))
			[ $misses -lt 4 ] || break
		fi
	done
	sleep 2
	"$adb" exec-out screencap -p > "$out/screen.png" || true
	kill $logger 2> /dev/null || true
	for f in $("$adb" shell run-as $app ls files 2> /dev/null | tr -d '\r' | grep -E "^(${name//+/|})_"); do
		"$adb" exec-out run-as $app cat "files/$f" > "$out/$f"
	done
	do_check "$out"
	echo "finished in $SECONDS s"
}

# What a lab does with the two apps, on the attached device.
do_run_device() {
	local dir=$1 out=$2 limit=${3:-900}
	mkdir -p "$out"
	# (Signed with another key than the last one, so that must go. A busy emulator can refuse once.)
	for _ in 1 2 3; do
		"$adb" shell pm path $app > /dev/null 2>&1 || break
		"$adb" uninstall $app >> "$out/install.log" 2>&1 || sleep 5
	done
	"$adb" install -t "$dir/app.apk" >> "$out/install.log" 2>&1 && "$adb" install -t "$dir/test.apk" >> "$out/install.log" 2>&1 || {
		cat "$out/install.log" >&2
		die "the apps did not install"
	}
	"$adb" shell am instrument -w -r -e name "$name" -e seconds "$limit" $app.test/androidx.test.runner.AndroidJUnitRunner | tee "$out/instrument.txt"
	"$adb" pull "/sdcard/Android/media/$app/phone_test/." "$out" > /dev/null || true
	do_check "$out"
	grep -q "^OK (1 test)" "$out/instrument.txt" || die "the test app failed"
}

# A run's log, memory.txt or heat.csv, in OUT.
do_check() {
	local out=$1 s
	grep -E "MOBILE_SMOKE|PHONE_SCENE|E/godot" "$out/log.txt" | cut -c1-300 | head -60 || true
	[ ! -f "$out/heat.csv" ] || cut -d, -f5 "$out/heat.csv" | grep -E "^[0-9]+$" > "$out/memory.txt" || true
	[ -f "$out/memory.txt" ] && echo "most memory: $(grep -oE '[0-9]+' "$out/memory.txt" | sort -n | tail -1) KB"
	grep -qE "$end" "$out/log.txt" || die "the app did not finish: stopped, or over its time"
	for s in "${names[@]}"; do
		grep -qE "$(ends "$s")" "$out/log.txt" || die "$s did not finish"
		! grep -q "PHONE_SCENE $s FAIL" "$out/log.txt" || die "$s failed"
	done
	# (A processor that plays the GPU can take over 10 s for a submission. The engine reports that as an error, with the
	# passes it was at; here the scene has ended by itself since. A lost device stops the engine.)
	if grep -E "E/godot *\([ 0-9]+\): ((SHADER|SCRIPT|USER) )?ERROR" "$out/log.txt" |
			grep -qvE "ERROR: (GPU wait: .* and the device was not lost|.*[Bb]readcrumb)"; then
		die "errors in the log"
	fi
}

do_compare() {
	local out=$1 size
	local also=()
	shift
	# mobile_smoke also saves the sky read back from the GPU, whatever its shots: SwiftShader's was black (24 Dec 2026).
	[ -f "$out/${scene}_skybake.png" ] && also=(skybake)
	size=$(python3 -c 'import json, sys; r = json.load(open(sys.argv[1])); print("%dx%d" % (r["width"], r["height"]))' "$out/${scene}_report.json")
	"$GODOT" --path "$root/docs/bench/$scene" --rendering-driver vulkan --rendering-method mobile --resolution "$size" \
		--fixed-fps 30 -- "--shots=$(IFS=,; echo "$*")" --measure "--out=$(realpath "$out")/desktop" > "$out/desktop.log" 2>&1
	python3 "$root/tools/mobile_smoke_compare.py" "$out/$scene" "$out/desktop" "$@" "${also[@]}" --min-psnr "${MIN_PSNR:-26}"
}

[ $# -ge 1 ] || die "a command is missing (see the head of this file)"
command=$1
shift
case $command in
	export | emulator | run | compare) "do_$command" "$@" ;;
	check) do_check "$@" ;;
	export-device) do_export_device "$@" ;;
	run-device) do_run_device "$@" ;;
	export-ios) do_export_ios "$@" ;;
	run-ios) do_run_ios "$@" ;;
	*) die "unknown command $command" ;;
esac

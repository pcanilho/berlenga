#!/usr/bin/env bash
# This file is part of Berlenga. Licensed under the Mozilla Public License 2.0 (see COPYRIGHT.txt).
#
# Runs docs/bench/mobile_smoke as an Android app, on a phone or on an emulator, and brings its stills, its report
# (times, draws, triangles, memory) and its log back. Nothing in it belongs to one CI system.
#
#   tools/phone_test.sh export APK [scene arguments...]   the app, from an editor and an Android template
#   tools/phone_test.sh emulator [gpu mode]               makes and boots an emulator (needs /dev/kvm)
#   tools/phone_test.sh run APK OUT [seconds]             installs, runs and reads back from the one attached device
#   tools/phone_test.sh compare OUT SHOT...               the stills against this machine's, at the device's size
#
# Environment: GODOT (the editor), ANDROID_TEMPLATE (android_debug.apk), ANDROID_HOME (platform-tools,
# build-tools; emulator and IMAGE for "emulator"), JAVA_HOME.
# An emulator proves that the app starts, draws and fits in memory. Its times mean nothing.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
app=dev.berlenga.mobilesmoke
image=${IMAGE:-system-images;android-36;google_apis;x86_64}
adb=${ANDROID_HOME:-}/platform-tools/adb

die() {
	echo "phone_test: $*" >&2
	exit 1
}

do_export() {
	local apk=$1 work
	shift
	apk=$(realpath -m "$apk")
	mkdir -p "$(dirname "$apk")"
	work=$(mktemp -d)
	cp -r "$root/docs/bench/mobile_smoke/." "$work"
	printf '\ntextures/vram_compression/import_etc2_astc=true\n' >> "$work/project.godot"
	printf 'custom_template/debug="%s"\ncommand_line/extra_args="--verbose --fixed-fps 30 -- %s"\n' \
		"$(realpath "$ANDROID_TEMPLATE")" "$*" >> "$work/export_presets.cfg"
	"$GODOT" --headless --path "$work" --export-debug Android "$apk" > "$apk.log" 2>&1 || true
	rm -rf "$work"
	[ -s "$apk" ] || {
		tail -40 "$apk.log" >&2
		die "no app was exported"
	}
	echo "exported $apk ($(stat -c %s "$apk") bytes)"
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
		grep -q "MOBILE_SMOKE done" "$out/log.txt" && break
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
	for f in $("$adb" shell run-as $app ls files 2> /dev/null | tr -d '\r' | grep '^mobile_smoke_'); do
		"$adb" exec-out run-as $app cat "files/$f" > "$out/$f"
	done
	grep -E "MOBILE_SMOKE|SHADER ERROR|USER ERROR| E godot" "$out/log.txt" | cut -c1-300 | head -60 || true
	[ -f "$out/memory.txt" ] && echo "most memory: $(grep -oE '[0-9]+' "$out/memory.txt" | sort -n | tail -1) KB"
	grep -q "MOBILE_SMOKE done" "$out/log.txt" || die "the app did not finish: stopped, or over $limit s"
	if grep -qE "SHADER ERROR| E godot *\([ 0-9]+\): (USER )?ERROR" "$out/log.txt"; then
		die "errors in the log"
	fi
	echo "finished in $SECONDS s"
}

do_compare() {
	local out=$1 size
	shift
	size=$(python3 -c 'import json, sys; r = json.load(open(sys.argv[1])); print("%dx%d" % (r["width"], r["height"]))' "$out/mobile_smoke_report.json")
	"$GODOT" --path "$root/docs/bench/mobile_smoke" --rendering-driver vulkan --rendering-method mobile --resolution "$size" \
		--fixed-fps 30 -- "--shots=$(IFS=,; echo "$*")" --measure "--out=$(realpath "$out")/desktop" > "$out/desktop.log" 2>&1
	python3 "$root/tools/mobile_smoke_compare.py" "$out/mobile_smoke" "$out/desktop" "$@" --min-psnr "${MIN_PSNR:-26}"
}

[ $# -ge 1 ] || die "export, emulator, run or compare (see the head of this file)"
command=$1
shift
case $command in
	export | emulator | run | compare) "do_$command" "$@" ;;
	*) die "unknown command $command" ;;
esac

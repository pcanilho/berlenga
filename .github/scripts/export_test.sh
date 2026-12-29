#!/bin/bash
# export_test.sh <dist dir> <version>: installs a release's own export templates the way its editor does
# (a folder named by the package's version.txt), exports a small game with them and runs it. Fails when the
# editor doesn't find its templates, as in v0.1.1, whose packages named another version.
set -eu
dist=$(realpath "$1") version=$2
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
export XDG_DATA_HOME=$work/data XDG_CONFIG_HOME=$work/config XDG_CACHE_HOME=$work/cache
templates=$XDG_DATA_HOME/godot/export_templates
mkdir -p "$templates" "$XDG_CONFIG_HOME" "$XDG_CACHE_HOME" "$work/game" "$work/out"

unzip -q "$dist/berlenga-linux-x86_64-$version.zip" -d "$work/editor"
editor=$(find "$work/editor" -name 'godot.linuxbsd.editor.x86_64' | head -1)
chmod +x "$editor"
# Every package names the folder its files go to: the same one for all of a precision.
for tpz in "$dist"/berlenga-export-templates*-"$version".tpz; do
  named=$(unzip -p "$tpz" templates/version.txt)
  case "$tpz" in *-double-*) wanted=$version.double ;; *) wanted=$version ;; esac
  [ "$named" = "$wanted" ] || { echo "::error::$(basename "$tpz") is for $named, not $wanted."; exit 1; }
done
# Flow (smoke and fire) in every Apple build: one that couldn't fetch Flow's shader headers built without it and passed.
has_flow() {  # has_flow <zip> <pattern of the binaries in it> <name>
  local binary found=""
  for binary in $(unzip -Z1 "$1" | grep -E "$2"); do
    found=1
    unzip -p "$1" "$binary" | grep -a -q NvFlow || { echo "::error::$3: $binary was built without Flow. Re-run its job."; exit 1; }
  done
  [ -n "$found" ] || { echo "::error::$3: no binary matches $2."; exit 1; }
  echo "$3 has Flow."
}
for platform in ios macos; do
  tpz=$dist/berlenga-export-templates-$platform-$version.tpz
  [ -f "$tpz" ] || continue
  unzip -p "$tpz" "templates/$platform.zip" > "$work/$platform.zip"
  has_flow "$work/$platform.zip" '(libgodot[.]a|/godot_macos_[a-z]+[.][a-z0-9_]+)$' "$(basename "$tpz")"
  rm "$work/$platform.zip"
done
for zip in "$dist"/berlenga-macos-*-"$version".zip; do
  [ ! -f "$zip" ] || has_flow "$zip" '[.]app/Contents/MacOS/[^/]+$' "$(basename "$zip")"
done
unzip -q "$dist/berlenga-export-templates-$version.tpz" -d "$work/tpz"
mv "$work/tpz/templates" "$templates/$(unzip -p "$dist/berlenga-export-templates-$version.tpz" templates/version.txt)"

cd "$work/game"
printf 'config_version=5\n[application]\nconfig/name="t"\nrun/main_scene="res://m.tscn"\n' > project.godot
printf 'extends Node\nfunc _ready():\n\tprint("EXPORTED GAME RUNS: ", OS.has_feature("template"))\n\tget_tree().quit()\n' > m.gd
printf '[gd_scene format=3]\n[ext_resource type="Script" path="res://m.gd" id="1"]\n[node name="M" type="Node"]\nscript = ExtResource("1")\n' > m.tscn
i=0
for platform in Linux "Windows Desktop"; do
  printf '[preset.%d]\nname="%s"\nplatform="%s"\nrunnable=true\nexport_filter="all_resources"\ninclude_filter=""\nexclude_filter=""\nexport_path=""\n[preset.%d.options]\nbinary_format/architecture="x86_64"\n' $i "$platform" "$platform" $i
  i=$((i + 1))
done > export_presets.cfg
export_game() {  # export_game <preset> <file>
  timeout 300 "$editor" --headless --path . --export-release "$1" "$work/out/$2" > "$work/log" 2>&1 && [ -s "$work/out/$2" ] ||
    { cat "$work/log"; echo "::error::The release's editor can't export for $1 with its own templates."; exit 1; }
}
timeout 300 "$editor" --headless --path . --import > /dev/null 2>&1 || true
export_game Linux game.x86_64
export_game "Windows Desktop" game.exe
timeout 60 "$work/out/game.x86_64" --headless | tee "$work/run"
grep -q "EXPORTED GAME RUNS: true" "$work/run"
echo "The editor of $version exports with its own templates."

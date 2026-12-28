#!/bin/bash
# Fetches what the Xcode project needs and Git doesn't hold: the engine's library, the app icon, the launch screen and the packed demo.
# Xcode Cloud runs it after every clone. On your own Mac, run it once before opening the project.
# The engine comes from the published release named in engine.txt; nothing here changes the Xcode project itself.
set -euo pipefail

scripts=$(cd "$(dirname "$0")" && pwd)
ios=$(dirname "$scripts")
demo=$(dirname "$ios")/ship_harbour
name=ship_harbour
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

pin() { # pin KEY FIELD: that word of KEY's line in engine.txt.
	local value
	value=$(awk -v key="$1" -v field="$2" '$1 == key { print $field }' "$scripts/engine.txt")
	if [ -z "$value" ]; then
		echo "error: engine.txt has no complete line for $1" >&2
		return 1
	fi
	echo "$value"
}

sha256() { if command -v shasum > /dev/null; then shasum -a 256 "$1"; else sha256sum "$1"; fi | cut -d ' ' -f 1; }

fetch() { # fetch KEY: downloads the release file named in engine.txt to $work/KEY.zip and checks it.
	local file sum tag
	file=$(pin "$1" 2)
	sum=$(pin "$1" 3)
	tag=$(pin tag 2)
	echo "Fetching $file"
	curl --fail --silent --show-error --location --retry 5 --retry-all-errors --retry-delay 5 \
		--output "$work/$1.zip" "https://github.com/pcanilho/berlenga/releases/download/$tag/$file"
	if [ "$(sha256 "$work/$1.zip")" != "$sum" ]; then
		echo "error: $file does not match the checksum in engine.txt" >&2
		exit 1
	fi
}

# GODOT and IOS_TEMPLATE take an editor and an ios.zip that are already there, for trying a build that isn't released.
if [ -n "${IOS_TEMPLATE:-}" ]; then
	template=$IOS_TEMPLATE
else
	fetch template
	unzip -q -j "$work/template.zip" '*ios.zip' -d "$work"
	template=$work/ios.zip
fi
test -f "$template"

if [ -n "${GODOT:-}" ]; then
	editor=$GODOT
else
	fetch editor
	unzip -q "$work/editor.zip" -d "$work/editor"
	app=$(find "$work/editor" -maxdepth 3 -name '*.app' | head -1)
	editor=$(find "$app/Contents/MacOS" -type f | head -1)
	chmod +x "$editor"
	xattr -cr "$app"
fi
"$editor" --headless --version

echo "Exporting the demo"
cp -R "$demo" "$work/demo"
rm -rf "$work/demo/.godot"
sed -i.bak "s|^\[preset\.0\.options\]\$|&\\
\\
custom_template/debug=\"$template\"\\
custom_template/release=\"$template\"|" "$work/demo/export_presets.cfg"
mkdir "$work/out"
# The first run makes the class names known. The editor may report faults in it that the second run doesn't have.
"$editor" --headless --path "$work/demo" --import > "$work/import.log" 2>&1 || true
"$editor" --headless --path "$work/demo" --export-release iOS "$work/out/$name.ipa" > "$work/export.log" 2>&1 || true
# An editor without a window can't make the phone's shaders. PCK takes a packed demo that already holds them (README.md).
if [ -n "${PCK:-}" ]; then
	cp "$PCK" "$work/out/$name.pck"
fi

for made in "$name.pck" "$name.xcframework" MoltenVK.xcframework "$name/Images.xcassets" "$name/Launch Screen.storyboard"; do
	if [ ! -e "$work/out/$made" ]; then
		echo "error: the export made no $made" >&2
		tail -40 "$work/import.log" "$work/export.log" >&2
		exit 1
	fi
	rm -rf "${ios:?}/$made"
	mv "$work/out/$made" "$ios/$made"
done
grep -E '^(ERROR|SCRIPT ERROR)' "$work/export.log" >&2 || true
if grep -qE 'SCRIPT ERROR|Parse Error' "$work/export.log"; then
	echo "error: the demo's scripts don't compile with this engine" >&2
	exit 1
fi
echo "Ready: $(du -sh "$ios" | cut -f 1) in $ios"

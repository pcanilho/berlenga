#!/usr/bin/env bash
# Editor screenshots for the site: shots.sh <shot> <focus x> <focus y> <focus z> <distance> <pitch> <yaw> [godot args...]
# Writes the editor's view state for world.tscn (where the 3D view looks), then runs shots.gd in the editor under Xvfb.
# RES=1280x720 sizes the window (lavapipe frames cost by the pixel).
# Needs the CC0 art (docs/bench/landscape/fetch_art.sh) linked as art/terrain_layers and art/trees_scans.
set -euo pipefail
cd "$(dirname "$0")"
SHOT=$1; FX=$2; FY=$3; FZ=$4; DIST=$5; PITCH=$6; YAW=$7; shift 7
G=${GODOT:-godot}
SCENE=${SCENE:-world.tscn} # sun.tscn: a bare plane, for tools that need no generated world
MD5=$(printf '%s' "res://$SCENE" | md5sum | cut -d' ' -f1)
mkdir -p .godot/editor
cat > ".godot/editor/$SCENE-editstate-$MD5.cfg" <<CFG
[editor_states]

3D={
"show_grid": false,
"show_origin": false,
"viewport_mode": 1,
"viewports": [{
"position": Vector3($FX, $FY, $FZ),
"distance": $DIST,
"x_rotation": $PITCH,
"y_rotation": $YAW,
"orthogonal": false
}]
}
CFG
VK_ICD_FILENAMES=${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json} xvfb-run -a -s "-screen 0 ${RES:-1920x1080}x24" \
	"$G" ${GODOT_ARGS:-} --audio-driver Dummy --path . --editor "$SCENE" --resolution ${RES:-1920x1080} --position 0,0 -- --shot="$SHOT" --scene="$SCENE" "$@"

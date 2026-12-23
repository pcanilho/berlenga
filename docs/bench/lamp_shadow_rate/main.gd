# Lamp shadow update rate bench: godot --path docs/bench/lamp_shadow_rate -- --dist=90 --fov=8
extends Node3D
# Lamps with a moving caster each; a camera at --dist m with --fov degrees looks at the first lamp.
# Prints shadow draw calls per frame over 24 frames: a lamp that skips frames shows as a pattern.
# Cached lamp shadows on the Mobile renderer (docs/ideas/mobile-shadow-caching.md), with --rendering-method mobile:
#   --cached=0|1          rendering/lights_and_shadows/mobile/cached_shadows (the setting's default, 1)
#   --mobile-restore=pass|copy  rendering/lights_and_shadows/mobile/cached_shadow_restore (pass)
#   --spot=1              spot lights looking down instead of omni lights (cube shadows)
#   --still=N             still boxes round each lamp (0), the casters a cache keeps
#   --out=FILE.png        the last frame saved (run with --fixed-fps so frames repeat)
#   --warm=N              frames before the 24 counted (16); placed casters count as moving for 90 frames, so 100 to
#                         see a cache keep its still casters
var movers := []
func _ready():
	var dist := 90.0
	var fov := 8.0
	var spot := false
	var still := 0
	var out := ""
	var warm := 16
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--dist="): dist = float(a.substr(7))
		if a.begins_with("--fov="): fov = float(a.substr(6))
		if a.begins_with("--cached="): ProjectSettings.set_setting("rendering/lights_and_shadows/mobile/cached_shadows", a.substr(9) != "0")
		if a.begins_with("--mobile-restore="): ProjectSettings.set_setting("rendering/lights_and_shadows/mobile/cached_shadow_restore", 1 if a.substr(17) == "copy" else 0)
		if a.begins_with("--spot="): spot = a.substr(7) != "0"
		if a.begins_with("--still="): still = int(a.substr(8))
		if a.begins_with("--out="): out = a.substr(6)
		if a.begins_with("--warm="): warm = int(a.substr(7))
	var floor_mi := MeshInstance3D.new(); var pm := PlaneMesh.new(); pm.size = Vector2(60, 60); floor_mi.mesh = pm; add_child(floor_mi)
	for i in 3:
		var l: Light3D
		if spot:
			var s := SpotLight3D.new(); s.spot_range = 10.0; s.spot_angle = 60.0; s.rotation_degrees = Vector3(-90, 0, 0); l = s
		else:
			var o := OmniLight3D.new(); o.omni_range = 10.0; l = o
		l.position = Vector3(i * 8.0, 4, 0); l.shadow_enabled = true; add_child(l)
		var m := MeshInstance3D.new(); m.mesh = BoxMesh.new(); m.position = Vector3(i * 8.0, 1, 0); add_child(m); movers.append(m)
		for k in still:
			var b := MeshInstance3D.new(); var bm := BoxMesh.new(); bm.size = Vector3(0.4, 0.8 + 0.1 * (k % 5), 0.4); b.mesh = bm
			var a := TAU * k / float(still)
			b.position = Vector3(i * 8.0 + cos(a) * (1.5 + 0.2 * (k % 7)), bm.size.y * 0.5, sin(a) * (1.5 + 0.2 * (k % 7))); add_child(b)
	var cam := Camera3D.new(); cam.fov = fov; cam.far = 500.0; add_child(cam)
	cam.look_at_from_position(Vector3(0, 6, dist), Vector3(0, 2, 0))
	var line := ""
	for f in warm + 24:
		await RenderingServer.frame_post_draw
		if f >= warm:
			line += "%d " % get_viewport().get_render_info(Viewport.RENDER_INFO_TYPE_SHADOW, Viewport.RENDER_INFO_DRAW_CALLS_IN_FRAME)
	print("LAMP_SHADOW_DRAWS dist=%s fov=%s: %s" % [dist, fov, line])
	if out != "":
		get_viewport().get_texture().get_image().save_png(out)
	get_tree().quit()
func _process(_d):
	for m in movers:
		m.position.x += 0.05

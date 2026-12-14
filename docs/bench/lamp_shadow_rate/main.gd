# Lamp shadow update rate bench: godot --path docs/bench/lamp_shadow_rate -- --dist=90 --fov=8
extends Node3D
# Lamps with a moving caster each; a camera at --dist m with --fov degrees looks at the first lamp.
# Prints shadow draw calls per frame over 24 frames: a lamp that skips frames shows as a pattern.
var movers := []
func _ready():
	var dist := 90.0
	var fov := 8.0
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--dist="): dist = float(a.substr(7))
		if a.begins_with("--fov="): fov = float(a.substr(6))
	var floor_mi := MeshInstance3D.new(); var pm := PlaneMesh.new(); pm.size = Vector2(60, 60); floor_mi.mesh = pm; add_child(floor_mi)
	for i in 3:
		var l := OmniLight3D.new(); l.position = Vector3(i * 8.0, 4, 0); l.omni_range = 10.0; l.shadow_enabled = true; add_child(l)
		var m := MeshInstance3D.new(); m.mesh = BoxMesh.new(); m.position = Vector3(i * 8.0, 1, 0); add_child(m); movers.append(m)
	var cam := Camera3D.new(); cam.fov = fov; cam.far = 500.0; add_child(cam)
	cam.look_at_from_position(Vector3(0, 6, dist), Vector3(0, 2, 0))
	var line := ""
	for f in 40:
		await RenderingServer.frame_post_draw
		if f >= 16:
			line += "%d " % get_viewport().get_render_info(Viewport.RENDER_INFO_TYPE_SHADOW, Viewport.RENDER_INFO_DRAW_CALLS_IN_FRAME)
	print("LAMP_SHADOW_DRAWS dist=%s fov=%s: %s" % [dist, fov, line])
	get_tree().quit()
func _process(_d):
	for m in movers:
		m.position.x += 0.05

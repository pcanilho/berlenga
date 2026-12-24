extends Node3D
## A camera sliding and turning past near posts, trees (MultiMesh records, culled on the GPU) shading the ground far
## behind them: each frame uncovers ground the last did not see. The two far cascades are kept every other frame, their
## casters culled to what the camera saw when they were drawn, so a frame that uncovers more than the cull allowed for
## has light where a tree's shadow falls.
##
##   godot --path docs/bench/kept_cascade_cull --fixed-fps 60 -- [--move=0.1] [--turn=0.5] [--frames=40] [--kept]
##
## Draws every camera step twice, the kept cascades' cull on and off, and prints the pixels that differ and the shadow
## triangles sent a frame, before the GPU's culling: how many cascades were drawn.

## --kept: the far cascades drawn every frame against every other frame, for casters missing in both of the above.

const KEPT := "rendering/lights_and_shadows/directional_shadow/far_cascades_every_other_frame"
const SETTING := "rendering/lights_and_shadows/directional_shadow/cull_hidden_casters_kept_cascades"

var move := 0.1 # metres a frame
var turn := 0.0 # degrees a frame
var frames := 40
var setting := SETTING
var out := ""
var cam := Camera3D.new()
var sent := {}


func _multimesh(p_mesh: Mesh, p_count: int, p_near: float, p_far: float, p_spread: float, p_height: float, p_seed: int) -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = p_seed
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = p_mesh
	mm.instance_count = p_count
	for i in p_count:
		var z := -lerpf(p_near, p_far, rng.randf())
		mm.set_instance_transform(i, Transform3D(Basis(Vector3.UP, rng.randf() * TAU), Vector3(rng.randf_range(-p_spread, p_spread), p_height, z)))
	var node := MultiMeshInstance3D.new()
	node.multimesh = mm
	add_child(node)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--move="):
			move = float(a.substr(7))
		elif a.begins_with("--turn="):
			turn = float(a.substr(7))
		elif a.begins_with("--frames="):
			frames = int(a.substr(9))
		elif a == "--kept":
			setting = KEPT
		elif a.begins_with("--out="):
			out = a.substr(6)
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(600, 600)
	ground.mesh = plane
	add_child(ground)
	var crown := SphereMesh.new()
	crown.radius = 1.2
	crown.height = 2.4
	crown.radial_segments = 48
	crown.rings = 32
	_multimesh(crown, 1500, 25.0, 200.0, 120.0, 4.0, 1)
	# Posts a metre or two from the camera's path, wide enough to hide a good part of what lies behind.
	var post := BoxMesh.new()
	post.size = Vector3(0.25, 4.0, 0.25)
	for i in 60:
		var p := MeshInstance3D.new()
		p.mesh = post
		p.position = Vector3(-15.0 + i * 0.6, 2.0, -1.0 - 0.7 * float(i % 3))
		add_child(p)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-38, 60, 0)
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 200.0
	add_child(sun)
	var we := WorldEnvironment.new()
	we.environment = Environment.new()
	we.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	we.environment.ambient_light_color = Color(0.3, 0.3, 0.35)
	add_child(we)
	cam.fov = 60
	add_child(cam)
	_run()


func _pose(p_i: int) -> void:
	cam.position = Vector3(-5.0 + p_i * move, 2.2, 0.0)
	cam.rotation_degrees = Vector3(-4.0, p_i * turn, 0.0)


func _pass(p_on: bool) -> Array:
	ProjectSettings.set_setting(setting, p_on)
	_pose(0)
	for i in 8:
		await RenderingServer.frame_post_draw
	# The same steps on the same parity of frames in both passes.
	if Engine.get_frames_drawn() & 1:
		await RenderingServer.frame_post_draw
	var images := []
	var sum := 0
	for i in frames:
		_pose(i)
		await RenderingServer.frame_post_draw
		images.append(get_viewport().get_texture().get_image())
		sum += RenderingServer.viewport_get_render_info(get_viewport().get_viewport_rid(), RenderingServer.VIEWPORT_RENDER_INFO_TYPE_SHADOW, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME)
	sent[p_on] = float(sum) / frames
	return images


func _run() -> void:
	var off: Array = await _pass(false)
	var on: Array = await _pass(true)
	var worst := 0
	var total := 0
	for i in frames:
		var a: PackedByteArray = off[i].get_data()
		var b: PackedByteArray = on[i].get_data()
		var n := 0
		var deep := 0
		if a != b:
			var bpp: int = a.size() / (off[i].get_width() * off[i].get_height())
			for k in range(0, a.size(), bpp):
				var d := maxi(absi(a[k] - b[k]), maxi(absi(a[k + 1] - b[k + 1]), absi(a[k + 2] - b[k + 2])))
				if d > 0:
					n += 1
					deep = maxi(deep, d)
		print("KEPT_CASCADE_CULL step %d: %d px differ, at most %d/255" % [i, n, deep])
		if n > worst and not out.is_empty():
			off[i].save_png(out + "_off.png")
			on[i].save_png(out + "_on.png")
		worst = maxi(worst, n)
		total += n
	print("KEPT_CASCADE_CULL move %.2f m turn %.2f deg a frame: %d px differ over %d frames, worst frame %d" % [move, turn, total, frames, worst])
	print("KEPT_CASCADE_CULL million shadow triangles a frame: %.1f off, %.1f on" % [sent[false] * 1e-6, sent[true] * 1e-6])
	get_tree().quit(0 if total == 0 else 1)

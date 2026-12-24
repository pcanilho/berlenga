# Sun shadow casters whose shadow nobody sees (docs/ideas/mobile-shadow-receivers.md): MultiMesh fields of swaying poles
# and still blocks on hills under a sun with four cascades, seen from a camera that walks and turns. The walk is drawn
# three times over: with directional_shadow/cull_hidden_casters, without it, and without it again. The first two must show
# the same frames, as far as the last two do.
#
#   godot --path docs/bench/shadow_receivers --rendering-driver vulkan --rendering-method mobile --fixed-fps 30 -- [options]
#     --frames=N        frames of the walk (48), --every=N every Nth is compared (6)
#     --speed=M         metres walked a frame (0.12), --turn=DEG turned a frame (0.6)
#     --sun=DEG         the sun's height (25)
#     --look=DEG        the camera's pitch (-6)
#     --ortho           an orthographic camera, --msaa 4x MSAA
#     --fog             volumetric fog, --soft a sun 2 degrees wide, --glass a pane before the sky and the ground
#     --set=NAME:VALUE  a project setting
#     --out=PREFIX      saves the frames compared (PREFIX_walk_frame.png)
# Prints PASS or FAIL and quits. BERLENGA_MM_CULL_STATS=1 prints what each frame drew.
extends Node3D

var opts := {"frames": "48", "every": "6", "speed": "0.12", "turn": "0.6", "sun": "25", "look": "-6"}
var camera := Camera3D.new()
var sway: ShaderMaterial


func _height(x: float, z: float) -> float:
	return 3.0 * sin(x * 0.045) * cos(z * 0.038) + 1.2 * sin(x * 0.11 + z * 0.07)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		if kv[0] == "set":
			ProjectSettings.set_setting(kv[1].get_slice(":", 0), str_to_var(kv[1].get_slice(":", 1)))
			continue
		opts[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var ground := SurfaceTool.new()
	ground.begin(Mesh.PRIMITIVE_TRIANGLES)
	const N := 100
	const STEP := 4.0
	for j in N + 1:
		for i in N + 1:
			var x := (i - N * 0.5) * STEP
			var z := (j - N * 0.5) * STEP
			ground.add_vertex(Vector3(x, _height(x, z), z))
	for j in N:
		for i in N:
			var k := j * (N + 1) + i
			for v: int in [k, k + 1, k + N + 1, k + 1, k + N + 2, k + N + 1]:
				ground.add_index(v)
	ground.generate_normals()
	var grey := StandardMaterial3D.new()
	grey.albedo_color = Color(0.6, 0.6, 0.55)
	ground.set_material(grey)
	var land := MeshInstance3D.new()
	land.mesh = ground.commit()
	add_child(land)

	sway = ShaderMaterial.new()
	sway.shader = Shader.new()
	# TIME makes it a caster that moves; the sway itself goes by the walk's frame, so that every walk is the same.
	sway.shader.code = "shader_type spatial;
uniform float phase;
void vertex() {
	VERTEX.x += sin(phase + float(INSTANCE_ID)) * 0.15 * max(VERTEX.y, 0.0) + TIME * 0.0;
}
void fragment() {
	ALBEDO = vec3(0.35, 0.5, 0.2);
}
"
	var pole := CylinderMesh.new()
	pole.top_radius = 0.02
	pole.bottom_radius = 0.12
	pole.height = 3.0
	pole.radial_segments = 6
	pole.rings = 3
	pole.material = sway
	var block := BoxMesh.new()
	block.size = Vector3(1.2, 1.6, 1.0)
	block.material = grey
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	# Fields 50 m wide, as a planted world has them: each holds casters in and out of view.
	for fz in 8:
		for fx in 8:
			for kind in 2:
				var mm := MultiMesh.new()
				mm.transform_format = MultiMesh.TRANSFORM_3D
				mm.mesh = pole if kind == 0 else block
				mm.instance_count = 260 if kind == 0 else 70
				for i in mm.instance_count:
					var x := (fx - 4 + rng.randf()) * 50.0
					var z := (fz - 4 + rng.randf()) * 50.0
					mm.set_instance_transform(i, Transform3D(Basis(Vector3.UP, rng.randf() * TAU), Vector3(x, _height(x, z) + (1.4 if kind == 0 else 0.6), z)))
				var field := MultiMeshInstance3D.new()
				field.multimesh = mm
				field.extra_cull_margin = 1.0
				add_child(field)

	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 160.0
	sun.directional_shadow_blend_splits = true
	sun.rotation_degrees = Vector3(-float(opts.sun), 215.0, 0.0)
	if opts.has("soft"):
		sun.light_angular_distance = 2.0
	add_child(sun)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.5, 0.65, 0.85)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.3, 0.35, 0.4)
	if opts.has("fog"):
		env.environment.volumetric_fog_enabled = true
		env.environment.volumetric_fog_density = 0.02
		env.environment.volumetric_fog_temporal_reprojection_enabled = false
	add_child(env)
	if opts.has("glass"):
		var glass := StandardMaterial3D.new()
		glass.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		glass.albedo_color = Color(0.9, 0.95, 1.0, 0.6)
		var pane := MeshInstance3D.new()
		pane.mesh = QuadMesh.new()
		pane.mesh.size = Vector2(40.0, 30.0)
		pane.mesh.material = glass
		pane.position = Vector3(0.0, 14.0, -30.0)
		pane.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		add_child(pane)
	camera.fov = 60.0
	camera.far = 400.0
	if opts.has("ortho"):
		camera.set_orthogonal(24.0, 0.05, 400.0)
	if opts.has("msaa"):
		get_viewport().msaa_3d = Viewport.MSAA_4X
	add_child(camera)
	_run()


func _pose(p_frame: int) -> void:
	var f := maxi(p_frame, 0)
	sway.set_shader_parameter("phase", f * 0.21)
	var turned := deg_to_rad(float(opts.turn)) * f
	var p := Vector3(0.0, 0.0, 10.0) + Vector3(sin(turned * 0.5), 0.0, -cos(turned * 0.5)) * float(opts.speed) * f
	p.y = _height(p.x, p.z) + 1.7
	camera.position = p
	camera.rotation = Vector3(deg_to_rad(float(opts.look)), -turned, 0.0)


func _run() -> void:
	var frames := int(opts.frames)
	var walks: Array[Dictionary] = [{}, {}, {}]
	for walk in 3:
		ProjectSettings.set_setting("rendering/lights_and_shadows/directional_shadow/cull_hidden_casters", walk == 0)
		# The far cascades are kept for up to four frames, so each walk starts on the same turn, with some to settle.
		for frame in range(-12, frames):
			_pose(frame)
			await RenderingServer.frame_post_draw
			if frame < 0 or frame % int(opts.every) != 0:
				continue
			var image := get_viewport().get_texture().get_image()
			image.convert(Image.FORMAT_RGB8)
			walks[walk][frame] = image
			if opts.has("out"):
				image.save_png("%s_%d_%d.png" % [opts.out, walk, frame])
	var culled := _apart(walks[0], walks[1])
	var control := _apart(walks[2], walks[1])
	print("SHADOW_RECEIVERS %d frames compared: %d pixels differ with the casters left out, at most by %d of 255; between two walks with all of them %d, at most by %d" % [walks[0].size(), culled.x, culled.y, control.x, control.y])
	# A pixel a frame may flicker on an edge between any two walks on Forward+; a lost shadow is far more.
	print("PASS" if culled.x <= maxi(control.x * 2, walks[0].size()) else "FAIL")
	get_tree().quit()


# How many pixels differ over all frames, and the largest difference.
func _apart(p_a: Dictionary, p_b: Dictionary) -> Vector2i:
	var result := Vector2i()
	for frame: int in p_a:
		var a: PackedByteArray = p_a[frame].get_data()
		var b: PackedByteArray = p_b[frame].get_data()
		if a == b:
			continue
		for i in range(0, a.size(), 3):
			var d := maxi(absi(a[i] - b[i]), maxi(absi(a[i + 1] - b[i + 1]), absi(a[i + 2] - b[i + 2])))
			if d > 0:
				result.x += 1
				result.y = maxi(result.y, d)
	return result

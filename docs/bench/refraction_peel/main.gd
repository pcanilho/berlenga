extends Node3D
# Two-layer refraction (render_forward_clustered.cpp, _render_refraction_second_layer): a stream of water in front of a
# pool, both refracting the screen, over a textured floor, among many transparent surfaces that do not read the
# screen (smoke-like blended quads). Times frames and shoots a still for byte comparison between builds.
#
#   godot --path docs/bench/refraction_peel --rendering-driver vulkan -- [options]
#     --quads=N    blended quads that do not read the screen (3000)
#     --frames=N   frames timed (60), after --settle=N (30)
#     --out=FILE   still (refraction_peel.png)

var args := {}


func _log(s: String) -> void:
	print("[refraction_peel] ", s)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	_run.call_deferred()


const WATER := """shader_type spatial;
render_mode blend_mix, cull_back;
uniform sampler2D screen : hint_screen_texture, filter_linear_mipmap;
uniform vec3 tint = vec3(0.2, 0.45, 0.5);
void fragment() {
	vec2 w = vec2(sin(UV.y * 40.0), cos(UV.x * 35.0)) * 0.012;
	vec3 behind = textureLod(screen, SCREEN_UV + w, 1.0).rgb;
	ALBEDO = vec3(0.0);
	EMISSION = mix(behind, tint, 0.25);
	ROUGHNESS = 0.05;
	ALPHA = 0.9;
}
"""


func _run() -> void:
	var quads := int(args.get("quads", "3000"))
	var frames := int(args.get("frames", "60"))
	var settle := int(args.get("settle", "30"))

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-45, 35, 0)
	add_child(sun)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.45, 0.55, 0.7)
	add_child(env)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 6, 14)
	add_child(cam)
	cam.look_at(Vector3(0, 0, 0))

	# Floor with a checker, so refraction offsets show.
	var floor_mat := StandardMaterial3D.new()
	var img := Image.create(64, 64, false, Image.FORMAT_RGB8)
	for y in 64:
		for x in 64:
			img.set_pixel(x, y, Color(0.8, 0.7, 0.5) if ((x / 8 + y / 8) % 2) == 0 else Color(0.3, 0.25, 0.2))
	floor_mat.albedo_texture = ImageTexture.create_from_image(img)
	floor_mat.uv1_scale = Vector3(4, 4, 1)
	var floor_mesh := PlaneMesh.new()
	floor_mesh.size = Vector2(40, 40)
	var floor := MeshInstance3D.new()
	floor.mesh = floor_mesh
	floor.material_override = floor_mat
	add_child(floor)

	# The pool, and a stream in front of it: two screen-reading layers.
	var water := Shader.new()
	water.code = WATER
	for spec in [[Vector3(0, 0.3, -2), Vector2(16, 8)], [Vector3(0, 1.6, 3), Vector2(3, 6)]]:
		var m := ShaderMaterial.new()
		m.shader = water
		var pm := PlaneMesh.new()
		pm.size = spec[1]
		var w := MeshInstance3D.new()
		w.mesh = pm
		w.material_override = m
		w.position = spec[0]
		if spec[1].x < 4.0:
			w.rotation_degrees = Vector3(55, 0, 0)
		add_child(w)

	# Blended quads that do not read the screen.
	var smoke := StandardMaterial3D.new()
	smoke.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	smoke.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	smoke.albedo_color = Color(0.9, 0.9, 0.95, 0.08)
	smoke.billboard_mode = BaseMaterial3D.BILLBOARD_ENABLED
	var qm := QuadMesh.new()
	qm.size = Vector2(2.5, 2.5)
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = qm
	mm.instance_count = quads
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	for i in quads:
		mm.set_instance_transform(i, Transform3D(Basis(), Vector3(rng.randf_range(-12, 12), rng.randf_range(0.5, 6), rng.randf_range(-10, 6))))
	var mmi := MultiMeshInstance3D.new()
	mmi.multimesh = mm
	mmi.material_override = smoke
	add_child(mmi)
	# And some separate blended objects, as particles and foliage cards give.
	for i in 200:
		var s := MeshInstance3D.new()
		var sm := SphereMesh.new()
		sm.radius = 0.4
		sm.height = 0.8
		s.mesh = sm
		s.material_override = smoke
		s.position = Vector3(rng.randf_range(-10, 10), rng.randf_range(0.5, 4), rng.randf_range(-8, 6))
		add_child(s)

	for i in settle:
		await RenderingServer.frame_post_draw
	var t := Time.get_ticks_usec()
	for i in frames:
		await RenderingServer.frame_post_draw
	_log("quads=%d mean frame %.2f ms over %d" % [quads, (Time.get_ticks_usec() - t) / 1000.0 / frames, frames])
	var out: String = args.get("out", "refraction_peel.png")
	get_viewport().get_texture().get_image().save_png(out)
	_log("saved %s" % out)
	get_tree().quit()

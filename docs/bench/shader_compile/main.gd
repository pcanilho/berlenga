extends Node3D
# Shader compile burst (docs/ideas/optimisation.md, "Compile shaders once"). Many materials, each with its own Shader
# resource; groups of them carry identical code, as duplicated scenes and per-instance materials give. Times the first
# drawn frame, then turns TAA on (which enables the forward renderer's advanced variant group, so every material
# recompiles) and times that frame. Then shoots a still for byte comparison.
#
#   godot --path docs/bench/shader_compile --rendering-driver vulkan -- [options]
#     --materials=N  materials (240)
#     --codes=K      distinct shader codes among them (8)
#     --frames=N     frames before the still (30)
#     --out=FILE     still (shader_compile.png)
#     --taa-first    TAA on before the materials exist (as project settings give); times creation to first frame
#
# Turn the disk cache off for a cold run, and A/B rendering/shader_compiler/share_identical_compiles, with an
# override.cfg next to project.godot:
#   [rendering]
#   shader_compiler/shader_cache/enabled=false
#   shader_compiler/share_identical_compiles=false

var args := {}


func _log(s: String) -> void:
	print("[shader_compile] ", s)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	_run.call_deferred()


func _code(k: int) -> String:
	# Each code is a lit surface with its own pattern, so the K codes compile to K different shaders.
	return """shader_type spatial;
uniform vec3 tint = vec3(0.6, 0.5, 0.4);
uniform float rough = 0.6;
void fragment() {
	vec2 p = UV * %d.0;
	float n = sin(p.x * 1.7 + %d.0) * cos(p.y * 2.3 - %d.0);
	ALBEDO = tint * (0.75 + 0.25 * n);
	ROUGHNESS = clamp(rough + 0.2 * n, 0.0, 1.0);
	METALLIC = %s;
	NORMAL_MAP = normalize(vec3(0.5 + 0.1 * n, 0.5 - 0.1 * n, 1.0));
}
""" % [4 + k, k, k * 3, "0.0" if k % 2 == 0 else "0.2"]


func _frame_ms() -> float:
	var t := Time.get_ticks_usec()
	await RenderingServer.frame_post_draw
	return (Time.get_ticks_usec() - t) / 1000.0


func _run() -> void:
	var count := int(args.get("materials", "240"))
	var codes := int(args.get("codes", "8"))
	var frames := int(args.get("frames", "30"))
	_log("share_identical_compiles=%s shader_cache=%s materials=%d codes=%d" % [
		ProjectSettings.get_setting("rendering/shader_compiler/share_identical_compiles", "n/a"),
		ProjectSettings.get_setting("rendering/shader_compiler/shader_cache/enabled"), count, codes])

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.4, 0.5, 0.6)
	env.environment.ambient_light_color = Color(0.5, 0.5, 0.5)
	add_child(env)
	var cam := Camera3D.new()
	add_child(cam)
	var side := int(ceil(sqrt(count)))
	cam.position = Vector3(side * 0.5, side * 0.9, side * 1.3)
	cam.look_at(Vector3(side * 0.5, 0, side * 0.5))

	var taa_first := args.has("taa-first")
	if taa_first:
		get_viewport().use_taa = true
		await RenderingServer.frame_post_draw
	var t0 := Time.get_ticks_usec()
	var mesh := SphereMesh.new()
	mesh.radius = 0.45
	mesh.height = 0.9
	for i in count:
		var sh := Shader.new()
		sh.code = _code(i % codes)
		var m := ShaderMaterial.new()
		m.shader = sh
		m.set_shader_parameter("tint", Color.from_hsv(float(i % 13) / 13.0, 0.5, 0.8))
		var mi := MeshInstance3D.new()
		mi.mesh = mesh
		mi.material_override = m
		mi.position = Vector3(i % side, 0.45, i / side)
		add_child(mi)

	await RenderingServer.frame_post_draw
	_log("materials to first frame %.1f ms" % ((Time.get_ticks_usec() - t0) / 1000.0))
	for i in 5:
		await _frame_ms()
	if not taa_first:
		get_viewport().use_taa = true
		var burst := await _frame_ms()
		_log("taa frame %.1f ms (advanced group for every material)" % burst)
	for i in frames:
		await RenderingServer.frame_post_draw
	var out: String = args.get("out", "shader_compile.png")
	get_viewport().get_texture().get_image().save_png(out)
	_log("saved %s" % out)
	get_tree().quit()

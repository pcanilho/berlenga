extends Node3D
# Leaf shadow bench: what rendering/pathtracing/opacity_micromap_2state_shadow_footprint does to the shadows of
# alpha-cut leaves (docs/ideas/leaf-shadow-rays.md). A branch of leaf cards over pale ground, and a chain-link fence
# with a coarse texture as the worst case.
#
#   godot --path docs/bench/leaf_shadows --rendering-driver vulkan --fixed-fps 30 -- [options]
#     --footprint=M     the setting, in metres (0: the exact alpha test)
#     --view=near|mid|far|fence   0.4, 1.5 and 8 m from the leaves' shadows; the fence's from 1.2 m
#     --atlas=FILE      a scanned leaf atlas (trees/scans/leafset009/hazel_leaves.png), --cols=6 --aspect=0.512
#                       (default: a drawn leaf)
#     --shader          the leaves as a custom shader with render_mode rt_opacity_albedo, as TreeGenerator's are
#     --lamp            a lamp of no size at 2 m instead of the sun (the sharpest shadows there are)
#     --spp=N           samples of the still (64), --bounces=N (2)
#     --time=N          frames of 1 sample timed after it (0)
#     --out=FILE        the still
# The same --footprint gives the same picture to the bit, so two launches differ by the setting alone.
# A device without opacity micromaps: BERLENGA_RT_OMM_2STATE_EMULATE=1 draws what the two-state form would.

const LEAF_LENGTH := 0.1

var args := {}
var environment := Environment.new()


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	ProjectSettings.set_setting("rendering/pathtracing/opacity_micromap_2state_shadow_footprint", float(args.get("footprint", "0")))
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.35, 0.45, 0.62)
	environment.pathtracing_enabled = true
	environment.pathtracing_max_bounces = int(args.get("bounces", "2"))
	var world := WorldEnvironment.new()
	world.environment = environment
	add_child(world)
	if args.has("lamp"):
		var lamp := OmniLight3D.new()
		lamp.position = Vector3(0.8, 2.0, 0.6)
		lamp.omni_range = 12.0
		lamp.light_energy = 6.0
		lamp.shadow_enabled = true
		add_child(lamp)
	else:
		var sun := DirectionalLight3D.new()
		sun.rotation_degrees = Vector3(-52, 35, 0)
		sun.light_energy = 2.5
		sun.light_angular_distance = 0.53
		sun.shadow_enabled = true
		add_child(sun)
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(60, 60)
	ground.mesh = plane
	var pale := StandardMaterial3D.new()
	pale.albedo_color = Color(0.72, 0.7, 0.66)
	ground.material_override = pale
	add_child(ground)
	_branch()
	_fence()
	var camera := Camera3D.new()
	add_child(camera)
	match args.get("view", "mid"):
		"near":
			camera.look_at_from_position(Vector3(-0.1, 0.38, 0.25), Vector3(-0.2, 0.0, -0.05))
		"mid":
			camera.look_at_from_position(Vector3(0.1, 1.0, 1.5), Vector3(-0.1, 0.12, 0.0))
		"far":
			camera.look_at_from_position(Vector3(0.6, 2.2, 8.0), Vector3(0.6, 0.3, 0.0))
		"fence":
			camera.look_at_from_position(Vector3(2.4, 1.1, 0.7), Vector3(2.2, 0.0, -0.2))
	_run()


# The card's texture: the scanned atlas, or one drawn leaf with teeth.
func _leaf_texture() -> Texture2D:
	if args.has("atlas"):
		var scan := Image.load_from_file(args["atlas"])
		scan.convert(Image.FORMAT_RGBA8)
		scan.generate_mipmaps()
		return ImageTexture.create_from_image(scan)
	var image := Image.create(384, 512, false, Image.FORMAT_RGBA8)
	for y in 512:
		for x in 384:
			var v := (y + 0.5) / 512.0
			var half := sin(PI * pow(v, 0.8)) * 0.9 * (1.0 - 0.12 * fposmod(v * 20.0, 1.0))
			var d := absf((x + 0.5) / 384.0 * 2.0 - 1.0)
			image.set_pixel(x, y, Color(0.8, 0.8, 0.8, clampf((half - d) * 192.0 + 0.5, 0.0, 1.0)))
	image.generate_mipmaps()
	return ImageTexture.create_from_image(image)


func _leaf_material() -> Material:
	var texture := _leaf_texture()
	var green := Color(0.30, 0.46, 0.14)
	if not args.has("shader"):
		var material := StandardMaterial3D.new()
		material.albedo_texture = texture
		material.albedo_color = green
		material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
		material.alpha_scissor_threshold = 0.5
		material.cull_mode = BaseMaterial3D.CULL_DISABLED
		return material
	var shader := Shader.new()
	shader.code = """shader_type spatial;
render_mode cull_disabled, rt_opacity_albedo;
uniform sampler2D texture_albedo : source_color, filter_linear_mipmap;
uniform vec4 albedo : source_color = vec4(1.0);
uniform float alpha_scissor_threshold = 0.5;
uniform vec3 uv1_scale = vec3(1.0);
uniform vec3 uv1_offset = vec3(0.0);
void vertex() {
	UV = UV * uv1_scale.xy + uv1_offset.xy;
}
void fragment() {
	vec4 c = texture(texture_albedo, UV) * albedo;
	ALBEDO = c.rgb;
	ALPHA = c.a;
	ALPHA_SCISSOR_THRESHOLD = alpha_scissor_threshold;
}
"""
	var material := ShaderMaterial.new()
	material.shader = shader
	material.set_shader_parameter("texture_albedo", texture)
	material.set_shader_parameter("albedo", green)
	return material


func _branch() -> void:
	var cols := int(args.get("cols", "6" if args.has("atlas") else "1"))
	var half := LEAF_LENGTH * float(args.get("aspect", "0.512" if args.has("atlas") else "0.375"))
	var random := RandomNumberGenerator.new()
	random.seed = 11
	var tool := SurfaceTool.new()
	tool.begin(Mesh.PRIMITIVE_TRIANGLES)
	for i in 420:
		var centre := Vector3(random.randf_range(-0.6, 0.6), random.randf_range(0.06, 0.7), random.randf_range(-0.45, 0.45))
		var turn := Basis.from_euler(Vector3(random.randf_range(-2.2, -0.9), random.randf() * TAU, random.randf_range(-0.4, 0.4)))
		var u0 := float(random.randi() % cols) / cols
		var corners := [Vector3(-half, 0, 0), Vector3(half, 0, 0), Vector3(half, LEAF_LENGTH, 0), Vector3(-half, LEAF_LENGTH, 0)]
		var uvs := [Vector2(u0, 1), Vector2(u0 + 1.0 / cols, 1), Vector2(u0 + 1.0 / cols, 0), Vector2(u0, 0)]
		for k in [0, 1, 2, 0, 2, 3]:
			tool.set_normal(turn.z)
			tool.set_uv(uvs[k])
			tool.add_vertex(centre + turn * corners[k])
	tool.index()
	var branch := MeshInstance3D.new()
	branch.mesh = tool.commit()
	branch.material_override = _leaf_material()
	add_child(branch)


# 3 mm wire at 50 mm, its texture 2 mm a texel: a micro-triangle is some 4 mm there, wider than the wire.
func _fence() -> void:
	var image := Image.create(128, 128, false, Image.FORMAT_RGBA8)
	for y in 128:
		for x in 128:
			var p := Vector2(x + 0.5, y + 0.5) * 0.25 / 128.0
			var a := absf(fposmod((p.x + p.y) / 0.05, 1.0) - 0.5) * 0.05 / sqrt(2.0)
			var b := absf(fposmod((p.x - p.y) / 0.05, 1.0) - 0.5) * 0.05 / sqrt(2.0)
			image.set_pixel(x, y, Color(0.6, 0.62, 0.64, clampf((0.0015 - minf(a, b)) / 0.002 + 0.5, 0.0, 1.0)))
	image.generate_mipmaps()
	var material := StandardMaterial3D.new()
	material.albedo_texture = ImageTexture.create_from_image(image)
	material.uv1_scale = Vector3(8, 8, 1)
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	material.alpha_scissor_threshold = 0.5
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	var quad := QuadMesh.new()
	quad.size = Vector2(2, 2)
	var fence := MeshInstance3D.new()
	fence.mesh = quad
	fence.material_override = material
	fence.position = Vector3(2.4, 1.0, 0.1)
	add_child(fence)


func _run() -> void:
	for i in 24:
		await RenderingServer.frame_post_draw
	environment.pathtracing_samples_per_pixel = int(args.get("spp", "64"))
	for i in 3:
		await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(args.get("out", "user://leaf_shadows.png"))
	environment.pathtracing_samples_per_pixel = 1
	var count := int(args.get("time", "0"))
	var gpu := 0.0
	for i in count + 8:
		await RenderingServer.frame_post_draw
		gpu += RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid()) if i >= 8 else 0.0
	print("LEAF_SHADOWS view=%s footprint=%s gpu_ms=%.3f" % [args.get("view", "mid"), args.get("footprint", "0"), gpu / maxi(count, 1)])
	get_tree().quit()

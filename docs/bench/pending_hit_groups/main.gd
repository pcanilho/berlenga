# What a hand-written shader's surface looks like while the path tracer's default hit group stands in for the shader's
# own, which can take tens of seconds to link on a cold shader cache (tools/precheck.sh). A stand-in without the
# surface's texture and colour shows as plain white, beside surfaces already drawn right. Two launches:
#   godot --path docs/bench/pending_hit_groups --rendering-driver vulkan --fixed-fps 30 --resolution 320x64 -- --out=FILE
#   BERLENGA_RT_SKIP_HIT_GROUPS=all godot ... -- --compare=FILE     every custom hit group is left out, as if pending
# Each panel's mean colour must match the first launch's.
# --fog: one launch. The fog is switched off and shadow rays go from inline to traced, for which the path tracer builds
# another pipeline: the frames until then must still be traced (light from a glowing sheet that raster has none of),
# without fog, as the new pipeline's are.
extends Node3D

# Uniform declarations, the albedo expression, and what is set on the material.
const PANELS := {
	"named": ["uniform vec4 wet_color : source_color = vec4(0.0, 0.0, 1.0, 1.0);\nuniform sampler2D detail_tex : source_color;\nuniform sampler2D albedo_tex : source_color, hint_default_white;\nuniform vec4 albedo_color : source_color = vec4(1.0);\nuniform sampler2D normal_tex : hint_normal;\nuniform sampler2D rough_tex : hint_roughness_g;",
			"texture(albedo_tex, UV).rgb * albedo_color.rgb", {"albedo_tex": "brown", "detail_tex": "blue", "albedo_color": Color(0.7, 0.8, 0.9)}],
	"texture": ["uniform sampler2D noise;\nuniform sampler2D cloth : source_color;", "texture(cloth, UV).rgb", {"cloth": "brown", "noise": "blue"}],
	"colour": ["uniform vec3 emission_color : source_color = vec3(0.0, 0.0, 1.0);\nuniform vec3 primary_color : source_color;", "primary_color", {"primary_color": Color(0.2, 0.5, 0.2)}],
	"default": ["uniform vec3 base_color : source_color = vec3(0.6, 0.2, 0.2);", "base_color", {}],
	"standard": ["uniform sampler2D texture_albedo : source_color;\nuniform vec4 albedo : source_color;", "texture(texture_albedo, UV).rgb * albedo.rgb", {"texture_albedo": "brown", "albedo": Color(0.9, 0.9, 0.9)}],
}
const FRAMES := 40
const READY_LIMIT_MS := 600000
const ALLOWED := 0.04 # Of a panel's mean, in each channel.

var out := ""
var compare := ""
var fog := false
var world := WorldEnvironment.new()


# Stripes of a colour and a darker one: a mean colour that only a sampled texture gives.
func _texture(p_name: String) -> ImageTexture:
	var c := Color(0.45, 0.28, 0.15) if p_name == "brown" else Color(0.05, 0.05, 0.9)
	var image := Image.create_empty(64, 64, false, Image.FORMAT_RGBA8)
	for y in 64:
		for x in 64:
			image.set_pixel(x, y, c if (x / 8) % 2 == 0 else c.darkened(0.5))
	return ImageTexture.create_from_image(image)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="): out = a.trim_prefix("--out=")
		elif a.begins_with("--compare="): compare = a.trim_prefix("--compare=")
		elif a == "--fog": fog = true
	if fog:
		ProjectSettings.set_setting("rendering/pathtracing/async_shader_compilation", true)
		ProjectSettings.set_setting("rendering/pathtracing/inline_shadow_rays", true)
	ProjectSettings.set_setting("rendering/pathtracing/inline_shadow_rays_auto", false)
	world.environment = Environment.new()
	world.environment.background_mode = Environment.BG_COLOR
	world.environment.background_color = Color.BLACK
	world.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	world.environment.ambient_light_color = Color.WHITE
	world.environment.pathtracing_enabled = true
	world.environment.pathtracing_samples_per_pixel = 4
	if fog:
		world.environment.fog_enabled = true
		world.environment.fog_light_color = Color(0.2, 0.9, 0.9)
		world.environment.fog_density = 0.3
		world.environment.volumetric_fog_enabled = true
		world.environment.ambient_light_color = Color(0.3, 0.3, 0.3)
		var sheet := MeshInstance3D.new()
		sheet.mesh = QuadMesh.new()
		sheet.mesh.size = Vector2(8, 1)
		sheet.position = Vector3(0, 1.1, 0.6)
		sheet.rotation.x = PI / 2.0
		var glow := StandardMaterial3D.new()
		glow.emission_enabled = true
		glow.emission = Color.WHITE
		glow.emission_energy_multiplier = 3.0
		glow.cull_mode = BaseMaterial3D.CULL_DISABLED
		sheet.material_override = glow
		add_child(sheet)
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-30, 20, 0)
	add_child(sun)
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = 1.0
	camera.position.z = 3.0
	add_child(camera)
	var i := 0
	for panel: String in PANELS:
		var shader := Shader.new()
		shader.code = "shader_type spatial;\n%s\nvoid fragment() { ALBEDO = %s; SPECULAR = 0.5; ROUGHNESS = 1.0; }" % [PANELS[panel][0], PANELS[panel][1]]
		var material := ShaderMaterial.new()
		material.shader = shader
		var set_to: Dictionary = PANELS[panel][2]
		for key: String in set_to:
			material.set_shader_parameter(key, _texture(set_to[key]) if set_to[key] is String else set_to[key])
		var quad := MeshInstance3D.new()
		quad.mesh = QuadMesh.new()
		quad.material_override = material
		quad.position.x = i - (PANELS.size() - 1) * 0.5
		add_child(quad)
		i += 1
	_shoot()


func _shoot() -> void:
	if not await _ready_to_shoot():
		return
	var image := await _still()
	if not out.is_empty():
		image.save_png(out)
	var fail := false
	if fog:
		world.environment.fog_enabled = false
		world.environment.volumetric_fog_enabled = false
		ProjectSettings.set_setting("rendering/pathtracing/inline_shadow_rays", false)
		for i in 6:
			await get_tree().process_frame
		var waiting := int(RenderingServer.get_rendering_not_ready_reasons()) & RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION
		var meanwhile := await _still()
		if not await _ready_to_shoot():
			return
		var own := await _still()
		fail = waiting == 0 or _differ("fogged", own, image, false) or _differ("meanwhile", own, meanwhile, true)
		if waiting == 0:
			print("pending_hit_groups: no pipeline was being built, nothing tested")
		if not out.is_empty():
			meanwhile.save_png(out.get_basename() + "_meanwhile.png")
			own.save_png(out.get_basename() + "_own.png")
	elif not compare.is_empty():
		fail = _differ("stand_in", Image.load_from_file(compare), image, true)
	print("PENDING_HIT_GROUPS done %s" % ("FAIL" if fail else "PASS"))
	get_tree().quit(1 if fail else 0)


func _still() -> Image:
	await RenderingServer.frame_post_draw
	return get_viewport().get_texture().get_image()


func _ready_to_shoot() -> bool:
	const MASK := RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES
	var start := Time.get_ticks_msec()
	var clear := 0
	while clear < FRAMES:
		await get_tree().process_frame
		clear = clear + 1 if Engine.get_frames_drawn() > 2 and (int(RenderingServer.get_rendering_not_ready_reasons()) & MASK) == 0 else 0
		if Time.get_ticks_msec() - start > READY_LIMIT_MS:
			push_error("PENDING_HIT_GROUPS path tracing not ready")
			get_tree().quit(1)
			return false
	return true


# Whether a panel's mean colour is off by more than allowed, or, where p_same is false, whether none is.
func _differ(p_what: String, p_own: Image, p_other: Image, p_same: bool) -> bool:
	var worst := 0.0
	for i in PANELS.size():
		var a := _mean(p_own, i)
		var b := _mean(p_other, i)
		var off := maxf(maxf(absf(a.r - b.r), absf(a.g - b.g)), absf(a.b - b.b))
		if a.get_luminance() < 0.02:
			off = 1.0 # Nothing drawn.
		worst = maxf(worst, off)
		print("pending_hit_groups %s own=%s %s=%s off=%.3f" % [PANELS.keys()[i], a.to_html(false), p_what, b.to_html(false), off])
	return (worst <= ALLOWED) != p_same


# The middle of a panel, clear of its edges.
func _mean(p_image: Image, p_panel: int) -> Color:
	var side := p_image.get_height()
	var left := p_image.get_width() / 2 + int((p_panel - PANELS.size() * 0.5) * side)
	var sum := Color(0, 0, 0)
	var count := 0
	for y in range(side / 8, side - side / 8):
		for x in range(left + side / 8, left + side - side / 8):
			sum += p_image.get_pixel(x, y)
			count += 1
	return sum / count

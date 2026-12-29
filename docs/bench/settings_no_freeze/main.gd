extends Node3D

# A setting changed while the game runs must not hold a frame until every pipeline of the scene exists again
# (docs/ideas/pipeline-precompilation.md, "Settings changed while the game runs").
#   godot --path docs/bench/settings_no_freeze --rendering-method mobile -- --case=msaa [--from-start] [--out=PREFIX]
# Cases: msaa, effect, glow, ssao, scaling, all, back. One a launch: what a launch has built stays built.
# --from-start sets it before the first frame instead: PREFIX.png is then what the changed scene has to look like.
# A software renderer makes its machine code at a pipeline's first draw: run a case twice there, the second one counts.
# Run with --fixed-fps 60 the engine switches at once and the frame is held: what the longest frame was before.

const LONGEST_MS := 1000.0
const WAIT_S := 120.0

var setting := "msaa"
var from_start := false
var out := ""
var camera: Camera3D
var environment := Environment.new()
var effect: CompositorEffect


class Counted extends CompositorEffect:
	var calls := 0
	func _init() -> void:
		effect_callback_type = EFFECT_CALLBACK_TYPE_POST_TRANSPARENT
	func _render_callback(_type: int, _data: RenderData) -> void:
		calls += 1


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--case="):
			setting = a.trim_prefix("--case=")
		elif a.begins_with("--out="):
			out = a.trim_prefix("--out=")
		elif a == "--from-start":
			from_start = true
	camera = Camera3D.new()
	add_child(camera)
	camera.look_at_from_position(Vector3(0, 4, 10), Vector3.ZERO)
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.3, 0.4, 0.5)
	camera.environment = environment
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, -50, 0)
	add_child(sun)
	for i in 60: # A shader each
		var box := MeshInstance3D.new()
		box.mesh = BoxMesh.new()
		box.position = Vector3(i % 10 - 4.5, 0, -(i / 10)) * 1.5
		box.rotation_degrees.y = i * 7
		var shader := Shader.new()
		shader.code = "shader_type spatial; void fragment() { ALBEDO = vec3(fract(UV * %d.0), 0.5); EMISSION = vec3(step(0.9, UV.x)) * 2.0; }" % (i + 1)
		var material := ShaderMaterial.new()
		material.shader = shader
		box.material_override = material
		add_child(box)
	if from_start:
		change()
	await settled()
	if from_start:
		await finish(true)
		return
	var before := await picture()
	var idle := await frames(60)
	change()
	var began := Time.get_ticks_usec()
	var longest := 0.0
	var longest_at := 0
	var held := 0
	var quiet := 0
	var count := 0
	while quiet < 20 and Time.get_ticks_usec() - began < WAIT_S * 1e6:
		var frame := Time.get_ticks_usec()
		await get_tree().process_frame
		var ms := (Time.get_ticks_usec() - frame) / 1000.0
		if ms > longest:
			longest = ms
			longest_at = count
		count += 1
		if RenderingServer.get_rendering_not_ready_reasons() == 0:
			quiet += 1
		else:
			quiet = 0
			held += 1
	var after := await picture()
	var changed := difference(before, after)
	print("SETTINGS case %s: idle longest %.0f ms, changing: longest %.0f ms (frame %d), %d frames said not ready, settled after %.1f s, %d pixels changed" % [setting, idle, longest, longest_at, held, (Time.get_ticks_usec() - began) / 1e6, changed])
	var switched := changed > 100
	if setting == "effect" or setting == "all":
		print("SETTINGS effect calls: %d" % effect.calls)
		switched = effect.calls > 0
	if setting == "back":
		switched = changed == 0
	if not switched:
		print("SETTINGS never switched")
	await finish(switched and quiet >= 20 and longest < LONGEST_MS)


func change() -> void:
	var viewport := get_viewport()
	if setting in ["msaa", "all"]:
		viewport.msaa_3d = Viewport.MSAA_4X # Every device has 4x; a software renderer has no 2x.
	if setting in ["effect", "all"]:
		effect = Counted.new()
		var compositor := Compositor.new()
		compositor.compositor_effects = [effect]
		camera.compositor = compositor
	if setting in ["glow", "all"]:
		environment.glow_enabled = true
	if setting in ["ssao", "all"]:
		environment.ssao_enabled = true
	if setting == "scaling":
		viewport.scaling_3d_scale = 0.5
	if setting == "back": # Asked for and taken back before it is there.
		viewport.msaa_3d = Viewport.MSAA_4X # Every device has 4x; a software renderer has no 2x.
		await get_tree().process_frame
		await get_tree().process_frame
		viewport.msaa_3d = Viewport.MSAA_DISABLED


func settled() -> void:
	var quiet := 0
	while quiet < 30:
		await get_tree().process_frame
		quiet = quiet + 1 if RenderingServer.get_rendering_not_ready_reasons() == 0 else 0


func frames(count: int) -> float:
	var longest := 0.0
	for i in count:
		var began := Time.get_ticks_usec()
		await get_tree().process_frame
		longest = maxf(longest, (Time.get_ticks_usec() - began) / 1000.0)
	return longest


func picture() -> Image:
	await RenderingServer.frame_post_draw
	return get_viewport().get_texture().get_image()


func difference(a: Image, b: Image) -> int:
	var count := 0
	for y in a.get_height():
		for x in a.get_width():
			var p := a.get_pixel(x, y)
			var q := b.get_pixel(x, y)
			if absf(p.r - q.r) + absf(p.g - q.g) + absf(p.b - q.b) > 0.02:
				count += 1
	return count


func finish(passed: bool) -> void:
	for i in 30:
		await get_tree().process_frame
	if out:
		(await picture()).save_png(out + ".png")
	print("SETTINGS_RESULT " + ("PASS" if passed else "FAIL"))
	get_tree().quit(0 if passed else 1)

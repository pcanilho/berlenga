extends "res://phone_scene.gd"
# What the sunlight mirrored by water costs on a phone (docs/ideas/water-light.md): laps with a switch on and off, side by
# side and repeated. "map": PhysXWaterSurface3D.reflected_light_enabled, with the material's switch on in both.
# "pixel": BaseMaterial3D.water_light on a wall that fills the screen, with the map drawn in both. A sheet of plain arithmetic
# in front keeps every frame slower than the screen, so the GPU's clock has no reason to move; how much is found at the start.
# The sea itself is not drawn (its own shader takes long to build, and it is the same in every lap).
# --quick: short laps, to try it on a computer.

const LAPS := [["map", true], ["map", false], ["map", true], ["map", false], ["map", true], ["map", false],
	["pixel", true], ["pixel", false], ["pixel", true], ["pixel", false], ["pixel", true], ["pixel", false]]
const LEAST_MS := 26.0 # of the GPU, a frame

var settle := 60
var frames := 300
var water: Node3D
var wall: StandardMaterial3D
var load_material := ShaderMaterial.new()


func _ready() -> void:
	if not stage("water_light", 0.0):
		return
	if OS.get_cmdline_user_args().has("--quick"):
		settle = 3
		frames = 6
	get_viewport().scaling_3d_scale = 1.0
	sun.transform = Transform3D(Basis.looking_at(Vector3(0, -sin(deg_to_rad(18.0)), -cos(deg_to_rad(18.0)))), Vector3.ZERO)
	water = make("PhysXWaterSurface3D")
	if water == null:
		finish()
		return
	water.set("domain_size", Vector2(60, 60))
	water.set("grid_resolution", 64)
	water.set("depth", 5.0)
	water.set("fetch", 600.0)
	water.set("wind_speed", 3.5)
	water.set("caustics_enabled", false)
	add_child(water)
	wall = paint(Color(0.8, 0.8, 0.8))
	wall.set("water_light", true)
	var mesh := solid(Vector3(30, 16, 0.5), Color.WHITE, Vector3(0, 4, -0.25))
	mesh.material_override = wall
	add_child(mesh)
	cam.fov = 40.0
	cam.look_at_from_position(Vector3(0, 2.2, 5), Vector3(0, 2.2, 0))
	cam.cull_mask = 1
	_add_load()
	for i in 20:
		for m: MeshInstance3D in water.find_children("*", "MeshInstance3D", true, false):
			m.layers = 2
		await get_tree().process_frame
	RenderingServer.set_frame_profiling_enabled(true)
	# Every shader once, so that none is built in a lap.
	for on: bool in [false, true]:
		water.set("reflected_light_enabled", on)
		wall.set("water_light", on)
		await _ready_to_draw()
		await shot("on" if on else "off")
	var a := Image.load_from_file("user://water_light_on.png")
	var b := Image.load_from_file("user://water_light_off.png")
	var lit := changed(a, b)
	number("lit_share_of_the_screen", snappedf(lit, 0.001))
	check(lit > 0.5, "the light covers most of the screen: %.2f" % lit)
	await _find_load()
	var sums := {}
	for lap: Array in LAPS:
		water.set("reflected_light_enabled", lap[1] or lap[0] == "pixel")
		wall.set("water_light", lap[1] or lap[0] == "map")
		await _ready_to_draw()
		var ms := await _measure()
		var key := "%s_%s" % [lap[0], "on" if lap[1] else "off"]
		if not sums.has(key):
			sums[key] = []
		sums[key].append(ms)
		var n: int = sums[key].size()
		number("%s_%d_gpu_ms" % [key, n], snappedf(ms.x, 0.001))
		number("%s_%d_map_ms" % [key, n], snappedf(ms.y, 0.001))
		number("%s_%d_frame_ms" % [key, n], snappedf(ms.z, 0.001))
		print("WATER_LIGHT %s lap %d: GPU %.3f ms, map %.3f ms, frame %.3f ms" % [key, n, ms.x, ms.y, ms.z])
		if key == "map_off":
			check(ms.y == 0.0, "no map drawn while it is off")
		else:
			check(ms.y > 0.0, "the map is drawn")
	for kind: String in ["map", "pixel"]:
		var differences := []
		for i in sums[kind + "_on"].size():
			differences.append(sums[kind + "_on"][i].x - sums[kind + "_off"][i].x)
		differences.sort()
		number(kind + "_costs_ms", snappedf(differences[differences.size() / 2], 0.001))
		number(kind + "_costs_ms_range", [snappedf(differences[0], 0.001), snappedf(differences[-1], 0.001)])
		print("WATER_LIGHT %s costs %.3f ms (%.3f to %.3f)" % [kind, differences[differences.size() / 2], differences[0], differences[-1]])
	finish()


# A see-through sheet before the camera whose pixels do as much arithmetic as "rounds" asks.
func _add_load() -> void:
	var shader := Shader.new()
	shader.code = """shader_type spatial;
render_mode unshaded, blend_add, depth_draw_never, depth_test_disabled, shadows_disabled, fog_disabled;
uniform int rounds = 0;
void vertex() { POSITION = vec4(VERTEX.xy * 2.0, 0.5, 1.0); }
void fragment() {
	vec4 v = vec4(SCREEN_UV, FRAGCOORD.xy * 0.001);
	for (int i = 0; i < rounds; i++) {
		v = fract(v.yzwx * 1.37 + v * v + 0.11);
	}
	ALBEDO = v.xyz * 0.001;
}
"""
	load_material.shader = shader
	var quad := QuadMesh.new()
	quad.size = Vector2(1, 1)
	quad.material = load_material
	var sheet := MeshInstance3D.new()
	sheet.mesh = quad
	sheet.extra_cull_margin = 1000.0
	sheet.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	sheet.position = Vector3(0, 2.2, 3)
	add_child(sheet)


func _ready_to_draw() -> void:
	var t := Time.get_ticks_msec()
	for i in 6:
		await RenderingServer.frame_post_draw
	while Time.get_ticks_msec() - t < 60000 and RenderingServer.get_rendering_not_ready_reasons() != 0:
		await RenderingServer.frame_post_draw


# With everything off, the fewest rounds that take LEAST_MS.
func _find_load() -> void:
	water.set("reflected_light_enabled", false)
	wall.set("water_light", false)
	var rounds := 16
	var keep := frames
	frames = mini(frames, 40)
	var ms := Vector3.ZERO
	for i in 12:
		load_material.set_shader_parameter("rounds", rounds)
		ms = await _measure()
		if ms.x >= LEAST_MS or rounds >= 200000:
			break
		rounds = int(rounds * clampf(LEAST_MS * 1.1 / maxf(ms.x, 0.1), 1.2, 4.0))
	frames = keep
	number("rounds", rounds)
	number("base_gpu_ms", snappedf(ms.x, 0.01))
	print("WATER_LIGHT %d rounds make a frame of %.2f ms" % [rounds, ms.x])
	check(ms.x >= LEAST_MS, "the frame is slower than the screen")


# x the GPU's time, y the map's part of it, z from frame to frame (ms, medians).
func _measure() -> Vector3:
	for i in settle:
		await RenderingServer.frame_post_draw
	var viewport := get_viewport().get_viewport_rid()
	var rd := RenderingServer.get_rendering_device()
	var gpu := []
	var map := []
	var whole := []
	var last := Time.get_ticks_usec()
	for i in frames:
		await RenderingServer.frame_post_draw
		var now := Time.get_ticks_usec()
		whole.append((now - last) / 1000.0)
		last = now
		var from := 0
		var part := 0.0
		var count := rd.get_captured_timestamps_count()
		for k in count:
			if rd.get_captured_timestamp_name(k) == "Water light":
				from = rd.get_captured_timestamp_gpu_time(k)
			elif rd.get_captured_timestamp_name(k) == "< Water light":
				part += (rd.get_captured_timestamp_gpu_time(k) - from) / 1e6
		map.append(part)
		# The map is drawn before the viewport and is not in its time.
		gpu.append(RenderingServer.viewport_get_measured_render_time_gpu(viewport) + part)
	for list: Array in [gpu, map, whole]:
		list.sort()
	return Vector3(gpu[gpu.size() / 2], map[map.size() / 2], whole[whole.size() / 2])

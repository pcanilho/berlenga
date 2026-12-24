extends Node3D
# A street slides past under a still camera, as a city does outside a train, a tyre runs through its water, and halfway
# the strip that carries it wraps: it jumps back 120 m and its road is put 120 m back in it, so nothing moves in the
# world. The water must not notice (StreetWater3D.shift_frame()).
#
#   godot --path docs/bench/street_water res://wrap.tscn --fixed-fps 60 -- --case=none|shift|jump --out=FILE
#     none   the strip runs on, never wraps: the reference
#     shift  it wraps and the water is told
#     jump   it wraps and the water is not told: it starts over
# Prints the most a frame's step took on the main thread from the wrap on, and writes the depths (m) at 128x64 points of
# the street 1/6, 1/2 and 2 s after it as floats, with a picture of the map as a road reads it 1/2 s after. --ref=FILE
# compares them: PASS when no depth is over 0.1 mm off and at most 1 in 1,000 of the picture's values over 2 levels.
const L := 120.0
const SPEED := 15.0
const WRAP_AT := 180
const RESOLUTION := 1024
const CELL := 0.04
var args := {}
var strip: Node3D
var road: Node3D
var water: Node3D
var travelled := L - SPEED * WRAP_AT / 60.0
var base := 0.0 # what the strip has wrapped
var t := 0
var worst := 0.0
var depths := PackedFloat32Array()
var picture: Image


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	strip = Node3D.new()
	strip.name = "Strip"
	add_child(strip)
	road = ClassDB.instantiate("RoadRelief3D")
	road.length = 200.0
	road.width = 9.0
	road.traffic = 0.8
	road.relief_frame = NodePath(".")
	road.position = Vector3(30.0, 0.0, 0.0)
	strip.position.x = -travelled
	strip.add_child(road)
	road.add_to_group("bed")
	water = ClassDB.instantiate("StreetWater3D")
	water.resolution = RESOLUTION
	water.cell = CELL
	water.height_group = &"bed"
	water.rain_from_weather = false
	water.rain_rate = 20.0
	water.prefill = 0.8
	water.readback_rate = 60.0
	add_child(water)
	water.frame_path = water.get_path_to(strip)
	# The road drawn by its water alone: depth, slope and damp, read as a road's material reads them.
	var sh := Shader.new()
	sh.code = "shader_type spatial;\nrender_mode unshaded;\n" + ClassDB.class_call_static("StreetWater3D", "get_shader_include") + """
void fragment() {
	vec4 w = street_water_sample((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz);
	ALBEDO = vec3(w.x * 100.0, 0.5 + w.y * 2.0, w.w);
}
"""
	var mat := ShaderMaterial.new()
	mat.shader = sh
	road.material_override = mat
	water.materials = [mat]
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 25, 12), Vector3.ZERO)


func _process(_d: float) -> void:
	t += 1
	if t > WRAP_AT:
		worst = maxf(worst, water.get_cost_ms())
	travelled += SPEED / 60.0
	if args["case"] != "none" and base == 0.0 and travelled >= L:
		base = L
		road.position.x -= L
		if args["case"] == "shift":
			water.shift_frame(Vector3(L, 0.0, 0.0))
	strip.position.x = -(travelled - base)
	# a tyre in the wheel path, 8 m/s over the street against the camera's 15
	water.submit_sphere(1, Vector3(-6.0 + fposmod(t * -7.0 / 60.0, 12.0), 0.30, 0.9), 0.32)
	if t in [WRAP_AT + 10, WRAP_AT + 30, WRAP_AT + 120]:
		for z in 64:
			for x in 128:
				depths.append(water.get_depth_at(Vector3((x - 63.5) * 0.28, 0.0, (z - 31.5) * 0.13)))
	if t == WRAP_AT + 30:
		RenderingServer.frame_post_draw.connect(func():
			picture = get_viewport().get_texture().get_image()
			picture.convert(Image.FORMAT_RGB8), CONNECT_ONE_SHOT)
	if t == WRAP_AT + 121:
		_done()


func _done() -> void:
	var wet := 0
	for d in depths:
		wet += int(d > 0.0005)
	print("[street_water_wrap] case %s: the longest step from the wrap on %.2f ms, %d of %d points wet" % [args["case"], worst, wet, depths.size()])
	if args.has("out"):
		FileAccess.open(args["out"], FileAccess.WRITE).store_buffer(depths.to_byte_array())
		picture.save_png(args["out"] + ".png")
	var failed := wet == 0
	if args.has("ref"):
		var ref := FileAccess.get_file_as_bytes(args["ref"]).to_float32_array()
		var off := 0.0
		var many := 0
		for i in depths.size():
			off = maxf(off, absf(depths[i] - ref[i]))
			many += int(absf(depths[i] - ref[i]) > 0.0001)
		var was := Image.load_from_file(args["ref"] + ".png").get_data()
		var now := picture.get_data()
		var levels := 0
		var others := 0
		for i in now.size():
			levels = maxi(levels, absi(now[i] - was[i]))
			others += int(absi(now[i] - was[i]) > 2)
		failed = failed or off > 0.0001 or others * 1000 > now.size()
		print("[street_water_wrap] %s: the furthest depth is %.3f mm off, %d points over 0.1 mm; in the picture %d of %d values over 2 levels off, the furthest %d" % ["FAIL" if failed else "PASS", off * 1000.0, many, others, now.size(), levels])
	get_tree().quit(1 if failed else 0)

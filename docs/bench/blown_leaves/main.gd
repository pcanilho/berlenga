extends Node3D
# Small leaves blown across the sky (LeafFall3D): that each keeps its place in its MultiMesh, as its motion vectors need,
# and how many are seen at a render scale.
#
# godot --path docs/bench/blown_leaves --fixed-fps 60 -- [options]
#   --scale=S       3D render scale of the shots (default 0.5)
#   --pt            path traced shots
#   --tree=N        the leaves of a TreeGenerator preset (0 oak, 3 Scots pine, 24 white pine), not bamboo's
#   --leaves=N      how many (default 1000; pines need 10000, of which few are drawn)
#   --sweep         more widths of min_pixels
#   --out=dir       save them
# Shots, all of the same leaves: with min_pixels 0 and 1, and the reference, the mean of REFERENCE renders at full size, each
# shifted by a part of a pixel. Prints LEAVES lines: leaves seen (separate dark spots), what they cover against the reference,
# and how much of it stays where it is as the picture shifts by parts of a pixel. LEAVES PASS or FAIL (exit code 1).

const REFERENCE := 16
const SHIFTS := 3
const MAX_STEP := 1.5 # m a leaf flies in a frame at the most.

var scale3d := 0.5
var pt := false
var sweep := false
var leaves := 1000
var trees := false # Few of a pine's needles are drawn.
var out := ""
var fall := LeafFall3D.new()
var cam := Camera3D.new()
var ok := true
var _linear := PackedFloat32Array() # Of each sRGB step: only linear light adds up to cover.


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--scale="): scale3d = float(a.substr(8))
		elif a == "--pt": pt = true
		elif a == "--sweep": sweep = true
		elif a.begins_with("--tree="): trees = true
		elif a.begins_with("--leaves="): leaves = int(a.substr(9))
		elif a.begins_with("--out="): out = a.substr(6)
	seed(1)
	for i in 256:
		_linear.push_back(Color(i / 255.0, 0, 0).srgb_to_linear().r)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.WHITE
	env.pathtracing_enabled = pt
	env.pathtracing_samples_per_pixel = 1
	env.pathtracing_max_bounces = 1
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	cam.position = Vector3(0, 1.7, 0)
	cam.rotation_degrees.x = 35.0
	cam.fov = 60.0
	add_child(cam)
	fall.auto_crowns = false
	fall.max_leaves = leaves + 200
	add_child(fall)
	_add_kinds()
	for i in leaves:
		_drop()
	# Leaves come and go: every record that holds a leaf in two frames must hold the same one.
	# One in the air must not blink either: hidden between two frames only as it gets farther away.
	get_viewport().scaling_3d_scale = scale3d
	var before := {}
	var jumps := 0
	var flown := 0
	var hidden := 0
	var compared := 0
	for f in 60:
		for i in 5:
			_drop()
		await get_tree().process_frame
		var now := _records()
		for key in now:
			if before.has(key):
				var step: float = now[key][0].distance_to(before[key][0])
				if now[key][1] and before[key][1]:
					compared += 1
					jumps += int(step > MAX_STEP)
				if before[key][1] and step > 0.0 and step < MAX_STEP:
					flown += 1
					hidden += int(not now[key][1])
		before = now
	print("LEAVES records: %d compared over 60 frames, %d jumped to another leaf" % [compared, jumps])
	var blinks := 60.0 * hidden / maxi(flown, 1)
	print("LEAVES blinks: %d of %d times a leaf in the air was gone in the next frame, %.2f a second for each leaf" % [hidden, flown, blinks])
	ok = compared > (500 if trees else 4000) and jumps == 0 and blinks < 0.1
	Engine.time_scale = 1e-6 # The leaves stop.
	get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR
	var reference := PackedFloat32Array()
	for i in REFERENCE:
		_shift(i, 1.0)
		var one := await _shot(1.0, 0.0, "")
		if reference.is_empty():
			reference = one
		else:
			for p in one.size():
				reference[p] += one[p]
	cam.rotation = Vector3(deg_to_rad(35.0), 0, 0)
	for p in reference.size():
		reference[p] /= REFERENCE
	var total := _sum(reference)
	print("LEAVES reference: %d seen" % _count(reference))
	for least in ([0.0, 1.0] if not sweep else [0.0, 0.75, 1.0, 1.25, 1.5, 2.0]):
		var name := "%.2f" % least
		var first := await _shot(scale3d, least, name)
		var cover := _sum(first) / total
		# The same leaves again, the picture shifted by parts of a pixel, as an upscaler's jitter does: one it finds in every
		# frame it can keep, one that comes and goes it takes for noise.
		var stays := 0.0
		for i in SHIFTS:
			_shift(i * 5 + 1, scale3d)
			var next := await _shot(scale3d, least, "")
			cover += _sum(next) / total
			stays += _stay(first, next) / SHIFTS
		cam.rotation = Vector3(deg_to_rad(35.0), 0, 0)
		cover /= SHIFTS + 1
		print("LEAVES min_pixels %s at scale %.2f: %d seen, cover %.2f of the reference, %.0f%% of a frame's leaves still there in the next" % [name, scale3d, _count(first), cover, stays * 100.0])
		if least == 1.0:
			ok = ok and cover > 0.8 and cover < 1.25 and stays > 0.7
	print("LEAVES ", "PASS" if ok else "FAIL")
	get_tree().quit(0 if ok else 1)


func _add_kinds() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--tree="):
			fall.add_tree_kinds(int(a.substr(7)), {}, 6)
			return
	fall.add_plant_kinds(PlantGenerator.PRESET_BAMBOO, {}, 6)


func _drop() -> void:
	var a := randf_range(-0.6, 0.6)
	var d := randf_range(4.0, 40.0)
	fall.drop_leaf(cam.position + Vector3(sin(a) * d, d * randf_range(0.2, 1.3), -cos(a) * d), randi() % 6)


# Record -> place, and whether a leaf is drawn there.
func _records() -> Dictionary:
	var held := {}
	for node in fall.get_children(true):
		if node is MultiMeshInstance3D and not node.is_queued_for_deletion():
			var data := RenderingServer.multimesh_get_buffer(node.multimesh.get_rid())
			for i in mini(maxi(node.multimesh.visible_instance_count, 0), data.size() / 12):
				var o := i * 12
				held[[node.get_instance_id(), i]] = [Vector3(data[o + 3], data[o + 7], data[o + 11]), absf(data[o]) + absf(data[o + 1]) + absf(data[o + 2]) > 0.001]
	return held


var last := PackedFloat32Array()


# Turns the camera by part p_index of 16 of a pixel at p_scale.
func _shift(p_index: int, p_scale: float) -> void:
	var pixel := deg_to_rad(60.0) / (get_viewport().get_texture().get_size().y * p_scale)
	cam.rotation = Vector3(deg_to_rad(35.0) + (p_index / 4 - 1.5) / 4.0 * pixel, (p_index % 4 - 1.5) / 4.0 * pixel, 0)


# The share of p_a's dark that p_b has dark within a drawn pixel.
func _stay(p_a: PackedFloat32Array, p_b: PackedFloat32Array) -> float:
	var w := int(get_viewport().get_texture().get_size().x)
	var reach := ceili(1.0 / scale3d)
	var there := 0.0
	var all := 0.0
	for p in p_a.size():
		if p_a[p] < 0.2:
			continue
		all += p_a[p]
		var found := false
		for y in range(-reach, reach + 1):
			for x in range(-reach, reach + 1):
				var q := p + x + y * w
				found = found or (q >= 0 and q < p_b.size() and p_b[q] >= 0.2)
		there += p_a[p] if found else 0.0
	return there / maxf(all, 1e-6)


# How dark each pixel is.
func _shot(p_scale: float, p_min_pixels: float, p_name: String) -> PackedFloat32Array:
	get_viewport().scaling_3d_scale = p_scale
	fall.min_pixels = p_min_pixels
	for i in 4:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	image.convert(Image.FORMAT_L8)
	if not p_name.is_empty() and not out.is_empty():
		image.save_png(out.path_join("leaves_%s_%s.png" % ["pt" if pt else "raster", p_name]))
	var bytes := image.get_data()
	last = PackedFloat32Array()
	last.resize(bytes.size())
	for p in bytes.size():
		last[p] = 1.0 - _linear[bytes[p]]
	return last


func _sum(p_dark: PackedFloat32Array) -> float:
	var sum := 0.0
	for d in p_dark:
		sum += d
	return sum


# Spots at least a fifth dark.
func _count(p_dark: PackedFloat32Array) -> int:
	var w := int(get_viewport().get_texture().get_size().x)
	var dark := p_dark.duplicate()
	var spots := 0
	for start in dark.size():
		if dark[start] < 0.2:
			continue
		spots += 1
		var open := [start]
		dark[start] = 0.0
		while not open.is_empty():
			var p: int = open.pop_back()
			for n in [p - 1, p + 1, p - w, p + w, p - w - 1, p - w + 1, p + w - 1, p + w + 1]:
				if n >= 0 and n < dark.size() and dark[n] >= 0.2:
					dark[n] = 0.0
					open.push_back(n)
	return spots

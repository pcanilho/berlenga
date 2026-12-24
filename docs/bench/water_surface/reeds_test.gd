extends SceneTree
# Reeds between the eye and a lake must not change what the open water between them mirrors. The far bank is a dark
# hill under a bright sky, so water that loses the hill (the screen march ending at a blade) turns bright.
# The same water is drawn without and with the reeds, and the bright share of the uncovered water is compared.
# Run (needs a GPU device; lavapipe works):
#   xvfb-run -a godot --path docs/bench/water_surface --rendering-driver vulkan --fixed-fps 30 --resolution 480x270 -s reeds_test.gd -- --out=/tmp/reeds
# Prints PASS/FAIL lines and quits; --out=PREFIX saves PREFIX_open.png and PREFIX_reeds.png.

const SETTLE := 24

var out := ""
var frame := 0
var reeds: MultiMeshInstance3D
var open_share := 0.0

func _flat(color: Color) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	m.albedo_color = color
	return m

func _initialize() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="): out = a.substr(6)
	if not ClassDB.class_exists("PhysXWaterSurface3D"):
		print("FAIL no PhysX module")
		quit(1)
		return
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	var sky := ProceduralSkyMaterial.new()
	for k in ["sky_top_color", "sky_horizon_color", "ground_bottom_color", "ground_horizon_color"]:
		sky.set(k, Color(0.9, 0.9, 0.9))
	env.sky.sky_material = sky
	var we := WorldEnvironment.new()
	we.environment = env
	root.add_child(we)

	var hill := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = Vector3(400, 80, 10)
	box.material = _flat(Color(0.01, 0.03, 0.01))
	hill.mesh = box
	hill.position = Vector3(0, 30, -70)
	root.add_child(hill)

	var water: Node3D = ClassDB.instantiate("PhysXWaterSurface3D")
	water.set("depth", 20.0)
	water.set("wind_speed", 1.0)
	root.add_child(water)

	# Blades 2 cm wide standing 5 m out, their tips at the height of the far waterline and a little below it.
	var blade := BoxMesh.new()
	blade.size = Vector3(0.02, 2.0, 0.02)
	blade.material = _flat(Color(1, 0, 0))
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = blade
	mm.instance_count = 60
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	for i in mm.instance_count:
		var lean := Basis(Vector3.BACK, rng.randf_range(-0.25, 0.25))
		mm.set_instance_transform(i, Transform3D(lean, Vector3(rng.randf_range(-5, 5), rng.randf_range(0.2, 0.7), rng.randf_range(-6, -4.5))))
	reeds = MultiMeshInstance3D.new()
	reeds.multimesh = mm
	reeds.visible = false
	root.add_child(reeds)

	var cam := Camera3D.new()
	cam.position = Vector3(0, 1.7, 0)
	cam.fov = 60
	root.add_child(cam)
	cam.look_at_from_position(cam.position, Vector3(0, 1.0, -8))

# The share of uncovered water pixels brighter than halfway to the sky: from the far waterline down to where the blades
# enter the water (their feet under it are pale), clear of the frame's sides, where the screen's mirror fades to the sky.
func _bright_share(name: String) -> float:
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGB8)
	if out != "":
		img.save_png(out + "_" + name + ".png")
	var bright := 0
	var total := 0
	for y in range(int(img.get_height() * 0.5), int(img.get_height() * 0.64)):
		for x in range(int(img.get_width() * 0.12), int(img.get_width() * 0.88)):
			var c := img.get_pixel(x, y)
			if c.r > c.g + 0.1:
				continue # a blade
			total += 1
			if c.g > 0.35:
				bright += 1
	return float(bright) / maxi(total, 1)

func _process(_delta: float) -> bool:
	frame += 1
	if frame == SETTLE:
		open_share = _bright_share("open")
		reeds.visible = true
	elif frame == SETTLE + 8:
		var share := _bright_share("reeds")
		# The open water must mirror the hill at all, or the comparison says nothing.
		var fails := 0
		for r in [["open water mirrors the hill, bright share", open_share, 0.2], ["bright share the reeds add", share - open_share, 0.02]]:
			var ok: bool = r[1] <= r[2]
			fails += 0 if ok else 1
			print("%s %s = %.4f (at most %.2f)" % ["PASS" if ok else "FAIL", r[0], r[1], r[2]])
		print("DONE fails=", fails)
		quit(0 if fails == 0 else 1)
	return false

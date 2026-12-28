# The ground at each geometry quality level (rendering/mesh_lod/lod_change/quality_scale scales Landscape3D.lod_error):
# Medium and Low draw fewer triangles, Ultra and High the node's own, and the way back gives the same ground.
# godot --headless --path docs/bench/landscape_edits --script quality_test.gd
# With a renderer and --out=DIR it also saves a still per level and logs how far each is from High's.
# Ends QUALITY_RESULT PASS or FAIL.
extends SceneTree

const KEY := "rendering/mesh_lod/lod_change/quality_scale"
const SCALES := { "high": 1.0, "medium": 2.0, "low": 4.0, "ultra": 0.0, "high_again": 1.0 }

var fails := 0
var args := {}


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


# Until no mesh was built for ten frames.
func settle(land: Landscape3D) -> bool:
	var builds := -1
	var still := 0
	# By time: without a display 600 frames can pass before the first ground is built.
	var start := Time.get_ticks_msec()
	while Time.get_ticks_msec() - start < 300_000:
		await process_frame
		var st := land.get_stats()
		still = still + 1 if int(st["mesh_builds"]) == builds and not st["busy"] else 0
		builds = int(st["mesh_builds"])
		if still >= 10 and builds > 0:
			return true
	return false


func _initialize() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	if DisplayServer.get_name() == "headless": # its window is 64 pixels high
		get_root().content_scale_mode = Window.CONTENT_SCALE_MODE_CANVAS_ITEMS
		get_root().content_scale_size = Vector2i(1280, 720)
	var world := Node3D.new()
	get_root().add_child(world)
	await process_frame
	var gen := TerrainGenerator3D.new()
	gen.name = "Gen"
	gen.generate_on_ready = false
	for flag in ["glacial_enabled", "glacial_converged", "tile_erosion_enabled", "strata_enabled", "dunes_enabled"]:
		gen.set(flag, false)
	gen.size = Vector2(1024, 1024)
	gen.cell_size = 8.0
	gen.seed = 3
	gen.uplift = 1.0
	world.add_child(gen)
	gen.generate()

	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.5, 0.6, 0.7)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.5, 0.6, 0.7)
	var we := WorldEnvironment.new()
	we.environment = env
	world.add_child(we)
	var sun := DirectionalLight3D.new()
	world.add_child(sun)
	sun.look_at_from_position(Vector3(-300, 200, -120), Vector3.ZERO)

	var land := Landscape3D.new()
	land.spacing = 1.0
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.45, 0.42, 0.36)
	land.material = mat
	world.add_child(land)
	land.source = land.get_path_to(gen)
	land.rebuild()
	land.load_all_heights()
	var cam := Camera3D.new()
	cam.far = 3000.0
	world.add_child(cam)
	var eye := Vector3(0, 0, 420)
	eye.y = land.get_height(eye) + 60.0 # over the near hill, so most ground in view is seen
	cam.look_at_from_position(eye, Vector3(0, land.get_height(Vector3.ZERO) + 10.0, 0))
	cam.make_current()
	land.camera = land.get_path_to(cam)

	var before: Variant = ProjectSettings.get_setting(KEY)
	var rows := {}
	var high: Image
	for level: String in SCALES:
		ProjectSettings.set_setting(KEY, SCALES[level])
		check(await settle(land), "%s: the ground settled" % level)
		var st := land.get_stats()
		rows[level] = st
		print("QUALITY %s: %.2f px, %d triangles, %d in view" % [level, st["lod_error_now"], st["triangles"], st["triangles_in_view"]])
		if args.has("out"):
			await RenderingServer.frame_post_draw
			var img := get_root().get_texture().get_image()
			img.convert(Image.FORMAT_RGB8)
			img.save_png(String(args["out"]).path_join("quality_%s.png" % level))
			if level == "high":
				high = img
			else:
				print("QUALITY %s against high: %.1f dB" % [level, high.compute_image_metrics(img, false)["peak_snr"]])
	ProjectSettings.set_setting(KEY, before)
	var n := func(level: String) -> int: return rows[level]["triangles_in_view"]
	check(n.call("high") > 0 and n.call("high") <= int(rows["high"]["triangles"]), "triangles in view are some of all")
	check(n.call("medium") < n.call("high"), "Medium draws fewer than High")
	check(n.call("low") < n.call("medium"), "Low draws fewer than Medium")
	# Within 2%: a chunk keeps its level between 0.7 and 1 times the limit, so the way it came matters a little.
	check(absi(n.call("ultra") - n.call("high")) <= n.call("high") / 50, "Ultra draws the ground High does")
	check(absi(n.call("high_again") - n.call("high")) <= n.call("high") / 50, "back on High, the same ground")
	print("QUALITY_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(0 if fails == 0 else 1)

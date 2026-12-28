# Landscape3D keeps the meshes of ground left behind for 600 frames and drops them in every 60th. Coming back in that very
# frame, with some meshes to build and the rest kept, must not drop the kept ones: they were built again on the main thread
# as the level was shown (get_stats()'s mesh_builds_late), over a second in one frame of a large landscape.
# godot --headless --path docs/bench/landscape_edits --script kept_meshes_test.gd
extends SceneTree

var fails := 0
var land: Landscape3D
var cam: Camera3D
var frames := 0


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


func next() -> int: # the meshes held after the frame before
	await process_frame
	frames += 1
	return land.get_stats()["meshes"]


func settle() -> void:
	for i in 30:
		await next()
	while land.get_stats()["busy"]:
		await next()


func hills(size: int) -> Image:
	var im := Image.create_empty(size, size, false, Image.FORMAT_RF)
	for y in size:
		for x in size:
			im.set_pixel(x, y, Color(14.0 * sin(x * 0.045) * cos(y * 0.037) + 3.0 * sin(x * 0.31 + y * 0.17), 0, 0))
	return im


func _initialize() -> void:
	var world := Node3D.new()
	get_root().add_child(world)
	await process_frame
	land = Landscape3D.new()
	land.spacing = 2.0
	land.chunk_quads = 16
	land.material = StandardMaterial3D.new()
	land.height_image = hills(1025)
	world.add_child(land)
	land.rebuild()
	cam = Camera3D.new()
	world.add_child(cam)
	var home := Vector3(-700, 30, -700)
	var away := Vector3(700, 30, 700)
	cam.position = home
	cam.make_current()
	await settle()
	# Which frames drop meshes: the count falls while the camera stands still.
	cam.position = away
	await settle()
	var phase := -1
	var held: int = land.get_stats()["meshes"]
	for i in 800:
		var n := await next()
		if n < held:
			phase = (frames - 1) % 60
			break
		held = n
	check(phase >= 0, "meshes left behind are dropped")
	for trip in 4:
		cam.position = home
		await settle()
		cam.position = away
		var left := frames
		await settle()
		while frames - left <= 601 or frames % 60 != phase:
			await next()
		var st := land.get_stats()
		var before: int = st["mesh_builds"]
		var late: int = st["mesh_builds_late"]
		cam.position = home + Vector3(330.0 + 70.0 * trip, 0, 0) # near enough for most of the kept ones, and some new
		await settle()
		st = land.get_stats()
		print("trip %d: %d meshes built on the way back, %d of them late" % [trip, st["mesh_builds"] - before, st["mesh_builds_late"] - late])
		check(st["mesh_builds"] > before, "trip %d: some were to build" % trip)
		check(st["mesh_builds_late"] == late, "trip %d: none on the main thread" % trip)
	print("KEPT_MESHES_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(1 if fails else 0)

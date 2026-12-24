extends SceneTree
# Plants that arrive under rain or snow are drawn into the height field its drops stop on (RainFall3D's shelter) until
# they are part of its kept layer, not for longer (docs/ideas/rain.md, "The shelter while it rains").
# Run (lavapipe works):
#   xvfb-run -a godot --path docs/bench/rain --rendering-driver vulkan --fixed-fps 30 -s arrivals_test.gd
# A MultiMesh of heavy spheres stands in the rain. Its copies are written once, as a block of plants is when a tile joins
# it: the frames it is drawn in after that are counted by triangles.
# Prints PASS/FAIL lines and quits.

var fails := 0


func check(label: String, ok: bool, value) -> void:
	print("%s %s = %s" % ["PASS" if ok else "FAIL", label, value])
	if not ok:
		fails += 1


func counters() -> Dictionary:
	return RenderingServer.get_perf_feature_counters()


# How many times over `frames` frames the tile was drawn into the field, and the field drawn whole.
func drawn(frames: int, tile_ktris: float) -> Array:
	var a := counters()
	for i in frames:
		await process_frame
	var b := counters()
	return [roundi((b["height_field_ktris"] - a["height_field_ktris"]) / tile_ktris), b["height_field_whole"] - a["height_field_whole"], b["height_field_draws"] - a["height_field_draws"]]


func _initialize() -> void:
	root.size = Vector2i(320, 180)
	var world := Node3D.new()
	root.add_child(world)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 1.7, 6)
	world.add_child(cam)
	var ground := MeshInstance3D.new()
	ground.mesh = BoxMesh.new()
	ground.mesh.size = Vector3(60, 1, 60)
	ground.position.y = -0.5
	world.add_child(ground)
	var sphere := SphereMesh.new()
	sphere.radius = 0.3
	sphere.height = 0.6
	sphere.radial_segments = 256
	sphere.rings = 128
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = sphere
	mm.instance_count = 4
	for i in 4:
		mm.set_instance_transform(i, Transform3D(Basis(), Vector3(i - 1.5, 0.3, 0)))
	var tile := MultiMeshInstance3D.new()
	tile.multimesh = mm
	world.add_child(tile)
	var tile_ktris: float = 4 * sphere.get_mesh_arrays()[Mesh.ARRAY_INDEX].size() / 3.0 / 1000.0
	var rain := RainFall3D.new()
	rain.rainfall_rate_override = 20.0
	world.add_child(rain)
	for i in 150:
		await process_frame
	var still: Array = await drawn(60, tile_ktris)
	check("standing, the tile is not drawn (times in 60 frames)", still[0] == 0, still)
	mm.set_instance_transform(3, Transform3D(Basis(), Vector3(1.5, 1.3, 0)))
	var after: Array = await drawn(120, tile_ktris)
	check("written once, drawn until the layer takes it in (times in 120 frames)", after[0] >= 1 and after[0] <= 45, after)
	check("the layer is drawn again for it at most twice", after[1] >= 1 and after[1] <= 2, after[1])
	# One written every 20 frames is drawn over the layer all along, and has it drawn again no more than one that comes once.
	var before := counters()
	for k in 12:
		mm.set_instance_transform(3, Transform3D(Basis(), Vector3(1.5, 0.3 + 0.1 * (k % 2), 0)))
		for i in 20:
			await process_frame
	var often: int = counters()["height_field_whole"] - before["height_field_whole"]
	check("written every 20 frames, 240 frames: the layer is drawn again at most twice", often <= 2, often)
	print("ARRIVALS_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(0 if fails == 0 else 1)

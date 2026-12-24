extends SceneTree
# What a streaming VegetationField3D costs a frame while the camera walks through tiles already placed, with a biome of
# many species of which a tile holds only a few (docs/ideas/vegetation-lod-streaming.md, "The step over placed tiles").
# Run (lavapipe works):
#   xvfb-run -a godot --path docs/bench/vegetation --rendering-driver vulkan --fixed-fps 60 -s tile_scan_test.gd
# First 40 steps of half a metre, each waited for until the field rests: PLACED prints the plants it then draws, to
# compare two builds. Then a walk at 4 m/s: WALK prints the step's processor time.

const KINDS := 130
const COMMON := 18 # The rest grow on slopes over 60 degrees, of which there are none.


func mesh(h: float) -> Mesh:
	var box := BoxMesh.new()
	box.size = Vector3(0.05, h, 0.05)
	var st := SurfaceTool.new()
	st.append_from(box, 0, Transform3D(Basis(), Vector3(0, h * 0.5, 0)))
	st.set_material(StandardMaterial3D.new())
	return st.commit()


# Order does not count: the plants of every MultiMesh the field shows, by place.
func placed(field: Node) -> Array:
	var n := 0
	var sum := 0
	for c in field.get_children(true):
		if c is MultiMeshInstance3D and c.multimesh:
			var mm: MultiMesh = c.multimesh
			for i in (mm.instance_count if mm.visible_instance_count < 0 else mm.visible_instance_count):
				var t := mm.get_instance_transform(i)
				if t.basis.determinant() > 1e-9:
					n += 1
					sum = (sum + hash([c.to_global(t.origin).snappedf(0.001), snappedf(t.basis.y.length(), 0.001)])) & 0xffffffffffff
	return [n, sum]


func _initialize() -> void:
	root.size = Vector2i(64, 64)
	root.disable_3d = true
	var world := Node3D.new()
	root.add_child(world)
	var body := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	shape.shape = BoxShape3D.new()
	shape.shape.size = Vector3(520, 2, 520)
	shape.position.y = -1.0
	body.add_child(shape)
	world.add_child(body)
	var map := TerrainDataMap3D.new()
	map.size = 512.0
	map.resolution = 128
	map.bake_on_ready = false
	world.add_child(map)
	var eye := Node3D.new()
	world.add_child(eye)
	var species: Array[PlantSpecies] = []
	for i in KINDS:
		var s := PlantSpecies.new()
		s.meshes = [mesh(0.2 + 0.01 * (i % 30))]
		s.spacing = 1.2
		s.density = 0.12
		s.visibility_range = 12.0 + 3.0 * (i % 17)
		s.patch_seed = i
		s.set_rule_range(PlantSpecies.RULE_SLOPE, Vector2(0, 30) if i % 7 == 0 and i / 7 < COMMON else Vector2(60, 90))
		species.append(s)
	var field := VegetationField3D.new()
	field.populate_on_ready = false
	field.tile_size = 8.0
	field.forest_floor_enabled = false
	field.biome = Biome.new()
	field.biome.species = species
	field.stream_radius = 80.0
	world.add_child(field)
	field.data_map = field.get_path_to(map)
	field.stream_target = field.get_path_to(eye)
	for i in 4:
		await physics_frame
	map.bake()
	field.streaming = true
	var waited := 0
	for k in 40:
		eye.position.x = 0.5 * k
		await process_frame
		await process_frame
		while not field.is_stream_idle() and waited < 20000:
			await process_frame
			waited += 1
		if k % 4 == 3 or k == 0:
			print("PLACED x=%.1f tiles=%d waited=%d plants=%s" % [eye.position.x, field.get_stream_tile_count(), waited, placed(field)])
	var usec: Array[float] = []
	var before := RenderingServer.get_perf_feature_counters()
	for k in 600:
		eye.position.x += 4.0 / 60.0
		await process_frame
		usec.append(field.get_stream_frame_stats()["stream_ms"] * 1000.0)
	var sorted := usec.duplicate()
	sorted.sort()
	var mean := 0.0
	for u in usec:
		mean += u / usec.size()
	var after := RenderingServer.get_perf_feature_counters()
	var a_frame := func(key: String) -> float: return (after.get(key, 0) - before.get(key, 0)) / float(usec.size())
	print("WALK tiles %d, species %d, step mean %.0f us, median %.0f, p95 %.0f, longest %.0f; a frame: %.0f species of tiles looked at, %.1f built" % [
			field.get_stream_tile_count(), KINDS, mean, sorted[300], sorted[570], sorted[-1], a_frame.call("plant_kinds_looked"), a_frame.call("plant_kinds_built")])
	# A tile here holds some 12 of the 130 species: looking at them all, or building the empty ones, is the fault.
	var tiles := float(field.get_stream_tile_count())
	var ok: bool = a_frame.call("plant_kinds_looked") > 0.0 and a_frame.call("plant_kinds_looked") < 25.0 * tiles and a_frame.call("plant_kinds_built") < 30.0
	print("%s only the species a tile holds are looked at" % ["PASS" if ok else "FAIL"])
	quit(0 if ok else 1)

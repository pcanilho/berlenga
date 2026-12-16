# Paged leaves bench (docs/ideas/cluster-blas-main.md, "Leaves"): the bamboo meadow's species as VegetationField3D
# draws them (generator meshes and plant materials, cluster LOD off, cluster foliage on) in MultiMesh stands, seen
# from standing height against a black sky, so the still's lit pixels are the plants' coverage.
# A/B through override.cfg ([rendering], restart):
#   streaming/raster_pages=false                  vertex path (the meshes' own LODs)
#   streaming/raster_pixel_error=0.0              pages at full detail
#   mesh_lod/lod_change/threshold_pixels=0.0      with raster_pages=false: the full-detail reference
#   gpu_driven/cluster_foliage_coverage_error=N   the foliage hierarchy's coverage bound (px2; 0 = no bound)
#   mesh_shading/cpu_devices=true                 lavapipe (software devices skip mesh shading otherwise)
# Run with --fixed-fps 30: the plant shader's wind reads TIME.
#
# Arguments (after --):
#   --species=LIST    comma list of bamboo, silver, mugwort, paspalum (default all)
#   --frames=N        frames before the still (default 60); the last half are timed
#   --out=PATH        still path (default user://paged_leaves.png)
#   --field           the species as one streamed VegetationField3D (4 m tiles, near/far crossfades, far thinning,
#                     cell swaps) instead of fixed MultiMesh stands: the field path the game draws
#   --move=V          with --field: the camera walks forward at V m/s, so cells stream in and swap while it moves
#   --card-reduction=0  leaf cards keep their size at every distance (the plant shader's card_reduction off, so the
#                     pages build no card rows): how much of the far cover the card reduction's growth holds
#   --jump=F:D        with --field: at frame F the camera jumps D m forward, so a band of cells streams in at once (how
#                     many frames each path takes to draw them: no pop-in means the same frames)
#   --shots=LIST      comma list of frames to save as well, at PATH_N.png (frame-matched A/Bs while cells stream)
# Prints PAGED_LEAVES_BENCH frames=.. cpu_ms=.. gpu_ms=.. coverage=.. out=.. at the end (coverage = lit fraction).
extends Node3D

var _args := {}


func _arg(name: String, fallback: String = "") -> String:
	return _args.get(name, fallback)


func _stand(m: Mesh, count: int, radius: float, seed: int) -> void:
	RenderingServer.mesh_set_cluster_lod(m.get_rid(), false)
	PlantGenerator.set_cluster_foliage(m) # The foliage hierarchy, leaf cards dropped by the card reduction's rule.
	var tris := 0
	for s in m.get_surface_count():
		tris += m.surface_get_array_index_len(s) / 3
	print("PAGED_LEAVES_STAND triangles=%d surfaces=%d copies=%d" % [tris, m.get_surface_count(), count])
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = m
	mm.instance_count = count
	var rng := RandomNumberGenerator.new()
	rng.seed = seed
	for i in count:
		# A half disc ahead of the camera, 1 m to radius + 1 m out.
		var r := radius * sqrt(rng.randf())
		var a := rng.randf() * TAU
		var p := Vector3(cos(a) * r, 0, -sin(a) * r * 0.5 - r * 0.5 - 1.0)
		var basis := Basis(Vector3.UP, rng.randf() * TAU).scaled(Vector3.ONE * rng.randf_range(0.85, 1.15))
		mm.set_instance_transform(i, Transform3D(basis, p))
	var mmi := MultiMeshInstance3D.new()
	mmi.multimesh = mm
	add_child(mmi)


# The meadow's species as the field streams them: patches as the bamboo shot's mix sets them (drawn), each species'
# visibility range from the shot (so near/far crossfades sit in view), over a flat data map.
func _no_card_reduction(m: Mesh) -> void:
	for s in m.get_surface_count():
		var mat := m.surface_get_material(s) as ShaderMaterial
		if mat:
			mat.set_shader_parameter("card_reduction", false)


func _field(species: PackedStringArray, cam: Camera3D) -> VegetationField3D:
	var list: Array[PlantSpecies] = []
	if species.has("bamboo"):
		var bam: Array = PlantGenerator.make_bamboo(2, false)
		(bam[0] as PlantSpecies).patch_cover = 0.45
		list.append(bam[0])
	var herbs := [["silver", PlantGenerator.PRESET_SILVER_GRASS, 1.0, Vector2(0.33, 0.4), 60.0],
			["mugwort", PlantGenerator.PRESET_MUGWORT, 0.3, Vector2(0.37, 0.45), 25.0],
			["paspalum", PlantGenerator.PRESET_PASPALUM, 0.3, Vector2(0.5, 0.7), 25.0]]
	for h in herbs:
		if species.has(h[0]):
			var sp := PlantSpecies.new()
			var meshes: Array[Mesh] = []
			var g := PlantGenerator.new()
			g.preset = h[1]
			g.textures = false
			meshes.assign(g.generate_variants(2))
			if _arg("card-reduction") == "0":
				for m in meshes:
					_no_card_reduction(m)
			sp.meshes = meshes
			sp.spacing = h[2]
			sp.footprint = 0.1
			sp.density = 0.9
			sp.scale_range = h[3]
			sp.visibility_range = h[4]
			list.append(sp)
	var f := VegetationField3D.new()
	f.name = "Field"
	f.far_volume = false
	f.populate_on_ready = false
	f.tile_size = 4.0
	f.streaming = true
	f.stream_radius = 80.0
	var b := Biome.new()
	b.species = list
	f.biome = b
	add_child(f)
	# Flat ground for the map's heights (it reads colliders under it); drawn black, so lit pixels stay the plants'.
	var ground := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(512, 1, 512)
	shape.shape = box
	shape.position.y = -0.5
	ground.add_child(shape)
	add_child(ground)
	var map := TerrainDataMap3D.new()
	map.name = "Map"
	map.size = 256.0
	map.resolution = 128
	add_child(map)
	map.bake()
	f.data_map = f.get_path_to(map)
	f.stream_target = f.get_path_to(cam)
	return f


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var species := _arg("species", "bamboo,silver,mugwort,paspalum").split(",")
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 1.7, 3), Vector3(0, 0.6, -12))
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-45, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0, 0, 0)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.4, 0.45, 0.5)
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var field := _arg("field") != ""
	if field:
		cam.look_at_from_position(Vector3(0, 1.7, 0), Vector3(0, 0.6, -15))
		_field(species, cam)
	if not field and species.has("bamboo"):
		var bamboo: PlantSpecies = PlantGenerator.make_bamboo(2, false)[0]
		_stand(bamboo.near_meshes[0] if bamboo.near_meshes.size() > 0 else bamboo.meshes[0], 40, 40.0, 3)
	var herbs := [["silver", PlantGenerator.PRESET_SILVER_GRASS, 400], ["mugwort", PlantGenerator.PRESET_MUGWORT, 300], ["paspalum", PlantGenerator.PRESET_PASPALUM, 400]]
	for h in herbs:
		if not field and species.has(h[0]):
			var g := PlantGenerator.new()
			g.preset = h[1]
			g.textures = false
			_stand(g.generate_variants(1)[0], h[2], 30.0, h[1])

	var vp := get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)
	var frames := int(_arg("frames", "60"))
	var cpu := 0.0
	var gpu := 0.0
	var timed := 0
	var move := float(_arg("move", "0"))
	var shots := {}
	for k in _arg("shots").split(",", false):
		shots[int(k)] = true
	var out := _arg("out", "user://paged_leaves.png")
	var jump := _arg("jump", "-1:0").split(":")
	for f in frames:
		await get_tree().process_frame
		cam.position.z -= move / 30.0 # --fixed-fps 30: the same place each frame on both sides of an A/B.
		if f == int(jump[0]):
			cam.position.z -= float(jump[1])
		if shots.has(f):
			get_viewport().get_texture().get_image().save_png(out.get_basename() + "_%d.png" % f)
		if f >= frames / 2:
			cpu += RenderingServer.viewport_get_measured_render_time_cpu(vp)
			gpu += RenderingServer.viewport_get_measured_render_time_gpu(vp)
			timed += 1
	var image := get_viewport().get_texture().get_image()
	image.save_png(out)
	image.convert(Image.FORMAT_RGB8)
	var data := image.get_data()
	var lit := 0
	for i in range(0, data.size(), 3):
		if data[i] != 0 or data[i + 1] != 0 or data[i + 2] != 0:
			lit += 1
	print("PAGED_LEAVES_BENCH frames=%d cpu_ms=%.3f gpu_ms=%.3f coverage=%.4f out=%s" % [timed, cpu / maxi(timed, 1), gpu / maxi(timed, 1), float(lit) / float(data.size() / 3), out])
	get_tree().quit()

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
# Prints PAGED_LEAVES_BENCH frames=.. cpu_ms=.. gpu_ms=.. coverage=.. out=.. at the end (coverage = lit fraction).
extends Node3D

var _args := {}


func _arg(name: String, fallback: String = "") -> String:
	return _args.get(name, fallback)


func _stand(m: Mesh, count: int, radius: float, seed: int) -> void:
	RenderingServer.mesh_set_cluster_lod(m.get_rid(), false)
	RenderingServer.mesh_set_cluster_foliage(m.get_rid(), true)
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
	if species.has("bamboo"):
		var bamboo: PlantSpecies = PlantGenerator.make_bamboo(2, false)[0]
		_stand(bamboo.near_meshes[0] if bamboo.near_meshes.size() > 0 else bamboo.meshes[0], 40, 40.0, 3)
	var herbs := [["silver", PlantGenerator.PRESET_SILVER_GRASS, 400], ["mugwort", PlantGenerator.PRESET_MUGWORT, 300], ["paspalum", PlantGenerator.PRESET_PASPALUM, 400]]
	for h in herbs:
		if species.has(h[0]):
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
	for f in frames:
		await get_tree().process_frame
		if f >= frames / 2:
			cpu += RenderingServer.viewport_get_measured_render_time_cpu(vp)
			gpu += RenderingServer.viewport_get_measured_render_time_gpu(vp)
			timed += 1
	var image := get_viewport().get_texture().get_image()
	var out := _arg("out", "user://paged_leaves.png")
	image.save_png(out)
	image.convert(Image.FORMAT_RGB8)
	var data := image.get_data()
	var lit := 0
	for i in range(0, data.size(), 3):
		if data[i] != 0 or data[i + 1] != 0 or data[i + 2] != 0:
			lit += 1
	print("PAGED_LEAVES_BENCH frames=%d cpu_ms=%.3f gpu_ms=%.3f coverage=%.4f out=%s" % [timed, cpu / maxi(timed, 1), gpu / maxi(timed, 1), float(lit) / float(data.size() / 3), out])
	get_tree().quit()

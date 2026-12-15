# Per-record mesh LOD bench (docs/ideas/multimesh-record-lod.md): a field of rocks as MultiMeshes over the path
# tracer's merge cap, so every rock is its own TLAS instance over the shared mesh. With rendering/pathtracing/mesh_lod
# and mesh_lod_per_record on, each rock traces the level the rasterizer would draw it at on its own; off, every rock
# traces full detail (mesh_lod alone picks one level per MultiMesh only for merged ones).
#
# Arguments (after --):
#   --per-record=0|1   rendering/pathtracing/mesh_lod_per_record (default 1)
#   --mesh-lod=0|1     rendering/pathtracing/mesh_lod (default 1)
#   --persistent=0|1   rendering/pathtracing/persistent_instances (default 1)
#   --gpu-records=0|1  rendering/pathtracing/gpu_tlas_records (default 0): the rocks' TLAS records written on the GPU
#   --rows=N           rocks deep (default 40, 4 m apart), 8 across, in 4 MultiMeshes
#   --segments=N       rock sphere segments (default 64)
#   --move=M           the camera moves M metres forward over frames 10..40, then holds (default 0)
#   --bounces=N        path tracing bounces (default 1)
#   --frames=N         frames before the still (default 60); the last half are timed
#   --flip=A,B         at frame A turn persistent_instances off, at frame B turn it back on with gpu_tlas_records on
#                      (the in-launch shot order of the PC batch; the still must match a --gpu-records=1 launch)
#   --out=PATH         still path (default user://record_lod.png)
# Run with --fixed-fps 30 --resolution 320x180. Checks on lavapipe:
#   --per-record=0 vs 1: fewer TLAS primitives; the still differs only where far rocks change level.
#   --move=30 with --persistent=1 vs --persistent=0: identical stills (kept slots follow the camera's LOD changes).
#   --gpu-records=1 vs 0 (still and --move=30): identical stills (the GPU picks the same levels).
# Prints RECORD_LOD_BENCH tlas_instances=.. tlas_primitives=.. triangles_built=.. cpu_ms=.. gpu_ms=.. at the end.
extends Node3D

var _args := {}

func _arg(name: String, fallback: String = "") -> String:
	return _args.get(name, fallback)

# A lumpy rock: a subdivided sphere pushed in and out by value noise (--segments=N around, N/2 rings; 64 = ~4k
# triangles), with generated LODs.
func _rock(rng: RandomNumberGenerator) -> ArrayMesh:
	var sphere := SphereMesh.new()
	sphere.radial_segments = int(_arg("segments", "64"))
	sphere.rings = int(_arg("segments", "64")) / 2
	var arrays := sphere.get_mesh_arrays()
	var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var noise := FastNoiseLite.new()
	noise.seed = rng.randi()
	noise.frequency = 1.7
	for i in verts.size():
		var v := verts[i]
		verts[i] = v * Vector3(1.0, 0.7, 1.2) * (1.0 + 0.35 * noise.get_noise_3dv(v * 2.0))
	arrays[Mesh.ARRAY_VERTEX] = verts
	arrays[Mesh.ARRAY_NORMAL] = null
	arrays[Mesh.ARRAY_TANGENT] = null
	var st := SurfaceTool.new()
	st.create_from_arrays(arrays)
	st.generate_normals()
	var im := ImporterMesh.new()
	im.add_surface(Mesh.PRIMITIVE_TRIANGLES, st.commit_to_arrays())
	im.generate_lods(25.0, 60.0, [])
	var mesh := im.get_mesh()
	var m := StandardMaterial3D.new()
	m.albedo_color = Color(0.45, 0.42, 0.38)
	m.roughness = 0.9
	mesh.surface_set_material(0, m)
	return mesh

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	ProjectSettings.set_setting("rendering/pathtracing/mesh_lod", _arg("mesh-lod", "1") == "1")
	ProjectSettings.set_setting("rendering/pathtracing/mesh_lod_per_record", _arg("per-record", "1") == "1")
	ProjectSettings.set_setting("rendering/pathtracing/persistent_instances", _arg("persistent", "1") == "1")
	ProjectSettings.set_setting("rendering/pathtracing/multimesh_merged_blas_max_triangles", 256)
	ProjectSettings.set_setting("rendering/pathtracing/gpu_tlas_records", _arg("gpu-records", "0") == "1")
	var rng := RandomNumberGenerator.new()
	rng.seed = 11
	var rows := int(_arg("rows", "40"))
	var meshes: Array[ArrayMesh] = []
	for k in 4:
		meshes.append(_rock(rng))
	for k in meshes.size():
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.mesh = meshes[k]
		var mine: Array[Transform3D] = []
		for z in rows:
			for x in 8:
				if (x + z * 8) % meshes.size() != k:
					continue
				var s := rng.randf_range(0.6, 1.4)
				var b := Basis(Vector3.UP, rng.randf() * TAU).scaled(Vector3(s, s, s))
				mine.append(Transform3D(b, Vector3((x - 3.5) * 4.0 + rng.randf_range(-1, 1), 0.2, -z * 4.0 + rng.randf_range(-1, 1))))
		mm.instance_count = mine.size()
		for i in mine.size():
			mm.set_instance_transform(i, mine[i])
		var mmi := MultiMeshInstance3D.new()
		mmi.multimesh = mm
		add_child(mmi)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(80, rows * 4.0 + 40.0)
	ground.mesh = pm
	ground.position = Vector3(0, 0, -rows * 2.0)
	add_child(ground)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, 40, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 2.5, 6.0)
	cam.rotation_degrees = Vector3(-8, 0, 0)
	cam.far = 1000.0
	add_child(cam)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.4, 0.5, 0.7)
	env.pathtracing_enabled = true
	env.pathtracing_samples_per_pixel = 1
	env.pathtracing_max_bounces = int(_arg("bounces", "1"))
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	var vp := get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)
	var frames := int(_arg("frames", "60"))
	var move := float(_arg("move", "0"))
	var cpu := 0.0
	var gpu := 0.0
	var timed := 0
	var flip: PackedStringArray = _arg("flip", "").split(",", false)
	for f in frames:
		if flip.size() == 2 and f == int(flip[0]):
			ProjectSettings.set_setting("rendering/pathtracing/persistent_instances", false)
		if flip.size() == 2 and f == int(flip[1]):
			ProjectSettings.set_setting("rendering/pathtracing/persistent_instances", true)
			ProjectSettings.set_setting("rendering/pathtracing/gpu_tlas_records", true)
		if move != 0.0:
			cam.position.z = 6.0 - move * clampf((f - 10) / 30.0, 0.0, 1.0)
		await get_tree().process_frame
		if f >= frames / 2:
			cpu += RenderingServer.viewport_get_measured_render_time_cpu(vp)
			gpu += RenderingServer.viewport_get_measured_render_time_gpu(vp)
			timed += 1
	var info := func(kind: int) -> int:
		return RenderingServer.viewport_get_render_info(vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, kind)
	var out := _arg("out", "user://record_lod.png")
	get_viewport().get_texture().get_image().save_png(out)
	print("RECORD_LOD_BENCH per_record=%s persistent=%s gpu_records=%s move=%s tlas_instances=%d tlas_primitives=%d triangles_built=%d cpu_ms=%.3f gpu_ms=%.3f out=%s" % [_arg("per-record", "1"), _arg("persistent", "1"), _arg("gpu-records", "0"), move,
			info.call(RenderingServer.VIEWPORT_RENDER_INFO_RT_TLAS_INSTANCES), info.call(RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME),
			info.call(RenderingServer.VIEWPORT_RENDER_INFO_RT_TRIANGLES_BUILT), cpu / maxi(timed, 1), gpu / maxi(timed, 1), out])
	get_tree().quit()

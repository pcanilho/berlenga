# Path-traced cluster LOD bench (docs/ideas/cluster-lod-streaming.md): rows of dense, wind-swayed rocks (captured
# surfaces with a cluster LOD hierarchy) from 3 m to about 250 m, so the cut ranges from full detail to the coarsest
# groups. A/B the cut through override.cfg:
#   [rendering]
#   pathtracing/cluster_lod=false
#
# Arguments (after --):
#   --rocks=N         rocks a row (default 24), 5 rows
#   --segments=N      sphere segments (default 384: about 147 k triangles a rock)
#   --meshes=N        N different rocks, dealt out in turn (default 1: all share one mesh, so small page and level
#                     pools never fill; use 24 for eviction tests)
#   --still           no sway: static surfaces (the cut needs captures; the check that nothing else changed)
#   --raster          raster instead of path traced
#   --frames=N        frames before the still (default 240); the last half are timed
#   --out=PATH        still path (default user://cluster_lod.png)
#   --emissive=E      emissive StandardMaterial3D rocks (energy E), no sun, black sky: emissive light sampling of
#                     cached LOD levels (with --still; StandardMaterial3D emission is light-sampled, shader EMISSION not)
#   --tangents        rocks with tangents
#   --compress        compressed vertex attributes (16-bit positions, axis-angle normal and tangent)
#   --fly=N           the camera flies 200 m down the rows and back over the first N frames (streaming and level
#                     pool evictions run), then holds its start position until the still
# With BERLENGA_CLUSTER_LOD_STATS=1 the engine prints CLUSTER_LOD lines: triangles the cuts trace against full detail
# (needs cluster acceleration structures; none on lavapipe).
# Prints CLUSTER_LOD_BENCH frames=.. cpu_ms=.. gpu_ms=.. prims=.. at the end.
extends Node3D

var _args := {}
var _vp: RID

func _arg(name: String, fallback: String = "") -> String:
	return _args.get(name, fallback)

# A lumpy rock: a sphere pushed in and out by a few octaves of value noise, so simplification has real error.
func _rock(segments: int, noise_seed: int) -> ArrayMesh:
	var sphere := SphereMesh.new()
	sphere.radial_segments = segments
	sphere.rings = segments / 2
	var arrays := sphere.get_mesh_arrays()
	var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var noise := FastNoiseLite.new()
	noise.seed = noise_seed
	noise.fractal_octaves = 5
	noise.frequency = 1.6
	for i in verts.size():
		var v := verts[i]
		verts[i] = v * (1.0 + 0.35 * noise.get_noise_3dv(v * 2.0))
	arrays[Mesh.ARRAY_VERTEX] = verts
	arrays[Mesh.ARRAY_NORMAL] = null
	arrays[Mesh.ARRAY_TANGENT] = null
	var st := SurfaceTool.new()
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	st.create_from(mesh, 0)
	st.generate_normals()
	if _args.has("tangents"):
		st.generate_tangents()
	if _args.has("compress"):
		var compressed := ArrayMesh.new()
		compressed.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, st.commit_to_arrays(), [], {}, Mesh.ARRAY_FLAG_COMPRESS_ATTRIBUTES)
		return compressed
	return st.commit()

func _material() -> Material:
	if _args.has("emissive"):
		var sm := StandardMaterial3D.new()
		sm.albedo_color = Color(0.1, 0.1, 0.1)
		sm.emission_enabled = true
		sm.emission = Color(1.0, 0.7, 0.3)
		sm.emission_energy_multiplier = float(_arg("emissive"))
		return sm
	var code := "shader_type spatial;\n"
	code += "void vertex() {\n"
	if not _args.has("still"):
		code += "\tVERTEX.x += 0.03 * sin(TIME * 1.3 + NODE_POSITION_WORLD.z * 0.4) * (VERTEX.y + 1.0);\n"
	code += "}\nvoid fragment() {\n\tALBEDO = vec3(0.42, 0.38, 0.33);\n\tROUGHNESS = 0.85;\n}\n"
	var sh := Shader.new()
	sh.code = code
	var m := ShaderMaterial.new()
	m.shader = sh
	return m

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var per_row := int(_arg("rocks", "24"))
	var meshes: Array[ArrayMesh] = []
	for m in maxi(int(_arg("meshes", "1")), 1):
		meshes.append(_rock(int(_arg("segments", "384")), 3 + m))
		RenderingServer.mesh_set_cluster_lod(meshes[m].get_rid(), true) # The material only sways it: its LODs hold.
	var mat := _material()
	var rng := RandomNumberGenerator.new()
	rng.seed = 11
	for row in 5:
		for i in per_row:
			var mi := MeshInstance3D.new()
			mi.mesh = meshes[(row * per_row + i) % meshes.size()]
			mi.material_override = mat
			# Distances grow geometrically: 3 m to about 250 m.
			var d := 3.0 * pow(1.2, i)
			mi.position = Vector3((row - 2) * 3.0 + rng.randf_range(-0.5, 0.5), 0.6, -d)
			mi.rotation = Vector3(rng.randf() * TAU, rng.randf() * TAU, 0)
			mi.scale = Vector3.ONE * (0.6 + 0.02 * d)
			add_child(mi)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(600, 600)
	ground.mesh = pm
	add_child(ground)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, 40, 0)
	sun.shadow_enabled = true
	sun.visible = not _args.has("emissive")
	add_child(sun)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 1.6, 1.0)
	cam.rotation_degrees = Vector3(-4, 0, 0)
	cam.far = 1000.0
	add_child(cam)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0, 0, 0) if _args.has("emissive") else Color(0.45, 0.55, 0.75)
	if not _args.has("raster"):
		env.pathtracing_enabled = true
		env.pathtracing_samples_per_pixel = 1
		env.pathtracing_max_bounces = 2
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	_vp = get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(_vp, true)
	var frames := int(_arg("frames", "240"))
	var cpu := 0.0
	var gpu := 0.0
	var timed := 0
	var fly := int(_arg("fly", "0"))
	for f in frames:
		if fly > 0:
			# Out and back: 0 -> 200 m -> 0 over fly frames, then still at the start.
			var t := clampf(float(f) / float(fly), 0.0, 1.0)
			cam.position.z = 1.0 - 200.0 * (1.0 - absf(2.0 * t - 1.0))
		await get_tree().process_frame
		if f >= frames / 2:
			cpu += RenderingServer.viewport_get_measured_render_time_cpu(_vp)
			gpu += RenderingServer.viewport_get_measured_render_time_gpu(_vp)
			timed += 1
	var prims := RenderingServer.viewport_get_render_info(_vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME)
	var out := _arg("out", "user://cluster_lod.png")
	get_viewport().get_texture().get_image().save_png(out)
	print("CLUSTER_LOD_BENCH frames=%d cpu_ms=%.3f gpu_ms=%.3f prims=%d out=%s" % [timed, cpu / maxi(timed, 1), gpu / maxi(timed, 1), prims, out])
	get_tree().quit()

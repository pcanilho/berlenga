# Displaced surfaces and cluster LOD (tools/precheck.sh). Four grids of 32768 triangles with no LODs of their own:
#   raised   flat, raised to hills by its material (a heightfield, a water surface): must draw every triangle
#   asked    the same with RenderingServer.mesh_set_cluster_lod(true): simplified flat, so it must lose its hills (this
#            shows that the check can fail)
#   built    the hills in the mesh: simplified within the error allowed
#   biased   the same with a LOD bias of 1000: must draw every triangle
# Each is shot with the cluster LOD off (the reference), with it on, and from streamed pages, in one launch.
extends Node3D

const N := 128
const NAMES: Array[String] = ["raised", "asked", "built", "biased"]
const RAISE := "VERTEX.y += 0.6 * sin(VERTEX.x * 3.0) * cos(VERTEX.z * 3.3);"
# Pixels that may differ, of 28800 a grid: none for a grid drawn whole, a loose bound for the simplified one (-1: must differ).
const ALLOWED: Array[int] = [0, -1, 2000, 0]


func _grid(p_flat: bool) -> ArrayMesh:
	var v := PackedVector3Array()
	var n := PackedVector3Array()
	var ix := PackedInt32Array()
	for z in N + 1:
		for x in N + 1:
			var p := Vector3(x * 6.0 / N - 3.0, 0.0, z * 6.0 / N - 3.0)
			if not p_flat:
				p.y = 0.6 * sin(p.x * 3.0) * cos(p.z * 3.3)
			v.push_back(p)
			n.push_back(Vector3.UP)
	for z in N:
		for x in N:
			var i := z * (N + 1) + x
			ix.append_array([i, i + 1, i + N + 1, i + 1, i + N + 2, i + N + 1])
	var a := []
	a.resize(Mesh.ARRAY_MAX)
	a[Mesh.ARRAY_VERTEX] = v
	a[Mesh.ARRAY_NORMAL] = n
	a[Mesh.ARRAY_INDEX] = ix
	var m := ArrayMesh.new()
	m.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, a)
	return m


func _shot(p_frames: int) -> Image:
	for i in p_frames:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	return get_viewport().get_texture().get_image()


# Pixels of each quarter of the view (one grid each) that differ by more than 8 of 255 in a channel.
func _differ(p_a: Image, p_b: Image) -> Array[int]:
	var out: Array[int] = [0, 0, 0, 0]
	for y in p_a.get_height():
		for x in p_a.get_width():
			var a := p_a.get_pixel(x, y)
			var b := p_b.get_pixel(x, y)
			if maxf(maxf(absf(a.r - b.r), absf(a.g - b.g)), absf(a.b - b.b)) > 8.0 / 255.0:
				out[x * 4 / p_a.get_width()] += 1
	return out


func _ready() -> void:
	for i in 4:
		var s := Shader.new()
		s.code = "shader_type spatial;\nrender_mode unshaded;\nvarying vec3 p;\nvoid vertex() { %s p = VERTEX; }\nvoid fragment() { ALBEDO = fract(p * vec3(1.0, 4.0, 1.0)); }" % (RAISE if i < 2 else "")
		var m := ShaderMaterial.new()
		m.shader = s
		var mi := MeshInstance3D.new()
		mi.mesh = _grid(i < 2)
		if i == 1:
			RenderingServer.mesh_set_cluster_lod(mi.mesh.get_rid(), true)
		if i == 3:
			mi.lod_bias = 1000.0
		mi.material_override = m
		mi.position.x = (i - 1.5) * 7.0
		mi.custom_aabb = AABB(Vector3(-3, -1, -3), Vector3(6, 2, 6))
		add_child(mi)
	var cam := Camera3D.new()
	add_child(cam)
	cam.fov = 5.1 # 28 m across at the grids: a quarter of the view each
	cam.look_at_from_position(Vector3(0, 60, 65), Vector3.ZERO)
	cam.current = true
	var out_dir := ""
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out_dir = a.trim_prefix("--out=")
	# The hierarchies and the pages are built on worker threads: a fixed wait, then the control says whether they came.
	ProjectSettings.set_setting("rendering/streaming/raster_pages", false)
	ProjectSettings.set_setting("rendering/gpu_driven/cluster_culling", false)
	var whole := await _shot(60)
	ProjectSettings.set_setting("rendering/gpu_driven/cluster_culling", true)
	var shots := {"clusters": await _shot(20)}
	ProjectSettings.set_setting("rendering/streaming/raster_pages", true)
	shots["pages"] = await _shot(60)
	var fail := false
	for path: String in shots:
		var d := _differ(whole, shots[path])
		for i in 4:
			var ok := d[i] > 2000 if ALLOWED[i] < 0 else d[i] <= ALLOWED[i]
			fail = fail or not ok
			print("displaced_lod %s %s differing_px=%d %s" % [path, NAMES[i], d[i], "ok" if ok else "FAIL"])
		if not out_dir.is_empty():
			(shots[path] as Image).save_png(out_dir.path_join(path + ".png"))
	if not out_dir.is_empty():
		whole.save_png(out_dir.path_join("whole.png"))
	print("DISPLACED_LOD done %s" % ("FAIL" if fail else "PASS"))
	get_tree().quit(1 if fail else 0)

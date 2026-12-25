extends SceneTree
# What vertex() hands to fragment() on the copies of a MultiMesh, path traced against raster. A merged MultiMesh is traced
# as one mesh in the node's space, and its hits run vertex() again: they must give it each copy's own space, as raster
# does (docs/ideas/displaced-hit-varyings.md). The copies are turned, scaled and spaced off the checker's period, so a
# varying read in the node's space draws other squares. Each row is one case; the colours are light of the surface's own.
#
#   godot --path docs/bench/displaced_varyings --script res://copies_test.gd [-- --out=dir --only=row,row]

const COPIES := 5
const FRAMES := 12
const LIMIT := 0.12 # of a row's pixels, where squares' edges fall otherwise

const SHADER := """
shader_type spatial;
render_mode cull_disabled%s;
varying vec3 v;
void vertex() {
	v = %s;
	%s
}
void fragment() {
	vec3 at = %s;
	vec2 c = floor(at.xz * 2.5 + 0.13);
	ALBEDO = vec3(0.0);
	SPECULAR = 0.0;
	EMISSION = mix(vec3(0.1, 0.1, 0.6), vec3(0.9, 0.7, 0.1), mod(c.x + c.y, 2.0));
}
"""
const MOVED := "VERTEX.y += 0.1 * sin(VERTEX.x * 2.5); VERTEX.x += 0.05;"
const WORLD := "(MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz"

const PLANT := "(ASSEMBLY_MATRIX * vec4(VERTEX, 1.0)).xyz"
const PARTS := "VERTEX + 0.7 * (ASSEMBLY_PART_MATRIX * vec4(VERTEX, 1.0)).xyz + 0.37 * ASSEMBLY_MATRIX[3].xyz"
const RIGGED := "VERTEX + 0.7 * (ASSEMBLY_MATRIX * vec4(VERTEX, 1.0)).xyz"
const IN_NODE := "(inverse(MODEL_MATRIX) * INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz" # In fragment(), where MODEL_MATRIX is the node's.

# Name, the varying, what vertex() moves, the copies' fields ("custom", "color", "bones" and how many, or none), whether
# a surface that doesn't move is merged too (RenderingServer.multimesh_set_rt_merged), what fragment() draws, and what
# owns the copies when they are its parts (RenderingServer.mesh_set_parts). Rows whose shaders differ in their render
# modes alone must not hold the same code: lavapipe draws both twice as bright, as if it ran two equal hit groups each.
const ROWS := [
	["moved, no fields", "VERTEX", MOVED, "", false, "v"],
	["moved, custom data", "VERTEX", MOVED, "custom", false, "v"],
	["moved, colours", "VERTEX", MOVED, "color", false, "v"],
	["still, no fields", "VERTEX", "", "", false, "v"],
	["still and merged, no fields", "VERTEX", "", "", true, "v"],
	["still and merged, custom data", "VERTEX", "", "custom", true, "v"],
	["moved, world position", WORLD, MOVED, "", false, "v"],
	["still and merged, world position", WORLD, "", "", true, "v"],
	["moved, custom data, the plant's matrix", PLANT, MOVED, "custom", false, "v"],
	["still, the plant's matrix", PLANT, "", "", false, "v"],
	["parts of one mesh, moved", PARTS, MOVED, "", true, "v", "mesh"],
	["parts of one mesh, still, custom data", PARTS, "", "custom", true, "v", "mesh"],
	["parts of a MultiMesh's copy, moved", PARTS, MOVED, "", true, "v", "copy"],
	["parts of a MultiMesh's copy, still", PARTS, "", "", true, "v", "copy"],
	["parts of a MultiMesh's copy, still, custom data", PARTS, "", "custom", true, "v", "copy"],
	["4 bones a copy, moved", RIGGED, MOVED, "bones 4", false, "v"],
	["13 bones a copy, moved, world position", WORLD + " * 1.01", MOVED, "bones 13", false, "v"],
	["moved, no fields, node's matrix", "VERTEX", MOVED, "", false, IN_NODE],
	["moved, custom data, node's matrix", "VERTEX", MOVED, "custom", false, IN_NODE],
	["still and merged, node's matrix", "VERTEX", "", "", true, IN_NODE],
]

var env := Environment.new()
var kept: Array[MultiMesh] = [] # Parts are held by their RIDs alone.

func _init() -> void:
	_run.call_deferred()

func _run() -> void:
	var out := ""
	var only: Array[int] = []
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="): out = a.substr(6)
		elif a.begins_with("--only="):
			for row in a.substr(7).split(","): only.push_back(int(row))
	root.size = Vector2i(640, 960) # The Precheck opens a window of 64 pixels.
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	env.pathtracing_samples_per_pixel = 1
	env.pathtracing_max_bounces = 0
	var world := WorldEnvironment.new()
	world.environment = env
	root.add_child(world)
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = ROWS.size() * 1.6
	camera.position = Vector3(0, 10, 0)
	camera.rotation_degrees = Vector3(-90, 0, 0)
	root.add_child(camera)
	for row in ROWS.size():
		if only.is_empty() or row in only:
			root.add_child(_row(row))
	var images: Array[Image] = []
	for traced in [false, true]:
		env.pathtracing_enabled = traced
		for i in FRAMES:
			await process_frame
		await RenderingServer.frame_post_draw
		images.push_back(root.get_texture().get_image())
		if out != "":
			images[-1].save_png(out.path_join("copies_traced.png" if traced else "copies_raster.png"))
	var ok := true
	var height := images[0].get_height() / float(ROWS.size())
	for row in ROWS.size():
		if not only.is_empty() and row not in only:
			continue
		var seen := 0
		var other := 0
		for y in range(int(row * height), int((row + 1) * height)):
			for x in images[0].get_width():
				var a := images[0].get_pixel(x, y)
				var b := images[1].get_pixel(x, y)
				if maxf(a.r, a.b) < 0.05 and maxf(b.r, b.b) < 0.05:
					continue
				seen += 1
				if absf(a.r - b.r) > 0.2 or absf(a.b - b.b) > 0.2:
					other += 1
		var share := other / maxf(seen, 1.0)
		var good := seen > 200 and share < LIMIT
		ok = ok and good
		print("%s %s: %.1f%% of %d pixels are another square than in raster" % ["PASS" if good else "FAIL", ROWS[row][0], 100.0 * share, seen])
	print("COPIES_RESULT ", "PASS" if ok else "FAIL")
	quit(0 if ok else 1)

func _row(p_row: int) -> GeometryInstance3D:
	var spec: Array = ROWS[p_row]
	var bones := int(spec[3].get_slice(" ", 1)) if spec[3].begins_with("bones") else 1
	var shader := Shader.new()
	shader.code = SHADER % [", particle_trails" if bones > 1 else "", spec[1], spec[2], spec[5]]
	var material := ShaderMaterial.new()
	material.shader = shader
	var tile := PlaneMesh.new()
	tile.size = Vector2(1.1, 1.1)
	tile.subdivide_width = 11
	tile.subdivide_depth = 11
	tile.material = material
	var mesh: Mesh = tile
	if bones > 1:
		mesh = _rigged(tile, material)
	var copies := MultiMesh.new()
	copies.transform_format = MultiMesh.TRANSFORM_3D
	copies.use_custom_data = spec[3] == "custom" or bones > 1
	copies.use_colors = spec[3] == "color" or bones > 1
	copies.mesh = mesh
	copies.bones_per_instance = bones
	copies.instance_count = COPIES * bones
	for record in COPIES * bones:
		var i := record / bones # Every bone of a copy where the copy is.
		var turn := 0.35 * i + 0.2
		var at := (i - 0.5 * (COPIES - 1)) * 1.73
		var size := 0.8 + 0.08 * i
		copies.set_instance_transform(record, Transform3D(Basis(Vector3.UP, turn).scaled(Vector3.ONE * size), Vector3(at, 0.0, 0.0)))
		if copies.use_custom_data:
			copies.set_instance_custom_data(record, Color(1, 1, 1, 1))
		if copies.use_colors:
			copies.set_instance_color(record, Color(1, 1, 1, 1))
	RenderingServer.multimesh_set_rt_merged(copies.get_rid(), spec[4])
	var node: GeometryInstance3D
	if spec.size() < 7:
		node = MultiMeshInstance3D.new()
		node.multimesh = copies
	else:
		# The owner: a speck under the first tile.
		var speck := QuadMesh.new()
		speck.size = Vector2(0.01, 0.01)
		var owner := ArrayMesh.new()
		owner.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, speck.get_mesh_arrays())
		RenderingServer.mesh_set_parts(owner.get_rid(), [copies.get_rid()])
		if spec[6] == "mesh":
			node = MeshInstance3D.new()
			node.mesh = owner
		else:
			var plants := MultiMesh.new()
			plants.transform_format = MultiMesh.TRANSFORM_3D
			plants.mesh = owner
			plants.instance_count = 1
			plants.set_instance_transform(0, Transform3D(Basis(Vector3.UP, 0.04), Vector3(0.1, 0, 0.05)))
			node = MultiMeshInstance3D.new()
			node.multimesh = plants
	kept.push_back(copies)
	node.position = Vector3(0.21, 0, (p_row - 0.5 * (ROWS.size() - 1)) * 1.6)
	return node

# The tile on its first bone.
func _rigged(p_tile: PlaneMesh, p_material: Material) -> ArrayMesh:
	var arrays := p_tile.get_mesh_arrays()
	var count: int = arrays[Mesh.ARRAY_VERTEX].size()
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	for i in count:
		bones.append_array([0, 0, 0, 0])
		weights.append_array([1.0, 0.0, 0.0, 0.0])
	arrays[Mesh.ARRAY_BONES] = bones
	arrays[Mesh.ARRAY_WEIGHTS] = weights
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	mesh.surface_set_material(0, p_material)
	return mesh

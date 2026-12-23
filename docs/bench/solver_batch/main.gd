extends Node3D
# Several cloths and strand hairs stepped in the same frame, one hair resting on a cloth: their GPU passes run side by
# side (SolverPassBatch), and the picture must match the one with each solver run on its own.
#
# godot --path docs/bench/solver_batch --rendering-driver vulkan --fixed-fps 30 -- [options]
#   --frames=N   frames before the still (default 40)
#   --out=PATH   where it goes
#   --apart      no hair rests on a cloth, and --strands=N for each hair (default 900 to 3700). A cloth's distance
#                field is not the same from run to run (triangles tie for a cell), so only without it do two launches,
#                or two builds, give the same picture to the last bit
# BERLENGA_SOLVERS_ONE_BY_ONE=1 in the environment: each solver on its own. The order in which points reach a hash grid
# changes from run to run on the GPU, so strand and cloth self-collision are off here and the pictures match exactly.
const COUNT := 5
var args := {}


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	var e := Environment.new()
	e.background_mode = Environment.BG_COLOR
	e.background_color = Color(0.35, 0.4, 0.45)
	e.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	e.ambient_light_color = Color(0.6, 0.7, 0.8)
	var we := WorldEnvironment.new()
	we.environment = e
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, -40, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var cam := Camera3D.new()
	add_child(cam)
	cam.fov = 40
	cam.look_at_from_position(Vector3(0, 0.3, 3.2), Vector3(0, -0.1, 0))
	for i in COUNT:
		_figure(Vector3(0.6 * (i - 0.5 * (COUNT - 1)), 0, 0), i)
	for f in int(args.get("frames", "40")):
		await RenderingServer.frame_post_draw
	var im := get_viewport().get_texture().get_image()
	if args.has("out"):
		im.save_png(args["out"])
	print("SOLVER_BATCH done")
	get_tree().quit()


# A capelet of its own mesh density, so the solvers' chains differ in length, and hair over it.
func _figure(at: Vector3, i: int) -> void:
	var root := Node3D.new()
	root.position = at
	add_child(root)
	var cape := MeshInstance3D.new()
	cape.mesh = _capelet(8 + 2 * i, 24 + 8 * i)
	var m := StandardMaterial3D.new()
	m.albedo_color = Color.from_hsv(0.13 * i, 0.4, 0.6)
	m.cull_mode = BaseMaterial3D.CULL_DISABLED
	cape.material_override = m
	var skel := Skeleton3D.new()
	skel.add_bone("spine")
	root.add_child(skel)
	var skin := Skin.new()
	skin.add_named_bind("spine", Transform3D())
	cape.skin = skin
	root.add_child(cape)
	cape.skeleton = cape.get_path_to(skel)
	var cloth := PhysXSkinnedCloth3D.new()
	cloth.collide_with_body = false
	cloth.self_collision = false
	cloth.max_distances = _capelet_distances(cape.mesh)
	root.add_child(cloth)
	cloth.mesh_instance_path = cloth.get_path_to(cape)
	var head := SphereMesh.new()
	head.radius = 0.1
	head.height = 0.22
	var hm := MeshInstance3D.new()
	hm.mesh = head
	root.add_child(hm)
	var g := HairGroom.new()
	g.grow_on_mesh(head, 0, int(args.get("strands", str(900 + 700 * i))), 0.3, 12, null, Vector3(0, 0.11, -0.03), 0.8, 0.8, 0.01, 9.0, 0.02, 11 + i)
	var h := PhysXHair3D.new()
	h.groom = g
	h.root_width = 0.0008
	h.tip_width = 0.0003
	h.lod_enabled = false
	h.cards_enabled = i % 2 == 0
	h.strand_collision = false
	h.wind = Vector3(4.0, 0.3, 1.0)
	h.collision_spheres = PackedVector4Array([Vector4(0, 0, 0, 0.1)])
	root.add_child(h)
	if i % 2 == 1 and not args.has("apart"):
		h.collision_cloth = h.get_path_to(cloth)


func _capelet(rings: int, segs: int) -> ArrayMesh:
	var verts := PackedVector3Array()
	var normals := PackedVector3Array()
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	var idx := PackedInt32Array()
	for r in rings + 1:
		var th := deg_to_rad(lerpf(35.0, 80.0, float(r) / rings))
		for sg in segs:
			var ph := TAU * sg / segs
			var d := Vector3(sin(th) * cos(ph), cos(th), sin(th) * sin(ph))
			verts.append(Vector3(0, -0.27, 0) + d * 0.19)
			normals.append(d)
			bones.append_array([0, 0, 0, 0])
			weights.append_array([1.0, 0.0, 0.0, 0.0])
	for r in rings:
		for sg in segs:
			var a := r * segs + sg
			var b := r * segs + (sg + 1) % segs
			idx.append_array([a, b, a + segs, b, b + segs, a + segs])
	var arr := []
	arr.resize(Mesh.ARRAY_MAX)
	arr[Mesh.ARRAY_VERTEX] = verts
	arr[Mesh.ARRAY_NORMAL] = normals
	arr[Mesh.ARRAY_BONES] = bones
	arr[Mesh.ARRAY_WEIGHTS] = weights
	arr[Mesh.ARRAY_INDEX] = idx
	var m := ArrayMesh.new()
	m.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arr)
	return m


# The capelet held at its neck, its hem free to move 3 cm.
func _capelet_distances(p_mesh: ArrayMesh) -> PackedFloat32Array:
	var verts: PackedVector3Array = p_mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
	var top := -1e9
	var low := 1e9
	for v in verts:
		top = maxf(top, v.y)
		low = minf(low, v.y)
	var out := PackedFloat32Array()
	for v in verts:
		out.append(0.03 * clampf((top - v.y) / maxf(top - low, 1e-4), 0.0, 1.0))
	return out



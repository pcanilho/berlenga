extends Node3D
# Run: godot --path docs/bench/hair_binding [-- --nobind]; prints BIND lines (any GPU, lavapipe too, about 3 s).
# -- --head=HEAD.glb --groom=DIR: a real head and its grooms, see head.gd.
# Skinning binding check: a skinned patch with one blend shape; hair grown on it; the patch morphs
# and a bone turns; the strands' roots and second points read back and compared with the deformed
# triangles. --nobind: the hair follows its node (the control).
const N := 12
const PPS := 5
var mi: MeshInstance3D
var sk: Skeleton3D
var h: PhysXHair3D
var groom: HairGroom
var verts := PackedVector3Array()
var deltas := PackedVector3Array()
var bones := PackedInt32Array()
var weights := PackedFloat32Array()
var idx := PackedInt32Array()

func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	for a in args:
		if a.begins_with("--head="): # a real head and its grooms: head.gd
			var hm: Node3D = load("res://head.gd").new()
			add_child(hm)
			return
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 0.3, 0.4), Vector3(0, 0, 0))
	# A 10 cm patch, N x N quads; the blend shape lifts the +x half up to 3 cm (a jaw-like change).
	for z in N + 1:
		for x in N + 1:
			var p := Vector3((x / float(N) - 0.5) * 0.1, 0.0, (z / float(N) - 0.5) * 0.1)
			verts.append(p)
			var t := clampf(p.x / 0.05, 0.0, 1.0)
			deltas.append(Vector3(0, 0.03 * t, 0.01 * t * t))
			var w1 := clampf(0.5 + p.x / 0.06, 0.0, 1.0)
			bones.append_array(PackedInt32Array([0, 1, 0, 0]))
			weights.append_array(PackedFloat32Array([1.0 - w1, w1, 0, 0]))
	for z in N:
		for x in N:
			var a := z * (N + 1) + x
			idx.append_array(PackedInt32Array([a, a + 1, a + N + 1, a + 1, a + N + 2, a + N + 1]))
	var normals := PackedVector3Array()
	for i in verts.size():
		normals.append(Vector3.UP)
	var arr := []
	arr.resize(Mesh.ARRAY_MAX)
	arr[Mesh.ARRAY_VERTEX] = verts
	arr[Mesh.ARRAY_NORMAL] = normals
	arr[Mesh.ARRAY_INDEX] = idx
	arr[Mesh.ARRAY_BONES] = bones
	arr[Mesh.ARRAY_WEIGHTS] = weights
	var shape := []
	shape.resize(Mesh.ARRAY_MAX)
	shape[Mesh.ARRAY_VERTEX] = deltas
	shape[Mesh.ARRAY_NORMAL] = normals
	var mesh := ArrayMesh.new()
	mesh.blend_shape_mode = Mesh.BLEND_SHAPE_MODE_RELATIVE
	mesh.add_blend_shape("lift")
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arr, [shape])
	sk = Skeleton3D.new()
	sk.add_bone("root")
	sk.add_bone("jaw")
	sk.set_bone_parent(1, 0)
	sk.set_bone_rest(1, Transform3D(Basis(), Vector3(0.02, 0, 0)))
	sk.set_bone_pose_position(1, Vector3(0.02, 0, 0))
	sk.position = Vector3(0.1, 0.2, -0.05)
	add_child(sk)
	var skin := Skin.new()
	skin.add_bind(0, Transform3D())
	skin.add_bind(1, Transform3D(Basis(), Vector3(0.02, 0, 0)).affine_inverse())
	mi = MeshInstance3D.new()
	mi.mesh = mesh
	mi.skin = skin
	sk.add_child(mi)
	mi.skeleton = NodePath("..")
	groom = HairGroom.new()
	groom.grow_on_mesh(mesh, 0, 400, 0.03, PPS, null, Vector3(0, -1, 0), 0.0, 0.2, 0.0, 0.0, 0.0, 7)
	h = PhysXHair3D.new()
	h.groom = groom
	h.simplify_tolerance = 0.0
	h.lod_enabled = false
	h.cards_enabled = false
	h.guide_ratio = 1.0
	h.use_world_gravity = false
	h.fixed_gravity = Vector3.ZERO
	h.wind = Vector3.ZERO
	h.weather_wind = false
	h.volume_enabled = false
	sk.add_child(h) # the groom is in the mesh's space: the hair node sits where the mesh does
	if not args.has("--nobind"):
		h.binding_mesh = h.get_path_to(mi)
	for i in 10:
		await get_tree().process_frame
	_report("rest", 0.0)
	mi.set_blend_shape_value(0, 1.0)
	sk.set_bone_pose_rotation(1, Quaternion(Vector3(0, 0, 1), deg_to_rad(25.0)))
	sk.rotation = Vector3(0.3, 0.5, 0.0)
	for i in 10:
		await get_tree().process_frame
	_report("deformed", 1.0)
	# The same hair from far away, drawn by its clumps' thick strands: they ride the skin too, and the
	# hair's bounds (culling, deep shadows) go where the skin went.
	h.card_count = 48
	h.cards_enabled = true
	cam.look_at_from_position(sk.position + Vector3(0, 6, 8), sk.position)
	for i in 10:
		await get_tree().process_frame
	_report_thick(1.0)
	get_tree().quit(fails)

var fails := 0

func _report_thick(w: float) -> void:
	var tex: Texture2DRD = null
	var box := AABB()
	for c in h.get_children(true):
		if c is MeshInstance3D and c.visible and not c.is_queued_for_deletion() and c.material_override is ShaderMaterial and c.material_override.get_shader_parameter("hair_positions") is Texture2DRD:
			tex = c.material_override.get_shader_parameter("hair_positions")
			box = c.global_transform * c.custom_aabb
	var f := RenderingServer.get_rendering_device().texture_get_data(tex.texture_rd_rid, 0).to_float32_array()
	var skin := PackedVector3Array()
	for i in verts.size():
		skin.append(_deform(i, w))
	var worst := 0.0
	var outside := 0
	for c in h.card_count: # the clumps' strands fill the first slots, PPS points each
		var o := c * PPS * 4
		var p := h.global_transform * Vector3(f[o], f[o + 1], f[o + 2])
		var best := 1e9
		for v in skin:
			best = minf(best, p.distance_to(v))
		worst = maxf(worst, best)
		if not box.has_point(p):
			outside += 1
	# The skin's vertices are 8.3 mm apart and a clump's root is the mean of its strands' roots.
	var ok := worst < 0.01 and outside == 0
	fails += 0 if ok else 1
	print("BIND thick strands: %s, %d roots, worst %.1f mm from the skin, %d outside the hair's bounds" % ["PASS" if ok else "FAIL", h.card_count, 1000.0 * worst, outside])

func _deform(i: int, w: float) -> Vector3:
	var v := verts[i] + deltas[i] * w
	var p := Vector3.ZERO
	var ws := 0.0
	for k in 4:
		var wt := weights[i * 4 + k]
		if wt <= 0.0:
			continue
		var b := bones[i * 4 + k]
		var bind: Transform3D = mi.skin.get_bind_pose(b)
		p += (sk.global_transform * sk.get_bone_global_pose(b) * bind) * v * wt
		ws += wt
	return p / ws

func _frame(a: Vector3, b: Vector3, c: Vector3, bary: Vector3) -> Transform3D:
	var x := (b - a).normalized()
	var z := (b - a).cross(c - a).normalized()
	var y := z.cross(x)
	return Transform3D(Basis(x, y, z), a * bary.x + b * bary.y + c * bary.z)

func _report(label: String, w: float) -> void:
	var ri: MeshInstance3D = null
	var tex: Texture2DRD = null
	for c in h.get_children(true):
		if c is MeshInstance3D and c.material_override is ShaderMaterial and c.material_override.get_shader_parameter("hair_positions") is Texture2DRD and c.material_override.get_shader_parameter("hair_previous_positions") != null:
			ri = c
			tex = c.material_override.get_shader_parameter("hair_positions")
			break
	var rd := RenderingServer.get_rendering_device()
	var data := rd.texture_get_data(tex.texture_rd_rid, 0)
	var f := data.to_float32_array()
	var to_world: Transform3D = ri.global_transform
	var roots := []
	var seconds := []
	var texels := f.size() / 4
	for t in texels:
		if f[t * 4 + 3] == 0.0 and t + 1 < texels:
			roots.append(to_world * Vector3(f[t * 4], f[t * 4 + 1], f[t * 4 + 2]))
			seconds.append(to_world * Vector3(f[t * 4 + 4], f[t * 4 + 5], f[t * 4 + 6]))
	var pts := groom.points
	var tris := groom.root_triangles
	var bary := groom.root_barycentrics
	var worst_root := 0.0
	var worst_angle := 0.0
	var sum_root := 0.0
	for s in groom.get_strand_count():
		var t := tris[s]
		var ia := idx[t * 3]
		var ib := idx[t * 3 + 1]
		var ic := idx[t * 3 + 2]
		var rest_f := _frame(verts[ia], verts[ib], verts[ic], bary[s])
		var now_f := _frame(_deform(ia, w), _deform(ib, w), _deform(ic, w), bary[s])
		var m := now_f * rest_f.affine_inverse()
		var want0 := m * pts[s * PPS]
		var want1 := m * pts[s * PPS + 1]
		var best := 1e9
		var bi := -1
		for r in roots.size():
			var d: float = roots[r].distance_to(want0)
			if d < best:
				best = d
				bi = r
		worst_root = max(worst_root, best)
		sum_root += best
		var got_dir: Vector3 = (seconds[bi] - roots[bi]).normalized()
		var want_dir := (want1 - want0).normalized()
		worst_angle = max(worst_angle, rad_to_deg(got_dir.angle_to(want_dir)))
	print("BIND %s: %d roots read, root error mean %.3f mm worst %.3f mm, second point angle worst %.2f deg" % [label, roots.size(), 1000.0 * sum_root / groom.get_strand_count(), 1000.0 * worst_root, worst_angle])

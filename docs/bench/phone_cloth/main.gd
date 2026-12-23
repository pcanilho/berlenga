extends "res://phone_scene.gd"
# Cloth, soft bodies and hair on a phone. PhysX solves cloth and soft bodies on NVIDIA cards only: a phone runs the
# processor's XPBD solver (PhysXCloth3D, SoftBody3D) and compute shaders (PhysXSkinnedCloth3D, PhysXHair3D). Each must
# hang, move and be drawn.

var flag: Node3D


func _ready() -> void:
	if not stage("phone_cloth"):
		return
	cam.look_at_from_position(Vector3(0, 1.5, 4.6), Vector3(0, 1.1, 0))
	cam.fov = 50
	var curtain := _cloth(Vector2(0.9, 1.3), 24, 32, 1, Color(0.6, 0.12, 0.1), Vector3(-2.0, 1.75, 0))
	flag = _cloth(Vector2(0.8, 0.5), 24, 16, 3, Color(0.85, 0.75, 0.3), Vector3(-0.9, 1.9, 0))
	if flag:
		flag.set("wind", Vector3(6, 0, -1))
	var ball := _soft(Vector3(0.0, 0.8, 0.4))
	var sheet := _sheet(Vector3(1.0, 2.1, 0))
	var hair := _hair(Vector3(2.0, 1.5, 0))
	await run("start", 5)
	var before := await shot("start")
	await run("hang", 85)
	var after := await shot("end")
	number("changed_share", changed(before, after))

	if curtain:
		var box: AABB = curtain.global_transform * (curtain as VisualInstance3D).get_aabb()
		number("curtain_bottom_m", box.position.y)
		check(box.size.y > 1.0 and box.size.y < 1.6, "the curtain hangs to its length (%.2f m)" % box.size.y)
		check(not curtain.call("is_gpu_accelerated"), "the curtain is solved on the processor")
	if flag:
		var box: AABB = (flag as VisualInstance3D).get_aabb()
		check(box.size.x > 0.4, "the wind holds the flag out (%.2f m)" % box.size.x)
	var low := INF
	var high := -INF
	for p in ball.get_meta("points"):
		var y := PhysicsServer3D.soft_body_get_point_global_position(ball.get_physics_rid(), p).y
		low = minf(low, y)
		high = maxf(high, y)
	number("ball_low_m", low)
	number("ball_high_m", high)
	check(low > -0.05 and low < 0.1 and high > 0.2 and high < 0.75, "the soft ball rests on the ground (%.2f to %.2f m)" % [low, high])
	# Each where it hangs, so neither the flag nor the other one counts.
	for e in [["sheet", sheet, Rect2(0.57, 0.1, 0.12, 0.5)], ["hair", hair, Rect2(0.7, 0.2, 0.2, 0.4)]]:
		if e[1]:
			var moved := changed(_crop(before, e[2]), _crop(after, e[2]))
			number(e[0] + "_moved_share", moved)
			check(moved > 0.02, "the %s is simulated (%.1f%% of where it hangs changed)" % [e[0], moved * 100.0])
			after = await shot("with_" + e[0])
			e[1].visible = false
			for c in e[1].get_children(true):
				if c is Node3D:
					c.visible = false
			await RenderingServer.frame_post_draw
			var share := changed(_crop(after, e[2]), _crop(await shot("without_" + e[0]), e[2]))
			number(e[0] + "_pixels_share", share)
			check(share > 0.05, "the %s is drawn (%.1f%% of where it hangs)" % [e[0], share * 100.0])
	finish()


func _crop(image: Image, part: Rect2) -> Image:
	return image.get_region(Rect2i(part.position * Vector2(image.get_size()), part.size * Vector2(image.get_size())))


func _cloth(size: Vector2, cols: int, rows: int, pin: int, color: Color, at: Vector3) -> Node3D:
	var c := make("PhysXCloth3D") as Node3D
	if c == null:
		return null
	c.set("grid_size", size)
	c.set("grid_columns", cols)
	c.set("grid_rows", rows)
	c.set("pin_mode", pin)
	c.set("weather_wind", false)
	c.set("material_override", paint(color))
	add_child(c)
	c.position = at
	return c


func _soft(at: Vector3) -> SoftBody3D:
	var b := SoftBody3D.new()
	var mesh := SphereMesh.new()
	mesh.radius = 0.25
	mesh.height = 0.5
	mesh.radial_segments = 20
	mesh.rings = 12
	b.mesh = mesh
	b.total_mass = 1.0
	b.pressure_coefficient = 40.0
	b.material_override = paint(Color(0.2, 0.5, 0.7))
	b.position = at
	add_child(b)
	b.set_meta("points", range(0, mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX].size()))
	return b


# A skinned sheet pinned by its top edge: the garment solver.
func _sheet(at: Vector3) -> Node3D:
	var skel := Skeleton3D.new()
	skel.add_bone("root")
	skel.position = at
	add_child(skel)
	var skin := Skin.new()
	skin.add_named_bind("root", Transform3D())
	var plane := PlaneMesh.new()
	plane.size = Vector2(0.6, 1.2)
	plane.subdivide_width = 14
	plane.subdivide_depth = 24
	plane.orientation = PlaneMesh.FACE_Z
	var arr := plane.surface_get_arrays(0)
	var verts: PackedVector3Array = arr[Mesh.ARRAY_VERTEX]
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	for i in verts.size():
		verts[i].y -= 0.6
		bones.append_array([0, 0, 0, 0])
		weights.append_array([1.0, 0.0, 0.0, 0.0])
	arr[Mesh.ARRAY_VERTEX] = verts
	arr[Mesh.ARRAY_BONES] = bones
	arr[Mesh.ARRAY_WEIGHTS] = weights
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arr)
	var mi := MeshInstance3D.new()
	mi.mesh = mesh
	mi.skin = skin
	mi.material_override = paint(Color(0.25, 0.55, 0.35))
	skel.add_child(mi)
	mi.skeleton = mi.get_path_to(skel)
	var cloth := make("PhysXSkinnedCloth3D") as Node3D
	if cloth == null:
		return null
	skel.add_child(cloth)
	cloth.set("pin_height", -0.03)
	cloth.set("max_distance", 0.6)
	cloth.set("use_world_gravity", true)
	cloth.set("extra_acceleration", Vector3(3, 0, 5))
	cloth.set("mesh_instance_path", cloth.get_path_to(mi))
	skel.name = "Sheet"
	return skel


func _hair(at: Vector3) -> Node3D:
	if not ClassDB.class_exists("PhysXHair3D"):
		check(false, "PhysXHair3D is not in this build")
		return null
	var head := SphereMesh.new()
	head.radius = 0.25
	head.height = 0.5
	head.radial_segments = 24
	head.rings = 12
	var mi := MeshInstance3D.new()
	mi.mesh = head
	mi.position = at
	mi.material_override = paint(Color(0.75, 0.55, 0.45))
	add_child(mi)
	var groom: Resource = ClassDB.instantiate("HairGroom")
	groom.call("grow_on_mesh", head, 0, 3000, 0.45, 12, null, Vector3(0, -1, 0), 0.5, 0.2, 0.0, 0.0, 0.0, 7)
	var hair := make("PhysXHair3D") as Node3D
	hair.set("groom", groom)
	hair.name = "Hair"
	mi.add_child(hair)
	return hair

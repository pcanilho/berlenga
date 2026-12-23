extends "res://phone_scene.gd"
# Everything PhysX and Blast do on the processor, on a phone: a stack, joints, a ray, a car, a motorcycle and a tank,
# and a Blast slab that breaks. Each must end where physics says it should.


func _ready() -> void:
	if not stage("phone_physics", 80.0):
		return
	cam.look_at_from_position(Vector3(0, 5, 12), Vector3(0, 0.8, 0))
	number("workers", ProjectSettings.get_setting("physics/physx_3d/simulation/cpu_worker_threads"))

	# A 5 x 5 wall of boxes, a pendulum on a pin joint, a door on a hinge.
	var boxes: Array[RigidBody3D] = []
	for y in 5:
		for x in 5:
			boxes.append(_body(Vector3(0.5, 0.5, 0.5), Vector3(-8 + x * 0.51, 0.25 + y * 0.5, -2), Color.from_hsv(0.08 * y, 0.5, 0.8)))
	var bob := _body(Vector3(0.3, 0.3, 0.3), Vector3(-1.5, 3, -2), Color(0.8, 0.3, 0.2))
	var pin := PinJoint3D.new()
	pin.position = Vector3(-3, 3, -2)
	add_child(pin)
	pin.node_b = pin.get_path_to(bob)
	var door := _body(Vector3(1, 2, 0.1), Vector3(0.55, 1.2, -2), Color(0.3, 0.5, 0.3))
	door.gravity_scale = 0.0
	var hinge := HingeJoint3D.new()
	hinge.position = Vector3(0, 1.2, -2)
	hinge.rotation_degrees.x = 90
	add_child(hinge)
	hinge.node_b = hinge.get_path_to(door)
	door.apply_torque_impulse(Vector3(0, 2, 0))

	var car := _vehicle("PhysXVehicle3D", Vector3(4, 1, 2), Vector3(1.8, 0.8, 4.0), [Vector3(0.8, -0.3, 1.4), Vector3(-0.8, -0.3, 1.4), Vector3(0.8, -0.3, -1.4), Vector3(-0.8, -0.3, -1.4)], 2)
	var bike := _vehicle("PhysXMotorcycle3D", Vector3(8, 0.9, 2), Vector3(0.4, 0.7, 1.6), [Vector3(0, -0.35, 0.7), Vector3(0, -0.35, -0.7)], 1)
	var track: Array[Vector3] = []
	for i in 4:
		track.append(Vector3(1.2, -0.4, 1.8 - i * 1.2))
		track.append(Vector3(-1.2, -0.4, 1.8 - i * 1.2))
	var tank := _vehicle("PhysXTank3D", Vector3(13, 1.2, 2), Vector3(2.2, 0.8, 4.6), track, 0)
	var slab := _slab()

	await run("settle", 45)
	if car:
		car.set("throttle", 0.6)
	if bike:
		bike.set("throttle", 0.3)
	if tank:
		tank.set("left_ratio", 0.6)
		tank.set("right_ratio", 0.6)
	if slab:
		slab.call("apply_radial_damage", slab.global_position, 1e6, 2.0, 3.0)
	var start := {}
	for v in [car, bike, tank]:
		if v:
			start[v] = v.global_position
	await run("drive", 90)
	await shot("end")

	var worst := 0.0
	for y in 5:
		for x in 5:
			worst = maxf(worst, boxes[y * 5 + x].position.distance_to(Vector3(-8 + x * 0.51, 0.25 + y * 0.5, -2)))
	number("wall_drift_m", worst)
	check(worst < 0.05, "the wall of boxes stands (drift %.3f m)" % worst)
	var rope := bob.position.distance_to(pin.position)
	check(absf(rope - 1.5) < 0.05, "the pendulum keeps its length (%.3f m)" % rope)
	check(bob.position.distance_to(Vector3(-1.5, 3, -2)) > 0.1 , "the pendulum swings")
	check(absf(door.rotation.y) > 0.1 and door.position.distance_to(hinge.position) < 0.6, "the door turns on its hinge (%.2f rad)" % door.rotation.y)
	for v in start:
		var gone: float = (v.global_position - start[v]).length()
		number(v.get_class() + "_driven_m", gone)
		check(gone > 0.5 and absf(v.global_position.y - start[v].y) < 0.4 and v.global_basis.y.y > 0.8, "%s drives upright (%.2f m)" % [v.get_class(), gone])
	var hit := get_world_3d().direct_space_state.intersect_ray(PhysicsRayQueryParameters3D.create(Vector3(20, 5, 20), Vector3(20, -5, 20)))
	check(not hit.is_empty() and absf(hit.position.y) < 0.01, "a ray finds the ground")
	if slab:
		var n: int = slab.call("get_piece_count")
		var low := 0
		for p in n:
			if absf((slab.call("get_piece_center", p) as Vector3).y) < 0.8:
				low += 1
		number("slab_pieces", n)
		check(n >= 4 and low == n, "the slab breaks and its %d pieces lie on the ground" % n)
	finish()


func _body(size: Vector3, at: Vector3, color: Color) -> RigidBody3D:
	var b := RigidBody3D.new()
	var cs := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = size
	cs.shape = box
	b.add_child(cs)
	b.add_child(solid(size, color))
	b.position = at
	add_child(b)
	return b


func _vehicle(type: String, at: Vector3, chassis: Vector3, wheels: Array, steering: int) -> Node3D:
	var v := make(type) as Node3D
	if v == null:
		return null
	var cs := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = chassis
	cs.shape = box
	v.add_child(cs)
	v.add_child(solid(chassis, Color(0.7, 0.25, 0.2)))
	for i in wheels.size():
		var w: Node3D = ClassDB.instantiate("PhysXVehicleWheel3D")
		w.position = wheels[i]
		w.set("use_as_steering", i < steering)
		w.set("use_as_traction", type != "PhysXMotorcycle3D" or i == 1)
		var tyre := MeshInstance3D.new()
		var mesh := CylinderMesh.new()
		mesh.top_radius = 0.35
		mesh.bottom_radius = 0.35
		mesh.height = 0.2
		tyre.mesh = mesh
		tyre.rotation_degrees.z = 90
		tyre.material_override = paint(Color(0.08, 0.08, 0.08))
		w.add_child(tyre)
		v.add_child(w)
	v.position = at
	add_child(v)
	return v


# A stone slab fractured by Blast on the device itself, as the editor's fracture dialog does.
func _slab() -> Node3D:
	var authoring := make("PhysXBlastAuthoring") # a RefCounted: make() only checks the class
	if authoring == null:
		return null
	var mesh := BoxMesh.new()
	mesh.size = Vector3(1.6, 1.2, 0.2)
	var asset: Resource = authoring.call("fracture_mesh", mesh, 8, 3)
	check(asset != null, "Blast fractures a slab " + String(authoring.call("get_last_error")))
	if asset == null:
		return null
	var d := make("PhysXDestructible3D") as Node3D
	d.set("blast_asset", asset)
	d.set("dynamic", true)
	d.position = Vector3(-3, 0.62, 6.5)
	add_child(d)
	return d

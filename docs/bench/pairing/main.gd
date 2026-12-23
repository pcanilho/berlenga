# Objects, lamps, reflection probes and decals that move, grow, hide, leave and return every frame, a few or all at once.
# With BERLENGA_PAIR_VALIDATE=1 the renderer holds the pairs of every instance it updated against all instances of the
# scenario and prints PAIR_MISMATCH for one missed or kept too long. tools/precheck.sh runs it on Forward+ and on
# Mobile, which also pairs probes and decals:
#   BERLENGA_PAIR_VALIDATE=1 godot --path docs/bench/pairing --rendering-driver vulkan --fixed-fps 30 --resolution 64x36
extends Node3D

const FRAMES := 240
const MESHES := 420
const VOLUMES := 60
const EXTENT := Vector3(40, 6, 40)

var rng := RandomNumberGenerator.new()
var nodes: Array[Node3D] = []
var box := BoxMesh.new()
var convoy := Node3D.new() # Moves with its lamps and objects, as a vehicle's.
var frame := 0


func _place(p_node: Node3D) -> void:
	p_node.position = Vector3(rng.randf_range(-1, 1), rng.randf_range(-1, 1), rng.randf_range(-1, 1)) * EXTENT
	p_node.rotation = Vector3(rng.randf(), rng.randf(), rng.randf()) * TAU


func _mesh(p_i: int) -> Node3D:
	if p_i % 20 == 0:
		var m := MultiMesh.new()
		m.transform_format = MultiMesh.TRANSFORM_3D
		m.mesh = box
		m.instance_count = 5
		for i in 5:
			m.set_instance_transform(i, Transform3D(Basis(), Vector3(i * 1.5, 0, 0)))
		var mm := MultiMeshInstance3D.new()
		mm.multimesh = m
		return mm
	var mi := MeshInstance3D.new()
	mi.mesh = box
	mi.scale = Vector3.ONE * rng.randf_range(0.2, 5.0)
	mi.layers = 1 if p_i % 3 else 2
	return mi


func _volume(p_i: int) -> Node3D:
	match p_i % 5:
		0, 1:
			var o := OmniLight3D.new()
			o.omni_range = rng.randf_range(1.0, 12.0)
			o.light_size = 0.2 if p_i % 2 else 0.0
			o.shadow_enabled = p_i % 10 == 0
			o.light_cull_mask = 1 if p_i % 3 else 0xFFFFF
			return o
		2:
			var s := SpotLight3D.new()
			s.spot_range = rng.randf_range(1.0, 15.0)
			return s
		3:
			var d := Decal.new()
			d.size = Vector3(6, 4, 6)
			return d
	var p := ReflectionProbe.new()
	p.size = Vector3(12, 8, 12)
	p.cull_mask = 0 # Nothing to draw: only its pairs are looked at.
	return p


func _ready() -> void:
	rng.seed = 3
	add_child(convoy)
	for i in MESHES + VOLUMES:
		var n := _mesh(i) if i < MESHES else _volume(i)
		_place(n)
		(convoy if i % 4 == 0 else self as Node3D).add_child(n)
		nodes.push_back(n)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 30, 60)
	camera.rotation.x = -0.5
	add_child(camera)


func _process(_delta: float) -> void:
	frame += 1
	if frame > FRAMES:
		print("PAIRING done")
		get_tree().quit()
		return
	convoy.position.x = 20.0 * sin(frame * 0.1) # 120 instances at once.
	# From one instance, looked at by itself, to all of them, on every thread.
	for i in [1, 7, 60, nodes.size()][frame % 4]:
		var n := nodes[rng.randi() % nodes.size()]
		match rng.randi() % 12:
			0: n.visible = not n.visible
			1: _place(n)
			2:
				if n is OmniLight3D: n.omni_range = rng.randf_range(1.0, 12.0)
				elif n is VisualInstance3D: n.layers = 1 + rng.randi() % 3
			3:
				var parent := n.get_parent()
				parent.remove_child(n)
				parent.add_child(n)
			4:
				var at := nodes.find(n)
				var fresh := _mesh(at) if at < MESHES else _volume(at)
				_place(fresh)
				n.get_parent().add_child(fresh)
				n.queue_free()
				nodes[at] = fresh
			_: n.position += Vector3(rng.randf_range(-1, 1), 0, rng.randf_range(-1, 1))

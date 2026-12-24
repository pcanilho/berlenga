class_name LinkChain
extends Node3D
## Rigid links joined end to end by PinJoint3D: a rope, a crane's chain or a line of buoys.

@export var link: PackedScene
@export var links := 8
## The distance from one joint to the next.
@export var spacing := 0.4
## Which way the links are laid out, in this node's space.
@export var direction := Vector3.DOWN
## The bodies its first and last joints hold on to. Left empty, that end is free (the first is then held by the world).
@export var start_body: NodePath
@export var end_body: NodePath
## How far a joint may be pulled open, in metres, before it lets go. 0 never does.
@export var parts_at := 0.0

var bodies: Array[RigidBody3D] = []
var _joints: Array[PinJoint3D] = []


func _ready() -> void:
	var way := direction.normalized()
	for i in links:
		var body: RigidBody3D = link.instantiate()
		body.position = way * spacing * (i + 0.5)
		body.quaternion = Quaternion(Vector3.UP, way) if absf(way.dot(Vector3.UP)) < 0.999 else Quaternion.IDENTITY
		add_child(body)
		bodies.append(body)
	for i in links + 1:
		var a: Node = bodies[i - 1] if i > 0 else get_node_or_null(start_body)
		var b: Node = bodies[i] if i < links else get_node_or_null(end_body)
		if a == null and b == null or (i == links and b == null):
			continue
		var pin := PinJoint3D.new()
		pin.position = way * spacing * i
		add_child(pin)
		if a:
			pin.node_a = pin.get_path_to(a)
		if b:
			pin.node_b = pin.get_path_to(b)
		_joints.append(pin)


func _physics_process(_delta: float) -> void:
	if parts_at <= 0.0:
		return
	for i in range(1, links):
		var pin := _joints[i]
		if pin == null or not is_instance_valid(pin):
			continue
		var a := bodies[i - 1]
		var b := bodies[i]
		var half := direction.normalized() * spacing * 0.5
		var end_a := a.global_position + a.global_basis * (Vector3.UP * spacing * 0.5)
		var end_b := b.global_position - b.global_basis * (Vector3.UP * spacing * 0.5)
		if half != Vector3.ZERO and end_a.distance_to(end_b) > parts_at:
			pin.queue_free()
			_joints[i] = null
			set_physics_process(false) # one break frees the whole line
			return

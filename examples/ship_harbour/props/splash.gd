extends Node3D
## Rings on the water and a burst of drops wherever a body of one of these groups falls into the harbour.

@export var watch: Array[StringName] = [&"splashes"]
@export var least_speed := 2.5

var _above := {}
var _next := 0

@onready var _bursts: Array[Node] = get_children()


func _physics_process(_delta: float) -> void:
	var water := get_tree().get_first_node_in_group("water")
	for group in watch:
		for node: Node in get_tree().get_nodes_in_group(group):
			if node is RigidBody3D:
				_check(node.get_instance_id(), node.global_position, node.linear_velocity, 0.6, water)
			elif node is PhysXDestructible3D and node.is_fractured():
				for i: int in node.get_piece_count():
					var size := pow(node.get_piece_volume(i), 1.0 / 3.0)
					_check(node.get_instance_id() * 1000 + i, node.get_piece_center(i), node.get_piece_linear_velocity(i), size, water)


func _check(id: int, at: Vector3, velocity: Vector3, size: float, water: Node) -> void:
	var above := at.y > 0.0
	if _above.get(id, false) and not above and velocity.y < -least_speed:
		water.submit_impulse(Vector3(at.x, 0, at.z), size * 1.2, minf(size * 0.8, 1.0))
		if size > 0.35:
			var burst: GPUParticles3D = _bursts[_next % _bursts.size()]
			_next += 1
			burst.global_position = Vector3(at.x, 0.05, at.z)
			burst.restart()
	_above[id] = above

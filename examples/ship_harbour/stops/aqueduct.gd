extends Node3D
## Water falls from the aqueduct onto whatever sails under it. This stirs the sea where the stream lands, unless the
## ship's deck is in the way.

@export var ripple_every := 0.15
## The ship covers the foot of the stream when it is this near.
@export var covered_within := 4.5

var _until_ripple := 0.0

@onready var _foot: GPUParticles3D = $Foot


func _physics_process(delta: float) -> void:
	var ship: Node3D = get_tree().get_first_node_in_group("ship")
	_foot.emitting = ship == null or ship.global_position.distance_to(_foot.global_position) > covered_within
	_until_ripple -= delta
	if _foot.emitting and _until_ripple <= 0.0:
		_until_ripple = ripple_every
		var water: PhysXWaterSurface3D = get_tree().get_first_node_in_group("water")
		water.submit_impulse(_foot.global_position, 0.7, 0.35)

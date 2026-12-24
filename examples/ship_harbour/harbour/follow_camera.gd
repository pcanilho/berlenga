extends Camera3D
## Follows the ship from above and outside the lap. Each stop may lean the view its own way while the ship is near it.

@export var ship: Node3D
@export var distance := 15.0
@export var height := 7.0
## Degrees round the ship from straight behind it; positive looks across it at the outer quay.
@export var swing := 38.0
@export var ahead := 4.0
@export var ease_time := 0.9

var _swing := 0.0
var _distance := 0.0
var _height := 0.0
var _at := Vector3.ZERO
var _yaw := 0.0


func _ready() -> void:
	process_physics_priority = 100
	_swing = swing
	_distance = distance
	_height = height
	_at = ship.global_position
	_yaw = _heading()
	_place()


func _physics_process(delta: float) -> void:
	var want := Vector3(swing, distance, height)
	for stop: Stop in get_tree().get_nodes_in_group("stops"):
		if stop.is_nearest():
			want += Vector3(stop.view_swing, stop.view_distance, stop.view_height)
	var k := 1.0 - exp(-delta / ease_time)
	_swing = lerpf(_swing, want.x, k)
	_distance = lerpf(_distance, want.y, k)
	_height = lerpf(_height, want.z, k)
	_yaw = lerp_angle(_yaw, _heading(), k)
	_at = _at.lerp(ship.global_position, 1.0 - exp(-delta / 0.15))
	_place()


func _heading() -> float:
	return atan2(ship.global_basis.z.x, ship.global_basis.z.z)


func _place() -> void:
	var back := Vector3(0, 0, -1).rotated(Vector3.UP, _yaw + deg_to_rad(_swing))
	var target := _at + Vector3(0, 2.2, ahead).rotated(Vector3.UP, _yaw)
	look_at_from_position(_at + back * _distance + Vector3.UP * _height, target)

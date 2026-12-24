class_name RallyDriver
extends Node
## Drives the course until the player steers, and again a few seconds after they let go. Pure pursuit steers (Coulter
## 1992); the speed is what the tightest bend within braking distance allows.

@export var buggy: PhysXVehicle3D
@export var course: Path3D
@export var top_speed := 14.0
## The share of the car's weight the tyres can hold sideways here, and m/s² it dares to brake at.
@export var side_grip := 0.42
@export var braking := 3.0
## Pure pursuit aims this many metres ahead, and this many seconds more.
@export var look_ahead := 3.0
@export var look_ahead_time := 0.45
@export var patience := 3.0
## With less than 1.5 m made good in this many seconds it backs out.
@export var stuck_after := 4.0

var _clock := 0.0
var _player_until := 0.0
var _player_steering := 0.0
var _mark := Vector3.INF
var _mark_age := 0.0
var _back_left := 0.0


## The player's wheel, -1 to 1, positive to the right.
func steer(amount: float) -> void:
	_player_steering = clampf(amount, -1.0, 1.0)
	_player_until = _clock + patience


func is_driving() -> bool:
	return _clock >= _player_until


func _physics_process(delta: float) -> void:
	_clock += delta
	var here := course.to_local(buggy.global_position)
	var along := course.curve.get_closest_offset(here)
	var speed := buggy.get_forward_speed()
	if is_driving():
		var aim := _road(along + look_ahead + look_ahead_time * maxf(speed, 0.0))
		var to_aim := buggy.global_basis.inverse() * (aim - buggy.global_position)
		var curvature := 2.0 * to_aim.x / maxf(to_aim.length_squared(), 1.0)
		buggy.steer = clampf(atan(curvature * 2.32) / buggy.max_steer_angle, -1.0, 1.0)
	else:
		buggy.steer = -_player_steering
	var wanted := _speed_for(along)
	buggy.throttle = clampf((wanted - speed) * 0.6 + 0.12, 0.0, 1.0)
	buggy.brake = clampf((speed - wanted - 0.7) * 0.25, 0.0, 0.7)
	_back_out(delta)


func _road(offset: float) -> Vector3:
	return course.to_global(course.curve.sample_baked(fposmod(offset, course.curve.get_baked_length()), true))


func _speed_for(along: float) -> float:
	var wanted := top_speed
	for ahead in range(0, 36, 3):
		var a := _road(along + ahead - 3.0)
		var b := _road(along + ahead)
		var c := _road(along + ahead + 3.0)
		var turn := absf(Vector2(b.x - a.x, b.z - a.z).angle_to(Vector2(c.x - b.x, c.z - b.z))) / 3.0
		var in_bend := sqrt(side_grip * 9.81 / maxf(turn, 0.001))
		wanted = minf(wanted, sqrt(in_bend * in_bend + 2.0 * braking * ahead))
	return wanted


func _back_out(delta: float) -> void:
	buggy.reverse = _back_left > 0.0
	if _back_left > 0.0:
		_back_left -= delta
		buggy.throttle = 0.7
		buggy.brake = 0.0
		buggy.steer = -buggy.steer
		return
	_mark_age += delta
	if buggy.global_position.distance_to(_mark) > 1.5:
		_mark = buggy.global_position
		_mark_age = 0.0
	elif _mark_age > stuck_after:
		_mark = Vector3.INF
		_back_left = 1.8

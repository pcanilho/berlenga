class_name Autopilot
extends Node
## Sails the ship along a path until the player takes the helm, and again when they let go.
## Pure pursuit (Coulter 1992): steer along the arc that meets the path a fixed distance ahead.

@export var ship: Ship
@export var route: Path3D
## How far ahead on the route it aims, in metres. Longer cuts corners, shorter weaves.
@export var look_ahead := 8.0
@export var cruise := 0.8
## The arc's curvature (1/m) that takes the whole rudder.
@export var full_rudder_curvature := 0.08
## Seconds without a touch before it takes the helm back.
@export var patience := 4.0
## Aground or wedged: with less than 2 m made good in this many seconds, it goes straight astern for as long.
@export var stuck_after := 5.0

var _player_until := 0.0
var _clock := 0.0
var _player_steering := 0.0
var _mark := Vector3.INF
var _mark_age := 0.0
var _astern_left := 0.0


## The player's helm, -1 to 1, positive to starboard.
func steer(amount: float) -> void:
	_player_steering = -clampf(amount, -1.0, 1.0)
	_player_until = _clock + patience


func is_sailing() -> bool:
	return _clock >= _player_until


## Forgets where the ship was, after it was put somewhere else.
func start_over() -> void:
	_mark = Vector3.INF
	_mark_age = 0.0
	_astern_left = 0.0
	_player_until = _clock


func _physics_process(delta: float) -> void:
	_clock += delta
	ship.throttle = cruise
	if not is_sailing():
		ship.steering = _player_steering
		return
	var here := route.to_local(ship.global_position)
	var along := route.curve.get_closest_offset(here) + look_ahead
	var aim := route.to_global(route.curve.sample_baked(fposmod(along, route.curve.get_baked_length()), true))
	var to_aim := ship.global_basis.inverse() * (aim - ship.global_position)
	var curvature := 2.0 * to_aim.x / maxf(to_aim.length_squared(), 1.0)
	ship.steering = clampf(curvature / full_rudder_curvature, -1.0, 1.0)
	_back_off(delta)


func _back_off(delta: float) -> void:
	if _astern_left > 0.0:
		_astern_left -= delta
		ship.throttle = -1.0
		ship.steering = 0.0
		return
	_mark_age += delta
	if ship.global_position.distance_to(_mark) > 2.0:
		_mark = ship.global_position
		_mark_age = 0.0
	elif _mark_age > stuck_after:
		_mark = Vector3.INF
		_astern_left = stuck_after

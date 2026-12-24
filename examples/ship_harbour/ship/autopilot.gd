class_name Autopilot
extends Node
## Sails the ship along a path until the player takes the helm, and again when they let go.
## Pure pursuit (Coulter 1992): steer along the arc that meets the path a fixed distance ahead.

@export var ship: Ship
@export var route: Path3D
## How far ahead on the route it aims, in metres. Longer cuts corners, shorter weaves.
@export var look_ahead := 7.0
@export var cruise := 0.8
## The arc's curvature (1/m) that takes the whole rudder.
@export var full_rudder_curvature := 0.14
## Seconds without a touch before it takes the helm back.
@export var patience := 4.0

var _player_until := 0.0
var _clock := 0.0
var _player_steering := 0.0


## The player's helm, -1 to 1, positive to starboard.
func steer(amount: float) -> void:
	_player_steering = -clampf(amount, -1.0, 1.0)
	_player_until = _clock + patience


func is_sailing() -> bool:
	return _clock >= _player_until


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

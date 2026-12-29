extends Node3D
## One lap of the harbour. Everything is in the scenes; this only makes the autopilot fire at the tower as it passes, so
## the lap shows itself with nobody playing.

@export var ship: Ship
@export var autopilot: Autopilot
@export var tower_stop: Stop
@export var fire_within := 17.0
@export var shots := 3

var _fired := 0

@onready var _berth := ship.global_transform


func _ready() -> void:
	StoneTower.pieces()
	Giant.prepare()


func _physics_process(_delta: float) -> void:
	if not tower_stop.awake:
		_fired = 0
	elif autopilot.is_sailing() and _fired < shots and tower_stop.ship_distance() < fire_within:
		if ship.fire_at(tower_stop.global_position + Vector3(0, 1.5 + 2.2 * _fired, 0)):
			_fired += 1


## Every stop whole and the ship at its berth, as at the start. Takes a few physics steps; the trim takes a few seconds more.
func start_over() -> void:
	ship.freeze = true
	ship.global_transform = _berth
	ship.linear_velocity = Vector3.ZERO
	ship.angular_velocity = Vector3.ZERO
	ship.reset_physics_interpolation()
	autopilot.start_over()
	_fired = 0
	for stop: Stop in get_tree().get_nodes_in_group("stops"):
		stop.renew()
	for tick in Stop.SET_UP_TICKS + 5:
		await get_tree().physics_frame
	ship.freeze = false
	await get_tree().process_frame

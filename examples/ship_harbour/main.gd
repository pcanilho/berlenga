extends Node3D
## One lap of the harbour. Everything is in the scenes; this only makes the autopilot fire at the tower as it passes, so
## the lap shows itself with nobody playing.

@export var ship: Ship
@export var autopilot: Autopilot
@export var tower_stop: Stop
@export var fire_within := 17.0
@export var shots := 3

var _fired := 0


func _ready() -> void:
	StoneTower.pieces()
	Giant.prepare()


func _physics_process(_delta: float) -> void:
	if tower_stop.content == null:
		_fired = 0
	elif autopilot.is_sailing() and _fired < shots and tower_stop.ship_distance() < fire_within:
		if ship.fire_at(tower_stop.global_position + Vector3(0, 1.5 + 2.2 * _fired, 0)):
			_fired += 1

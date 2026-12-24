extends Node3D
## The sea gate. A PhysXVehicle3D drives off with the gate on its winch cable, a PhysXMotorcycle3D takes the ramp and a
## PhysXTank3D rolls over crates, each when the ship is this near.

@export var car_starts_at := 24.0
@export var tank_starts_at := 20.0
@export var bike_starts_at := 16.0
## Where along the quay (local Z) each one brakes.
@export var car_stops_z := -15.0
@export var tank_stops_z := -13.0
@export var bike_stops_z := -14.0

@onready var _car: PhysXVehicle3D = $Car
@onready var _tank: PhysXTank3D = $Tank
@onready var _bike: PhysXMotorcycle3D = $Motorcycle

var _nearest := INF


func _physics_process(_delta: float) -> void:
	_nearest = minf(_nearest, (get_parent() as Stop).ship_distance())
	_drive(_car, _nearest < car_starts_at, car_stops_z, 0.55)
	_drive(_bike, _nearest < bike_starts_at, bike_stops_z, 0.9)
	var go := _nearest < tank_starts_at and to_local(_tank.global_position).z > tank_stops_z
	_tank.left_ratio = 0.7 if go else 0.0
	_tank.right_ratio = 0.7 if go else 0.0
	_tank.brake = 0.0 if go else 1.0


func _drive(vehicle: Node3D, started: bool, stop_z: float, throttle: float) -> void:
	var there := to_local(vehicle.global_position).z < stop_z
	vehicle.set("throttle", throttle if started and not there else 0.0)
	vehicle.set("brake", 1.0 if there else 0.0)
	vehicle.set("handbrake", 0.0 if started and not there else 1.0)

class_name Ship
extends RigidBody3D
## The ship. PhysXBuoyancy3D floats it, PhysXBoat3D drives it, PhysXWaterWake3D and PhysXWaterSpray3D draw what it does
## to the sea, and the sails are PhysXCloth3D. This script only passes the helm on and fires the cannon.

signal fired(ball: RigidBody3D)

@export var ball_scene: PackedScene
## The cannonball's speed as it leaves the muzzle, m/s.
@export var muzzle_speed := 26.0
@export var reload_time := 1.2

var throttle := 0.0
var steering := 0.0 ## Positive turns to port, as in PhysXBoat3D.

var _reload_left := 0.0

@onready var _boat: PhysXBoat3D = $Boat
@onready var _cannon: Node3D = $Cannon
@onready var _muzzle: Node3D = $Cannon/Muzzle


func _physics_process(delta: float) -> void:
	_reload_left -= delta
	_boat.throttle = throttle
	_boat.steering = steering


## Lobs a ball at a point in the world. False while the cannon is being loaded.
func fire_at(target: Vector3) -> bool:
	if _reload_left > 0.0:
		return false
	_reload_left = reload_time
	var velocity := _aim(_muzzle.global_position, target)
	_cannon.look_at(_cannon.global_position + velocity, Vector3.UP, true)
	var ball: RigidBody3D = ball_scene.instantiate()
	ball.position = _muzzle.global_position
	ball.linear_velocity = velocity
	ball.add_collision_exception_with(self)
	get_parent().add_child(ball)
	apply_impulse(-velocity * ball.mass, _muzzle.global_position - global_position)
	$Cannon/Muzzle/Smoke.restart()
	fired.emit(ball)
	return true


## The launch velocity that lands on the target: the lower of a projectile's two arcs, or 45 degrees if out of reach.
func _aim(from: Vector3, to: Vector3) -> Vector3:
	var g := absf(get_gravity().y)
	var flat := Vector3(to.x - from.x, 0, to.z - from.z)
	var x := maxf(flat.length(), 0.1)
	var y := to.y - from.y
	var v2 := muzzle_speed * muzzle_speed
	var root := v2 * v2 - g * (g * x * x + 2.0 * y * v2)
	var angle := atan((v2 - sqrt(root)) / (g * x)) if root > 0.0 else PI / 4.0
	return flat / x * cos(angle) * muzzle_speed + Vector3.UP * sin(angle) * muzzle_speed

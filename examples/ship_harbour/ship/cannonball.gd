extends RigidBody3D
## Breaks what it hits: any PhysXDestructible3D within reach takes Blast damage where the ball strikes.

@export var damage := 4.0
@export var full_damage_radius := 1.3
@export var reach := 3.0
@export var lifetime := 6.0

var _struck := false


func _ready() -> void:
	contact_monitor = true
	max_contacts_reported = 2
	get_tree().create_timer(lifetime, false).timeout.connect(queue_free)


func _integrate_forces(state: PhysicsDirectBodyState3D) -> void:
	if _struck or state.get_contact_count() == 0:
		return
	_struck = true
	_strike.call_deferred(state.get_contact_collider_position(0))


func _strike(at: Vector3) -> void:
	get_tree().call_group("breakable", "hit", at, damage, full_damage_radius, reach)

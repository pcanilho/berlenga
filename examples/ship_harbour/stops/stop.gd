class_name Stop
extends Node3D
## A place on the route. Its scene is there only while the ship is near, so a phone runs one or two stops at a time and
## every lap finds them whole again.

@export var title := ""
## The PhysX nodes it shows, for the caption.
@export var shows := ""
@export var scene: PackedScene
@export var wake_distance := 27.0
@export_group("View", "view_")
@export var view_swing := 0.0
@export var view_distance := 0.0
@export var view_height := 0.0

var content: Node3D
var _ship: Node3D


func _ready() -> void:
	add_to_group("stops")


func _physics_process(_delta: float) -> void:
	if _ship == null:
		_ship = get_tree().get_first_node_in_group("ship")
		return
	var away := ship_distance()
	if content == null and away < wake_distance:
		content = scene.instantiate()
		add_child(content)
	elif content != null and away > wake_distance + 4.0:
		content.queue_free()
		content = null


func ship_distance() -> float:
	return Vector2(_ship.global_position.x - global_position.x, _ship.global_position.z - global_position.z).length() if _ship else INF


## The stop the ship is at, or closest to.
static func nearest(tree: SceneTree) -> Stop:
	var best: Stop
	for stop: Stop in tree.get_nodes_in_group("stops"):
		if best == null or stop.ship_distance() < best.ship_distance():
			best = stop
	return best

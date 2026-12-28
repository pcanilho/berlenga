class_name Stop
extends Node3D
## A place on the route. Its scene is there only while the ship is near, so a phone runs two or three stops at a time and
## every lap finds them whole again.

@export var title := ""
## The PhysX nodes it shows, for the caption.
@export var shows := ""
@export var scene: PackedScene
## Metres along the route before the stop at which its scene is made, and past it at which the scene goes.
@export var wake_ahead := 24.0
@export var sleep_behind := 17.0
@export_group("View", "view_")
@export var view_swing := 0.0
@export var view_distance := 0.0
@export var view_height := 0.0

var content: Node3D
var _ship: Node3D
var _route: Path3D
var _offset := 0.0


func _ready() -> void:
	add_to_group("stops")


func _physics_process(_delta: float) -> void:
	if _ship == null:
		_ship = get_tree().get_first_node_in_group("ship")
		_route = get_tree().get_first_node_in_group("route")
		_offset = _route.curve.get_closest_offset(_route.to_local(global_position))
		return
	var to_go := route_distance()
	if content == null and to_go < wake_ahead and to_go > -sleep_behind:
		content = scene.instantiate()
		add_child(content)
	elif content != null and (to_go > wake_ahead + 4.0 or to_go < -sleep_behind - 4.0):
		content.queue_free()
		content = null


## Metres the ship still has to sail along the route to be abreast of the stop, negative once it is past. The straight
## distance would also wake the stops across the pier.
func route_distance() -> float:
	var length := _route.curve.get_baked_length()
	var here := _route.curve.get_closest_offset(_route.to_local(_ship.global_position))
	return wrapf(_offset - here, -length * 0.5, length * 0.5)


func ship_distance() -> float:
	return Vector2(_ship.global_position.x - global_position.x, _ship.global_position.z - global_position.z).length() if _ship else INF


## The stop the ship is at, or closest to.
static func nearest(tree: SceneTree) -> Stop:
	var best: Stop
	for stop: Stop in tree.get_nodes_in_group("stops"):
		if best == null or stop.ship_distance() < best.ship_distance():
			best = stop
	return best

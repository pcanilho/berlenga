class_name Stop
extends Node3D
## A place on the route. All of them are made while the harbour loads, and only the two or three near the ship are awake,
## so nothing is made or freed on the way: either would hold a frame.

## The content stays awake this many physics steps wherever the ship is, so it is set up from the start.
const SET_UP_TICKS := 10

@export var title := ""
## The PhysX nodes it shows, for the caption.
@export var shows := ""
@export var scene: PackedScene
## Metres along the route before the stop at which it wakes, and past it at which it sleeps.
@export var wake_ahead := 24.0
@export var sleep_behind := 17.0
## A visit breaks it or moves it about, so every lap after the first needs a new one.
@export var wears := false
@export_group("View", "view_")
@export var view_swing := 0.0
@export var view_distance := 0.0
@export var view_height := 0.0

var content: Node3D
var awake := true

var _ship: Node3D
var _route: Path3D
var _offset := 0.0
var _ticks := 0
var _worn := false


func _ready() -> void:
	add_to_group("stops")
	content = scene.instantiate()
	add_child(content)


func _physics_process(_delta: float) -> void:
	if _ship == null:
		_ship = get_tree().get_first_node_in_group("ship")
		_route = get_tree().get_first_node_in_group("route")
		_offset = _route.curve.get_closest_offset(_route.to_local(global_position))
		return
	_ticks += 1
	var to_go := route_distance()
	var near := to_go < wake_ahead and to_go > -sleep_behind
	if near and not awake:
		renew()
		_set_awake(true)
	if near:
		_worn = wears
	elif awake and _ticks > SET_UP_TICKS and (to_go > wake_ahead + 4.0 or to_go < -sleep_behind - 4.0):
		_set_awake(false)


## Makes the content again if a visit has worn it.
func renew() -> void:
	if not _worn:
		return
	_worn = false
	_ticks = 0
	content.queue_free()
	content = scene.instantiate()
	add_child(content)
	awake = true


func _set_awake(on: bool) -> void:
	awake = on
	content.visible = on
	content.process_mode = Node.PROCESS_MODE_INHERIT if on else Node.PROCESS_MODE_DISABLED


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

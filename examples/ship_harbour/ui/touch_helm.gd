extends Control
## Drag sideways to steer, tap to fire. Leave it alone and the autopilot sails on.

@export var ship: Ship
@export var autopilot: Autopilot
## A drag this wide, as a share of the screen's width, is the whole rudder.
@export var full_drag := 0.18
@export var show_caption := true

var _finger := -1
var _from := Vector2.ZERO
var _at := Vector2.ZERO
var _dragged := false

@onready var _title: Label = $Caption/Title
@onready var _shows: Label = $Caption/Shows


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventScreenTouch:
		if event.pressed and _finger < 0:
			_finger = event.index
			_from = event.position
			_at = _from
			_dragged = false
		elif not event.pressed and event.index == _finger:
			_finger = -1
			if not _dragged:
				_fire(event.position)
	elif event is InputEventScreenDrag and event.index == _finger:
		_at = event.position
		if absf(event.position.x - _from.x) > size.x * 0.02:
			_dragged = true


func _physics_process(_delta: float) -> void:
	if _finger >= 0 and _dragged:
		autopilot.steer((_at.x - _from.x) / (size.x * full_drag))


func _process(_delta: float) -> void:
	$Caption.visible = show_caption
	for stop: Stop in get_tree().get_nodes_in_group("stops"):
		if stop.is_nearest() and _title.text != stop.title:
			_title.text = stop.title
			_shows.text = stop.shows


func _fire(at: Vector2) -> void:
	var camera := get_viewport().get_camera_3d()
	var from := camera.project_ray_origin(at)
	var way := camera.project_ray_normal(at)
	var hit := ship.get_world_3d().direct_space_state.intersect_ray(PhysicsRayQueryParameters3D.create(from, from + way * 200.0, 1, [ship.get_rid()]))
	ship.fire_at(hit.position if hit else from + way * 60.0)

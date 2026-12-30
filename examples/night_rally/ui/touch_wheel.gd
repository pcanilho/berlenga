extends Control
## Drag sideways to steer. Leave it alone and the buggy drives itself.

@export var driver: RallyDriver
## A drag this wide, as a share of the screen's width, is full lock.
@export var full_drag := 0.16

var _finger := -1
var _from := 0.0
var _at := 0.0


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventScreenTouch:
		if event.pressed and _finger < 0:
			_finger = event.index
			_from = event.position.x
			_at = _from
		elif not event.pressed and event.index == _finger:
			_finger = -1
	elif event is InputEventScreenDrag and event.index == _finger:
		_at = event.position.x


func _physics_process(_delta: float) -> void:
	if _finger >= 0 and absf(_at - _from) > size.x * 0.015:
		driver.steer((_at - _from) / (size.x * full_drag))

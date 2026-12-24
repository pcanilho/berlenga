class_name RallyCamera
extends Camera3D
## Covers the lap like rally television: cuts between the trackside posts under this node's `posts` as the buggy comes
## past, pans with it and zooms to keep it one size. With no post near, it chases.

@export var buggy: PhysXVehicle3D
@export var course: RallyCourse
@export var posts: Node3D
## A post takes over when the buggy is this near, and keeps it for a little further.
@export var post_reach := 17.0
## The share of the picture's height the buggy fills, and the lens it may use.
@export var fill := 0.34
@export var widest := 62.0
@export var longest := 24.0
@export_group("Chase", "chase_")
@export var chase_back := 5.2
@export var chase_up := 1.9
@export var chase_fov := 58.0

var _post: Node3D
var _looking := Vector3.ZERO
var _chase_from := Vector3.INF


func _ready() -> void:
	top_level = true
	# It follows what is already smoothed between physics ticks.
	physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF


func _process(delta: float) -> void:
	var car := buggy.get_global_transform_interpolated()
	var middle := car * Vector3(0, 0.75, 0)
	var next := _pick(middle)
	var cut := next != _post or _looking == Vector3.ZERO
	_post = next
	var ahead := middle + buggy.get_linear_velocity() * 0.12
	_looking = ahead if cut else _looking.lerp(ahead, 1.0 - exp(-delta * 9.0))
	if _post:
		var far := _post.global_position.distance_to(_looking)
		var lens := clampf(rad_to_deg(2.0 * atan(1.5 / fill * 0.5 / far)), longest, widest)
		fov = lens if cut else lerpf(fov, lens, 1.0 - exp(-delta * 3.0))
		look_at_from_position(_post.global_position, _looking)
		return
	var behind := middle - car.basis.z * chase_back + Vector3(0, chase_up - 0.75, 0)
	_chase_from = behind if cut or _chase_from == Vector3.INF else _chase_from.lerp(behind, 1.0 - exp(-delta * 5.0))
	_chase_from.y = maxf(_chase_from.y, course.get_height(_chase_from) + 0.6)
	fov = chase_fov
	look_at_from_position(_chase_from, _looking + car.basis.z * 1.5)


func _pick(middle: Vector3) -> Node3D:
	if _post and _post.global_position.distance_to(middle) < post_reach * 1.15:
		return _post
	var best: Node3D = null
	var near := post_reach
	for post: Node3D in posts.get_children():
		var far := post.global_position.distance_to(middle)
		if far < near:
			near = far
			best = post
	return best

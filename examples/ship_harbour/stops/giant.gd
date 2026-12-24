extends Node3D
## The sea giant: strand hair of weed (PhysXHair3D) and a cloak (PhysXSkinnedCloth3D) on a carved head. It turns to watch
## the ship go by, so both have something to swing from.

@export var turn_speed := 0.5

static var _weed: HairGroom

@onready var _head: Node3D = $Head


func _ready() -> void:
	if _weed == null:
		_weed = _grow_weed()
	($Head/Hair as PhysXHair3D).groom = _weed


## Strands rooted on a sphere the size of the skull, on the crown and the back.
func _grow_weed() -> HairGroom:
	var scalp := SphereMesh.new()
	scalp.radius = 2.02
	scalp.height = 4.04
	scalp.radial_segments = 32
	scalp.rings = 16
	# White grows hair. The middle column of the picture is the back of the head, its edges the face.
	var where := Image.create(64, 32, false, Image.FORMAT_L8)
	where.fill_rect(Rect2i(0, 0, 64, 7), Color.WHITE)
	where.fill_rect(Rect2i(11, 0, 43, 17), Color.WHITE)
	var groom := HairGroom.new()
	groom.grow_on_mesh(scalp, 0, 2600, 5.2, 14, where, Vector3.UP, 0.6, 0.6, 0.05, 0.4, 0.15, 7)
	return groom


func _process(delta: float) -> void:
	var ship: Node3D = get_tree().get_first_node_in_group("ship")
	if ship == null:
		return
	var to_ship := global_transform.affine_inverse() * ship.global_position - _head.position
	var yaw := clampf(atan2(to_ship.x, to_ship.z), -0.9, 0.9)
	_head.rotation.y = move_toward(_head.rotation.y, yaw, turn_speed * delta)

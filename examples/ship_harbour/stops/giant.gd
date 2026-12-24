class_name Giant
extends Node3D
## The sea giant: white hair and a beard (PhysXHair3D) and a cloak (PhysXSkinnedCloth3D) on a carved head. It turns to
## watch the ship go by, so all three have something to swing from.

@export var turn_speed := 0.5

static var _hair: HairGroom
static var _cloak: ArrayMesh

@onready var _head: Node3D = $Head


## The hair and the cloth read what they are given as they become ready, which is before this node does.
func _enter_tree() -> void:
	prepare()
	($Head/Hair as PhysXHair3D).groom = _hair
	($Shoulders/Cloak as MeshInstance3D).mesh = _cloak


## The strands stay out of the shadow maps: ShadowOfMane, ShadowOfBack and ShadowOfBeard cast for them.
func _ready() -> void:
	for child: Node in $Head/Hair.get_children(true):
		if child is GeometryInstance3D:
			(child as GeometryInstance3D).cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF


## Makes the groom and the cloak once; every giant shares them. Call it while loading, so the first visit has no hitch.
static func prepare() -> void:
	if _hair == null:
		_hair = GiantHair.grow()
		_cloak = _cut_cloak()


func _process(delta: float) -> void:
	var ship: Node3D = get_tree().get_first_node_in_group("ship")
	if ship == null:
		return
	var to_ship := global_transform.affine_inverse() * ship.global_position - _head.position
	var yaw := clampf(atan2(to_ship.x, to_ship.z), -0.9, 0.9)
	_head.rotation.y = move_toward(_head.rotation.y, yaw, turn_speed * delta)


## Half a cone round the back of the shoulders, open at the front, skinned to the one bone.
static func _cut_cloak() -> ArrayMesh:
	const COLUMNS := 30
	const ROWS := 18
	var points := PackedVector3Array()
	var normals := PackedVector3Array()
	var uvs := PackedVector2Array()
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	var indices := PackedInt32Array()
	for r in ROWS:
		var v := float(r) / (ROWS - 1)
		var radius := lerpf(1.6, 3.6, sqrt(v))
		for c in COLUMNS:
			var u := float(c) / (COLUMNS - 1)
			var angle := deg_to_rad(lerpf(60.0, 300.0, u))
			points.append(Vector3(sin(angle) * radius * 1.25, -v * 4.0, cos(angle) * radius * 0.9))
			normals.append(Vector3(sin(angle), 0.3, cos(angle)).normalized())
			uvs.append(Vector2(u, v))
			bones.append_array([0, 0, 0, 0])
			weights.append_array([1.0, 0.0, 0.0, 0.0])
	for r in ROWS - 1:
		for c in COLUMNS - 1:
			var i := r * COLUMNS + c
			indices.append_array([i, i + COLUMNS, i + 1, i + 1, i + COLUMNS, i + COLUMNS + 1])
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = points
	arrays[Mesh.ARRAY_NORMAL] = normals
	arrays[Mesh.ARRAY_TEX_UV] = uvs
	arrays[Mesh.ARRAY_BONES] = bones
	arrays[Mesh.ARRAY_WEIGHTS] = weights
	arrays[Mesh.ARRAY_INDEX] = indices
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	return mesh

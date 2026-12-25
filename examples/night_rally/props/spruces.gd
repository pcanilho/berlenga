extends StaticBody3D
## Spruces on both sides of the road. Two trees are grown once at the start and planted many times, each with its own turn
## and size; every one picks its own level of detail.

@export var course: RallyCourse
## Nothing grows within a few metres of what stands under these nodes.
@export var keep_clear: Array[Node3D] = []
@export var count := 56
@export var from_road := 6.5
@export var apart := 5.0
@export var material_shade := 0.35


func _ready() -> void:
	var trees: Array[ArrayMesh] = []
	for kind in 2:
		var grower := TreeGenerator.new()
		grower.preset = TreeGenerator.PRESET_NORWAY_SPRUCE
		grower.needle_sprays = true
		grower.years = 18 + kind * 8
		grower.forest_shade = material_shade * kind
		grower.seed = 3 + kind
		trees.append(grower.generate())
	var random := RandomNumberGenerator.new()
	random.seed = 11
	var planted: Array[Vector3] = []
	var trunk := CylinderShape3D.new()
	trunk.radius = 0.2
	trunk.height = 4.0
	for attempt in count * 40:
		if planted.size() >= count:
			break
		var at := Vector3(random.randf_range(-60, 60), 0.0, random.randf_range(-60, 60))
		if not _is_free(at, planted):
			continue
		at.y = course.get_height(at) - 0.1
		planted.append(at)
		var tree := MeshInstance3D.new()
		tree.mesh = trees[planted.size() % 2]
		var grown := random.randf_range(0.75, 1.1)
		tree.transform = Transform3D(Basis(Vector3.UP, random.randf() * TAU).scaled(Vector3.ONE * grown), at)
		add_child(tree)
		var shape := CollisionShape3D.new()
		shape.shape = trunk
		shape.position = at + Vector3.UP * 2.0
		add_child(shape)


func _is_free(at: Vector3, planted: Array[Vector3]) -> bool:
	if course.road_distance(at) < from_road or absf(at.z - course.stream_middle(at.x)) < 5.0:
		return false
	for group in keep_clear:
		for thing: Node3D in group.get_children():
			if Vector2(at.x - thing.global_position.x, at.z - thing.global_position.z).length() < 4.5:
				return false
	for other in planted:
		if Vector2(at.x - other.x, at.z - other.z).length() < apart:
			return false
	return true

extends SoftBody3D
## A rubber pillar: a tube that keeps its volume, as an inflated one does, so it bends and dents under the hull and
## springs back up. Its foot is fixed under water.

## Metres of the foot that don't move.
@export var foot := 0.9


func _ready() -> void:
	var points: PackedVector3Array = mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
	var fixed_below := mesh.get_aabb().position.y + foot
	for i in points.size():
		if points[i].y < fixed_below:
			set_point_pinned(i, true)

extends SoftBody3D
## A rubber fender: a soft body inflated by its pressure, glued to the post behind it (its -Z side).


func _ready() -> void:
	var points: PackedVector3Array = mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
	var back := mesh.get_aabb().position.z * 0.72
	for i in points.size():
		if points[i].z < back:
			set_point_pinned(i, true)

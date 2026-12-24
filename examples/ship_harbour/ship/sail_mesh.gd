@tool
class_name SailMesh
extends PrimitiveMesh
## A square sail cut with a belly, hanging from y = 0. PhysXCloth3D takes its rest lengths from the mesh it is given, so
## cloth cut round fills with wind instead of stretching flat.
## Vertices run along the yard, row by row: row 0 is the head, the last row the foot.

@export var width_head := 3.2: set = _set_width_head
@export var width_foot := 3.6: set = _set_width_foot
@export var drop := 3.0: set = _set_drop
@export var belly := 0.7: set = _set_belly
@export var columns := 18: set = _set_columns
@export var rows := 16: set = _set_rows


func _set_width_head(v: float) -> void:
	width_head = v
	request_update()


func _set_width_foot(v: float) -> void:
	width_foot = v
	request_update()


func _set_drop(v: float) -> void:
	drop = v
	request_update()


func _set_belly(v: float) -> void:
	belly = v
	request_update()


func _set_columns(v: int) -> void:
	columns = maxi(v, 2)
	request_update()


func _set_rows(v: int) -> void:
	rows = maxi(v, 2)
	request_update()


## The vertices lashed to the ship: the whole head and the foot's two corners.
func lashed() -> PackedInt32Array:
	var out := PackedInt32Array(range(columns))
	out.append((rows - 1) * columns)
	out.append(rows * columns - 1)
	return out


func _create_mesh_array() -> Array:
	var points := PackedVector3Array()
	var normals := PackedVector3Array()
	var uvs := PackedVector2Array()
	var indices := PackedInt32Array()
	for r in rows:
		var v := float(r) / (rows - 1)
		for c in columns:
			var u := float(c) / (columns - 1)
			var x := (u - 0.5) * lerpf(width_head, width_foot, v)
			points.append(Vector3(x, -v * drop, belly * sin(u * PI) * sin(minf(v * 1.15, 1.0) * PI * 0.75)))
			normals.append(Vector3(0, 0, 1))
			uvs.append(Vector2(u, v))
	for r in rows - 1:
		for c in columns - 1:
			var i := r * columns + c
			indices.append_array([i, i + 1, i + columns, i + 1, i + columns + 1, i + columns])
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = points
	arrays[Mesh.ARRAY_NORMAL] = normals
	arrays[Mesh.ARRAY_TEX_UV] = uvs
	arrays[Mesh.ARRAY_INDEX] = indices
	return arrays

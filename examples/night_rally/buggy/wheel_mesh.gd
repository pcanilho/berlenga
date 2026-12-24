@tool
class_name BuggyWheelMesh
extends PrimitiveMesh
## An off-road tyre with separate tread blocks on a steel rim, turning about X. The outer face looks to +X.

@export var radius := 0.315: set = _set_radius
@export var width := 0.22: set = _set_width
@export var rim_radius := 0.19: set = _set_rim_radius
@export var blocks := 22: set = _set_blocks
@export var block_height := 0.016: set = _set_block_height
@export var rubber := Color(0.045, 0.043, 0.04): set = _set_rubber
@export var steel := Color(0.5, 0.48, 0.44): set = _set_steel

const AROUND := 44


func _set_radius(v: float) -> void:
	radius = v
	request_update()


func _set_width(v: float) -> void:
	width = v
	request_update()


func _set_rim_radius(v: float) -> void:
	rim_radius = v
	request_update()


func _set_blocks(v: int) -> void:
	blocks = v
	request_update()


func _set_block_height(v: float) -> void:
	block_height = v
	request_update()


func _set_rubber(v: Color) -> void:
	rubber = v
	request_update()


func _set_steel(v: Color) -> void:
	steel = v
	request_update()


func _create_mesh_array() -> Array:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var w := width * 0.5
	var r := radius - block_height
	var bead := rim_radius
	# Profiles are (across, radius) from the inner bead over the tread to the outer bead, then in over the rim.
	_turn(st, [Vector2(-w * 0.78, bead), Vector2(-w * 0.97, lerpf(bead, r, 0.45)), Vector2(-w * 0.93, lerpf(bead, r, 0.8)), Vector2(-w * 0.78, r * 0.985),
		Vector2(0, r), Vector2(w * 0.78, r * 0.985), Vector2(w * 0.93, lerpf(bead, r, 0.8)), Vector2(w * 0.97, lerpf(bead, r, 0.45)), Vector2(w * 0.78, bead)], rubber)
	_turn(st, [Vector2(w * 0.78, bead), Vector2(w * 0.74, bead * 0.93), Vector2(w * 0.35, bead * 0.86), Vector2(w * 0.3, bead * 0.7),
		Vector2(w * 0.5, bead * 0.5), Vector2(w * 0.42, bead * 0.34), Vector2(w * 0.7, bead * 0.28), Vector2(w * 0.74, 0.0)], steel)
	_turn(st, [Vector2(-w * 0.2, 0.0), Vector2(-w * 0.2, bead * 0.86), Vector2(-w * 0.78, bead)], steel * 0.5)
	st.set_smooth_group(-1)
	st.set_color(rubber * 1.25)
	var step := TAU / blocks
	for k in blocks:
		for side: float in [1.0, -1.0]:
			var at := k * step + (0.5 * step if side < 0.0 else 0.0)
			_block(st, side * w * 0.08, side * w * 0.48, at, at + step * 0.3, step * 0.4, r)
			_block(st, side * w * 0.56, side * w * 0.98, at + step * 0.3, at + step * 0.42, step * 0.46, r * 0.985)
	st.generate_normals()
	st.index()
	st.generate_tangents()
	return st.commit_to_arrays()


func _turn(st: SurfaceTool, profile: Array, color: Color) -> void:
	st.set_smooth_group(0)
	st.set_color(color)
	for i in profile.size() - 1:
		for k in AROUND:
			var a := k * TAU / AROUND
			var b := (k + 1) * TAU / AROUND
			for p: Vector3 in [_at(profile[i], a), _at(profile[i + 1], a), _at(profile[i + 1], b), _at(profile[i], a), _at(profile[i + 1], b), _at(profile[i], b)]:
				_point(st, p)


func _at(p: Vector2, angle: float) -> Vector3:
	return Vector3(p.x, p.y * cos(angle), p.y * sin(angle))


## A tread block from across0 to across1, slanted from angle0 to angle1.
func _block(st: SurfaceTool, across0: float, across1: float, angle0: float, angle1: float, long: float, base: float) -> void:
	var low := base - 0.004
	var high := base + block_height
	var foot := [_at(Vector2(across0, low), angle0), _at(Vector2(across1, low), angle1), _at(Vector2(across1, low), angle1 + long), _at(Vector2(across0, low), angle0 + long)]
	var top := [_at(Vector2(across0, high), angle0 + long * 0.08), _at(Vector2(across1, high), angle1 + long * 0.08), _at(Vector2(across1, high), angle1 + long * 0.92), _at(Vector2(across0, high), angle0 + long * 0.92)]
	var flip := across1 < across0
	_quad(st, top, not flip)
	for k in 4:
		_quad(st, [foot[k], foot[(k + 1) % 4], top[(k + 1) % 4], top[k]], not flip)


func _quad(st: SurfaceTool, quad: Array, flip: bool) -> void:
	for k: int in ([0, 2, 1, 0, 3, 2] if flip else [0, 1, 2, 0, 2, 3]):
		_point(st, quad[k])


func _point(st: SurfaceTool, p: Vector3) -> void:
	st.set_uv(Vector2(p.x * 4.0, atan2(p.z, p.y) * radius))
	st.add_vertex(p)

@tool
class_name SpringMesh
extends PrimitiveMesh
## A coil spring round a damper, one metre long along Y with its middle at the origin, to be stretched to size.

@export var coil_radius := 0.045
@export var wire_radius := 0.007
@export var turns := 9

const SIDES := 6
const STEPS := 12


func _create_mesh_array() -> Array:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	st.set_smooth_group(0)
	st.set_color(Color(0.5, 0.05, 0.03))
	for k in turns * STEPS:
		_ring(st, _coil.bind(k), _coil.bind(k + 1))
	st.set_color(Color(0.2, 0.2, 0.2))
	_ring(st, _rod.bind(0.0, 0.022), _rod.bind(0.55, 0.022))
	_ring(st, _rod.bind(0.55, 0.011), _rod.bind(1.0, 0.011))
	st.generate_normals()
	st.index()
	return st.commit_to_arrays()


func _coil(side: int, k: int) -> Vector3:
	var out := Vector3.RIGHT.rotated(Vector3.UP, k * TAU / STEPS)
	var round_wire := side * TAU / SIDES
	# The wire is a metre-long spring's: thicker along Y, to look right once squeezed to about 0.45 m.
	return out * (coil_radius + wire_radius * cos(round_wire)) + Vector3.UP * (-0.44 + 0.88 * k / (turns * STEPS) + 2.2 * wire_radius * sin(round_wire))


func _rod(side: int, along: float, thick: float) -> Vector3:
	return Vector3.RIGHT.rotated(Vector3.UP, side * TAU / SIDES) * thick + Vector3.UP * (along - 0.5)


func _ring(st: SurfaceTool, a: Callable, b: Callable) -> void:
	for s in SIDES:
		for p: Vector3 in [a.call(s), b.call(s + 1), a.call(s + 1), a.call(s), b.call(s), b.call(s + 1)]:
			st.add_vertex(p)

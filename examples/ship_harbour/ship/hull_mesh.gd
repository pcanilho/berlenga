@tool
class_name HullMesh
extends PrimitiveMesh
## A wooden ship's hull lofted from cross-sections, with bulwarks and a deck. The bow points to +Z, the keel's middle
## is the origin's column and y = 0 is where the designer wants the waterline.
## COLOR marks the parts for ship_paint.gdshader: red the deck, green the height up the side.

@export var length := 8.0: set = _set_length
@export var beam := 2.6: set = _set_beam
## Keel depth under the waterline and side height over it, amidships.
@export var draft := 0.7: set = _set_draft
@export var freeboard := 0.9: set = _set_freeboard
## How much higher bow and stern stand than the middle.
@export var sheer := 0.55: set = _set_sheer
@export var bulwark := 0.35: set = _set_bulwark

const STATIONS := 25
const RIBS := 9 # points from keel to rail on one side


func _set_length(v: float) -> void:
	length = v
	request_update()


func _set_beam(v: float) -> void:
	beam = v
	request_update()


func _set_draft(v: float) -> void:
	draft = v
	request_update()


func _set_freeboard(v: float) -> void:
	freeboard = v
	request_update()


func _set_sheer(v: float) -> void:
	sheer = v
	request_update()


func _set_bulwark(v: float) -> void:
	bulwark = v
	request_update()


## The hull's half width at t, 0 at the stern to 1 at the bow.
func half_beam(t: float) -> float:
	var bow := clampf((t - 0.45) / 0.55, 0.0, 1.0)
	var stern := clampf((0.35 - t) / 0.35, 0.0, 1.0)
	return beam * 0.5 * (1.0 - pow(bow, 2.4)) * (1.0 - 0.3 * stern * stern) + 0.02


func rail_height(t: float) -> float:
	var u := t * 2.0 - 1.0
	return freeboard + sheer * u * u


## From the keel (a = 0) to the rail (a = 1).
func _side(t: float, a: float) -> Vector3:
	var bow := clampf((t - 0.6) / 0.4, 0.0, 1.0)
	var keel := -draft * (1.0 - 0.9 * bow * bow * bow)
	var flare := lerpf(0.42, 0.95, bow)
	var x := half_beam(t) * pow(sin(a * PI * 0.5), flare)
	var y := lerpf(keel, rail_height(t), pow(a, 1.35))
	var rake := bow * bow * a * 0.7 # the stem leans forward
	return Vector3(x, y, (t - 0.5) * length + rake)


func _create_mesh_array() -> Array:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for s: float in [1.0, -1.0]:
		var outside := func(t: float, a: float) -> Vector3: return _side(t, a) * Vector3(s, 1, 1)
		_sheet(st, s > 0.0, RIBS, outside, func(_t: float, a: float) -> Color: return Color(0, a, 0))
		# Over the rail and down the bulwark's inner face to the deck.
		var inside := func(t: float, a: float) -> Vector3:
			var rail := _side(t, 1.0)
			var x := maxf(rail.x - (0.1 if a > 0.0 else 0.0), 0.0)
			var down := 0.0 if a < 0.6 else bulwark
			return Vector3(x * s, rail.y - down, rail.z)
		_sheet(st, s > 0.0, 3, inside, func(_t: float, _a: float) -> Color: return Color(0, 1, 0))
		var deck := func(t: float, a: float) -> Vector3:
			var rail := _side(t, 1.0)
			return Vector3(maxf(rail.x - 0.1, 0.0) * (1.0 - a) * s, rail.y - bulwark, rail.z)
		_sheet(st, s > 0.0, 2, deck, func(_t: float, _a: float) -> Color: return Color(1, 0, 0))
		# The transom closes the stern.
		for r in RIBS - 1:
			var a0 := float(r) / (RIBS - 1)
			var a1 := float(r + 1) / (RIBS - 1)
			var p := [_side(0, a0), _side(0, a1)]
			var quad := [p[0] * Vector3(s, 1, 1), p[1] * Vector3(s, 1, 1), p[1] * Vector3(0, 1, 1), p[0] * Vector3(0, 1, 1)]
			_quad(st, quad, s < 0.0, Color(0, a0, 0))
	st.generate_normals()
	st.index()
	st.generate_tangents()
	return st.commit_to_arrays()


func _sheet(st: SurfaceTool, flip: bool, across: int, at: Callable, tint: Callable) -> void:
	st.set_smooth_group(0 if across == RIBS else -1)
	for i in STATIONS - 1:
		for r in across - 1:
			var t0 := float(i) / (STATIONS - 1)
			var t1 := float(i + 1) / (STATIONS - 1)
			var a0 := float(r) / (across - 1)
			var a1 := float(r + 1) / (across - 1)
			var quad := [at.call(t0, a0), at.call(t0, a1), at.call(t1, a1), at.call(t1, a0)]
			_quad(st, quad, flip, tint.call(t0, a0))


func _quad(st: SurfaceTool, quad: Array, flip: bool, color: Color) -> void:
	for k: int in ([0, 2, 1, 0, 3, 2] if flip else [0, 1, 2, 0, 2, 3]):
		var p: Vector3 = quad[k]
		st.set_color(color)
		st.set_uv(Vector2(p.z, p.y if color.r < 0.5 else p.x))
		st.add_vertex(p)

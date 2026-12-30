@tool
class_name BuggyBodyMesh
extends PrimitiveMesh
## The buggy's shell as flat panels and bent tubes, one side written down and the other mirrored. X left, Y up, Z ahead,
## in metres, measured off the "Off Road Buggy" scan (README.md).

enum Part { SHELL, GLASS, HEADLAMPS, TAIL_LAMPS, DRIVER }

@export var part := Part.SHELL: set = _set_part
@export var paint := Color(0.7, 0.56, 0.36): set = _set_paint
@export var trim := Color(0.3, 0.29, 0.27): set = _set_trim
@export var inside := Color(0.05, 0.05, 0.05): set = _set_inside
@export var suit := Color(0.5, 0.06, 0.04): set = _set_suit

const PAINTED := [
	# Bonnet, wings and the mask round grille and lamps.
	[Vector3(0, 1.08, 0.66), Vector3(0.3, 1.07, 0.68), Vector3(0.27, 0.95, 1.32), Vector3(0, 0.92, 1.4)],
	[Vector3(0.3, 1.07, 0.68), Vector3(0.52, 1.04, 0.6), Vector3(0.68, 0.99, 0.84), Vector3(0.5, 0.92, 1.22), Vector3(0.27, 0.95, 1.32)],
	[Vector3(0, 0.92, 1.4), Vector3(0.27, 0.95, 1.32), Vector3(0.25, 0.84, 1.4), Vector3(0, 0.82, 1.43)],
	[Vector3(0.27, 0.95, 1.32), Vector3(0.5, 0.92, 1.22), Vector3(0.52, 0.86, 1.22), Vector3(0.33, 0.84, 1.35), Vector3(0.25, 0.84, 1.4)],
	[Vector3(0.25, 0.84, 1.4), Vector3(0.33, 0.84, 1.35), Vector3(0.32, 0.7, 1.38), Vector3(0.25, 0.71, 1.43)],
	[Vector3(0.32, 0.7, 1.38), Vector3(0.52, 0.77, 1.2), Vector3(0.52, 0.71, 1.2), Vector3(0.28, 0.6, 1.42)],
	[Vector3(0.25, 0.71, 1.43), Vector3(0.32, 0.7, 1.38), Vector3(0.28, 0.6, 1.42), Vector3(0.17, 0.67, 1.45)],
	[Vector3(0.17, 0.67, 1.45), Vector3(0.28, 0.6, 1.42), Vector3(0, 0.58, 1.46), Vector3(0, 0.67, 1.46)],
	[Vector3(0.68, 0.99, 0.84), Vector3(0.54, 1.03, 0.6), Vector3(0.6, 0.62, 0.43), Vector3(0.66, 0.61, 0.56)],
	# The rear fins.
	[Vector3(0.34, 1.12, -0.52), Vector3(0.58, 1.12, -0.52), Vector3(0.6, 1.17, -1.42), Vector3(0.34, 1.18, -1.42)],
	[Vector3(0.58, 1.12, -0.52), Vector3(0.8, 1.02, -0.82), Vector3(0.68, 1.06, -1.4), Vector3(0.6, 1.17, -1.42)],
	[Vector3(0.58, 1.12, -0.52), Vector3(0.64, 1.01, -0.5), Vector3(0.8, 1.02, -0.82)],
	[Vector3(0.6, 1.17, -1.42), Vector3(0.68, 1.06, -1.4), Vector3(0.46, 1.07, -1.52), Vector3(0.34, 1.08, -1.52), Vector3(0.34, 1.18, -1.42)],
]
const TRIMMED := [
	# Door, sill and the fin behind it.
	[Vector3(0.54, 1.03, 0.6), Vector3(0.57, 0.89, 0.42), Vector3(0.6, 0.62, 0.43)],
	[Vector3(0.57, 0.89, 0.42), Vector3(0.61, 0.87, -0.15), Vector3(0.66, 0.6, -0.07), Vector3(0.6, 0.62, 0.43)],
	[Vector3(0.6, 0.62, 0.43), Vector3(0.66, 0.6, -0.07), Vector3(0.62, 0.5, -0.1), Vector3(0.55, 0.38, -0.1), Vector3(0.52, 0.38, 0.55), Vector3(0.57, 0.41, 0.51)],
	[Vector3(0.61, 0.87, -0.15), Vector3(0.64, 1.01, -0.5), Vector3(0.7, 0.94, -0.32), Vector3(0.66, 0.6, -0.07)],
	[Vector3(0.7, 0.94, -0.32), Vector3(0.64, 1.01, -0.5), Vector3(0.8, 1.02, -0.82), Vector3(0.79, 0.68, -0.6), Vector3(0.66, 0.6, -0.07)],
	[Vector3(0.66, 0.6, -0.07), Vector3(0.79, 0.68, -0.6), Vector3(0.52, 0.42, -0.62), Vector3(0.55, 0.38, -0.1), Vector3(0.62, 0.5, -0.1)],
	[Vector3(0, 1.1, -0.55), Vector3(0.34, 1.1, -0.55), Vector3(0.34, 1.12, -1.25), Vector3(0, 1.12, -1.25)],
]
const DARK := [
	# Grille, lamp wells, belly, dash, bulkheads and engine bay.
	[Vector3(0, 0.82, 1.39), Vector3(0.25, 0.84, 1.36), Vector3(0.25, 0.71, 1.39), Vector3(0, 0.67, 1.41)],
	[Vector3(0.3, 0.86, 1.28), Vector3(0.52, 0.9, 1.17), Vector3(0.53, 0.7, 1.14), Vector3(0.3, 0.66, 1.28)],
	[Vector3(0, 0.58, 1.44), Vector3(0.28, 0.6, 1.4), Vector3(0.28, 0.4, 1.24), Vector3(0, 0.4, 1.24)],
	[Vector3(0.28, 0.6, 1.4), Vector3(0.3, 0.95, 1.0), Vector3(0.3, 0.95, 0.6), Vector3(0.3, 0.4, 0.6), Vector3(0.28, 0.4, 1.24)],
	[Vector3(0.66, 0.9, 0.8), Vector3(0.66, 0.61, 0.56), Vector3(0.57, 0.41, 0.54), Vector3(0.3, 0.4, 0.62), Vector3(0.3, 0.95, 0.8)],
	[Vector3(0, 0.39, 1.25), Vector3(0.28, 0.39, 1.25), Vector3(0.52, 0.38, 0.55), Vector3(0.55, 0.38, -0.1), Vector3(0.52, 0.38, -0.5), Vector3(0.38, 0.39, -1.28), Vector3(0, 0.39, -1.28)],
	[Vector3(0, 1.05, 0.62), Vector3(0.54, 1.03, 0.6), Vector3(0.5, 0.85, 0.42), Vector3(0, 0.85, 0.42)],
	[Vector3(0, 0.85, 0.42), Vector3(0.5, 0.85, 0.42), Vector3(0.5, 0.4, 0.62), Vector3(0, 0.4, 0.62)],
	[Vector3(0, 1.1, -0.5), Vector3(0.6, 1.1, -0.5), Vector3(0.55, 0.4, -0.42), Vector3(0, 0.4, -0.42)],
	[Vector3(0.62, 1.0, -0.5), Vector3(0.55, 0.4, -0.42), Vector3(0.36, 0.4, -1.28), Vector3(0.36, 1.08, -1.28)],
	[Vector3(0, 0.42, -1.28), Vector3(0.36, 0.42, -1.28), Vector3(0.36, 1.08, -1.28), Vector3(0, 1.08, -1.28)],
	# Seats.
	[Vector3(0.12, 0.55, -0.3), Vector3(0.46, 0.55, -0.3), Vector3(0.43, 1.22, -0.46), Vector3(0.15, 1.22, -0.46)],
	[Vector3(0.46, 0.55, -0.3), Vector3(0.5, 0.58, -0.18), Vector3(0.48, 1.05, -0.34), Vector3(0.43, 1.12, -0.44)],
	[Vector3(0.12, 0.55, -0.3), Vector3(0.08, 0.58, -0.18), Vector3(0.1, 1.05, -0.34), Vector3(0.15, 1.12, -0.44)],
	[Vector3(0.12, 0.58, -0.3), Vector3(0.46, 0.58, -0.3), Vector3(0.46, 0.63, 0.12), Vector3(0.12, 0.63, 0.12)],
	[Vector3(0.12, 0.63, 0.12), Vector3(0.46, 0.63, 0.12), Vector3(0.46, 0.4, 0.16), Vector3(0.12, 0.4, 0.16)],
]
const WINDSCREEN := [
	[Vector3(0, 1.08, 0.6), Vector3(0.52, 1.06, 0.57), Vector3(0.43, 1.42, 0.31), Vector3(0, 1.44, 0.31)],
]
## Bent tubes: a radius, then the points it runs through.
const FRAME := [
	[0.024, Vector3(0.54, 1.03, 0.6), Vector3(0.48, 1.35, 0.35), Vector3(0.41, 1.44, 0.29), Vector3(0, 1.46, 0.29)],
	[0.022, Vector3(0.09, 1.46, 0.29), Vector3(0.09, 1.49, -0.52)],
	[0.024, Vector3(0.61, 1.0, -0.52), Vector3(0.55, 1.25, -0.52), Vector3(0.47, 1.44, -0.52), Vector3(0.36, 1.49, -0.52), Vector3(0, 1.5, -0.52)],
	[0.018, Vector3(0.34, 1.1, -0.54), Vector3(0.34, 1.48, -0.54)],
	[0.016, Vector3(0.34, 1.47, -0.54), Vector3(-0.34, 1.12, -0.54)],
	[0.022, Vector3(0.34, 1.47, -0.54), Vector3(0.36, 1.14, -1.05)],
	[0.018, Vector3(0.54, 1.03, 0.6), Vector3(0.57, 0.9, 0.42), Vector3(0.61, 0.88, -0.15), Vector3(0.64, 1.01, -0.5)],
	[0.024, Vector3(0, 0.6, 1.55), Vector3(0.3, 0.61, 1.54), Vector3(0.44, 0.66, 1.4), Vector3(0.44, 0.72, 1.28)],
	[0.016, Vector3(0, 0.42, 1.38), Vector3(0.25, 0.42, 1.38), Vector3(0.27, 0.45, 1.38), Vector3(0.27, 0.6, 1.44)],
	[0.018, Vector3(0.36, 1.05, -1.3), Vector3(0.3, 0.44, -1.3), Vector3(0, 0.42, -1.3)],
]
const ENGINE := [
	[0.08, Vector3(0, 0.8, -1.38), Vector3(0.17, 0.8, -1.38)],
	[0.022, Vector3(0.12, 0.74, -1.36), Vector3(0.2, 0.6, -1.33), Vector3(0.1, 0.5, -1.2)],
	[0.03, Vector3(0, 1.485, 0.35), Vector3(0.26, 1.485, 0.34)], # The light bar's housing.
]
## The driver, on the left: not mirrored.
const DRIVER := [
	[0.15, Vector3(0.29, 0.68, -0.18), Vector3(0.29, 0.9, -0.24), Vector3(0.29, 1.06, -0.27)],
	[0.055, Vector3(0.45, 1.04, -0.26), Vector3(0.49, 0.86, -0.08), Vector3(0.4, 0.98, 0.16)],
	[0.055, Vector3(0.13, 1.04, -0.26), Vector3(0.1, 0.86, -0.08), Vector3(0.18, 0.98, 0.16)],
	[0.08, Vector3(0.36, 0.7, -0.15), Vector3(0.38, 0.74, 0.2), Vector3(0.35, 0.52, 0.42)],
	[0.08, Vector3(0.22, 0.7, -0.15), Vector3(0.18, 0.74, 0.2), Vector3(0.2, 0.52, 0.42)],
]
const HELMET := Vector3(0.29, 1.21, -0.26)
const STEERING_WHEEL := Vector3(0.29, 0.98, 0.2)
## Each a middle and a radius; they face ahead or behind.
const HEADLAMPS := [
	[Vector3(0.36, 0.765, 1.337), 0.042], [Vector3(0.444, 0.81, 1.29), 0.04],
	[Vector3(0.03, 1.468, 0.395), 0.021], [Vector3(0.09, 1.468, 0.395), 0.021], [Vector3(0.15, 1.468, 0.395), 0.021], [Vector3(0.21, 1.468, 0.395), 0.021],
]
const TAIL_LAMPS := [[Vector3(0.463, 0.892, -1.265), 0.055]]

const TUBE_SIDES := 8


func _set_part(v: Part) -> void:
	part = v
	request_update()


func _set_paint(v: Color) -> void:
	paint = v
	request_update()


func _set_trim(v: Color) -> void:
	trim = v
	request_update()


func _set_inside(v: Color) -> void:
	inside = v
	request_update()


func _set_suit(v: Color) -> void:
	suit = v
	request_update()


func _create_mesh_array() -> Array:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	match part:
		Part.SHELL:
			_panels(st, PAINTED, paint)
			_panels(st, TRIMMED, trim)
			_panels(st, DARK, inside)
			_tubes(st, FRAME, paint, true)
			_tubes(st, ENGINE, trim, true)
			var rim := [0.014]
			for k in 17:
				rim.append(STEERING_WHEEL + Basis(Vector3.RIGHT, 0.5) * Vector3(0.16 * cos(k * TAU / 16), 0.16 * sin(k * TAU / 16), 0))
			_tubes(st, [rim], inside, false)
		Part.GLASS:
			_panels(st, WINDSCREEN, Color.WHITE)
		Part.HEADLAMPS:
			_lamps(st, HEADLAMPS, 1.0)
		Part.TAIL_LAMPS:
			_lamps(st, TAIL_LAMPS, -1.0)
		Part.DRIVER:
			_tubes(st, DRIVER, suit, false)
			_ball(st, HELMET, Vector3(0.12, 0.135, 0.15), Color(0.05, 0.05, 0.055))
			_ball(st, HELMET + Vector3(0, 0.015, 0.022), Vector3(0.116, 0.055, 0.137), Color(0.4, 0.2, 0.05))
			_ball(st, HELMET + Vector3(0, -0.07, 0.05), Vector3(0.085, 0.055, 0.105), Color(0.05, 0.05, 0.055))
	st.generate_normals()
	st.index()
	st.generate_tangents()
	return st.commit_to_arrays()


func _panels(st: SurfaceTool, panels: Array, color: Color) -> void:
	st.set_smooth_group(-1)
	st.set_color(color)
	for panel: Array in panels:
		var middle := Vector3.ZERO
		for p: Vector3 in panel:
			middle += p / panel.size()
		var normal: Vector3 = (panel[2] - panel[0]).cross(panel[1] - panel[0])
		# Every panel looks away from a point low in the cab.
		var turned: bool = normal.dot(middle - Vector3(0, 0.7, 0)) < 0.0
		for side: float in [1.0, -1.0]:
			for k in range(1, panel.size() - 1):
				var corners := [panel[0], panel[k], panel[k + 1]]
				if turned != (side < 0.0):
					corners.reverse()
				for p: Vector3 in corners:
					_point(st, p * Vector3(side, 1, 1))


func _tubes(st: SurfaceTool, tubes: Array, color: Color, both_sides: bool) -> void:
	st.set_smooth_group(0)
	st.set_color(color)
	for tube: Array in tubes:
		for side: float in ([1.0, -1.0] if both_sides else [1.0]):
			var rings := []
			for k in range(1, tube.size()):
				var before: Vector3 = tube[maxi(k - 1, 1)]
				var after: Vector3 = tube[mini(k + 1, tube.size() - 1)]
				var along := (after - before).normalized() * Vector3(side, 1, 1)
				var across := along.cross(Vector3.UP if absf(along.y) < 0.9 else Vector3.BACK).normalized()
				var ring := PackedVector3Array()
				for s in TUBE_SIDES + 1:
					ring.append(tube[k] * Vector3(side, 1, 1) + across.rotated(along, -s * TAU / TUBE_SIDES) * float(tube[0]))
				rings.append(ring)
			for k in rings.size() - 1:
				for s in TUBE_SIDES:
					for p: Vector3 in [rings[k][s], rings[k][s + 1], rings[k + 1][s + 1], rings[k][s], rings[k + 1][s + 1], rings[k + 1][s]]:
						_point(st, p)


func _ball(st: SurfaceTool, middle: Vector3, radii: Vector3, color: Color) -> void:
	st.set_smooth_group(0)
	st.set_color(color)
	var at := func(i: int, j: int) -> Vector3:
		var ring := Vector3(0, cos(i * PI / 10), sin(i * PI / 10)).rotated(Vector3.UP, j * TAU / 16)
		return middle + ring * radii
	for i in 10:
		for j in 16:
			for p: Vector3 in [at.call(i, j), at.call(i + 1, j + 1), at.call(i + 1, j), at.call(i, j), at.call(i, j + 1), at.call(i + 1, j + 1)]:
				_point(st, p)


func _lamps(st: SurfaceTool, lamps: Array, facing: float) -> void:
	st.set_smooth_group(-1)
	st.set_color(Color.WHITE)
	for lamp: Array in lamps:
		for side: float in [1.0, -1.0]:
			for k in 12:
				var a := Vector3(cos(k * TAU / 12), sin(k * TAU / 12), 0) * float(lamp[1])
				var b := Vector3(cos((k + 1) * TAU / 12), sin((k + 1) * TAU / 12), 0) * float(lamp[1])
				for p: Vector3 in ([Vector3.ZERO, b, a] if facing > 0.0 else [Vector3.ZERO, a, b]):
					_point(st, lamp[0] * Vector3(side, 1, 1) + p)


func _point(st: SurfaceTool, p: Vector3) -> void:
	st.set_uv(Vector2(p.z, p.y + p.x))
	st.add_vertex(p)

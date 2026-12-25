@tool
class_name RallyCourse
extends Path3D
## The shape of the ground. The curve is the road's middle line, height included; hills, the stream's bed and the road
## cut into them come from the numbers here. Landscape3D, the snow and the mud all read this node.

@export var size := 128.0
@export var spacing := 0.5
@export var road_width := 5.0
## Metres past the road's edge over which it meets the hill.
@export var road_shoulder := 3.5
@export_group("Hill", "hill_")
@export var hill_rise := 0.075
@export var hill_relief := 1.5
@export var hill_seed := 5
@export_group("Stream", "stream_")
@export var stream_z := 14.0
@export var stream_bend := 3.0
@export var stream_width := 4.0
@export var stream_depth := 1.7

var _grid := PackedFloat32Array()
var _road := PackedFloat32Array() # metres from the road's middle, for the same points
var _n := 0


func get_world_rect() -> Rect2:
	return Rect2(-size * 0.5, -size * 0.5, size, size)


## What Landscape3D asks its source for.
func sample_heights(origin: Vector2, step: float, count: Vector2i) -> Image:
	var data := PackedFloat32Array()
	data.resize(count.x * count.y)
	for z in count.y:
		for x in count.x:
			data[z * count.x + x] = get_height(Vector3(origin.x + x * step, 0, origin.y + z * step))
	return Image.create_from_data(count.x, count.y, false, Image.FORMAT_RF, data.to_byte_array())


func get_height(at: Vector3) -> float:
	return _read(_heights(), at)


## Metres from the middle of the road.
func road_distance(at: Vector3) -> float:
	_heights()
	return _read(_road, at)


## A map for TerrainMaterial3D's surface classes: 1 on the road, 0 elsewhere.
func road_map() -> Image:
	_heights()
	var data := PackedByteArray()
	data.resize(_n * _n)
	for i in data.size():
		data[i] = 1 if _road[i] < road_width * 0.5 else 0
	return Image.create_from_data(_n, _n, false, Image.FORMAT_R8, data)


func stream_middle(x: float) -> float:
	return stream_z + stream_bend * sin(x / 13.0)


func _heights() -> PackedFloat32Array:
	if _grid.is_empty():
		_build()
	return _grid


func _read(grid: PackedFloat32Array, at: Vector3) -> float:
	var fx := clampf((at.x + size * 0.5) / spacing, 0.0, _n - 1.001)
	var fz := clampf((at.z + size * 0.5) / spacing, 0.0, _n - 1.001)
	var i := int(fz) * _n + int(fx)
	fx -= int(fx)
	fz -= int(fz)
	return lerpf(lerpf(grid[i], grid[i + 1], fx), lerpf(grid[i + _n], grid[i + _n + 1], fx), fz)


func _build() -> void:
	_n = int(size / spacing) + 1
	var noise := FastNoiseLite.new()
	noise.seed = hill_seed
	noise.frequency = 0.035
	noise.fractal_octaves = 4
	var grid := PackedFloat32Array()
	grid.resize(_n * _n)
	_road.resize(_n * _n)
	for iz in _n:
		var z := iz * spacing - size * 0.5
		for ix in _n:
			var x := ix * spacing - size * 0.5
			var h := _hill(x, z, noise)
			var on_road := curve.sample_baked(curve.get_closest_offset(Vector3(x, 0, z)))
			var away := Vector2(x - on_road.x, z - on_road.z).length()
			h = lerpf(on_road.y, h, smoothstep(road_width * 0.5, road_width * 0.5 + road_shoulder, away))
			# The road's own crown and lumps.
			h += 0.05 * noise.get_noise_2d(x * 9.0, z * 9.0)
			grid[iz * _n + ix] = h
			_road[iz * _n + ix] = away
	_grid = grid


func _hill(x: float, z: float, noise: FastNoiseLite) -> float:
	var bed := absf(z - stream_middle(x)) / stream_width
	var h := -hill_rise * (z - stream_z) if z < stream_z else 0.05 * (z - stream_z)
	h += hill_relief * noise.get_noise_2d(x, z) * clampf(bed - 0.6, 0.0, 1.0)
	return h - stream_depth * exp(-bed * bed)

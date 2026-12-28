extends PhysXCloth3D
## A sheet hung across the lane. Woven cloth rips along its threads, so when the ship's mast meets it, rips run up from
## the hem and leave ribbons; whatever the yards still catch tears under the strain (tear_factor).

@export var rips := 7
## Metres of cloth a rip opens each second.
@export var rip_speed := 9.0
## The cloth between two rips, in metres.
@export var ribbon := 0.7

var _tops := PackedFloat32Array()
var _done := 0.0
var _middle := 0.0


func _physics_process(delta: float) -> void:
	if _tops.is_empty():
		var ship: Node3D = get_tree().get_first_node_in_group("ship")
		if ship == null:
			return
		var at := to_local(ship.global_position)
		if absf(at.z) < 1.2 and absf(at.x) < grid_size.x * 0.5:
			_start(at.x)
	elif _done < grid_size.y:
		var hem := -grid_size.y * 0.5
		var next := _done + rip_speed * delta
		for i in rips:
			if _done < _tops[i]:
				var x := _thread(i)
				tear(Vector3(x, hem + _done - 0.01, 0), Vector3(x, hem + minf(next, _tops[i]), 0))
		_done = next


func _start(middle: float) -> void:
	_middle = middle
	for i in rips:
		_tops.append(grid_size.y * randf_range(0.55, 0.96))


## The line of rip i, halfway between two columns of vertices.
func _thread(i: int) -> float:
	var cell := grid_size.x / (grid_columns - 1)
	var x := _middle + (i - (rips - 1) * 0.5) * ribbon
	return (floorf(x / cell) + 0.5) * cell

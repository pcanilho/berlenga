extends PhysXBuoyancy3D
## Buoyancy for anything dropped into the harbour: finds the water by its group, so a prop's scene can be placed anywhere.


func _ready() -> void:
	var water := get_tree().get_first_node_in_group("water")
	if water:
		water_surface_path = get_path_to(water)

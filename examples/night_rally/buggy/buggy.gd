class_name Buggy
extends PhysXVehicle3D
## Wears the scanned buggy if it has been fetched (scan/README.md), and otherwise the one built from the scripts here.

## The parts the scan replaces.
@export var built: Node3D
@export_file("*.tscn") var scan := "res://buggy/scan/scan.tscn"


func _enter_tree() -> void:
	if built and ResourceLoader.exists(scan):
		for wheel in find_children("Wheel*", "PhysXVehicleWheel3D", false):
			for tyre in wheel.get_children():
				tyre.queue_free()
		built.queue_free()
		built = null
		add_child((load(scan) as PackedScene).instantiate())

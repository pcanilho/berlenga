extends Node3D
## A lap in the thaw. Everything is in the scene; this builds the ground from the course and sets the buggy on the road.

@export var buggy: PhysXVehicle3D
@export var course: RallyCourse
@export var ground: Landscape3D
@export var snow: SnowCover3D
## Metres along the road.
@export var start_at := 130.0


func _ready() -> void:
	var material: TerrainMaterial3D = ground.material
	material.surface_class_map = course.road_map()
	material.surface_class_rect = course.get_world_rect()
	material.surface_classes = [TerrainMaterial3D.TARGET_NONE, TerrainMaterial3D.TARGET_GRAVEL]
	ground.rebuild()
	snow.lay()
	var road := course.curve
	var here := road.sample_baked(start_at)
	here.y = course.get_height(here) + 0.35
	var ahead := road.sample_baked(start_at + 2.0)
	buggy.global_transform = Transform3D(Basis.looking_at(here - Vector3(ahead.x, here.y, ahead.z)), here)

extends MultiMeshInstance3D
## Course stakes on both sides of the road, red on the left and white on the right.

@export var course: RallyCourse
@export var every := 6.0


func _ready() -> void:
	var road := course.curve
	var count := int(road.get_baked_length() / every)
	multimesh.instance_count = count * 2
	for k in count * 2:
		var along := (k >> 1) * every
		var here := road.sample_baked(along)
		var way := road.sample_baked(fposmod(along + 0.5, road.get_baked_length())) - here
		var side := 1.0 if k % 2 == 0 else -1.0
		here += Vector3(way.z, 0, -way.x).normalized() * side * (course.road_width * 0.5 + 0.9)
		here.y = course.get_height(here)
		var lean := Basis(Vector3(sin(k * 2.1), 0, cos(k * 3.7)).normalized(), 0.12 * sin(k * 1.3))
		multimesh.set_instance_transform(k, Transform3D(lean, here))
		multimesh.set_instance_color(k, Color(0.9, 0.05, 0.03) if side > 0.0 else Color(0.9, 0.9, 0.88))

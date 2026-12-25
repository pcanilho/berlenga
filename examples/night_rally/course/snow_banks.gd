extends SnowCover3D
## Old snow in a thaw: banks where the plough and the wind left it on the cold north side, and last night's snow over one
## stretch of the road.

@export var course: RallyCourse
@export var banks := 170
## Banks lie north of this z.
@export var south_edge := -1.0
## The snowed-over stretch of road: middle x, z, and its radius.
@export var over_road := Vector3(-13, -18, 11)
@export var over_road_depth := 0.24
@export var scatter_seed := 11


## Once the cover itself is ready: main.gd calls it.
func lay() -> void:
	var random := RandomNumberGenerator.new()
	random.seed = scatter_seed
	var rect := course.get_world_rect()
	var left := banks
	while left > 0:
		var at := Vector3(random.randf_range(rect.position.x, rect.end.x), 0, random.randf_range(rect.position.y, south_edge))
		var room := course.road_distance(at) - course.road_width * 0.5
		if room < 0.8:
			continue
		var radius := minf(random.randf_range(3.0, 8.0), room + 1.6)
		at.y = course.get_height(at)
		add_drift(at, radius, random.randf_range(0.25, 0.6) * clampf(radius / 4.0, 0.4, 1.0), 320.0)
		left -= 1
	for k in 34:
		var away := Vector2.from_angle(k * 2.4) * over_road.z * sqrt((k + 0.5) / 34.0)
		var at := Vector3(over_road.x + away.x, 0, over_road.y + away.y)
		at.y = course.get_height(at)
		add_drift(at, 3.5, over_road_depth, 190.0)

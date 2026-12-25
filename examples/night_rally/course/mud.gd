extends GroundSurface3D
## Paints the deep mud: along the road, deepest in the hairpin and where the road leaves the stream.

@export var course: RallyCourse
## Middles of the deep places: x, z, radius, and the share of mud_max_depth.
@export var wallows: Array[Vector4] = []
## The share everywhere else on the road.
@export var on_road := 0.3


func _ready() -> void:
	var rect := course.get_world_rect()
	var image := Image.create_empty(256, 256, false, Image.FORMAT_R8)
	for y in 256:
		for x in 256:
			var at := rect.position + rect.size * Vector2(x + 0.5, y + 0.5) / 256.0
			var share := on_road
			for wallow in wallows:
				share = maxf(share, wallow.w * smoothstep(wallow.z, wallow.z * 0.5, at.distance_to(Vector2(wallow.x, wallow.y))))
			var edge := course.road_width * 0.5
			share *= smoothstep(edge + 1.8, edge, course.road_distance(Vector3(at.x, 0, at.y)))
			image.set_pixel(x, y, Color(share, 0, 0))
	mud_map = image
	mud_map_rect = rect

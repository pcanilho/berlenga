# The ground GroundSurface3D draws round its target is culled by a box that follows its heights, also while the target
# stands still: a height source set after the first frames, then ground that is raised under it.
# godot --headless --path docs/bench/ground --script patch_bounds_test.gd
extends SceneTree


class Plateau extends Node3D:
	var height := 110.0

	func get_height(_p: Vector3) -> float:
		return height


var fails := 0
var ground: GroundSurface3D


func check(height: float, what: String) -> void:
	for child in ground.get_children(true):
		if child is MeshInstance3D and child.custom_aabb.has_volume():
			var box: AABB = child.global_transform * child.custom_aabb
			var ok := box.position.y < height and box.end.y > height
			print("%s: %s: ground at %.1f m, the box from %.1f to %.1f m" % ["PASS" if ok else "FAIL", what, height, box.position.y, box.end.y])
			fails += 0 if ok else 1
			return
	print("FAIL: %s: no patch" % what)
	fails += 1


func _initialize() -> void:
	var walker := Node3D.new()
	get_root().add_child(walker)
	var plateau := Plateau.new()
	get_root().add_child(plateau)
	ground = GroundSurface3D.new()
	ground.keep_ruts = false
	ground.ground_type = GroundSurface3D.GROUND_SOIL
	get_root().add_child(ground)
	ground.follow_target = ground.get_path_to(walker)
	for i in 8:
		await physics_frame
	check(0.0, "no height source")
	ground.height_source = ground.get_path_to(plateau)
	for i in 8:
		await physics_frame
	check(110.0, "a height source set later")
	plateau.height = 140.0
	ground.refresh_ground()
	for i in 8:
		await physics_frame
	check(140.0, "the ground raised")
	print("%d failed" % fails)
	quit(1 if fails else 0)

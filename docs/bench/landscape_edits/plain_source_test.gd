# Landscape3D builds itself from any source with sample_heights(), and from height_image, not only from a TerrainGenerator3D.
# It did not: a scene with a script as its source stayed empty until something called rebuild().
# godot --headless --path docs/bench/landscape_edits --script plain_source_test.gd
extends SceneTree

const SIZE := 64.0

var fails := 0


# Heights that are only there after _ready(), as a script that loads them would have them.
class Plain extends Node3D:
	var level := 0.0
	var reads := 0

	func _ready() -> void:
		level = 7.0

	func get_world_rect() -> Rect2:
		return Rect2(-SIZE * 0.5, -SIZE * 0.5, SIZE, SIZE)

	func sample_heights(_origin: Vector2, _spacing: float, size: Vector2i) -> Image:
		reads += 1
		var im := Image.create_empty(size.x, size.y, false, Image.FORMAT_RF)
		im.fill(Color(level, 0, 0))
		return im


# Heights that come later and say so.
class Late extends Plain:
	signal generated
	var done := false

	func has_result() -> bool:
		return done

	func finish(to: float) -> void:
		level = to
		done = true
		generated.emit()


# A script that builds the ground itself.
class Builder extends Node3D:
	func _ready() -> void:
		(get_node("Land") as Landscape3D).rebuild()


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


func frames(count: int) -> void:
	for i in count:
		await process_frame


# The landscape comes first in the tree, so the source gets ready after it.
func scene(source: Node, parent := Node3D.new()) -> Landscape3D:
	var land := Landscape3D.new()
	land.name = "Land"
	land.chunk_quads = 32
	parent.add_child(land)
	if source:
		source.name = "Heights"
		parent.add_child(source)
		land.source = NodePath("../Heights")
	return land


func show_scene(land: Landscape3D) -> void:
	root.add_child(land.get_parent())
	await frames(3)


func _initialize() -> void:
	await process_frame

	var plain := Plain.new()
	var land := scene(plain)
	await show_scene(land)
	check(is_equal_approx(land.get_height(Vector3.ZERO), 7.0), "a plain source is built by itself, with the heights its _ready() made (%.1f m)" % land.get_height(Vector3.ZERO))
	check(plain.reads == 1, "built once (%d)" % plain.reads)
	land.get_parent().free()

	var late := Late.new()
	land = scene(late)
	await show_scene(land)
	check(late.reads == 0, "a source without its result yet is waited for")
	late.finish(3.0)
	await frames(3)
	check(is_equal_approx(land.get_height(Vector3.ZERO), 3.0) and late.reads == 1, "and built when it says generated")
	late.finish(5.0)
	await frames(3)
	check(is_equal_approx(land.get_height(Vector3.ZERO), 5.0) and late.reads == 2, "and again each time")
	land.get_parent().free()

	plain = Plain.new()
	land = scene(plain, Builder.new())
	await show_scene(land)
	check(plain.reads == 1, "a script's own rebuild() is not followed by a second one (%d)" % plain.reads)
	land.get_parent().free()

	plain = Plain.new()
	land = scene(plain)
	land.auto_rebuild = false
	await show_scene(land)
	check(plain.reads == 0, "auto_rebuild off builds nothing")
	land.get_parent().free()

	land = scene(null)
	var im := Image.create_empty(65, 65, false, Image.FORMAT_RF)
	im.fill(Color(9.0, 0, 0))
	land.height_image = im
	await show_scene(land)
	check(is_equal_approx(land.get_height(Vector3(10, 0, 10)), 9.0), "height_image alone is built by itself")
	land.get_parent().free()

	land = scene(Node3D.new())
	await show_scene(land)
	check(land.get_stats()["meshes"] == 0, "a source without sample_heights() builds nothing, without an error")
	land.get_parent().free()

	print("PLAIN_SOURCE_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(1 if fails else 0)

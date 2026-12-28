# The stones' cells are kept in the world cache under a name made from the terrain's whole result, worked out once after
# each change of it (TerrainGenerator3D::get_result_key()). Every kind of change must renew the name: else a field reads
# the stones of the ground as it was.
# godot --headless --path docs/bench/rocks --script ground_key_test.gd
extends SceneTree

class Errors extends Logger:
	var seen := PackedStringArray()

	func _log_error(_function: String, _file: String, _line: int, code: String, rationale: String, _editor: bool, type: int, _traces: Array[ScriptBacktrace]) -> void:
		if type == ERROR_TYPE_ERROR:
			seen.push_back(rationale if rationale else code)


var fails := 0
var world: Node3D
var gen: TerrainGenerator3D
var errors := Errors.new()


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


# The stones over a few squares, each asked for on its own as the plants do.
func stones() -> PackedVector4Array:
	var rocks := RockField3D.new()
	world.add_child(rocks)
	rocks.generator = rocks.get_path_to(gen)
	var all := PackedVector4Array()
	for k in 6:
		all.append_array(rocks.get_obstacles(Rect2(-300.0 + 100.0 * k, -50.0, 100.0, 100.0), 0.25))
	rocks.free()
	return all


# After a change of the ground: a new field places its stones (none may come from the cache under the old name) and
# keeps them, the next one reads them.
func compare(what: String, before: PackedVector4Array) -> PackedVector4Array:
	var placed := stones()
	var again := stones()
	check(placed.size() > 0 and placed != before and again == placed, "%s: %d stones, others than before, the same from the cache" % [what, placed.size()])
	return placed


func _initialize() -> void:
	OS.set_environment("BERLENGA_RESULT_KEY_CHECK", "1") # Every name asked for is worked out anew and compared.
	OS.add_logger(errors)
	ProjectSettings.set_setting("world/cache/path", OS.get_user_data_dir().path_join("ground_key_test_%d" % Time.get_ticks_usec()))
	world = Node3D.new()
	get_root().add_child(world)
	await process_frame
	gen = TerrainGenerator3D.new()
	gen.generate_on_ready = false
	gen.glacial_enabled = false
	gen.glacial_converged = false
	gen.tile_erosion_enabled = false
	gen.dunes_enabled = false
	gen.size = Vector2(1024.0, 1024.0)
	gen.cell_size = 8.0
	gen.seed = 3
	gen.uplift = 6.0
	world.add_child(gen)
	gen.generate()
	var first := compare("generated", PackedVector4Array())
	var brush := TerrainBrush3D.new()
	brush.mode = TerrainBrush3D.MODE_LOWER
	brush.size = Vector2(300.0, 300.0)
	brush.depth = 20.0
	gen.add_child(brush)
	gen.apply_touch_ups()
	var touched := compare("touched up", first)
	gen.add_hole(Transform3D(Basis.from_scale(Vector3(30.0, 60.0, 30.0)), Vector3(50.0, gen.get_height(Vector3(50.0, 0.0, 0.0)), 0.0)))
	stones()
	gen.clear_holes()
	check(stones() == touched, "a hole opened and closed")
	gen.seed = 8
	gen.generate()
	compare("generated anew", touched)
	check(errors.seen.is_empty(), "no error (%s)" % ", ".join(errors.seen))
	print("GROUND_KEY_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(0 if fails == 0 else 1)

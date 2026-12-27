# The sea's settled shader (physics/physx_3d/water/settled_uniforms): uniforms that keep still become constants of a second
# shader, a scene with no weather has neither rain nor gusts in it, and changing one of them brings the general shader back.
# godot --path docs/bench/water_surface --script settled_test.gd
extends SceneTree

const FRAMES := 1200


class Errors:
	extends Logger
	var seen: PackedStringArray = []

	func _log_error(_function: String, _file: String, _line: int, code: String, rationale: String, _notify: bool, _type: int, _traces: Array[ScriptBacktrace]) -> void:
		seen.append(rationale if rationale != "" else code)


var water: PhysXWaterSurface3D
var fails := 0


func _initialize() -> void:
	var errors := Errors.new()
	OS.add_logger(errors)
	ProjectSettings.set_setting("physics/physx_3d/water/settled_uniforms", true)
	var camera := Camera3D.new()
	root.add_child(camera)
	camera.look_at_from_position(Vector3(0, 6, 12), Vector3.ZERO)
	water = PhysXWaterSurface3D.new()
	root.add_child(water)
	await process_frame
	var general := _code()
	_check("starts with the general shader", not general.contains("const float foam_detail_scale"))

	var code := await _wait(true)
	_check("settles", code.contains("const float foam_detail_scale"))
	_check("no rain without weather", code.contains("const bool rain_possible = false;"))
	if general.contains("weather_wind_map"):
		_check("no gusts without weather", code.contains("const bool weather_possible = false;"))
	_check("time stays a uniform", code.contains("uniform float water_time"))

	var material := water.water_material as ShaderMaterial
	# The shore's grids: smoothed beforehand, three times as fine, on the Mobile renderer only.
	var grid: Vector2 = (material.get_shader_parameter("shore_depth_tex") as Texture2D).get_size()
	var fine := 3 if RenderingServer.get_current_rendering_method() == "mobile" else 1
	_check("the still-water depth has %d texels a cell" % fine, grid.x == water.grid_resolution * fine)
	material.set_shader_parameter("foam_detail_scale", 1.25)
	code = await _wait(false)
	_check("a changed value brings the general shader back", _body(code) == _body(general))
	code = await _wait(true)
	_check("settles again without that one", code.contains("const float foam_crisp") and code.contains("uniform float foam_detail_scale"))
	_check("no shader error (%s)" % ("none" if errors.seen.is_empty() else errors.seen[0]), errors.seen.is_empty())
	OS.remove_logger(errors)
	print("SETTLED_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(fails)


func _code() -> String:
	return (water.water_material as ShaderMaterial).shader.code


# Without the feature defines in front: a feature may join the sea after its first frame.
func _body(code: String) -> String:
	return code.substr(code.find("shader_type"))


# Until the surface draws with its settled shader, or with the general one.
func _wait(settled: bool) -> String:
	for i in FRAMES:
		await process_frame
		if _code().contains("const float foam_crisp") == settled:
			break
	return _code()


func _check(what: String, ok: bool) -> void:
	print("%s: %s" % [what, "ok" if ok else "FAIL"])
	fails += int(not ok)

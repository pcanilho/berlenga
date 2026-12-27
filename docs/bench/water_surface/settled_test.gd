# The sea's settled shader (physics/physx_3d/water/settled_uniforms): uniforms that keep still are constants of the
# shader from the first frame drawn on, a scene with no weather has neither rain nor gusts in it, and changing one of them
# makes a shader without it. The general shader, long to compile on a phone, is never drawn.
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
var general_drawn := 0 # frames the surface was shown with its general shader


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
	_check("waits for its settled shader", not general.contains("const float foam_detail_scale") and not _drawn())

	var code := await _wait("const float foam_detail_scale")
	_check("settles, and is drawn", code.contains("const float foam_detail_scale") and _drawn())
	_check("no rain without weather", code.contains("const bool rain_possible = false;"))
	if general.contains("weather_wind_map"):
		_check("no gusts without weather", code.contains("const bool weather_possible = false;"))
	_check("time stays a uniform", code.contains("uniform float water_time"))
	_check("diving stays a uniform", code.contains("uniform bool underwater_active"))

	var material := water.water_material as ShaderMaterial
	# The shore's grids: smoothed beforehand, three times as fine, on the Mobile renderer only.
	var grid: Vector2 = (material.get_shader_parameter("shore_depth_tex") as Texture2D).get_size()
	var fine := 3 if RenderingServer.get_current_rendering_method() == "mobile" else 1
	_check("the still-water depth has %d texels a cell" % fine, grid.x == water.grid_resolution * fine)
	material.set_shader_parameter("foam_detail_scale", 1.25)
	await process_frame
	await process_frame
	_check("a changed value keeps the shader on screen", _code().contains("const float foam_crisp") and _drawn())
	code = await _wait("uniform float foam_detail_scale")
	_check("settles again without that one", code.contains("const float foam_crisp") and code.contains("uniform float foam_detail_scale"))
	for i in 240: # past the last shader, of what kept still since the first frame
		await process_frame
		general_drawn += int(_drawn() and not _code().contains("const float foam_crisp"))
	_check("that one stays out", _code().contains("const float foam_crisp") and _code().contains("uniform float foam_detail_scale"))
	# A dive: its passes are made from the same source.
	camera.position.y = -0.7
	var fog: ShaderMaterial
	for i in FRAMES:
		await process_frame
		fog = _pass("UNDERWATER_FOG")
		if fog:
			break
	_check("the underwater pass is made from the settled source", fog != null and fog.shader.code.contains("const float foam_crisp"))
	_check("diving shows at once", bool(material.get_shader_parameter("underwater_active")))
	material.set_shader_parameter("foam_crisp", 3.25)
	code = await _wait("uniform float foam_crisp", "")
	await process_frame
	_check("a changed value reaches it too", fog != null and fog.shader.code.contains("uniform float foam_crisp") and fog.get_shader_parameter("foam_crisp") == 3.25)
	_check("never drawn with the general shader (%d frames)" % general_drawn, general_drawn == 0)
	_check("no shader error (%s)" % ("none" if errors.seen.is_empty() else errors.seen[0]), errors.seen.is_empty())
	OS.remove_logger(errors)
	print("SETTLED_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(fails)


func _code() -> String:
	return (water.water_material as ShaderMaterial).shader.code


func _drawn() -> bool:
	for child in water.get_children(true):
		if child is MeshInstance3D and child.visible and child.material_override == water.water_material:
			return true
	return false


func _pass(define: String) -> ShaderMaterial:
	for child in water.get_children(true):
		if child is MeshInstance3D and child.visible and child.material_override is ShaderMaterial:
			if (child.material_override as ShaderMaterial).shader.code.begins_with("#define " + define):
				return child.material_override
	return null


# Until the surface's shader holds this line.
func _wait(line: String, settled := "const float foam_crisp") -> String:
	for i in FRAMES:
		await process_frame
		general_drawn += int(_drawn() and settled != "" and not _code().contains(settled))
		if _code().contains(line):
			break
	return _code()


func _check(what: String, ok: bool) -> void:
	print("%s: %s" % [what, "ok" if ok else "FAIL"])
	fails += int(not ok)

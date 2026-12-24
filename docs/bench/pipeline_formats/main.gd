# Pipelines per world on Mobile (docs/ideas/mobile-loading.md): a small view with a world and a color format of its own
# must not make the game's surfaces build pipelines in that format, and a view, a probe or a material that comes in
# while running must not make a draw wait for one. Prints "PIPELINE_FORMATS done failed=N".
#
# godot --path docs/bench/pipeline_formats --rendering-driver vulkan --rendering-method mobile --fixed-fps 30
extends Node3D

const SURFACES := 7 # Of the game's world, each with a shader of its own.

var _frame := 0
var _failed := 0
var _draws := -1


func _ready() -> void:
	var cam := Camera3D.new()
	cam.position = Vector3(0, 1, 6)
	add_child(cam)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	for i in SURFACES:
		add_child(_ball(i, Vector3((i - 3) * 1.2, 0, 0)))


func _ball(index: int, at: Vector3) -> MeshInstance3D:
	var shader := Shader.new()
	shader.code = "shader_type spatial; void fragment() { ALBEDO = vec3(%f, 0.5, 0.3); }" % (0.2 + index * 0.1)
	return _mesh(shader, at)


func _mesh(shader: Shader, at: Vector3) -> MeshInstance3D:
	var material := ShaderMaterial.new()
	material.shader = shader
	var mesh := MeshInstance3D.new()
	mesh.mesh = SphereMesh.new()
	mesh.material_override = material
	mesh.position = at
	return mesh


func _view(hdr: bool, transparent: bool, own_world: bool) -> SubViewport:
	var view := SubViewport.new()
	view.size = Vector2i(64, 64)
	view.use_hdr_2d = hdr
	view.transparent_bg = transparent
	view.own_world_3d = own_world
	view.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	var cam := Camera3D.new()
	cam.position = Vector3(0, 1, 6)
	view.add_child(cam)
	add_child(view)
	return view


func _surfaces() -> int:
	return int(Performance.get_monitor(Performance.PIPELINE_COMPILATIONS_SURFACE))


func _check(name: String, added: int, least: int, most: int) -> void:
	var draws := int(Performance.get_monitor(Performance.PIPELINE_COMPILATIONS_DRAW))
	var ok := added >= least and added <= most and (_draws < 0 or draws == _draws)
	print("PIPELINE_FORMATS %s: %d pipelines built for surfaces (%d to %d), %d waited for by a draw: %s" % [name, added, least, most, maxi(draws - _draws, 0) if _draws >= 0 else 0, "ok" if ok else "FAILED"])
	_failed += 0 if ok else 1
	_draws = draws


var _before := 0


func _process(_delta: float) -> void:
	_frame += 1
	match _frame:
		10:
			_check("the game's world", _surfaces(), SURFACES, 1000)
			_before = _surfaces()
			_view(true, false, true).add_child(_ball(SURFACES, Vector3.ZERO))
		20:
			_check("an HDR view with a world of its own", _surfaces() - _before, 1, SURFACES - 1)
			_before = _surfaces()
			_view(true, false, false)
		30:
			_check("an HDR view of the game's world", _surfaces() - _before, SURFACES, 1000)
			_before = _surfaces()
			_view(false, true, false)
		40:
			_check("a transparent view of it", _surfaces() - _before, SURFACES, 1000)
			_before = _surfaces()
			var probe := ReflectionProbe.new()
			probe.size = Vector3(20, 20, 20)
			add_child(probe)
		55:
			_check("a reflection probe in it", _surfaces() - _before, SURFACES, 1000)
			_before = _surfaces()
			var shader := Shader.new()
			shader.code = "shader_type spatial; uniform sampler2D screen : hint_screen_texture; void fragment() { ALBEDO = texture(screen, SCREEN_UV + 0.02).rgb; }"
			add_child(_mesh(shader, Vector3(0, 0, 2)))
		70:
			_check("a material that reads the screen", _surfaces() - _before, SURFACES, 1000)
			print("PIPELINE_FORMATS done failed=%d" % _failed)
			get_tree().quit(1 if _failed else 0)

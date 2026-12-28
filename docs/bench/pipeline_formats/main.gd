# Pipelines per world on Mobile (docs/ideas/mobile-loading.md): a small view with a world and a color format of its own
# must not make the game's surfaces build pipelines in that format, and a view, a probe or a material that comes in
# while running must not make a draw wait for one; nor may a mesh that is loaded while the game runs, before and after the
# screen's MSAA changes. The small views have no MSAA, so with rendering/anti_aliasing/quality/msaa_3d set (override.cfg)
# they differ from the screen in samples too. Prints "PIPELINE_FORMATS done failed=N".
#
# godot --path docs/bench/pipeline_formats --rendering-driver vulkan --rendering-method mobile --fixed-fps 30
extends Node3D

const SURFACES := 7 # Of the game's world, each with a shader of its own.
const LOADED := "user://loaded.res"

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
	# A mesh as an import saves it, with its material: its pipelines are built when it is loaded.
	var sphere := ArrayMesh.new()
	sphere.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, SphereMesh.new().get_mesh_arrays())
	var ball := _ball(SURFACES + 1, Vector3.ZERO)
	sphere.surface_set_material(0, ball.material_override)
	ball.free()
	ResourceSaver.save(sphere, LOADED)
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


func _show_loaded(at: Vector3) -> void:
	var loaded := MeshInstance3D.new()
	loaded.mesh = ResourceLoader.load_threaded_get(LOADED)
	loaded.position = at
	add_child(loaded)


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
			# Ambient occlusion: a depth prepass, with pipelines of its own.
			var env := WorldEnvironment.new()
			env.environment = Environment.new()
			env.environment.ssao_enabled = true
			add_child(env)
		20:
			_check("ambient occlusion", _surfaces() - _before, SURFACES, 1000)
			ResourceLoader.load_threaded_request(LOADED, "", false, ResourceLoader.CACHE_MODE_IGNORE_DEEP)
		30:
			_before = _surfaces()
			_show_loaded(Vector3(0, 1.5, 0))
		40:
			_check("a mesh loaded ten frames before it is shown", _surfaces() - _before, 0, 0)
			_before = _surfaces()
			_view(true, false, true).add_child(_ball(SURFACES, Vector3.ZERO))
		50:
			_check("an HDR view with a world of its own", _surfaces() - _before, 1, SURFACES - 1)
			_before = _surfaces()
			_view(true, false, false)
		60:
			_check("an HDR view of the game's world", _surfaces() - _before, SURFACES, 1000)
			_before = _surfaces()
			_view(false, true, false)
		70:
			_check("a transparent view of it", _surfaces() - _before, SURFACES, 1000)
			_before = _surfaces()
			var probe := ReflectionProbe.new()
			probe.size = Vector3(20, 20, 20)
			add_child(probe)
		85:
			_check("a reflection probe in it", _surfaces() - _before, SURFACES, 1000)
			_before = _surfaces()
			var shader := Shader.new()
			shader.code = "shader_type spatial; uniform sampler2D screen : hint_screen_texture; void fragment() { ALBEDO = texture(screen, SCREEN_UV + 0.02).rgb; }"
			add_child(_mesh(shader, Vector3(0, 0, 2)))
		100:
			# Its own only: the ambient occlusion ended the post-process subpass for the others already.
			_check("a material that reads the screen", _surfaces() - _before, 1, 1000)
			_before = _surfaces()
			get_viewport().msaa_3d = Viewport.MSAA_2X if get_viewport().msaa_3d != Viewport.MSAA_2X else Viewport.MSAA_4X
		110:
			_check("other MSAA on the screen", _surfaces() - _before, SURFACES, 1000)
			ResourceLoader.load_threaded_request(LOADED, "", false, ResourceLoader.CACHE_MODE_IGNORE_DEEP)
		120:
			_before = _surfaces()
			_show_loaded(Vector3(1.2, 1.5, 0))
		130:
			# The HDR and the transparent view, the probe and the small views' depth prepass; nothing for the screen.
			_check("a mesh loaded after that", _surfaces() - _before, 0, 5)
			print("PIPELINE_FORMATS done failed=%d" % _failed)
			get_tree().quit(1 if _failed else 0)

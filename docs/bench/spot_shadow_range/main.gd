# Spot shadow range bench: a spot light's shadow in the 16 bit atlas against the same picture from the 32 bit one, which
# has no steps to show. Prints SPOT_SHADOW_RANGE per case and SPOT_SHADOW_RANGE_RESULT PASS|FAIL, and quits non-zero on FAIL.
#
#   godot --path docs/bench/spot_shadow_range --fixed-fps 60 -- --out=/tmp/spot
# Cases: long (a 500 m light along a wall), soft (the same with a light size), close (a board 40 cm before a 500 m light),
# close_soft, short (a 10 m light), glass (a 500 m light in a lamp whose glass, 1 cm before it, belongs to a mesh that
# reaches further out: closer than 2.5 cm nothing casts), glass_short (10 m), fog (Forward+: a post's shaft).
# Arguments (after --):
#   --case=NAME   only that one
#   --out=PREFIX  saves PREFIX_<case>_16.png and _32.png
extends Node3D

# Pixels (of 960x540) that may differ by over 12 of 255: a shadow's edge moves by a texel.
const MAX_PIXELS := 1500

var _args := {}
var _stage: Node3D
var _camera: Camera3D
var _environment: Environment

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	_camera = Camera3D.new()
	_camera.far = 2000.0
	add_child(_camera)
	_environment = Environment.new()
	_environment.background_mode = Environment.BG_COLOR
	_environment.background_color = Color.BLACK
	_environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	_environment.ambient_light_color = Color(0.05, 0.05, 0.05)
	var world := WorldEnvironment.new()
	world.environment = _environment
	add_child(world)
	get_viewport().positional_shadow_atlas_size = 4096
	get_viewport().set_positional_shadow_atlas_quadrant_subdiv(0, Viewport.SHADOW_ATLAS_QUADRANT_SUBDIV_1)
	var forward_plus := RenderingServer.get_current_rendering_method() == "forward_plus"
	var ok := true
	for which in ["long", "soft", "close", "close_soft", "short", "glass", "glass_short", "fog"]:
		if _args.get("case", which) != which or (which == "fog" and not forward_plus):
			continue
		_build(which)
		var images: Array[Image] = []
		for bits in [16, 32]:
			get_viewport().positional_shadow_atlas_16_bits = bits == 16
			for i in 40:
				await get_tree().process_frame
			await RenderingServer.frame_post_draw
			images.append(get_viewport().get_texture().get_image())
			if _args.has("out"):
				images[-1].save_png("%s_%s_%d.png" % [_args["out"], which, bits])
		ok = _compare(which, images[0], images[1]) and ok
	print("SPOT_SHADOW_RANGE_RESULT ", "PASS" if ok else "FAIL")
	get_tree().quit(0 if ok else 1)

func _compare(which: String, a: Image, b: Image) -> bool:
	a.convert(Image.FORMAT_RGB8)
	b.convert(Image.FORMAT_RGB8)
	var da := a.get_data()
	var db := b.get_data()
	var over := 0
	var lit := 0
	var dark := 0
	for i in range(0, da.size(), 3):
		if absi(da[i] - db[i]) > 12:
			over += 1
		if db[i] > 90:
			lit += 1
		elif db[i] < 60:
			dark += 1
	# Both light and shadow have to be in the picture, or the comparison says nothing.
	var shown := lit > 5000 and dark > 5000
	var ok := shown and over <= MAX_PIXELS
	print("SPOT_SHADOW_RANGE case=%s differ=%d lit=%d dark=%d %s" % [which, over, lit, dark, "ok" if ok else ("WRONG" if shown else "EMPTY")])
	return ok

func _box(size: Vector3, at: Vector3) -> MeshInstance3D:
	var mesh := BoxMesh.new()
	mesh.size = size
	var node := MeshInstance3D.new()
	node.mesh = mesh
	node.position = at
	_stage.add_child(node)
	return node

func _build(which: String) -> void:
	if _stage:
		_stage.free()
	_stage = Node3D.new()
	add_child(_stage)
	var light := SpotLight3D.new()
	light.shadow_enabled = true
	light.spot_attenuation = 0.0
	light.spot_angle_attenuation = 0.01
	light.light_energy = 2.0
	light.light_size = 1.0 if which.ends_with("soft") else 0.0
	_stage.add_child(light)
	_environment.volumetric_fog_enabled = which == "fog"
	if which in ["long", "soft"]:
		light.spot_range = 500.0
		light.spot_angle = 30.0
		_box(Vector3(400, 1, 400), Vector3(0, -0.5, 0))
		_box(Vector3(2, 15, 200), Vector3(0, 7.5, 0))
		for i in 5:
			_box(Vector3(4, 8, 4), Vector3(25, 4, -60 + i * 30))
		light.look_at_from_position(Vector3(100, 150, 0), Vector3(0, 5, 0), Vector3.BACK)
		_camera.look_at_from_position(Vector3(90, 45, 70), Vector3(5, 5, 0))
	elif which == "short":
		light.spot_range = 10.0
		light.spot_angle = 40.0
		_box(Vector3(20, 1, 20), Vector3(0, -0.5, 0))
		_box(Vector3(1, 1, 1), Vector3(0, 0.5, 0))
		_box(Vector3(0.1, 2, 0.1), Vector3(1.5, 1, 0))
		light.look_at_from_position(Vector3(3, 5, 0), Vector3.ZERO, Vector3.BACK)
		_camera.look_at_from_position(Vector3(4, 4, 5), Vector3.ZERO)
	elif which.begins_with("glass"):
		light.spot_range = 10.0 if which == "glass_short" else 500.0
		light.spot_angle = 40.0
		_box(Vector3(20, 1, 20), Vector3(0, -0.5, 0))
		_box(Vector3(1, 1, 1), Vector3(1, 0.5, 0))
		var lamp := SurfaceTool.new()
		lamp.begin(Mesh.PRIMITIVE_TRIANGLES)
		_quad(lamp, Vector3(0, 0, -0.01), 0.05)
		_quad(lamp, Vector3(0.05, 0.03, -0.1), 0.01) # Its shadow is that of any caster.
		var material := StandardMaterial3D.new()
		material.cull_mode = BaseMaterial3D.CULL_DISABLED
		lamp.set_material(material)
		var glass := MeshInstance3D.new()
		glass.mesh = lamp.commit()
		light.look_at_from_position(Vector3(0, 6, 0), Vector3.ZERO, Vector3.BACK)
		light.add_child(glass)
		_camera.look_at_from_position(Vector3(4, 7, 7), Vector3.ZERO)
	elif which == "fog":
		_environment.volumetric_fog_density = 0.01
		light.light_volumetric_fog_energy = 2.0
		light.spot_range = 300.0
		light.light_energy = 0.7
		light.spot_angle = 35.0
		_box(Vector3(100, 1, 100), Vector3(0, -0.5, 0))
		_box(Vector3(6, 1, 6), Vector3(0, 14, 0))
		light.look_at_from_position(Vector3(0, 30, 0), Vector3.ZERO, Vector3.BACK)
		_camera.look_at_from_position(Vector3(0, 10, 32), Vector3(0, 8, 0))
	else:
		light.spot_range = 500.0
		light.spot_angle = 40.0
		_box(Vector3(60, 1, 60), Vector3(0, -0.5, 0))
		_box(Vector3(2, 6, 2), Vector3(8, 3, 0))
		# Whole within the near plane's distance, and one that crosses it.
		_box(Vector3(0.15, 0.02, 0.15), Vector3(0, 19.6, 0))
		_box(Vector3(0.05, 4.0, 0.05), Vector3(-0.25, 17.7, 0))
		light.look_at_from_position(Vector3(0, 20, 0), Vector3.ZERO, Vector3.BACK)
		_camera.look_at_from_position(Vector3(0, 28, 30), Vector3.ZERO)

func _quad(surface: SurfaceTool, at: Vector3, half: float) -> void:
	for corner: Vector2 in [Vector2(-1, -1), Vector2(1, -1), Vector2(1, 1), Vector2(-1, -1), Vector2(1, 1), Vector2(-1, 1)]:
		surface.set_normal(Vector3.BACK)
		surface.add_vertex(at + Vector3(corner.x, corner.y, 0) * half)

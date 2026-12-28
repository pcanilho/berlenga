# The raster speed-ups are meant to leave the picture alone. This draws one moving view of what they act on (dense
# ground, plants and cut-out leaves in MultiMeshes with levels of detail, moving, spinning and still casters, a sun with
# cascades, lamps, glass, ambient occlusion) and saves a still at a few frames. tools/raster_switches.py launches it once
# per switch, with the switch in override.cfg, and compares each run with the plain one.
# godot --path docs/bench/raster_switches --fixed-fps 30 -- [options]
#   --out=PREFIX     stills to PREFIX_<frame>.png
#   --shots=A,B      frames to save (default 20,40,60)
#   --still          nothing moves, camera included
#   --cut            the camera jumps at frame 30
#   --sun            the sun turns
#   --taa, --fsr2    with temporal antialiasing, or FSR 2 at 0.67
#   --night          lamps only
#   --no-ao          no ambient occlusion: nothing reads the depth prepass's normals, so it does not write them
#   --changes        still boxes whose shadow changes through their material, mesh or a global parameter, one every 8
#                    frames from frame 110 on (kept shadow layers hold them by then), beside some TIME animates
#                    (two shrink as the camera nears, and the camera steps forward last)
#   --cutout         still boxes cut round a player who walks behind them (the camera_cutout global moves every frame):
#                    the cut-out leaves shadows whole, so once kept, no shadow is drawn again (the bench fails otherwise)
#   --edges          ground under one lamp, in a window just past a multiple of the light clusters' 32 pixels both ways: the
#                    lamp reaches the last row and column (the bench fails otherwise)
#   --pt=SPP         the picture path traced at that many samples a pixel, direct light and one bounce: the reference
#                    for what raster draws (with --still; TIME stands still, so both draw the same sway)
#   --bare           open sunlit ground under an orthographic camera: no contact shadow falls anywhere
#   --backlit        leaves apart from each other with the sun behind them: light through a leaf gets no contact shadow
#                    from the leaf itself
#   --blades         patches of thin blades whose shadow the cull thins and their material widens to match: small patches
#                    (never culled) in front, one large patch behind (--blades=small: without it)
#   --lifted         balls behind a wall that their shader lifts above it, with the room declared by their node
#   --cases          a wall of dense balls instead, each with a material or a mesh a speed-up could get wrong
#   --costly-ground  the ground's fragment() works for long wherever IN_DEPTH_ONLY_PASS is false, as layered terrain does: a
#                    depth prepass that costs like the colour pass ran it for nothing (--gpu-profile shows both)
#   --levels         MultiMeshes of meshes with levels of detail and a shadow mesh, their copies from near to far, so that
#                    many levels are drawn at once (the default scene draws little but the finest)
#   --shared         one material on a single mesh and on MultiMeshes with and without colours and custom data
#   --displaced      tiles raised by a texture with mipmaps read in vertex(), single meshes and a MultiMesh
extends Node3D

var _args := {}
var _frame := 0
var _cam: Camera3D
var _sun: DirectionalLight3D
var _movers: Array[Node3D] = []
var _shots: PackedInt32Array
var _changes: Array[Callable] = []


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else ""
	for s: String in String(_args.get("shots", "20,40,60")).split(","):
		_shots.append(int(s))
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.ambient_light_energy = 0.4
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.ssao_enabled = not _args.has("no-ao")
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	_cam = Camera3D.new()
	_cam.fov = 60.0
	_cam.far = 400.0
	add_child(_cam)
	_sun = DirectionalLight3D.new()
	_sun.rotation_degrees = Vector3(-38, 50, 0)
	_sun.shadow_enabled = true
	_sun.directional_shadow_max_distance = 150.0
	_sun.visible = not _args.has("night")
	add_child(_sun)
	if _args.has("night"):
		env.background_energy_multiplier = 0.05
	if _args.has("pt"):
		env.pathtracing_enabled = true
		env.pathtracing_samples_per_pixel = int(_args["pt"])
		env.pathtracing_max_bounces = 1
		env.pathtracing_denoiser = RenderingServer.PT_DENOISER_NONE
	if _args.has("pt") or _args.has("still"):
		Engine.time_scale = 0.0
	if _args.has("taa"):
		get_viewport().use_taa = true
	if _args.has("fsr2"):
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR2
		get_viewport().scaling_3d_scale = 0.67
	if _args.has("cases"):
		_cases()
	elif _args.has("displaced"):
		_displaced()
	elif _args.has("levels"):
		_levels()
	elif _args.has("shared"):
		_shared()
	elif _args.has("changes"):
		# What TIME animates may wait for its cascade's turn: not what this looks at.
		ProjectSettings.set_setting("rendering/lights_and_shadows/directional_shadow/swaying_casters_kept_from", 3)
		_changing()
	elif _args.has("cutout"):
		_cut_out()
	elif _args.has("edges"):
		_edges()
	elif _args.has("lifted"):
		_lifted()
	elif _args.has("bare"):
		_bare()
	elif _args.has("backlit"):
		_backlit()
	elif _args.has("blades"):
		_blades()
	else:
		_scene()
	_place()


func _height(x: float, z: float) -> float:
	return 1.5 * sin(x * 0.11) * cos(z * 0.09) + 0.25 * sin(x * 0.7 + z * 0.4)


func _material(c: Color, rough := 0.8) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = c
	m.roughness = rough
	return m


func _add(mesh: Mesh, m: Material, at: Vector3) -> MeshInstance3D:
	var mi := MeshInstance3D.new()
	mi.mesh = mesh
	mi.material_override = m
	mi.position = at
	add_child(mi)
	return mi


func _ground() -> Mesh:
	const N := 220
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for z in N + 1:
		for x in N + 1:
			var p := (Vector2(x, z) / N - Vector2(0.5, 0.5)) * 160.0
			st.set_uv(p * 0.25)
			st.set_color(Color(0.35 + 0.15 * sin(p.x), 0.4, 0.25 + 0.1 * cos(p.y * 0.5)))
			st.add_vertex(Vector3(p.x, _height(p.x, p.y), p.y))
	for z in N:
		for x in N:
			var a := z * (N + 1) + x
			for i in [a, a + 1, a + N + 1, a + 1, a + N + 2, a + N + 1]:
				st.add_index(i)
	st.generate_normals()
	return _with_lods(st.commit_to_arrays())


# A mesh with levels of detail, as an imported one has.
func _with_lods(arrays: Array) -> Mesh:
	var im := ImporterMesh.new()
	im.add_surface(Mesh.PRIMITIVE_TRIANGLES, arrays)
	im.generate_lods(60.0, 60.0, [])
	return im.get_mesh()


func _leaf_mesh() -> Mesh:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var rng := RandomNumberGenerator.new()
	rng.seed = 4
	for i in 260:
		var at := Vector3(rng.randfn(0.0, 0.45), 1.4 + rng.randfn(0.0, 0.4), rng.randfn(0.0, 0.45))
		var b := Basis(Vector3(rng.randfn(), rng.randfn(), rng.randfn()).normalized(), rng.randf() * TAU) * 0.22
		var q := [Vector2(0, 0), Vector2(1, 0), Vector2(1, 1), Vector2(0, 0), Vector2(1, 1), Vector2(0, 1)]
		for uv: Vector2 in q:
			st.set_normal(at.normalized())
			st.set_uv(uv)
			st.add_vertex(at + b * Vector3(uv.x - 0.5, uv.y - 0.5, 0))
	return st.commit()


func _scatter(mesh: Mesh, m: Material, count: int, radius: float, seed_value: int, size: float) -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = seed_value
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = mesh
	mm.instance_count = count
	for i in count:
		var p := Vector2.from_angle(rng.randf() * TAU) * sqrt(rng.randf()) * radius
		mm.set_instance_transform(i, Transform3D(Basis(Vector3.UP, rng.randf() * TAU) * Basis.from_scale(Vector3.ONE * size * rng.randf_range(0.7, 1.3)), Vector3(p.x, _height(p.x, p.y), p.y)))
	var mmi := MultiMeshInstance3D.new()
	mmi.multimesh = mm
	mmi.material_override = m
	add_child(mmi)


func _scene() -> void:
	var ground := _material(Color.WHITE)
	ground.vertex_color_use_as_albedo = true
	var costly := _shader("""
void fragment() {
	ALBEDO = COLOR.rgb;
	if (!IN_DEPTH_ONLY_PASS) {
		vec3 n = NORMAL;
		for (int i = 0; i < 4000; i++) {
			n = normalize(n + 0.01 * sin(n.yzx * 9.0 + UV.xyx));
		}
		ALBEDO *= 0.9 + 0.1 * n.x;
		NORMAL = normalize(mix(NORMAL, n, 0.05));
	}
}
""") if _args.has("costly-ground") else null
	_add(_ground(), costly if costly else ground, Vector3.ZERO)

	var rock := SphereMesh.new()
	rock.radial_segments = 64
	rock.rings = 32
	rock.radius = 0.5
	rock.height = 0.8
	_scatter(_with_lods(rock.get_mesh_arrays()), _material(Color(0.5, 0.48, 0.45)), 900, 70.0, 1, 1.0)

	# Leaves that sway in their vertex shader, cut out of a disc.
	var leaf := ShaderMaterial.new()
	leaf.shader = Shader.new()
	leaf.shader.code = """
shader_type spatial;
render_mode cull_disabled;
void vertex() {
	VERTEX.x += 0.06 * VERTEX.y * sin(TIME * 2.0 + (MODEL_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).x);
}
void fragment() {
	ALBEDO = vec3(0.2, 0.45, 0.12);
	BACKLIGHT = vec3(0.1, 0.2, 0.05);
	ROUGHNESS = 0.7;
	ALPHA = 1.0 - smoothstep(0.42, 0.5, length(UV - 0.5));
	ALPHA_SCISSOR_THRESHOLD = 0.5;
}
"""
	_scatter(_leaf_mesh(), leaf, 500, 60.0, 2, 1.0)
	var trunk := CylinderMesh.new()
	trunk.top_radius = 0.05
	trunk.bottom_radius = 0.1
	trunk.height = 2.6
	_scatter(trunk, _material(Color(0.3, 0.22, 0.15)), 500, 60.0, 2, 1.0)

	# One dense mesh of its own (clusters), still; one spinning, one moving.
	var knot := TorusMesh.new()
	knot.rings = 160
	knot.ring_segments = 80
	knot.inner_radius = 0.8
	knot.outer_radius = 1.6
	var knot_lods := _with_lods(knot.get_mesh_arrays())
	_add(knot_lods, _material(Color(0.7, 0.3, 0.2), 0.3), Vector3(-3, _height(-3, 4) + 1.4, 4)).rotation = Vector3(1.2, 0, 0.3)
	_movers.append(_add(knot_lods, _material(Color(0.2, 0.4, 0.7), 0.3), Vector3(3, 2.5, 2)))
	var box := BoxMesh.new()
	_movers.append(_add(box, _material(Color(0.8, 0.7, 0.2)), Vector3(0, 1.5, 8)))
	for i in 12:
		var post := BoxMesh.new()
		post.size = Vector3(0.3, 4.0, 0.3)
		var z := 12.0 - 9.0 * i
		_add(post, _material(Color(0.6, 0.6, 0.6)), Vector3(-6, _height(-6, z) + 1.5, z))

	var glass := _material(Color(0.7, 0.9, 1.0, 0.35), 0.05)
	glass.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	var pane := QuadMesh.new()
	pane.size = Vector2(2.0, 2.4)
	_add(pane, glass, Vector3(5.5, _height(5.5, 7) + 1.4, 7))

	for i in 3:
		var omni := OmniLight3D.new()
		omni.position = Vector3(-4.0 + 5.0 * i, 3.2, 5.0 - 3.0 * i)
		omni.omni_range = 9.0
		omni.light_energy = 2.0
		omni.light_color = [Color(1, 0.8, 0.6), Color(0.6, 0.8, 1), Color(0.8, 1, 0.7)][i]
		omni.shadow_enabled = true
		add_child(omni)
	var spot := SpotLight3D.new()
	spot.spot_range = 20.0
	spot.light_energy = 5.0
	spot.shadow_enabled = true
	add_child(spot)
	spot.look_at_from_position(Vector3(6, 7, 12), Vector3(0, 0, 4))


# One custom shader per ball: what each does is what a pass that rebuilds or skips the vertex stage has to repeat.
const CASES := {
	"plain": "void fragment() { ALBEDO = vec3(0.8, 0.4, 0.3); }",
	"lifted out of its bounds": "void vertex() { VERTEX.y += 0.55; } void fragment() { ALBEDO = vec3(0.9, 0.7, 0.2); }",
	"clip position": "void vertex() { POSITION = PROJECTION_MATRIX * MODELVIEW_MATRIX * vec4(VERTEX * vec3(1.0, 0.7, 1.0) + vec3(0.5, 0.0, 0.0), 1.0); } void fragment() { ALBEDO = vec3(0.3, 0.8, 0.6); }",
	"billboard": "void vertex() { MODELVIEW_MATRIX = VIEW_MATRIX * mat4(INV_VIEW_MATRIX[0], INV_VIEW_MATRIX[1], INV_VIEW_MATRIX[2], MODEL_MATRIX[3]); MODELVIEW_NORMAL_MATRIX = mat3(MODELVIEW_MATRIX); } void fragment() { ALBEDO = vec3(UV, 0.4); }",
	"world coordinates": "render_mode world_vertex_coords; varying vec3 w; void vertex() { VERTEX.x += 0.1 * sin(VERTEX.y * 9.0); w = VERTEX; } void fragment() { ALBEDO = fract(w * 2.0); }",
	"varyings": "varying flat int f; varying smooth vec2 s; varying mat3 m; varying vec4 a[2]; void vertex() { f = VERTEX_ID % 3; s = UV * 8.0; m = mat3(vec3(NORMAL.x, 0.0, 0.0), vec3(0.0, NORMAL.y, 0.0), vec3(0.0, 0.0, 1.0)); a[0] = vec4(0.2); a[1] = vec4(NORMAL, 1.0) * 0.5 + 0.5; } void fragment() { ALBEDO = (m * vec3(0.4) + a[1].rgb + a[0].rgb + 0.2 * float(f)) * step(0.3, fract(s.x)); }",
	"derivatives": "void fragment() { vec2 g = fwidth(UV * 40.0); vec2 c = smoothstep(vec2(0.5) - g, vec2(0.5) + g, abs(fract(UV * 40.0) - 0.5) * 2.0); ALBEDO = vec3(c, 0.5); NORMAL = normalize(cross(dFdx(VERTEX), dFdy(VERTEX))) * (FRONT_FACING ? -1.0 : 1.0); }",
	"facing, open mesh": "render_mode cull_disabled; void fragment() { ALBEDO = FRONT_FACING ? vec3(0.2, 0.7, 0.3) : vec3(0.8, 0.2, 0.5); }",
	"cull front": "render_mode cull_front; void fragment() { ALBEDO = vec3(0.5, 0.5, 0.9); }",
	"colors and second UV": "void fragment() { ALBEDO = COLOR.rgb * vec3(UV2, 1.0); }",
	"custom attribute": "varying vec4 c; void vertex() { c = CUSTOM0; VERTEX += NORMAL * CUSTOM0.x * 0.1; } void fragment() { ALBEDO = c.rgb; }",
	"tangent": "void fragment() { NORMAL_MAP = vec3(0.5 + 0.4 * sin(UV.x * 60.0), 0.5, 1.0); ALBEDO = vec3(0.7); ROUGHNESS = 0.3; ANISOTROPY = 0.7; }",
	"own depth": "void fragment() { DEPTH = FRAGCOORD.z + 0.002; ALBEDO = vec3(0.9, 0.5, 0.9); }",
	"screen read": "uniform sampler2D s : hint_screen_texture; void fragment() { ALBEDO = vec3(0.0); EMISSION = texture(s, SCREEN_UV + 0.05).rgb; }",
	"light function": "void fragment() { ALBEDO = vec3(0.6); } void light() { DIFFUSE_LIGHT += ATTENUATION * LIGHT_COLOR * step(0.3, dot(NORMAL, LIGHT)) * 0.3; }",
	"light vertex": "void fragment() { ALBEDO = vec3(0.6, 0.8, 0.9); LIGHT_VERTEX = VERTEX + vec3(0.0, 0.0, 0.6); }",
	"vertex lighting": "render_mode vertex_lighting; void fragment() { ALBEDO = vec3(0.8, 0.8, 0.4); }",
	"instance uniform": "instance uniform vec3 tint : source_color = vec3(1.0, 0.0, 0.0); void fragment() { ALBEDO = tint; }",
	"cut out": "void fragment() { ALBEDO = vec3(0.3, 0.6, 0.9); ALPHA = step(0.4, fract(UV.x * 12.0)); ALPHA_SCISSOR_THRESHOLD = 0.5; }",
	"discard": "void fragment() { ALBEDO = vec3(0.9, 0.6, 0.3); if (fract(UV.y * 12.0) < 0.4) { discard; } }",
	"skin": "void fragment() { ALBEDO = vec3(0.9, 0.6, 0.5); SSS_STRENGTH = 0.8; BACKLIGHT = vec3(0.3, 0.1, 0.0); CLEARCOAT = 1.0; RIM = 0.5; }",
	"unshaded": "render_mode unshaded; void fragment() { ALBEDO = vec3(fract(FRAGCOORD.xy / 16.0), fract(TIME)); }",
	"time": "void vertex() { VERTEX *= 1.0 + 0.15 * sin(TIME * 6.0 + VERTEX.y * 6.0); } void fragment() { ALBEDO = vec3(0.4, 0.9, 0.4); }",
}


func _cases() -> void:
	var ball := SphereMesh.new()
	ball.radial_segments = 96
	ball.rings = 48
	ball.radius = 0.42
	ball.height = 0.84
	var arrays := ball.get_mesh_arrays()
	var count: int = arrays[Mesh.ARRAY_VERTEX].size()
	var colors := PackedColorArray()
	var custom := PackedFloat32Array()
	for i in count:
		var n: Vector3 = arrays[Mesh.ARRAY_NORMAL][i]
		colors.append(Color(absf(n.x), absf(n.y), absf(n.z)))
		custom.append_array([0.5 + 0.5 * sin(n.y * 12.0), 0.5 + 0.5 * n.x, 0.3, 1.0])
	arrays[Mesh.ARRAY_COLOR] = colors
	arrays[Mesh.ARRAY_TEX_UV2] = arrays[Mesh.ARRAY_TEX_UV]
	arrays[Mesh.ARRAY_CUSTOM0] = custom
	const CUSTOM_FLOATS := Mesh.ARRAY_CUSTOM_RGBA_FLOAT << Mesh.ARRAY_FORMAT_CUSTOM0_SHIFT
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays, [], {}, CUSTOM_FLOATS)
	var open := ArrayMesh.new() # the lower half and a bit: its inside shows
	var part := arrays.duplicate()
	part[Mesh.ARRAY_INDEX] = arrays[Mesh.ARRAY_INDEX].slice(int(arrays[Mesh.ARRAY_INDEX].size() * 0.45 / 3.0) * 3)
	open.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, part, [], {}, CUSTOM_FLOATS)
	var small := ArrayMesh.new() # compressed attributes
	small.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays, [], {}, CUSTOM_FLOATS | Mesh.ARRAY_FLAG_COMPRESS_ATTRIBUTES)

	var spots: Array[Array] = []
	for title: String in CASES:
		var m := ShaderMaterial.new()
		m.shader = Shader.new()
		m.shader.code = "shader_type spatial;\n" + CASES[title]
		spots.append([open if title.begins_with("facing") else mesh, m, Transform3D()])
	var plain := _material(Color(0.6, 0.7, 0.8), 0.4)
	spots.append([mesh, plain, Transform3D(Basis.from_scale(Vector3(-1, 1, 1)))])
	spots.append([mesh, plain, Transform3D(Basis.from_scale(Vector3(1.3, 0.5, 0.8)).rotated(Vector3.BACK, 0.6))])
	spots.append([small, spots[5][1], Transform3D()])
	spots.append([small, spots[11][1], Transform3D()])
	var triplanar := _material(Color(0.9, 0.9, 0.9))
	triplanar.uv1_triplanar = true
	var checks := Image.create_empty(64, 64, false, Image.FORMAT_RGB8)
	checks.fill_rect(Rect2i(0, 0, 32, 32), Color.ORANGE)
	checks.fill_rect(Rect2i(32, 32, 32, 32), Color.TEAL)
	checks.generate_mipmaps()
	triplanar.albedo_texture = ImageTexture.create_from_image(checks)
	spots.append([mesh, triplanar, Transform3D()])
	var layered := _material(Color(0.3, 0.3, 0.35))
	var shell := _material(Color(0.9, 0.2, 0.2, 0.4))
	shell.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	shell.grow = true
	shell.grow_amount = 0.05
	layered.next_pass = shell
	spots.append([mesh, layered, Transform3D()])
	var outlined := _material(Color(0.8, 0.8, 0.8))
	var outline := _material(Color(0.1, 0.1, 0.6))
	outline.cull_mode = BaseMaterial3D.CULL_FRONT
	outline.grow = true
	outline.grow_amount = 0.04
	outlined.next_pass = outline
	spots.append([mesh, outlined, Transform3D()])
	const COLUMNS := 8
	for i in spots.size():
		var at := Vector3((i % COLUMNS - (COLUMNS - 1) * 0.5) * 1.15, 1.75 - 1.15 * floorf(i / float(COLUMNS)), 0)
		var mi := MeshInstance3D.new()
		mi.mesh = spots[i][0]
		mi.material_override = spots[i][1]
		mi.transform = Transform3D(spots[i][2].basis, at)
		mi.set_instance_shader_parameter("tint", Color(0.2, 0.9, 0.7))
		add_child(mi)
	var wall := BoxMesh.new()
	wall.size = Vector3(12, 7, 0.2)
	_add(wall, _material(Color(0.5, 0.5, 0.5)), Vector3(0, 0, -1.2))
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(0, 0, 3)
	lamp.omni_range = 8.0
	lamp.shadow_enabled = true
	add_child(lamp)


# Tiles raised by a texture with mipmaps that vertex() reads, straight and through a helper fragment() calls too: a speed-up
# that runs vertex() for a pixel must read the level the vertex shader does, the largest one.
func _displaced() -> void:
	var heights := Image.create_empty(256, 256, false, Image.FORMAT_RF)
	var rng := RandomNumberGenerator.new()
	rng.seed = 5
	for y in 256:
		for x in 256:
			heights.set_pixel(x, y, Color(rng.randf(), 0, 0))
	heights.generate_mipmaps()
	var raised := _shader("""uniform sampler2D height : filter_linear_mipmap, repeat_enable;
varying vec3 tint;
float height_at(vec2 uv) { return texture(height, uv).r; }
void vertex() {
	float a = texture(height, UV).r;
	float b = height_at(UV * 0.5 + 0.13);
	VERTEX.y += 0.35 * a + 0.25 * b;
	NORMAL = normalize(vec3(a - height_at(UV + vec2(0.02, 0.0)), 0.3, a - height_at(UV + vec2(0.0, 0.02))));
	tint = vec3(a, b, 1.0 - a);
}
void fragment() { ALBEDO = tint * (0.5 + 0.5 * height_at(UV * 4.0)); }""")
	raised.set_shader_parameter("height", ImageTexture.create_from_image(heights))
	var tile := PlaneMesh.new()
	tile.size = Vector2(4, 4)
	tile.subdivide_width = 60
	tile.subdivide_depth = 60
	for i in 4:
		_add(tile, raised, Vector3(-6 + 4 * i, 0, 2)).extra_cull_margin = 1.0
	var many := MultiMesh.new()
	many.transform_format = MultiMesh.TRANSFORM_3D
	many.mesh = tile
	many.instance_count = 12
	for i in 12:
		many.set_instance_transform(i, Transform3D(Basis(), Vector3(-10 + 4 * (i % 6), 0, -2 - 4 * floorf(i / 6.0))))
	var tiles := MultiMeshInstance3D.new()
	tiles.multimesh = many
	tiles.material_override = raised
	tiles.extra_cull_margin = 1.0
	add_child(tiles)


# Every level of a mesh, with a shadow mesh as the importer makes it: the positions alone, welded, with the same levels.
func _with_levels(arrays: Array) -> Mesh:
	var im := ImporterMesh.new()
	im.add_surface(Mesh.PRIMITIVE_TRIANGLES, arrays)
	im.generate_lods(60.0, 60.0, [])
	var welded := {}
	var positions := PackedVector3Array()
	var to := PackedInt32Array()
	for p: Vector3 in im.get_surface_arrays(0)[Mesh.ARRAY_VERTEX]:
		if not welded.has(p):
			welded[p] = positions.size()
			positions.append(p)
		to.append(welded[p])
	var weld := func(indices: PackedInt32Array) -> PackedInt32Array:
		for i in indices.size():
			indices[i] = to[indices[i]]
		return indices
	var shadow_arrays := []
	shadow_arrays.resize(Mesh.ARRAY_MAX)
	shadow_arrays[Mesh.ARRAY_VERTEX] = positions
	shadow_arrays[Mesh.ARRAY_INDEX] = weld.call(im.get_surface_arrays(0)[Mesh.ARRAY_INDEX])
	var levels := {}
	for i in im.get_surface_lod_count(0):
		levels[im.get_surface_lod_size(0, i)] = weld.call(im.get_surface_lod_indices(0, i))
	var mesh: ArrayMesh = im.get_mesh()
	mesh.shadow_mesh = ArrayMesh.new()
	mesh.shadow_mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, shadow_arrays, [], levels)
	return mesh


func _levels() -> void:
	var ground := PlaneMesh.new()
	ground.size = Vector2(400, 400)
	_add(ground, _material(Color(0.6, 0.6, 0.6)), Vector3.ZERO)
	var torus := TorusMesh.new()
	torus.rings = 48
	torus.ring_segments = 24
	# Over 65,536 vertices, so 32-bit indices; its shadow mesh has fewer.
	var ball := SphereMesh.new()
	ball.radial_segments = 256
	ball.rings = 255
	var knobbly := ball.get_mesh_arrays()
	var vertices: PackedVector3Array = knobbly[Mesh.ARRAY_VERTEX]
	for i in vertices.size():
		var v := vertices[i]
		vertices[i] = v * (1.0 + 0.35 * sin(v.x * 9.0) * sin(v.y * 11.0) * sin(v.z * 8.0))
	knobbly[Mesh.ARRAY_VERTEX] = vertices
	var swaying := _shader("""render_mode cull_disabled;
void vertex() { VERTEX.x += 0.2 * sin(TIME * 3.0 + NODE_POSITION_WORLD.x) * VERTEX.y; }
void fragment() { ALBEDO = vec3(0.2, 0.6, 0.3); if (fract(UV.x * 24.0) < 0.3) { discard; } }""")
	var rings := _with_levels(torus.get_mesh_arrays())
	var rng := RandomNumberGenerator.new()
	rng.seed = 5
	for kind: Array in [[rings, _material(Color(0.8, 0.3, 0.2)), 500], [_with_levels(knobbly), _material(Color(0.8, 0.8, 0.8)), 40], [rings, swaying, 500]]:
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.mesh = kind[0]
		mm.instance_count = kind[2]
		for i in mm.instance_count:
			var far := pow(rng.randf(), 1.6) * 110.0 + 3.0
			var turn := Basis.from_euler(Vector3(rng.randf() * TAU, rng.randf() * TAU, 0)) * rng.randf_range(0.5, 1.1)
			mm.set_instance_transform(i, Transform3D(turn, Vector3(rng.randf_range(-0.6, 0.6) * far, 0.9, -far)))
		var mmi := MultiMeshInstance3D.new()
		mmi.multimesh = mm
		mmi.material_override = kind[1]
		add_child(mmi)


func _shared() -> void:
	var one := _shader("""varying vec3 own;
void vertex() { own = INSTANCE_CUSTOM.rgb; }
void fragment() { ALBEDO = 0.6 * COLOR.rgb + 0.4 * own; }""")
	var ground := PlaneMesh.new()
	ground.size = Vector2(30, 30)
	_add(ground, one, Vector3.ZERO)
	var ball := SphereMesh.new()
	ball.radial_segments = 24
	ball.rings = 12
	_add(ball, one, Vector3(0, 0.5, 2.5))
	for row in 4:
		var many := MultiMesh.new()
		many.transform_format = MultiMesh.TRANSFORM_3D
		many.use_colors = row % 2 == 1
		many.use_custom_data = row >= 2
		many.mesh = ball
		many.instance_count = 7
		for i in 7:
			many.set_instance_transform(i, Transform3D(Basis(), Vector3(1.3 * (i - 3), 0.5, 1.0 - 1.6 * row)))
			if many.use_colors:
				many.set_instance_color(i, Color.from_hsv(i / 7.0, 0.7, 1.0))
			if many.use_custom_data:
				many.set_instance_custom_data(i, Color.from_hsv(0.5 + i / 14.0, 1.0, 1.0))
		var balls := MultiMeshInstance3D.new()
		balls.multimesh = many
		balls.material_override = one
		add_child(balls)


func _shader(code: String) -> ShaderMaterial:
	var m := ShaderMaterial.new()
	m.shader = Shader.new()
	m.shader.code = "shader_type spatial;\n" + code
	return m


func _changing() -> void:
	RenderingServer.global_shader_parameter_add("switch_grow", RenderingServer.GLOBAL_VAR_TYPE_FLOAT, 0.0)
	_sun.directional_shadow_max_distance = 60.0
	var ground := PlaneMesh.new()
	ground.size = Vector2(30, 30)
	_add(ground, _material(Color(0.7, 0.7, 0.7)), Vector3.ZERO)
	var half := Image.create_empty(16, 16, false, Image.FORMAT_RGBA8)
	half.fill(Color.WHITE)
	half.fill_rect(Rect2i(0, 0, 8, 16), Color(1, 1, 1, 0.6))
	var moved := _shader("uniform float grow = 0.0; void vertex() { VERTEX *= 1.0 + grow; }")
	var dissolved := _shader("uniform float gone = 0.0; void fragment() { if (fract(UV.x * 3.0) < gone) { discard; } }")
	var by_global := _shader("global uniform float switch_grow; void vertex() { VERTEX *= 1.0 + switch_grow; }")
	var cut := _material(Color.WHITE)
	cut.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	cut.alpha_scissor_threshold = 0.5
	cut.albedo_texture = ImageTexture.create_from_image(half)
	var grown := _material(Color.WHITE)
	grown.grow = true
	var recoded := _shader("void vertex() { VERTEX *= 1.0; }")
	var materials: Array[Material] = [
		moved, dissolved, by_global, cut, grown, recoded, _material(Color.WHITE), _material(Color.WHITE),
		# Moving from the start.
		_shader("float sway() { return 0.4 * sin(TIME * 3.0); } void vertex() { VERTEX *= 1.0 + sway(); }"),
		_shader("void fragment() { ALPHA = step(fract(UV.x * 3.0 + TIME), 0.5); ALPHA_SCISSOR_THRESHOLD = 0.5; }"),
		_shader("varying float v; void vertex() { v = TIME; } void fragment() { if (fract(UV.x * 3.0 + v) > 0.5) { discard; } }"),
		_shader("void vertex() { POSITION = PROJECTION_MATRIX * MODELVIEW_MATRIX * vec4(VERTEX * (1.0 + 0.4 * sin(TIME * 3.0)), 1.0); }"),
	]
	var box := ArrayMesh.new()
	box.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, BoxMesh.new().get_mesh_arrays())
	var edited: ArrayMesh = box.duplicate()
	var boxes: Array[MeshInstance3D] = []
	for i in materials.size():
		boxes.append(_add(edited if i == 6 else box, materials[i], Vector3(-3.0 + 2.0 * (i % 4), 0.8, -2.0 + 2.0 * floorf(i / 4.0))))
		boxes[i].scale = Vector3.ONE * 0.7
	var near := _shader("void vertex() { VERTEX *= clamp((distance(MODEL_MATRIX[3].xyz, MAIN_CAM_INV_VIEW_MATRIX[3].xyz) - 5.0) * 0.6, 0.2, 1.4); }")
	_add(box, near, Vector3(0, 0.8, 4))
	# The same with a sway it declares: kept, but for the camera's distance.
	var swaying := _shader("void vertex() { VERTEX *= clamp((distance(MODEL_MATRIX[3].xyz, MAIN_CAM_INV_VIEW_MATRIX[3].xyz) - 5.0) * 0.6, 0.2, 1.4); VERTEX.x += 0.0005 * sin(TIME); }")
	_add(box, swaying, Vector3(-2.5, 0.8, 4)).vertex_motion_bound = 0.0005
	# A row of posts in one MultiMesh the camera walks along: how far its box is does not change, how far each post is does.
	var row := MultiMesh.new()
	row.transform_format = MultiMesh.TRANSFORM_3D
	row.mesh = box
	row.instance_count = 24
	for i in 24:
		row.set_instance_transform(i, Transform3D(Basis.from_scale(Vector3(0.12, 1, 0.12)), Vector3(-5.75 + 0.5 * i, 0.5, 3.0)))
	var posts := MultiMeshInstance3D.new()
	posts.multimesh = row
	posts.material_override = _shader("void vertex() { VERTEX.y *= clamp((distance(MODEL_MATRIX[3].xz, MAIN_CAM_INV_VIEW_MATRIX[3].xz) - 2.0) * 0.4, 0.2, 1.4); VERTEX.x += 0.0005 * sin(TIME); }")
	posts.vertex_motion_bound = 0.0005
	add_child(posts)
	var bounded: ArrayMesh = box.duplicate()
	_add(bounded, _material(Color.WHITE), Vector3(2.5, 0.8, 4)).vertex_motion_bound = 0.01
	_changes = [
		func() -> void: moved.set_shader_parameter("grow", 0.7),
		func() -> void: dissolved.set_shader_parameter("gone", 0.6),
		func() -> void: RenderingServer.global_shader_parameter_set("switch_grow", 0.7),
		func() -> void: cut.alpha_scissor_threshold = 0.8,
		func() -> void: grown.grow_amount = 0.3,
		func() -> void: recoded.shader.code = "shader_type spatial; void vertex() { VERTEX *= 1.7; }",
		func() -> void:
			for m: ArrayMesh in [edited, bounded]:
				var at: PackedVector3Array = m.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
				for i in at.size():
					at[i] *= 1.6
				m.surface_update_vertex_region(0, 0, at.to_byte_array()),
		func() -> void: boxes[7].visible = false,
		func() -> void: _cam.position += Vector3(0, -2.0, -0.5),
		func() -> void: _cam.position.x += 2.5,
	]


func _cut_out() -> void:
	RenderingServer.global_shader_parameter_set("camera_cutout_floor", 0.0)
	_sun.directional_shadow_max_distance = 60.0
	var ground := PlaneMesh.new()
	ground.size = Vector2(30, 30)
	_add(ground, _material(Color(0.7, 0.7, 0.7)), Vector3.ZERO)
	var cut := _material(Color(0.8, 0.5, 0.4))
	cut.camera_cutout = true
	var holed := cut.duplicate() as StandardMaterial3D
	var half := Image.create_empty(16, 16, false, Image.FORMAT_RGBA8)
	half.fill(Color.WHITE)
	half.fill_rect(Rect2i(0, 0, 8, 16), Color(1, 1, 1, 0.2))
	holed.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	holed.albedo_texture = ImageTexture.create_from_image(half)
	var leaning := ShaderMaterial.new() # moves its vertices, and is cut round the player like the rest
	leaning.shader = Shader.new()
	leaning.shader.code = "shader_type spatial;\n" + BaseMaterial3D.get_camera_cutout_shader_code() + """
void vertex() { VERTEX.x += 0.3 * VERTEX.y; }
void fragment() {
	if (!IN_SHADOW_PASS && camera_cutout.w > 0.0 && camera_cutout_discard((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, INV_VIEW_MATRIX, PROJECTION_MATRIX, FRAGCOORD.xy)) {
		discard;
	}
	ALBEDO = vec3(0.4, 0.6, 0.8);
}"""
	var materials: Array[Material] = [cut, holed, leaning]
	for i in 6:
		_add(BoxMesh.new(), materials[i % 3], Vector3(-3.75 + 1.5 * i, 0.5, 0))


func _lifted() -> void:
	var ground := PlaneMesh.new()
	ground.size = Vector2(30, 30)
	_add(ground, _material(Color(0.7, 0.7, 0.7)), Vector3(0, -1, 0))
	var wall := BoxMesh.new()
	wall.size = Vector3(8, 2, 0.2)
	_add(wall, _material(Color(0.6, 0.6, 0.6)), Vector3.ZERO)
	var lift := _shader("void vertex() { VERTEX.y += 2.2; } void fragment() { ALBEDO = vec3(0.9, 0.3, 0.2); }")
	var lift_more := _shader("void vertex() { VERTEX.y += 7.0; } void fragment() { ALBEDO = vec3(0.2, 0.5, 0.9); }")
	var ball := SphereMesh.new()
	ball.radial_segments = 96
	ball.rings = 64
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, ball.get_mesh_arrays())
	_add(mesh, lift, Vector3(-2, -0.4, -1.5)).extra_cull_margin = 2.5
	_add(mesh, lift, Vector3(0, -0.4, -1.5)).custom_aabb = AABB(Vector3(-0.5, -0.5, -0.5), Vector3(1, 3.5, 1))
	_add(mesh, lift, Vector3(2, -0.4, -1.5)).vertex_motion_bound = 2.2
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = mesh
	mm.instance_count = 100
	for i in 100:
		mm.set_instance_transform(i, Transform3D(Basis.from_scale(Vector3.ONE * 0.3), Vector3(-3.0 + 0.06 * i, 0.1, -2.5 - 0.02 * (i % 7))))
	var many := MultiMeshInstance3D.new()
	many.multimesh = mm
	many.material_override = lift_more
	many.extra_cull_margin = 7.0
	add_child(many)


func _edges() -> void:
	get_window().size = Vector2i(385, 225)
	_sun.visible = false
	var ground := PlaneMesh.new()
	ground.size = Vector2(60, 60)
	_add(ground, _material(Color(0.7, 0.7, 0.7)), Vector3.ZERO)
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(0, 6, 0)
	lamp.omni_range = 40.0
	lamp.light_energy = 6.0
	add_child(lamp)


# How much darker the picture's last row or column is than the one beside it.
func _edge_step(image: Image) -> float:
	var last := image.get_size() - Vector2i.ONE
	var step := 0.0
	for x in last.x:
		step = maxf(step, image.get_pixel(x, last.y - 1).v - image.get_pixel(x, last.y).v)
	for y in last.y:
		step = maxf(step, image.get_pixel(last.x - 1, y).v - image.get_pixel(last.x, y).v)
	return step


func _bare() -> void:
	var ground := PlaneMesh.new()
	ground.size = Vector2(200, 200)
	_add(ground, _material(Color(0.7, 0.7, 0.7)), Vector3.ZERO)
	_cam.projection = Camera3D.PROJECTION_ORTHOGONAL
	_cam.size = 14.0


func _backlit() -> void:
	_sun.rotation_degrees = Vector3(-35, 160, 0)
	var leaf := _material(Color(0.2, 0.45, 0.12))
	leaf.cull_mode = BaseMaterial3D.CULL_DISABLED
	leaf.backlight_enabled = true
	leaf.backlight = Color(0.3, 0.6, 0.15)
	var disc := QuadMesh.new()
	for i in 15:
		var at := Vector3(1.6 * (i % 5) - 3.2, 1.4 * floorf(i / 5.0) - 1.4, -6.0)
		_add(disc, leaf, at).rotation_degrees = Vector3(12.0 * (i % 4) - 18.0, 14.0 * (i % 5) - 28.0, 25.0 * i)


func _blades() -> void:
	var ground := PlaneMesh.new()
	ground.size = Vector2(200, 200)
	_add(ground, _material(Color(0.7, 0.7, 0.7)), Vector3.ZERO)
	const WIDTH := 0.01
	const KEEP_MIN := 0.25
	var blade := _shader("""
render_mode cull_disabled;
void vertex() {
	if (SHADOW_TEXEL > 0.0) {
		VERTEX.x /= clamp(%f / SHADOW_TEXEL, %f, 1.0);
	}
}
void fragment() { ALBEDO = vec3(0.3, 0.5, 0.2); }""" % [WIDTH, KEEP_MIN])
	var quad := QuadMesh.new()
	quad.size = Vector2(WIDTH, 0.3)
	quad.center_offset = Vector3(0, 0.15, 0)
	var rng := RandomNumberGenerator.new()
	rng.seed = 5
	var patch := func(at: Vector3, size: Vector2, count: int) -> void:
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.mesh = quad
		mm.instance_count = count
		for i in count:
			var spot := Vector3(rng.randf_range(-0.5, 0.5) * size.x, 0, rng.randf_range(-0.5, 0.5) * size.y)
			mm.set_instance_transform(i, Transform3D(Basis(Vector3.UP, rng.randf() * TAU), at + spot))
		RenderingServer.multimesh_set_shadow_thinning(mm.get_rid(), WIDTH, KEEP_MIN)
		var mmi := MultiMeshInstance3D.new()
		mmi.multimesh = mm
		mmi.material_override = blade
		add_child(mmi)
	for x in 7:
		for z in 3:
			patch.call(Vector3(x - 3, 0, z), Vector2.ONE, 60)
	if _args["blades"] != "small":
		patch.call(Vector3(0, 0, -3), Vector2(7, 3), 6000)


func _place() -> void:
	if _args.has("edges"):
		_cam.position = Vector3(0, 10, 0)
		_cam.rotation_degrees = Vector3(-90, 0, 0)
		return
	if _args.has("cutout"):
		_cam.position = Vector3(0, 7, 6)
		_cam.rotation_degrees = Vector3(-52, 0, 0)
		RenderingServer.global_shader_parameter_set("camera_cutout", Vector4(4.0 * sin(_frame * 0.05), 0.5, -1.5, 1.2))
		return
	if _args.has("changes"):
		if _frame == 0:
			_cam.position = Vector3(0, 7, 6)
			_cam.rotation_degrees = Vector3(-52, 0, 0)
		var step := _frame - 110
		if step >= 0 and step % 8 == 0 and step / 8 < _changes.size():
			_changes[step / 8].call()
		return
	if _args.has("bare"):
		_cam.position = Vector3(0, 20, 30)
		_cam.rotation_degrees = Vector3(-35, 0, 0)
		return
	if _args.has("backlit"):
		return
	if _args.has("blades"):
		_cam.position = Vector3(0, 4, 5)
		_cam.rotation_degrees = Vector3(-42, 0, 0)
		return
	if _args.has("shared"):
		_cam.position = Vector3(0.02 * _frame, 3.0, 7)
		_cam.rotation_degrees = Vector3(-22, 0, 0)
		return
	if _args.has("displaced"):
		_cam.position = Vector3(0.07 * _frame, 2.6, 6)
		_cam.rotation_degrees = Vector3(-16, 0, 0)
		return
	if _args.has("lifted"):
		_cam.position = Vector3(0, 1, 6)
		return
	if _args.has("levels"):
		_cam.position = Vector3(0, 3.5, 2.0 - 0.25 * _frame)
		_cam.rotation = Vector3(-0.12, 0.004 * _frame, 0)
		return
	var t := 0.0 if _args.has("still") else _frame / 30.0
	if _args.has("cases"):
		_cam.position = Vector3(0.1 * t, 0.05 * t, 5.2)
		return
	var at := Vector3(1.0 + 1.2 * t, 0, 14.0 - 1.5 * t)
	var yaw := 0.12 * t
	if _args.has("cut") and _frame >= 30:
		at = Vector3(-12, 0, -8)
		yaw += 2.2
	at.y = _height(at.x, at.z) + 2.2
	_cam.position = at
	_cam.rotation = Vector3(-0.12, yaw, 0)
	_movers[0].rotation = Vector3(0.9 * t, 1.7 * t, 0)
	_movers[1].position = Vector3(3.0 * sin(t * 1.5), 1.6, 8.0 - t)
	if _args.has("sun"):
		_sun.rotation_degrees = Vector3(-38, 50 + 6.0 * t, 0)


func _process(_delta: float) -> void:
	# The path tracer's shaders and structures are ready before frames count.
	if _args.has("pt") and _frame == 1 and RenderingServer.get_rendering_not_ready_reasons() != 0:
		return
	_frame += 1
	_place()
	RenderingServer.get_perf_feature_counters() # asks for the counts the GPU keeps, printed at the end
	if _frame in _shots:
		var f := _frame
		await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		image.save_png("%s_%d.png" % [_args.get("out", "user://switch"), f])
		if f == _shots[-1]:
			print("FEATURES ", RenderingServer.get_perf_feature_counters())
			if _args.has("edges"):
				print("RASTER_SWITCHES edge step ", _edge_step(image), " at ", image.get_size())
				if _edge_step(image) > 0.05:
					push_error("The lamp does not reach the picture's last row or column")
			if _args.has("cutout"):
				var drawn := RenderingServer.viewport_get_render_info(get_viewport().get_viewport_rid(), RenderingServer.VIEWPORT_RENDER_INFO_TYPE_SHADOW, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME)
				print("RASTER_SWITCHES shadow draws of the last frame: ", drawn)
				if drawn > 0 and ProjectSettings.get_setting("rendering/lights_and_shadows/directional_shadow/near_cascades_cached", true):
					push_error("The camera cut-out redraws kept shadows")
			print("RASTER_SWITCHES done")
			get_tree().quit()

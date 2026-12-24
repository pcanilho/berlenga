extends Node3D
# What a walking camera costs the path tracer among plants that read the trample map (GrassField3D).
#   godot --path docs/bench/trample_walk --rendering-driver vulkan --fixed-fps 30 --resolution 160x90 -- [options]
#   --press         a ball lies in the plants from the start: its print holds a press while the map follows the camera
#   --low           with --press, the ball lies on the ground: both fields hold its print, each its own
#   --swap          the short field enters the tree first: the still must be the same
#   --lone          the short field alone
#   --off=N         the tall field is hidden and stops processing at frame N, so the short one's print, unchanged by then,
#                   takes its place in the plants: with --low --stand the still must be that of --lone
#   --probe         in raster, no plants and no blades: the ground shows the prints that plants would read. Quick, and the test
#                   of who publishes them; path traced plants past 1 m keep their rest pose here and show none
#                   It also prints the frames in which a plant under the ball is told to redraw its kept shadow: with --off=N
#                   --stand the hand-over (N to N + 2) must be one
#   --unfelt        with --press, the ball presses nothing: with --probe the still must differ, or the others prove nothing
#   --stand         the camera stands where the walk ends from the start (the reference still of a walk)
#   --out=FILE      save the still after the walk
#   --compare=FILE  print how many pixels differ from an earlier still
# With BERLENGA_FRAME_CPU_STATS=1, FRAME_CPU_MATERIALS must not show grass_trample_map requeueing materials while it walks,
# and with BERLENGA_TLAS_CPU_STATS=1 RT_TLAS_KEEP's "changed" must stay 0. The still must be that of --stand.

class Listener extends MeshInstance3D:
	var told := 0
	@warning_ignore("native_method_override")
	func bump_motion_version() -> void:
		told += 1


const PLANTS := 14 # Tiles a side.
const WALK_FROM := 20
const WALK_STEP := 0.05
const WALK_FRAMES := 40
const STILL := 80

var press := false
var low := false
var probe := false
var unfelt := false
var swap := false
var lone := false
var off := -1
var fields: Array[GrassField3D] = []
var stand := false
var out := ""
var compare := ""
var camera := Camera3D.new()
var clear := 0
var listener := Listener.new()
var n := -1 # -1 until path tracing is ready.


func _init() -> void:
	for a in OS.get_cmdline_user_args():
		if a == "--press": press = true
		elif a == "--low": low = true
		elif a == "--probe": probe = true
		elif a == "--unfelt": unfelt = true
		elif a == "--swap": swap = true
		elif a == "--lone": lone = true
		elif a.begins_with("--off="): off = int(a.substr(6))
		elif a == "--stand": stand = true
		elif a.begins_with("--out="): out = a.substr(6)
		elif a.begins_with("--compare="): compare = a.substr(10)
	ProjectSettings.set_setting("rendering/pathtracing/radiance_cache", false) # Not repeatable to the bit.
	ProjectSettings.set_setting("rendering/pathtracing/inline_shadow_rays_auto", false)
	ProjectSettings.set_setting("rendering/pathtracing/shadow_transmittance_roulette", 0.0)
	ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_rest_distance", 1.0) # Plants keep their traced geometry.


func _ready() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.4, 0.5, 0.7)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color.WHITE
	env.pathtracing_enabled = not probe
	env.pathtracing_samples_per_pixel = 2
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	add_child(camera)
	camera.look_at_from_position(Vector3(0, 1.4, 3.0), Vector3(0, 0.1, 0))
	if stand:
		_walk(WALK_FRAMES)
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(60, 60)
	ground.mesh = plane
	if probe:
		ground.material_override = _probe_material()
	add_child(ground)

	# Two fields over one ground, as a meadow with an undercoat, each with its trample map: the ball presses the tall one's
	# blades and hangs above the short one's (--low: it presses both).
	for i in ([1] if lone else [1, 0] if swap else [0, 1]):
		var grass := GrassField3D.new()
		grass.radius = 3.0
		grass.far_rings = false
		grass.far_shell = false
		grass.density = 60.0
		grass.blade_height = [Vector2(0.4, 0.6), Vector2(0.05, 0.1)][i]
		grass.visible = not probe and (i == 1 or off < 0)
		add_child(grass)
		fields.append(grass)

	var species: PlantSpecies = PlantGenerator.make_heath(PlantGenerator.HEATH_DRY, 1, false)[0]
	var rng := RandomNumberGenerator.new()
	rng.seed = 3
	for t in 0 if probe else PLANTS * PLANTS:
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.use_custom_data = true
		mm.mesh = species.meshes[0]
		mm.instance_count = 4
		for i in 4:
			mm.set_instance_transform(i, Transform3D(Basis(Vector3.UP, rng.randf() * TAU), Vector3(rng.randf_range(-0.7, 0.7), 0, rng.randf_range(-0.7, 0.7))))
			mm.set_instance_custom_data(i, Color(rng.randf(), rng.randf(), rng.randf(), 1.0))
		var mi := MultiMeshInstance3D.new()
		mi.multimesh = mm
		mi.position = Vector3((t % PLANTS - PLANTS / 2) * 1.6, 0, (t / PLANTS - PLANTS / 2) * -1.6)
		mi.add_to_group("vegetation_pressable")
		add_child(mi)
	if press:
		var ball := MeshInstance3D.new()
		ball.mesh = SphereMesh.new()
		if probe:
			ball.layers = 0 # Its print lies under it.
			listener.mesh = BoxMesh.new()
			listener.layers = 0
			listener.position = Vector3(0.6, 0.5, 0)
			listener.add_to_group("vegetation_pressable")
			add_child(listener)
		ball.position = Vector3(0.6, 0.45 if low else 0.7, 0)
		if not unfelt:
			ball.add_to_group("grass_trample")
		add_child(ball)


func _probe_material() -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = """shader_type spatial;
render_mode unshaded;
global uniform sampler2D grass_trample_map : repeat_enable, filter_nearest;
global uniform vec4 grass_trample_rect;
global uniform vec4 grass_trample_live;
varying vec2 at;
void vertex() { at = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xz; }
void fragment() {
	vec2 live = at - grass_trample_live.xy;
	bool on = all(greaterThanEqual(live, vec2(0.0))) && all(lessThan(live, grass_trample_live.zw));
	vec2 bend = on ? texture(grass_trample_map, (at - grass_trample_rect.xy) / grass_trample_rect.zw).rg : vec2(0.0);
	ALBEDO = vec3(0.5 + 0.5 * bend, on ? 0.6 : 0.3);
}"""
	var material := ShaderMaterial.new()
	material.shader = shader
	return material


func _walk(p_step: int) -> void:
	camera.position = Vector3(0.31, 0, -0.95).normalized() * WALK_STEP * p_step + Vector3(0, 1.4, 3.0)


func _process(_delta: float) -> void:
	if n < 0:
		clear = clear + 1 if RenderingServer.get_rendering_not_ready_reasons() == 0 else 0
		if clear < 8:
			return
	n += 1
	if n >= WALK_FROM and n < WALK_FROM + WALK_FRAMES and not stand:
		_walk(n - WALK_FROM + 1)
		print("TRAMPLE_WALK step %d at %.3f %.3f" % [n - WALK_FROM + 1, camera.position.x, camera.position.z])
	if off >= 0 and n == off:
		fields[1 if swap else 0].process_mode = Node.PROCESS_MODE_DISABLED
	if listener.told > 0:
		print("TRAMPLE_WALK frame %d: shadow redrawn" % n)
		listener.told = 0
	if n == STILL:
		await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		if not out.is_empty():
			image.save_png(out)
		if not compare.is_empty():
			var other := Image.load_from_file(compare)
			other.convert(Image.FORMAT_RGB8)
			print("TRAMPLE_WALK %s" % image.compute_image_metrics(other, false))
		print("TRAMPLE_WALK done")
		get_tree().quit()

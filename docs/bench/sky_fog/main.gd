extends Node3D
# The environment's fog lies over the sky once, however many passes the sky is drawn in. One even sky, drawn whole and drawn in
# parts (a quarter resolution pass, a half resolution pass that adds to it, the screen's pass that adds to both), must come
# out the same behind volumetric fog and behind the environment's own fog, and as dark as the fog's transmittance says.
#
#   godot --path docs/bench/sky_fog --rendering-method forward_plus (or mobile) --resolution 160x90 --fixed-fps 30
#
# Prints a line a case and "SKY_FOG PASS" or "SKY_FOG FAIL".

const SKY := Vector3(0.6, 0.4, 0.2)
const DENSITY := 0.0005 # per metre
const REACH := 1000.0 # m

const WHOLE := "shader_type sky;
uniform vec3 tint;
void sky() {
	COLOR = tint;
}
"
const PARTS := "shader_type sky;
render_mode use_half_res_pass, use_quarter_res_pass;
uniform vec3 tint;
void sky() {
	if (AT_QUARTER_RES_PASS) {
		COLOR = tint * 0.5;
	} else if (AT_HALF_RES_PASS) {
		COLOR = QUARTER_RES_COLOR.rgb + tint * 0.3;
	} else {
		COLOR = HALF_RES_COLOR.rgb + tint * 0.2;
	}
}
"

var _env := Environment.new()


func _ready() -> void:
	get_viewport().use_hdr_2d = true
	_env.background_mode = Environment.BG_SKY
	_env.sky = Sky.new()
	_env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	_env.volumetric_fog_length = REACH
	_env.volumetric_fog_ambient_inject = 0.0
	var we := WorldEnvironment.new()
	we.environment = _env
	add_child(we)
	add_child(Camera3D.new())
	var froxels: bool = RenderingServer.get_current_rendering_method() == "forward_plus"
	var ok := true
	for fog: String in ["clear", "environment"] + (["volumetric"] if froxels else []):
		_env.fog_enabled = fog == "environment"
		_env.fog_sky_affect = 0.5
		_env.fog_light_color = Color.BLACK
		_env.volumetric_fog_enabled = fog == "volumetric"
		_env.volumetric_fog_density = DENSITY
		# What a black fog leaves of the sky. The froxels end at REACH.
		var expected: float = {"clear": 1.0, "environment": 0.5, "volumetric": exp(-DENSITY * REACH)}[fog]
		var whole := await _share(WHOLE)
		var parts := await _share(PARTS)
		var good := absf(parts - whole) < 0.01 and absf(whole - expected) < 0.03
		ok = ok and good
		print("SKY_FOG %s: %.3f of the sky left in one pass, %.3f in three, %.3f expected%s" % [fog, whole, parts, expected, "" if good else "  <-- wrong"])
	print("SKY_FOG ", "PASS" if ok else "FAIL")
	get_tree().quit(0 if ok else 1)


# How much of the sky's light arrives, at the middle of the screen.
func _share(code: String) -> float:
	var shader := Shader.new()
	shader.code = code
	var mat := ShaderMaterial.new()
	mat.shader = shader
	mat.set_shader_parameter("tint", SKY)
	_env.sky.sky_material = mat
	for f in 40: # the fog's temporal blend settles
		await RenderingServer.frame_post_draw
	var img := get_viewport().get_texture().get_image()
	return img.get_pixelv(img.get_size() / 2).g / SKY.y

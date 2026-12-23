# Do the depth prepass and the colour passes draw the same leaves (tools/precheck.sh)? Needles and leaf cards that use
# alpha to coverage get their depth in the prepass and their colour in the alpha pass. When the two draw other triangles
# (one by clusters, one whole), the pixels only the depth covers show the sky through the crown.
# A spruce of needle sprays and an ash of leaflets, both cut by alpha to coverage, stand before a plain background,
# near and far; the spruce also as a stand (MultiMesh).
# After the last pass a compute shader counts the pixels with depth, and those of them still in the background's
# colour: the holes.
#   godot --path docs/bench/leaf_cover --rendering-driver vulkan --fixed-fps 30 --resolution 320x320 [-- --out=DIR]
extends Node3D

const PRESETS := {"spruce": TreeGenerator.PRESET_NORWAY_SPRUCE, "ash": TreeGenerator.PRESET_ASH}
const DISTANCES: Array[float] = [50.0, 100.0]
const MAX_HOLES := 0.02 # of the covered pixels
const BACK := Color(1, 0, 1)


class Counter extends CompositorEffect:
	const CODE := "#version 450
layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 0, binding = 0) uniform sampler2D depth_tex;
layout(set = 0, binding = 1) uniform sampler2D color_tex;
layout(set = 0, binding = 2, std430) buffer Count { uint covered; uint holes; } count;
void main() {
	ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, textureSize(depth_tex, 0)))) {
		return;
	}
	if (texelFetch(depth_tex, p, 0).r > 0.0) {
		atomicAdd(count.covered, 1);
		if (all(lessThan(abs(texelFetch(color_tex, p, 0).rgb - vec3(1.0, 0.0, 1.0)), vec3(0.02)))) {
			atomicAdd(count.holes, 1);
		}
	}
}
"
	var covered := 0
	var holes := 0
	var _shader: RID
	var _pipeline: RID
	var _sampler: RID

	func _init() -> void:
		effect_callback_type = EFFECT_CALLBACK_TYPE_POST_TRANSPARENT

	func _render_callback(_type: int, p_data: RenderData) -> void:
		var rd := RenderingServer.get_rendering_device()
		if not _pipeline.is_valid():
			var src := RDShaderSource.new()
			src.source_compute = CODE
			var spirv := rd.shader_compile_spirv_from_source(src)
			_shader = rd.shader_create_from_spirv(spirv)
			_pipeline = rd.compute_pipeline_create(_shader)
			_sampler = rd.sampler_create(RDSamplerState.new())
		var buffers: RenderSceneBuffersRD = p_data.get_render_scene_buffers()
		var zero := PackedByteArray()
		zero.resize(8)
		var storage := rd.storage_buffer_create(8, zero)
		var uniforms: Array[RDUniform] = []
		for i in 3:
			var u := RDUniform.new()
			u.binding = i
			u.uniform_type = RenderingDevice.UNIFORM_TYPE_STORAGE_BUFFER if i == 2 else RenderingDevice.UNIFORM_TYPE_SAMPLER_WITH_TEXTURE
			if i < 2:
				u.add_id(_sampler)
			u.add_id([buffers.get_depth_layer(0), buffers.get_color_layer(0), storage][i])
			uniforms.push_back(u)
		var uniform_set := rd.uniform_set_create(uniforms, _shader, 0)
		var size := buffers.get_internal_size()
		var list := rd.compute_list_begin()
		rd.compute_list_bind_compute_pipeline(list, _pipeline)
		rd.compute_list_bind_uniform_set(list, uniform_set, 0)
		rd.compute_list_dispatch(list, (size.x + 7) / 8, (size.y + 7) / 8, 1)
		rd.compute_list_end()
		var out := rd.buffer_get_data(storage)
		covered = out.decode_u32(0)
		holes = out.decode_u32(4)
		rd.free_rid(uniform_set)
		rd.free_rid(storage)


func _ready() -> void:
	var out_dir := ""
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out_dir = a.trim_prefix("--out=")
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = BACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.6, 0.7, 0.6)
	var counter := Counter.new()
	var compositor := Compositor.new()
	compositor.compositor_effects = [counter]
	var cam := Camera3D.new()
	cam.environment = env
	cam.compositor = compositor
	add_child(cam)
	cam.current = true
	var fail := false
	for tree: String in PRESETS:
		var gen := TreeGenerator.new()
		gen.set_preset(PRESETS[tree])
		gen.needle_sprays = true
		var mesh: ArrayMesh = gen.generate()
		var box := mesh.get_aabb()
		for stand: bool in [false, true] if tree == "spruce" else [false]:
			var node: GeometryInstance3D
			if stand:
				var mm := MultiMesh.new()
				mm.transform_format = MultiMesh.TRANSFORM_3D
				mm.mesh = mesh
				mm.instance_count = 6
				for i in mm.instance_count:
					mm.set_instance_transform(i, Transform3D(Basis(Vector3.UP, i * 1.1), Vector3((i % 3 - 1) * box.size.x * 0.6, 0.0, (i / 3) * box.size.z)))
				node = MultiMeshInstance3D.new()
				node.multimesh = mm
			else:
				node = MeshInstance3D.new()
				node.mesh = mesh
			add_child(node)
			for distance in DISTANCES:
				cam.fov = 40.0
				cam.far = 1000.0
				var middle := box.get_center()
				cam.look_at_from_position(middle + Vector3(0, 0, distance), middle)
				# The cluster hierarchy is built on worker threads: the first shot of a tree waits for it.
				for i in 90 if distance == DISTANCES[0] else 12:
					await get_tree().process_frame
				await RenderingServer.frame_post_draw
				var ok := counter.covered > 100 and counter.holes <= counter.covered * MAX_HOLES
				fail = fail or not ok
				print("leaf_cover %s %s %.0f m covered=%d holes=%d (%.1f%%) %s" % [tree, "stand" if stand else "alone", distance, counter.covered, counter.holes, 100.0 * counter.holes / maxi(counter.covered, 1), "ok" if ok else "FAIL"])
				if not out_dir.is_empty():
					get_viewport().get_texture().get_image().save_png(out_dir.path_join("%s_%s_%.0f.png" % [tree, "stand" if stand else "alone", distance]))
			node.queue_free()
	print("LEAF_COVER done %s" % ("FAIL" if fail else "PASS"))
	get_tree().quit(1 if fail else 0)

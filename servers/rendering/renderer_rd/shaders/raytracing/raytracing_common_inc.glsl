// Shared defines and common bindings for all RT shader stages.
// Include AFTER raytracing_inc.glsl and scene_data_inc.glsl.
// The includer must set exactly one of RT_STAGE_{RAYGEN,MISS,CLOSEST_HIT,ANY_HIT,INTERSECTION,CALLABLE}.

// Specialization constant (bits 0-25: flags, 26-27: sample mode, 28-31: bounces).
layout(constant_id = 0) const uint RT_FLAGS = 0u;

// Banded trace (render_forward_clustered_pt.cpp): a frame that asks for many samples is traced as bands of rows, one
// dispatch each, so no dispatch runs long enough to trip the system's GPU watchdog (Windows TDR, 2 s by default; as
// Unreal's path tracer splits its dispatches, r.PathTracing.DispatchSize). Every stage sees the whole frame: use
// RT_LAUNCH_ID and RT_LAUNCH_SIZE, never gl_LaunchIDEXT and gl_LaunchSizeEXT.
layout(push_constant, std430) uniform RTLaunchBand {
	uint offset_y; // the band's first row
	uint height; // the frame's rows
	// The samples this dispatch traces, [sample_begin, sample_end); sample_end 0 is all of them. A pixel whose samples
	// alone outrun the dispatch cap is traced in runs of samples, one dispatch each (as Cycles' render scheduler sizes
	// its kernel launches in samples): each run adds its share to the running mean in the output image.
	uint sample_begin;
	uint sample_end;
	uint pass; // RT_PASS_*: the trace, or a reuse pass after it (one dispatch over the whole frame)
	// ORCA per-frame radiance cache (rendering/pathtracing/radiance_cache_per_frame): 0 off, 1 the sparse pass (one
	// pixel per 4x4 tile traces full paths and fills the cache), 2 the reconstruction pass (the other pixels read it).
	uint orca_phase;
	// ORCA: the frame's columns (the sparse pass launches one thread a tile) in the low 16 bits, the frame's draw of
	// each tile's sparse pixel in the high 16. Read only while orca_phase != 0: the RT GI tier's launch (RT_HYBRID_GI,
	// always orca_phase 0) carries its variable rate's ray rate here instead, as float bits.
	uint orca_width_seed;
	// The RT GI tier's variable rate: the history length at which a block counts as full (0: variable rate off).
	uint hgi_full_len;
	// Dynamic resolution (rendering/scaling_3d/dynamic_resolution, docs/ideas/dynamic-resolution.md): the frame is
	// traced at a render size that can change every frame inside buffers allocated once at the largest (the internal
	// size), as Unreal's view rect inside its buffer extent. The per-pixel stores that outlive the frame (light and
	// indirect reuse reservoirs) are laid out on that allocation's grid, width in the low 16 bits and height in the
	// high 16, so last frame's are still where it left them after a size change; 0: the launch size.
	uint reuse_grid;
	// Last frame's render size, packed the same way, for reprojecting into last frame's reservoirs; 0: this frame's.
	uint prev_size;
}
rt_launch_band;
// sample_end of the dispatch that only resolves the radiance cache (raygen, before the trace's bands).
#define RT_LAUNCH_RC_RESOLVE 0xfffffffeu
#define RT_PASS_TRACE 0u
#define RT_PASS_IR_TEMPORAL 1u // indirect light reuse, temporal (raytracing_indirect_reuse_inc.glsl)
#define RT_PASS_IR_PAIR 2u // indirect light reuse, the paired spatial shifts
#define RT_PASS_IR_SPATIAL 3u // indirect light reuse, spatial and shading
#define RT_PASS_IR_REPLAY 4u // ReSTIR PT random replay: hit shaders sample the BSDF only (raytracing_restir_pt_inc.glsl)
// rendering/pathtracing/path_core 1, one dispatch per bounce (docs/ideas/pt-core-occupancy.md, Form A): the path core's
// camera variant traces each camera segment and parks the path in the path queue (binding 60), its bounce variant takes
// every parked path one segment further per dispatch, and the camera variant then finishes them (any segments past the
// bounce dispatches, the radiance cache's training, the pixel's output). See RT_FLAG_PATH_CORE.
#define RT_PASS_PATH_CAMERA 5u
#define RT_PASS_PATH_BOUNCE 6u
#define RT_PASS_PATH_FINISH 7u
// rendering/pathtracing/path_core 2, wavefront (docs/ideas/pt-core-occupancy.md, Form B): a bounce is an extend pass (the
// raygen traces the parked path's ray and its closest hit only records the hit, rt_wf_record()), the sort and the
// material shade kernels (the closest hit compiled as a compute shader, RT_STAGE_SHADE, one per hit group), then a resume
// pass (the raygen traces the shaded point's queued shadow and sky rays and takes the path on as a bounce pass would).
#define RT_PASS_PATH_EXTEND 8u
#define RT_PASS_PATH_RESUME 9u
// The light grid of the transparents (rendering/pathtracing/transparent_lighting, plight_update()) after the trace, in
// its own variant (RT_LIGHT_GRID_VARIANT): how far each tile sees, the blocks' sky and bounce rays, then the cells.
#define RT_PASS_GRID_REACH 10u
#define RT_PASS_GRID_BOUNCE 11u
#define RT_PASS_GRID_CELLS 12u
// The caustics' photons by need in their own variant (RT_CAUSTICS_VARIANT): the probes, a small launch whose threads all send
// one, after the launch of a thread a pixel that sends the wet tiles' photons. orca_phase is 3 there: a launch narrower than
// the frame, as ORCA's sparse pass, without its choice of pixels.
#define RT_PASS_CAUSTICS_PROBES 13u
// Whether this launch is the trace, known at compile time: the reuse passes run only in their own variant
// (RT_FLAG_IR_PASSES), so rt_launch_band.pass is read only there, to pick the pass.
#define RT_IN_TRACE ((RT_FLAGS & RT_FLAG_IR_PASSES) == 0u)
// A hybrid shift can only arise with ReSTIR PT Enhanced (RT_FLAG_IR_ENHANCED): without it the path replay compiles out
// of the passes and their hit shaders. (Not a sample mode bit: hit stages are specialized with those cleared.)
// One comparison, not || of two: lavapipe fails to link a pipeline whose specialization constant expression joins
// two tests with a logical operator (9 Dec).
#define RT_IR_HYBRID_COMPILED ((RT_FLAGS & (RT_FLAG_IR_PASSES | RT_FLAG_IR_ENHANCED)) != RT_FLAG_IR_PASSES)
// ORCA: the tile's sparse pixel, drawn per frame (stratified, as SHaRC's 5x5 block; ORCA uses blue or FAST noise).
uint rt_orca_tile_slot(uvec2 p_tile) {
	uint h = (p_tile.x * 0x8da6b343u) ^ (p_tile.y * 0xd8163841u) ^ ((rt_launch_band.orca_width_seed >> 16u) * 0xcb1ab31fu);
	h ^= h >> 16u;
	h *= 0x7feb352du;
	h ^= h >> 15u;
	h *= 0x846ca68bu;
	h ^= h >> 16u;
	return h & 15u;
}
// The sparse pass launches one thread a 4x4 tile (offset_y in tile rows), so no warp carries 15 idle lanes beside
// each full path; every stage then sees the tile's sparse pixel as its launch id.
uvec2 rt_launch_pixel() {
	uvec2 id = gl_LaunchIDEXT.xy + uvec2(0u, rt_launch_band.offset_y);
	if (rt_launch_band.orca_phase != 1u) {
		return id;
	}
	uint slot = rt_orca_tile_slot(id);
	return id * 4u + uvec2(slot & 3u, slot >> 2u);
}
#define RT_LAUNCH_ID uvec3(rt_launch_pixel(), gl_LaunchIDEXT.z)
// (orca_phase & 1): the sparse pass, and the probes' launch below (3).
#define RT_LAUNCH_SIZE uvec3((rt_launch_band.orca_phase & 1u) != 0u ? (rt_launch_band.orca_width_seed & 0xffffu) : gl_LaunchSizeEXT.x, rt_launch_band.height, gl_LaunchSizeEXT.z)
// The grid of the reservoirs that outlive the frame (RTLaunchBand.reuse_grid): a pixel's index is y * width + x, and
// a slot holds width * height pixels, whatever this frame's render size.
uvec2 rt_reuse_grid() {
	return rt_launch_band.reuse_grid == 0u ? RT_LAUNCH_SIZE.xy : uvec2(rt_launch_band.reuse_grid & 0xffffu, rt_launch_band.reuse_grid >> 16u);
}
uint rt_reuse_index(ivec2 p_pixel) {
	return uint(p_pixel.y) * rt_reuse_grid().x + uint(p_pixel.x);
}
// Last frame's render size (RTLaunchBand.prev_size).
uvec2 rt_prev_size() {
	return rt_launch_band.prev_size == 0u ? RT_LAUNCH_SIZE.xy : uvec2(rt_launch_band.prev_size & 0xffffu, rt_launch_band.prev_size >> 16u);
}
// Where p_pixel's surface was last frame in last frame's pixels, from its motion (screen UV, rt_motion_vector()): the
// same UV at last frame's render size when that differs from this frame's (dynamic resolution).
vec2 rt_prev_pixel(ivec2 p_pixel, vec2 p_motion) {
	const uvec2 prev = rt_prev_size();
	if (all(equal(prev, RT_LAUNCH_SIZE.xy))) {
		return vec2(p_pixel) + 0.5 + p_motion * vec2(RT_LAUNCH_SIZE.xy);
	}
	return ((vec2(p_pixel) + 0.5) / vec2(RT_LAUNCH_SIZE.xy) + p_motion) * vec2(prev);
}
// Whether p_pixel lies inside last frame's render size.
bool rt_prev_inside(ivec2 p_pixel) {
	return all(greaterThanEqual(p_pixel, ivec2(0))) && all(lessThan(p_pixel, ivec2(rt_prev_size())));
}

#if defined(RT_STAGE_RAYGEN) || defined(RT_STAGE_CLOSEST_HIT)
// rendering/pathtracing/path_core 1 and 2 (RT_PASS_PATH_*): each pixel's path between its dispatches, one 32-bit word a
// field, field-major so a warp's loads and stores coalesce (rt_pq()). It holds a pool of whole rows (the path core runs
// a pool through every pass, then the next; RenderRaytracing::path_pool_paths()), its planes' size in every path pass's
// word 7 (rt_pq_capacity()). While the queue is unused the trace
// keeps its radiance cache training records here (rt_rcr_store()). The closest hits read and write it only in
// the wavefront passes (rt_wf_record(), the shade kernels).
// Coherent: a thread that reorderThreadNV() moved to another core sees what it wrote before the move only with this and
// a barrier (HLSL proposal 0027, shader execution reordering).
layout(set = 0, binding = 60, std430) restrict coherent buffer PathQueueBuffer {
	uint data[];
}
rt_path_queue;

// Cheap hit groups (rendering/pathtracing/cheap_camera_hits): per 8 x 8 pixel cell, up to 3840 x 2160, whether the cheap
// build could not shade the cell's last tested pixel. The camera segment goes straight to the whole shader there, so ground
// that needs it throughout (under snow, a cliff its pages do not hold) is not traced twice. A different pixel of the cell
// tries the cheap build each frame, so the answer follows the view. Either way the picture is the same.
#define RT_CHEAP_REFUSED_CELLS (480u * 270u)
layout(set = 0, binding = 64, std430) restrict buffer RTCheapRefused {
	uint data[RT_CHEAP_REFUSED_CELLS];
}
rt_cheap_refused;

// The path queue (binding 60, rendering/pathtracing/path_core 1): field p_field of path p_path, field-major. A path holds
// RT_PQ_BASE_WORDS words and RT_PQ_RECORD_WORDS per radiance cache training record it may keep (RenderRaytracing sizes
// the queue with the same counts: RT_PATH_QUEUE_*_WORDS).
#define RT_PQ_BASE_WORDS 33u
#define RT_PQ_RECORD_WORDS 6u
#define RT_PQ_STATUS 0u // bit 0 alive, bits 1-8 next segment, bit 9 sky NEE open, bit 10 replacement pending, 16-31 debug layers
#define RT_PQ_RADIANCE 1u
#define RT_PQ_THROUGHPUT 4u
#define RT_PQ_FLAGS 7u
#define RT_PQ_RNG 8u
#define RT_PQ_HIT_T 9u
#define RT_PQ_OFFSET_NORMAL 10u
#define RT_PQ_NEXT_DIR 13u
#define RT_PQ_BSDF_PDF 16u
#define RT_PQ_SKY_WEIGHT 17u
#define RT_PQ_RAY_ORIGIN 20u
#define RT_PQ_RAY_DIR 23u
#define RT_PQ_CONE 26u
#define RT_PQ_MEDIUM 27u
#define RT_PQ_MEDIUM_WORD 28u
#define RT_PQ_REPLACE_T 29u
#define RT_PQ_VOLUME_SCATTERS 30u
#define RT_PQ_MEDIUM_SCATTERS 31u
#define RT_PQ_RC_COUNT 32u
#define RT_PQ_RC 33u // per record: key, radiance (3), throughput (2, fp16 pairs)

// The planes' size (paths): the pool's, whole rows of the internal width.
uint rt_pq_capacity() {
	return rt_launch_band.hgi_full_len;
}

// The path of a pixel in its pool: pools are whole runs of capacity / width rows from row 0, so a pool's first path is
// its first row's first pixel (render_forward_clustered_pt.cpp).
uint rt_pq_local(uvec2 p_pixel) {
	return (p_pixel.y % max(rt_pq_capacity() / RT_LAUNCH_SIZE.x, 1u)) * RT_LAUNCH_SIZE.x + p_pixel.x;
}

uint rt_pq(uint p_field, uint p_path) {
	return p_field * rt_pq_capacity() + p_path;
}

void rt_pq_store(uint p_field, uint p_path, uint p_value) {
	rt_path_queue.data[rt_pq(p_field, p_path)] = p_value;
}

uint rt_pq_load(uint p_field, uint p_path) {
	return rt_path_queue.data[rt_pq(p_field, p_path)];
}

void rt_pq_store3(uint p_field, uint p_path, vec3 p_value) {
	rt_pq_store(p_field, p_path, floatBitsToUint(p_value.x));
	rt_pq_store(p_field + 1u, p_path, floatBitsToUint(p_value.y));
	rt_pq_store(p_field + 2u, p_path, floatBitsToUint(p_value.z));
}

vec3 rt_pq_load3(uint p_field, uint p_path) {
	return uintBitsToFloat(uvec3(rt_pq_load(p_field, p_path), rt_pq_load(p_field + 1u, p_path), rt_pq_load(p_field + 2u, p_path)));
}

// rendering/pathtracing/path_core 2 (wavefront, RT_PASS_PATH_EXTEND/RESUME): after the planes above, sized for
// RT_PQ_FULL_WORDS whatever the records in use, the wavefront's region (RenderRaytracing sizes it the same way,
// RT_PATH_WAVEFRONT_*). A header (per sort key: count, offset, cursor), the band's
// sorted local paths, then RT_WF_FIELDS planes of a path each, for the pool (its first row the launch's offset_y in the
// wavefront's passes, its plane size rt_pq_capacity()).
// A sort key is hit group slot * 2 + bounce hit group (RT_BOUNCE_HIT_GROUP): one shade kernel each.
#define RT_PQ_FULL_WORDS 57u // RT_PQ_RC + RT_PQ_RECORD_WORDS * RT_RC_MAX_RECORDS
#define RT_WF_KEYS 8192u // two a hit group slot (SceneShaderRaytracing HIT_SBT_CAPACITY 4096)
#define RT_WF_HDR_COUNT 0u
#define RT_WF_HDR_OFFSET RT_WF_KEYS
#define RT_WF_HDR_CURSOR (2u * RT_WF_KEYS)
#define RT_WF_HDR_WORDS (3u * RT_WF_KEYS) // the kernels' indirect dispatches are a buffer of their own (raytracing_path_sort.glsl)
// A recorded hit (the extend pass's closest hit writes it, the shade kernel reads it).
#define RT_WF_KEY 0u
#define RT_WF_CUSTOM_INDEX 1u
#define RT_WF_GEOMETRY_INDEX 2u
#define RT_WF_PRIMITIVE 3u
#define RT_WF_CLUSTER 4u
#define RT_WF_INSTANCE 5u
#define RT_WF_HIT_KIND 6u
#define RT_WF_HIT_T 7u
#define RT_WF_ATTRIBS 8u // HitAttribs, 5 words
#define RT_WF_OBJECT_TO_WORLD 13u // 12
#define RT_WF_WORLD_TO_OBJECT 25u // 12
#define RT_WF_RAY_ORIGIN 37u
#define RT_WF_RAY_DIR 40u
#define RT_WF_LSS 43u // swept spheres: the strip triangle's barycentrics (2), primitive, hit, offset (3)
// What the shade kernel leaves for the resume pass, over the record (read first).
#define RT_WF_TAIL 0u // bit 0 the hit reached its end (shadow queue to trace), bit 1 a peel layer, bit 2 a sky ray waits
#define RT_WF_RADIANCE 1u // the path's radiance at the hit's end, the sky ray blocked
#define RT_WF_RADIANCE_OPEN 4u // the same with the sky ray through
#define RT_WF_LIGHT_SCALE 7u // shadow_light_scale (shade_and_bounce())
#define RT_WF_RNG 10u // the random state the shadow queue is traced with
#define RT_WF_SKY_RNG 11u // the random state the sky ray was to be traced with
#define RT_WF_SKY_ORIGIN 12u
#define RT_WF_SKY_DIR 15u
#define RT_WF_REQ_COUNT 18u
#define RT_WF_REQ 19u // RT_WF_REQ_WORDS a queued shadow ray (RTShadowRequest), at most 3
#define RT_WF_REQ_WORDS 17u
#define RT_WF_REQ_MAX 3u // RT_SHADOW_REQ_MAX (raytracing_lights_inc.glsl)
#define RT_WF_PAYLOAD 70u // PathPayload (9 words): the hit's in the record, the shaded one after
#define RT_WF_FIELDS 79u
#define RT_WF_RECORD_T -1.5 // the extend pass's payload hit_t: record the hit (a miss writes -1)
#define RT_WF_RECORDED_T -1.25 // the closest hit's answer: recorded, shade it later

uint rt_wf_base() {
	return rt_pq_capacity() * RT_PQ_FULL_WORDS;
}

// The pool's plane size (paths), and where field p_field of its local path p_local is.
uint rt_wf_capacity() {
	return rt_pq_capacity();
}

uint rt_wf(uint p_field, uint p_local) {
	return rt_wf_base() + RT_WF_HDR_WORDS + rt_wf_capacity() * (1u + p_field) + p_local;
}

// The local path of a pixel: its path in the pool (the queue's planes and the wavefront's share it).
uint rt_wf_local(uvec2 p_pixel) {
	return rt_pq_local(p_pixel);
}

void rt_wf_store(uint p_field, uint p_local, uint p_value) {
	rt_path_queue.data[rt_wf(p_field, p_local)] = p_value;
}

uint rt_wf_load(uint p_field, uint p_local) {
	return rt_path_queue.data[rt_wf(p_field, p_local)];
}

void rt_wf_store3(uint p_field, uint p_local, vec3 p_value) {
	rt_wf_store(p_field, p_local, floatBitsToUint(p_value.x));
	rt_wf_store(p_field + 1u, p_local, floatBitsToUint(p_value.y));
	rt_wf_store(p_field + 2u, p_local, floatBitsToUint(p_value.z));
}

vec3 rt_wf_load3(uint p_field, uint p_local) {
	return uintBitsToFloat(uvec3(rt_wf_load(p_field, p_local), rt_wf_load(p_field + 1u, p_local), rt_wf_load(p_field + 2u, p_local)));
}
#endif // RT_STAGE_RAYGEN || RT_STAGE_CLOSEST_HIT

#define SHADER_IS_SRGB false

#define RT_FLAG_DLSS_RR_ENABLED (1u << 1)
#define RT_FLAG_FOG_ENABLED (1u << 2)
#define RT_FLAG_DEPTH_COMPOSITE_ENABLED (1u << 5)
#define RT_FLAG_VOLUMETRIC_FOG_ENABLED (1u << 7)
#define RT_FLAG_INDIRECT_REUSE_ENABLED (1u << 9)
#define RT_FLAG_LIGHT_REUSE_ENABLED (1u << 10)
// Scene-feature elision (SceneShaderRaytracing::compute_scene_elision_flags()): set while no material holds the
// BaseMaterial3D feature, so its accessor in raytracing_data_inc.glsl folds to off and its code leaves the hit shaders.
#define RT_FLAG_SCENE_NO_SNOW (1u << 11)
// No omni, spot or area light and no emissive surface sampled as one: the light buffer holds directional lights only and
// the light grid no emissive section (RenderRaytracing::update_scene_ubo()), so choosing among them folds away.
#define RT_FLAG_SCENE_NO_LOCAL_LIGHTS (1u << 12)
#define RT_FLAG_SCENE_NO_GROUND (1u << 13)
#define RT_FLAG_SCENE_NO_BLENDED_LAYERS (1u << 14) // No blended surface in the paths' reach: no layers to walk through.
#define RT_FLAG_SCENE_NO_CANOPY_WET (1u << 15)
#define RT_FLAG_SCENE_NO_MOVING_WET (1u << 16)
#define RT_FLAG_SCENE_NO_HAIR (1u << 17) // Neither Hair nor subsurface scattering: rt_sss_walk() folds away as well.
// rendering/pathtracing/sky_light_sampling (raytracing_sky_nee_inc.glsl).
#define RT_FLAG_SKY_NEE_ENABLED (1u << 18)
// The reuse passes' own variant (render_forward_clustered_pt.cpp): the trace's variant (this bit clear) folds the passes
// and the hit shaders' replay out, and this one folds the trace out, so neither carries the other's code and registers.
#define RT_FLAG_IR_PASSES (1u << 19)
#define RT_FLAG_SCENE_NO_SHADOW_FALLBACK (1u << 20) // No procedural or swept-sphere caster: no traced shadow fallback.
// rendering/pathtracing/indirect_reuse_enhanced (rt_ir_enhanced()): the Enhanced rules and hybrids compiled in.
#define RT_FLAG_IR_ENHANCED (1u << 24)
// rendering/pathtracing/path_core 1: the path core's own raygen variants. Ray generation only: hit stages are specialized
// with it (and the sample mode) cleared, so both share the trace variant's hit groups. The trace's own variant (bit clear)
// compiles the path queue out, so the megakernel is unchanged. In the path core's variants one sample a pixel is implied
// and the sample mode field picks the raygen instead: 0 the camera and finish passes, 1 the bounce passes, whose raygen
// compiles the camera segment's code out so they run at their own register count. Each test is one comparison (lavapipe
// fails to link a specialization constant expression that joins two tests with a logical operator, 9 Dec).
#define RT_FLAG_PATH_CORE (1u << 25)
#define RT_PATH_CORE_VARIANT ((RT_FLAGS & RT_FLAG_PATH_CORE) != 0u)
// The bounce variants: sample mode 1 (path_core 1's bounce passes) or 2 (path_core 2's wavefront passes, which take a
// bounce in an extend and a resume pass around the material shade kernels). One comparison: the mode plus one has bit 1
// set for modes 1 and 2 only, times the path core bit.
#define RT_PATH_BOUNCE_VARIANT (((((RT_FLAGS >> 26u) + 1u) & 2u) * ((RT_FLAGS >> 25u) & 1u)) != 0u)
// Sample mode 3: the transparents' light grid (RT_PASS_GRID_*), with any path core or none. With the depth composite's
// bit, which only a camera segment reads: the caustics' photons (rendering/pathtracing/caustics_own_pass).
#define RT_LIGHT_GRID_VARIANT ((RT_FLAGS & (RT_FLAG_PATH_CORE | (3u << 26) | RT_FLAG_DEPTH_COMPOSITE_ENABLED)) == (RT_FLAG_PATH_CORE | (3u << 26)))
#define RT_CAUSTICS_VARIANT ((RT_FLAGS & (RT_FLAG_PATH_CORE | (3u << 26) | RT_FLAG_DEPTH_COMPOSITE_ENABLED)) == (RT_FLAG_PATH_CORE | (3u << 26) | RT_FLAG_DEPTH_COMPOSITE_ENABLED))
#define RT_PATH_WAVEFRONT_VARIANT ((RT_FLAGS & (RT_FLAG_PATH_CORE | (3u << 26))) == (RT_FLAG_PATH_CORE | (2u << 26)))
#define RT_FLAG_SCENE_NO_VOLUME (1u << 21) // No gas volume published lately: rt_volume_enabled() folds to false.
// No simulated gas lately, only dense boxes of mist: rt_volume_is_dense() folds to true. RT_FLAG_IR_ENHANCED's bit without
// indirect light reuse, which alone reads that one (all bits are taken).
#define RT_SCENE_NO_SIMULATED_GAS ((RT_FLAGS & (RT_FLAG_INDIRECT_REUSE_ENABLED | RT_FLAG_IR_ENHANCED)) == RT_FLAG_IR_ENHANCED)
// No material bounds a medium (or refraction is off): a path never travels in water, and caustics find nothing to refract
// into. The medium segments, their light and rt_caustics_enabled() fold away.
#define RT_FLAG_SCENE_NO_MEDIA (1u << 22)
#define RT_SCENE_ELIDES(m_flag) ((RT_FLAGS & (m_flag)) != 0u)

// Scene TLAS masks: bit 0 = opaque camera lane, bit 1 = bounce lane (opaque surfaces the camera sees or that cast
// shadows), bits 2-7 = shadow-caster groups. The transparent TLAS holds the blended surfaces the camera sees, on bit 1.
// rendering/pathtracing/tiny_far_cull takes the last group's bit as a camera-only lane (rt_tiny_bit(), 0 when off): tiny far
// instances sit on it alone, so camera rays meet them and shadow and bounce rays do not.
#define RT_VIS_MASK (0x01u | rt_tiny_bit())
#define RT_TMASK_TRANSPARENT 0x02u
#define RT_SHADOW_GROUPS_MASK 0xFCu
// Bounce rays also meet shadow-only instances (hidden from the camera, as in raster), so
// a hidden wall or ceiling still bounces light back into the room. They pass blended surfaces, whether these cast
// shadows or not: raygen peels those from the transparent TLAS (max_transparency_layers_indirect and _reflection).
#define RT_BOUNCE_MASK 0x02u
// Every opaque surface and every caster but those of the self-shadowing or tiny lanes the caller takes out.
#define RT_ANY_CASTER_MASK (0x01u | RT_SHADOW_GROUPS_MASK)

// Sample mode: 0/1/2 = 1/2/4 samples (compile-time), 3 = dynamic (RT_PARAM_SAMPLE_COUNT).
// Ray generation only: hit stages are specialized with these bits cleared (RT_HIT_STAGE_FLAGS_MASK in
// scene_shader_raytracing.h), so a sample count change keeps every hit group. Read them in raygen alone.
#define RT_SAMPLE_MODE_SHIFT 26u
#define RT_SAMPLE_MODE_MASK 0x3u
#define RT_SAMPLE_MODE_DYNAMIC 3u
#define RT_GET_SAMPLE_MODE() (RT_PATH_CORE_VARIANT ? 0u : ((RT_FLAGS >> RT_SAMPLE_MODE_SHIFT) & RT_SAMPLE_MODE_MASK))
#define RT_GET_SAMPLE_COUNT() (RT_GET_SAMPLE_MODE() == RT_SAMPLE_MODE_DYNAMIC \
				? max(1u, uint(get_rt_param(RT_PARAM_SAMPLE_COUNT)))          \
				: (1u << RT_GET_SAMPLE_MODE()))

#define RT_MAX_BOUNCES_SHIFT 28u
#define RT_MAX_BOUNCES_MASK 0xFu
#define RT_GET_MAX_BOUNCES() ((RT_FLAGS >> RT_MAX_BOUNCES_SHIFT) & RT_MAX_BOUNCES_MASK)

// Cull back faces by default; double-sided instances override via CULL_DISABLE flag.
#ifdef RT_RADIANCE_OPAQUE
// Timing only (BERLENGA_RT_RADIANCE_OPAQUE=1): camera and bounce rays take every candidate as opaque, so no any-hit
// runs for them (cut-outs drawn solid); shadow rays are unchanged. The ceiling of an opaque open sea for those rays
// (docs/ideas/water.md, "An opaque open sea per ray type").
#define RT_RAY_FLAGS (gl_RayFlagsCullBackFacingTrianglesEXT | gl_RayFlagsOpaqueEXT)
#else
#define RT_RAY_FLAGS gl_RayFlagsCullBackFacingTrianglesEXT
#endif

// Indirect rays (bounces, caustic photons, the specular inline ray) read opacity micromaps in their two-state form:
// unknown micro-triangles count as opaque, so alpha-tested foliage skips the any-hit (Indiana Jones and the Great
// Circle, NVIDIA 2025: trace pass 7.90 -> 3.58 ms). Camera and shadow rays keep the conservative four-state form
// and the exact alpha test (rendering/pathtracing/opacity_micromap_2state_indirect; docs/ideas/opacity-micromaps.md).
#ifdef RT_OMM_2STATE_INDIRECT
#extension GL_EXT_opacity_micromap : require
#define RT_INDIRECT_RAY_FLAGS (RT_RAY_FLAGS | gl_RayFlagsForceOpacityMicromap2StateEXT)
#else
#define RT_INDIRECT_RAY_FLAGS RT_RAY_FLAGS
#endif

// The sky's visibility ray (rt_sky_visibility(), rt_wf_sky_visibility()) asks whether the bounce ray from the same point
// would leave the scene, and the sky's sample is weighed by MIS against that bounce finding the sky. With
// rendering/pathtracing/opacity_micromap_2state_sky_visibility it reads the micromaps as that bounce ray does
// (two-state: no any-hit on micromapped cut-outs, the same leaves for both estimators); off, the four-state form and
// the exact alpha test. docs/ideas/pt-light-ray-cost.md.
// Where bounces peel blended surfaces it also meets the ones that cast shadows and keeps the light they let through,
// as the peeled bounce does; where they don't, both pass them.
#define RT_SKY_VISIBILITY_MASK (get_rt_param(RT_PARAM_MAX_TRANSPARENCY_LAYERS_INDIRECT) > 0.0 && get_rt_param(RT_PARAM_TRANSPARENT_COUNT) > 0.0 ? RT_BOUNCE_MASK | (RT_SHADOW_GROUPS_MASK & ~rt_tiny_bit()) : RT_BOUNCE_MASK)
#ifdef RT_OMM_2STATE_INDIRECT
#define RT_SKY_VISIBILITY_RAY_FLAGS (rt_material_feature(RT_MATERIAL_FEATURE_SKY_VISIBILITY_2STATE) ? RT_INDIRECT_RAY_FLAGS : RT_RAY_FLAGS)
#else
#define RT_SKY_VISIBILITY_RAY_FLAGS RT_RAY_FLAGS
#endif

// Light shadow rays (sun, lamps, emitters) read the micromaps in their two-state form where nobody can tell: the
// two-state cut-out strays from the exact one by less than a micro-triangle (its state is the texture's at its centre),
// so where the pixel's footprint at the shaded point is at least rendering/pathtracing/opacity_micromap_2state_shadow_footprint
// (RT_PARAM_OMM_SHADOW_FOOTPRINT, m; 0 = off) the shadow's edge moves by less than a pixel, and what a diffuse bounce
// finds is spread over far more than one. Nearer, the four-state form and the exact alpha test. The closest hit sets
// rt_omm_shadow_footprint; a stage that does not keeps the exact form. docs/ideas/leaf-shadow-rays.md.
#if defined(RT_OMM_2STATE_INDIRECT) || defined(RT_OMM_2STATE_EMULATE)
float rt_omm_shadow_footprint = 0.0;
#ifdef RT_OMM_2STATE_EMULATE
#define RT_RAY_FLAG_OMM_2STATE 0x400u // gl_RayFlagsForceOpacityMicromap2StateEXT, where the extension is missing.
#else
#define RT_RAY_FLAG_OMM_2STATE gl_RayFlagsForceOpacityMicromap2StateEXT
#endif
#define rt_shadow_omm_flags() ((get_rt_param(RT_PARAM_OMM_SHADOW_FOOTPRINT) > 0.0 && rt_omm_shadow_footprint >= get_rt_param(RT_PARAM_OMM_SHADOW_FOOTPRINT)) ? RT_RAY_FLAG_OMM_2STATE : 0u)
#else
#define rt_shadow_omm_flags() 0u
#endif

layout(set = 0, binding = 2, std140) uniform SceneDataBlock {
	SceneData data;
	SceneData prev_data;
}
scene_data_block;

layout(set = 0, binding = 14, std430) readonly buffer GlobalShaderUniformData {
	vec4 data[]; // Global uniforms, then the instances' (instance_uniforms_ofs).
}
global_shader_uniforms;

// Octahedral radiance-map UV (with border) for a world-space direction.
vec2 rt_sky_oct_uv(vec3 p_world_dir) {
	mat3 world_to_sky = scene_data_block.data.radiance_inverse_xform * mat3(scene_data_block.data.inv_view_matrix);
	vec2 border = vec2(scene_data_block.data.radiance_border_size,
			1.0 - scene_data_block.data.radiance_border_size * 2.0);
	return vec3_to_oct_with_border(world_to_sky * p_world_dir, border);
}

layout(set = 0, binding = 6, std140) uniform RaytracingParams {
	vec4 rt_params[RT_PARAM_COUNT / 4];
	mat4 prev_vp_unjittered;
	mat4 curr_vp_unjittered;
	// The anchor trace positions are relative to: the TLAS, lights, decals, the camera in
	// scene_data_block and the VPs above all hold world minus rt_origin.xyz (any-hit reads it
	// to hand user shaders absolute matrices).
	vec4 rt_origin;
	// The cage record table's address (x low, y high) and the TLAS index of the cage block's first record (z): a cage
	// tet entry shared by a MultiMesh's records (FLAG_CAGE_RECORD) finds the hit's record there. From word w on (0:
	// none), per record its MultiMesh's source slot, then from word 2w per slot its record buffer's address: what a
	// tet entry shared across MultiMeshes (no record address of its own) reads its records from.
	uvec4 rt_cage_records;
	// The rest tile table's address (x low, y high): per slot 8 words, the tile's instance data address (2), its
	// layout, its rest records' address (2), the cage record table index of its first row and its live list's first
	// word in the rest records. FLAG_REST_VARIANT entries read it. z: the word of the cage record table where each record's
	// plant pose starts (plant_poses.glsl; plus one, 0: none), 0 without a table.
	uvec4 rt_rest_tiles;
};

float get_rt_param(uint idx) {
	return rt_params[idx >> 2u][idx & 3u];
}

// The light a shadow ray has let through so far, rounded as its payload holds it between any-hits (path_pack(): half
// floats), so the inline query (raytracing_shadow_inline_inc.glsl) and the pipeline's any-hit decide on equal values.
vec3 rt_shadow_payload_round(vec3 p_transmittance) {
	const vec3 t = clamp(p_transmittance, vec3(0.0), vec3(65504.0));
	return max(vec3(unpackHalf2x16(packHalf2x16(t.rg)), unpackHalf2x16(packHalf2x16(vec2(t.b, 0.0))).x), vec3(0.0));
}

// Whether a shadow ray goes on past a caster that let r_transmittance of the light through so far (back light,
// transmission, blended coverage); false stops it there, blocked. With rendering/pathtracing/shadow_transmittance_roulette
// (RT_PARAM_SHADOW_ROULETTE) above 0, light below that share plays Russian roulette: kept with probability
// light / threshold and divided by it, so the shadow keeps its expected value while a ray through a deep stack of thin
// casters (a meadow toward a low sun) stops after a couple more of them instead of filtering through every one (Arvo
// and Kirk 1990, "Particle Transport and Image Synthesis"; Novak et al. 2014 residual ratio tracking roulettes
// transmittance the same way; Enderton et al. 2010 / Sun et al. 2025 take coverage stochastically on ray tracing
// hardware). The draw hashes the ray and the candidate (instance, geometry, primitive), never a running state, so the
// any-hit, its shadow callable and the inline query decide each candidate alike in any traversal order, and a frame
// repeats exactly. Off: filtered down to 1e-3, as before.
// p_thin_share: above 0 once the ray has passed a thin caster, the share of the rays that filter through those. Its light
// will be divided by that share (rt_thin_shadow_weight()), so the share is the threshold too: light T under it then
// arrives as share / share = 1 with chance share * T / share = T, whatever the share, and fewer rays can filter without
// more noise (docs/ideas/thin-shadow-casters.md, "One roulette, not two").
bool rt_shadow_transmittance_goes_on(inout vec3 r_transmittance, vec3 p_origin, vec3 p_direction, uint p_instance, uint p_geometry, uint p_primitive, float p_thin_share) {
	float threshold = get_rt_param(RT_PARAM_SHADOW_ROULETTE);
	if (!(threshold > 0.0)) {
		return max(r_transmittance.r, max(r_transmittance.g, r_transmittance.b)) > 1e-3;
	}
	if (p_thin_share > 0.0) {
		threshold = min(threshold, p_thin_share);
	}
	r_transmittance = rt_shadow_payload_round(r_transmittance);
	const float light = max(r_transmittance.r, max(r_transmittance.g, r_transmittance.b));
	if (light >= threshold) {
		return true;
	}
	if (!(light > 0.0)) {
		return false;
	}
	const uvec3 o = floatBitsToUint(p_origin);
	const uvec3 d = floatBitsToUint(p_direction);
	uint h = pcg_hash(o.x ^ pcg_hash(o.y ^ pcg_hash(o.z ^ pcg_hash(d.x ^ pcg_hash(d.y ^ pcg_hash(d.z ^ uint(get_rt_param(RT_PARAM_FRAME_INDEX))))))));
	h = pcg_hash(h ^ pcg_hash(p_instance ^ pcg_hash(p_geometry ^ pcg_hash(p_primitive))));
	const float keep = light / threshold;
	if (float(h >> 8u) * (1.0 / 16777216.0) >= keep) {
		return false;
	}
	r_transmittance = rt_shadow_payload_round(r_transmittance / keep);
	return true;
}

// Thin casters (RT_BLEND_CLASS_THIN: grass blades, herb leaves) let a few percent of the light through. They carry the
// opaque geometry flag, so every ray meets them in hardware, with no any-hit. Only this share of the light's shadow
// rays (rendering/pathtracing/thin_shadow_ray_share, RT_PARAM_THIN_SHADOW_SHARE) traces with NoOpaque and filters
// through them, and what it finds past one is divided by the share (rt_thin_shadow_weight()); the rest stop at the
// first blade. A ray that meets no thin caster answers alike either way, so the mean is exact and only the light let
// through is sampled: Russian roulette (Arvo and Kirk 1990) played before the ray, on the one term that needs a shader.
// docs/ideas/thin-shadow-casters.md. The draw hashes the ray and p_rng without advancing it: a traced ray and its
// inline query decide alike, and the other random numbers do not move.
// Set around a shadow ray that only asks whether the segment is clear (a ReSTIR reconnection): thin casters are solid.
bool rt_shadow_clear_only = false;

// One draw for all the shadow rays of a path vertex, from the random state its hit receives (p_rng). The ray generation
// shader makes the same draw before it reorders the threads (rendering/pathtracing/ser_thin_shadow_hint), so that the
// rays that run a shader at every blade share their groups, and a group of rays that need none never waits for one.
// p_share: rt_thin_shadow_vertex_share().
bool rt_thin_shadow_vertex_filters(uint p_rng, float p_share) {
	return float(pcg_hash(pcg_hash(p_rng ^ 0x7468696eu)) >> 8u) * (1.0 / 16777216.0) < p_share;
}

// The closest hit's draw: 1 its shadow rays stop at thin casters, 2 they filter through them, 0 each ray draws its own.
uint rt_thin_shadow_choice = 0u;
// The share that draw was made with. Read only where the choice is 1 or 2.
float rt_thin_shadow_choice_share = 1.0;

// The share the ray at hand is drawn with.
float rt_thin_shadow_share() {
	return rt_thin_shadow_choice != 0u ? rt_thin_shadow_choice_share : get_rt_param(RT_PARAM_THIN_SHADOW_SHARE);
}

// The share a ray carries to its any-hits and shadow callables, for rt_shadow_transmittance_goes_on(): 0 for a ray that
// does not filter. In 16 bits, which is what a callable has room for, so that a traced ray and its inline query compare
// against one value.
uint rt_thin_shadow_code(float p_share) {
	return clamp(uint(p_share * 65535.0 + 0.5), 1u, 65535u);
}
uint rt_thin_shadow_share_code(bool p_filters) {
	return p_filters ? rt_thin_shadow_code(rt_thin_shadow_share()) : 0u;
}
float rt_thin_shadow_share_decode(uint p_code) {
	return float(p_code) * (1.0 / 65535.0);
}

bool rt_thin_shadow_filters(vec3 p_origin, vec3 p_direction, uint p_rng) {
	const float share = get_rt_param(RT_PARAM_THIN_SHADOW_SHARE);
	if (rt_shadow_clear_only || !(share > 0.0)) {
		return false; // Off: thin casters are not flagged opaque, and every ray filters through them.
	}
	if (rt_thin_shadow_choice != 0u) {
		return rt_thin_shadow_choice == 2u;
	}
	const uvec3 o = floatBitsToUint(p_origin);
	const uvec3 d = floatBitsToUint(p_direction);
	uint h = pcg_hash(o.x ^ pcg_hash(o.y ^ pcg_hash(o.z ^ pcg_hash(d.x ^ pcg_hash(d.y ^ pcg_hash(d.z ^ uint(get_rt_param(RT_PARAM_FRAME_INDEX))))))));
	h = pcg_hash(h ^ pcg_hash(p_rng ^ 0x7468696eu));
	return float(h >> 8u) * (1.0 / 16777216.0) < share;
}

// The weight of the light a ray that rt_thin_shadow_filters() chose found, p_passed: past at least one thin caster.
float rt_thin_shadow_weight(bool p_filters, bool p_passed) {
	return p_filters && p_passed ? 1.0 / rt_thin_shadow_share() : 1.0;
}

// RT_PARAM_SELF_SHADOW_MASK: low byte = the SELF_SHADOWING group bit, next byte = the tiny far lane's bit.
uint rt_tiny_bit() {
	return (uint(get_rt_param(RT_PARAM_SELF_SHADOW_MASK)) >> 8u) & 0xFFu;
}

uint rt_self_shadow_bit() {
	return uint(get_rt_param(RT_PARAM_SELF_SHADOW_MASK)) & 0xFFu;
}

// True when the RT_MATERIAL_FEATURE_* setting p_feature is on.
bool rt_material_feature(uint p_feature) {
	return (uint(get_rt_param(RT_PARAM_MATERIAL_FEATURES)) & p_feature) != 0u;
}

// Project a world-space point to UV through an unjittered VP.
vec2 project_uv(vec3 world_pos, mat4 vp) {
	vec4 clip = vp * vec4(world_pos, 1.0);
	return clip.xy / clip.w * 0.5 + 0.5;
}

// The cell index of trace position p on a world grid of size p_cell, as if taken in
// absolute world space: cells stay put when the anchor moves. The anchor's whole cells are
// added as integers, so the index is exact far from the world origin.
ivec3 rt_world_cell(vec3 p, float p_cell) {
	vec3 a = rt_origin.xyz / p_cell;
	vec3 a_whole = floor(a);
	return ivec3(a_whole) + ivec3(floor(p / p_cell + (a - a_whole)));
}

#if !defined(RT_STAGE_ANY_HIT) && !defined(RT_STAGE_CALLABLE)

// Uses unjittered VP matrices matching the raster motion_vectors_store convention.
vec2 rt_motion_vector(vec3 p_pos, vec3 p_prev_pos) {
	return project_uv(p_prev_pos, prev_vp_unjittered) - project_uv(p_pos, curr_vp_unjittered);
}

// Ray cones (texture level of detail): the pixel's spread angle, 0 for an orthogonal camera,
// whose rays start one pixel's footprint wide instead and never spread.
bool rt_cone_orthogonal() {
	return scene_data_block.data.projection_matrix[3][3] != 0.0;
}
float rt_cone_spread_angle() {
	return rt_cone_orthogonal() ? 0.0 : atan(2.0 / (abs(scene_data_block.data.projection_matrix[1][1]) * float(RT_LAUNCH_SIZE.y)));
}
float rt_cone_eye_width() {
	return rt_cone_orthogonal() ? 2.0 / (abs(scene_data_block.data.projection_matrix[1][1]) * float(RT_LAUNCH_SIZE.y)) : 0.0;
}

float rt_ndc_depth(vec3 p_world_pos) {
	mat4 view_mat = transpose(mat4(scene_data_block.data.view_matrix[0],
			scene_data_block.data.view_matrix[1],
			scene_data_block.data.view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));
	vec4 clip_pos = scene_data_block.data.projection_matrix * vec4((view_mat * vec4(p_world_pos, 1.0)).xyz, 1.0);
	return clip_pos.z / clip_pos.w;
}

#ifdef DLSS_RR_ENABLED
// Coherent, and rt_velocity_image too: the camera's hit leaves values here that a later hit and raygen act on
// (dlss_rr_hand_over_specular_motion()), and a reorder between them may move the path to another shader core, whose own
// cache would still hold the old ones. The hit ends its writes with memoryBarrierImage().
// Without RT_REFLECTION_MOTION_LATE (rendering/pathtracing/reflection_motion_after_paths) nothing reads them back.
#ifdef RT_REFLECTION_MOTION_LATE
#define RT_GUIDE_ACCESS coherent
#else
#define RT_GUIDE_ACCESS
#endif
layout(set = 0, binding = 9, rgba16f) RT_GUIDE_ACCESS uniform image2D dlss_rr_diffuse_albedo;
layout(set = 0, binding = 10, rgba16f) RT_GUIDE_ACCESS uniform image2D dlss_rr_specular_albedo;
layout(set = 0, binding = 11, rgba8_snorm) RT_GUIDE_ACCESS uniform image2D dlss_rr_normal_roughness; // Created R8G8B8A8_SNORM (render_raytracing.cpp).
layout(set = 0, binding = 12, rg16f) RT_GUIDE_ACCESS uniform image2D dlss_rr_specular_motion_vectors;

// Share of a surface's reflectance leaving through the specular lobe, by Rec. 709 luminance.
float dlss_rr_specular_share(vec3 p_diffuse, vec3 p_specular) {
	const vec3 rec709 = vec3(0.2126, 0.7152, 0.0722);
	float specular = dot(p_specular, rec709);
	return specular / max(specular + dot(p_diffuse, rec709), 0.0001);
}

void dlss_rr_write_specular_motion_vector(vec2 p_mv) {
	imageStore(dlss_rr_specular_motion_vectors, ivec2(RT_LAUNCH_ID.xy), vec4(p_mv, 0.0, 0.0));
}

// DLSS-RR handles near-black albedo; unlike NRD's 0.04 floor, a metal's diffuse must stay ~0 or RR
// filters part of its reflection as diffuse. Only both guides at zero is invalid (RTXPT floor).
#define DLSS_RR_MIN_ALBEDO 0.0001
void dlss_rr_write_albedo_guides_alpha(vec3 p_diffuse, vec3 p_specular, float p_diffuse_alpha, float p_specular_alpha) {
	ivec2 pixel = ivec2(RT_LAUNCH_ID.xy);
	vec3 diffuse = clamp(p_diffuse, vec3(0.0), vec3(1.0));
	vec3 specular = clamp(p_specular, vec3(0.0), vec3(1.0));
	if (dot(diffuse + specular, vec3(1.0 / 3.0)) < DLSS_RR_MIN_ALBEDO) {
		diffuse += DLSS_RR_MIN_ALBEDO;
	}
	imageStore(dlss_rr_diffuse_albedo, pixel, vec4(diffuse, p_diffuse_alpha));
	imageStore(dlss_rr_specular_albedo, pixel, vec4(specular, p_specular_alpha));
}
void dlss_rr_write_albedo_guides(vec3 p_diffuse, vec3 p_specular) {
	dlss_rr_write_albedo_guides_alpha(p_diffuse, p_specular, 1.0, 1.0);
}

// The velocity of a sharp metal waits for its reflection's motion with this in y, far past any motion, and the surface's
// largest curvature in x (dlss_rr_hand_over_specular_motion()).
#define DLSS_RR_VELOCITY_OWED 4096.0
#endif

// Binding 14 is reserved for GlobalShaderUniformData (declared above).
// Samplers occupy 16-27 (see raytracing_samplers_inc.glsl); velocity sits at
// the first free slot past them so we do not collide with either.
#ifdef DLSS_RR_ENABLED
layout(set = 0, binding = 28, rg16f) RT_GUIDE_ACCESS uniform image2D rt_velocity_image;
#else
layout(set = 0, binding = 28, rg16f) uniform image2D rt_velocity_image;
#endif
layout(set = 0, binding = 15, r32f) uniform image2D rt_depth_image;
// A shader medium's scattering (RT_MEDIUM_CODE_SCATTER), from the hit that entered it to raygen.
layout(set = 0, binding = 50, r32ui) uniform uimage2D rt_medium_image;

#ifdef DLSS_RR_ENABLED
// Reflection through a plane with unit normal p_n; the sign of p_n does not matter.
mat3 dlss_rr_householder(vec3 p_n) {
	return mat3(1.0) - 2.0 * outerProduct(p_n, p_n);
}

// Primary surface replacement: writes motion and albedo guides of a surface seen through the primary
// mirror (and any mirrors after it, p_chain_throughput). Depth and normal/roughness stay the mirror's,
// texture-modulated roughness flips replacement per texel and replaced depth would tear there.
// Reads the primary mirror's albedos back from this pixel's guides, so it must run before anything
// else overwrites them.
void dlss_rr_write_replaced_guides(vec3 p_virtual_pos, vec3 p_virtual_motion, vec3 p_chain_throughput,
		vec3 p_hit_diffuse, vec3 p_hit_specular) {
	ivec2 pixel = ivec2(RT_LAUNCH_ID.xy);
	vec3 own_diffuse = imageLoad(dlss_rr_diffuse_albedo, pixel).rgb;
	vec3 own_specular = imageLoad(dlss_rr_specular_albedo, pixel).rgb;
	vec2 mv = rt_motion_vector(p_virtual_pos, p_virtual_pos + p_virtual_motion);
	dlss_rr_write_specular_motion_vector(mv);
	imageStore(rt_velocity_image, pixel, vec4(mv, 0.0, 0.0));
	// Seen through the chain, the reflected surface is scaled by its throughput; the mirror's own
	// diffuse stays on top and its specular hands over by its specular share.
	vec3 throughput = own_specular * p_chain_throughput;
	dlss_rr_write_albedo_guides(throughput * p_hit_diffuse + own_diffuse,
			mix(own_specular, throughput * p_hit_specular, dlss_rr_specular_share(own_diffuse, own_specular)));
}
#endif

#endif // !RT_STAGE_ANY_HIT && !RT_STAGE_CALLABLE

// Shared hitAttributeEXT layout for all hit-group stages.
// Vulkan requires every shader in a hit group to agree on this layout.
#if defined(RT_STAGE_CLOSEST_HIT) || defined(RT_STAGE_ANY_HIT) || defined(RT_STAGE_INTERSECTION)
struct HitAttribs {
	vec2 bary_or_uv;
#ifdef ENABLE_INTERSECTION_SHADERS
	uint packed_normal; // xyz: snorm8 normal,  w: delta.x FP16 low byte.
	uint packed_tangent; // xyz: snorm8 tangent, w: delta.x FP16 high byte.
	uint prev_pos_delta_yz; // packHalf2x16(delta.y, delta.z).
#endif
};
#ifdef RT_STAGE_SHADE
HitAttribs hit_attribs; // the recorded hit's (path_core 2 shade kernels)
#else
hitAttributeEXT HitAttribs hit_attribs;
#endif
#endif

// The hit record a trace takes (traceRayEXT's sbtRecordOffset): bounce hit groups (rt_sbt_ray_type() in
// raytracing_inc.glsl, PR 454) give rays past the camera's hit a smaller record. Without them, one record a slot.
#ifndef rt_sbt_ray_type
#define rt_sbt_ray_type(m_packed) 0u
#endif

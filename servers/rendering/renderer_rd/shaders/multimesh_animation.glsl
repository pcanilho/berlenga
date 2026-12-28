#[compute]

#version 450

#VERSION_DEFINES

// Baked bone animation for MultiMesh crowds (docs/ideas/mobile-animated-crowds.md). One thread per bone of every
// instance posed this frame (MultiMeshPoseSchedule picks them): sample the instance's clip (and the clip it blends to, on
// the same normalised phase) from the bone animation buffer, on a Catmull-Rom curve through the four nearest baked
// frames, place it, and write the bone's record. The records are MultiMesh instance bones
// (multimesh_set_bones_per_instance()), so the Forward+ and Mobile vertex shaders skin from them as they do for particle
// trails, and culling, LODs, shadows and motion vectors read them as any record.

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// MultiMesh records, 5 vec4 each: three rows of the 3x4 transform, colour, custom data.
layout(set = 0, binding = 0, std430) buffer restrict Records {
	vec4 data[];
}
records;

#ifndef MODE_CARDS
// Skin matrix of each bone per baked frame, three rows: ((frame * bone_count) + bone) * 3.
layout(set = 0, binding = 1, std430) buffer restrict readonly Frames {
	vec4 data[];
}
frames;
#endif

// Per clip: first frame, frame count, frames per second, loops (1, or 2 for a ping-pong cycle) or holds its last frame (0).
layout(set = 0, binding = 2, std430) buffer restrict readonly Clips {
	vec4 data[];
}
clips;

// Per instance, 6 vec4: three rows of its placement, colour, custom data, playback.
// Playback: x clip + 4096 * blend clip, y blend weight to the blend clip, z rate, w offset (seconds).
layout(set = 0, binding = 3, std430) buffer restrict readonly Instances {
	vec4 data[];
}
instances;

#ifdef MODE_CARDS
// Per clip: the first pose its cards hold, how many.
layout(set = 0, binding = 4, std430) buffer restrict readonly ClipPoses {
	uvec2 data[];
}
clip_poses;
#else
// The figures this pass writes, when not all of them in order. The top bit: only copy the pose of the other half.
layout(set = 0, binding = 4, std430) buffer restrict readonly Poses {
	uint data[];
}
poses;
#endif

// The placement each instance comes from, three rows: with a fraction below 1 it is drawn on its way from there.
layout(set = 0, binding = 5, std430) buffer restrict readonly PreviousPlacements {
	vec4 data[];
}
previous_placements;

layout(push_constant, std430) uniform Params {
	uint instance_count;
	uint bone_count;
	uint clip_count;
	uint record_base; // Record where this frame's half starts (the current motion-vector half).

	float time;
	uint previous_base; // Where the other half starts.
	uint pose_count;
	bool use_list;

	float fraction;
	uint pad0;
	uint pad1;
	uint pad2;
}
params;

// Where the instance is drawn. MultiMeshPoseSchedule::blend_placement() does the same.
void drawn_placement(uint p_instance, out vec4 p0, out vec4 p1, out vec4 p2) {
	uint io = p_instance * 6u;
	p0 = instances.data[io];
	p1 = instances.data[io + 1u];
	p2 = instances.data[io + 2u];
	float fraction = params.fraction;
	if (fraction >= 1.0) {
		return;
	}
	uint po = p_instance * 3u;
	vec4 b0 = previous_placements.data[po];
	vec4 b1 = previous_placements.data[po + 1u];
	vec4 b2 = previous_placements.data[po + 2u];
	// Each axis turns and stretches; half a turn has no way to go, and takes the nearer end.
	vec3 before = sqrt(b0.xyz * b0.xyz + b1.xyz * b1.xyz + b2.xyz * b2.xyz);
	vec3 now = sqrt(p0.xyz * p0.xyz + p1.xyz * p1.xyz + p2.xyz * p2.xyz);
	if (any(lessThanEqual(min(before, now), vec3(0.0)))) {
		return; // Hidden at either end, or without a previous placement: it jumps.
	}
	vec4 m0 = mix(b0, p0, fraction);
	vec4 m1 = mix(b1, p1, fraction);
	vec4 m2 = mix(b2, p2, fraction);
	vec3 straight = sqrt(m0.xyz * m0.xyz + m1.xyz * m1.xyz + m2.xyz * m2.xyz);
	vec3 wanted = mix(before, now, fraction);
	bvec3 half_turn = lessThan(straight, wanted * 1e-3);
	vec3 stretch = wanted / max(straight, wanted * 1e-3);
	bool late = fraction >= 0.5;
	p0 = vec4(mix(m0.xyz * stretch, late ? p0.xyz : b0.xyz, half_turn), m0.w);
	p1 = vec4(mix(m1.xyz * stretch, late ? p1.xyz : b1.xyz, half_turn), m1.w);
	p2 = vec4(mix(m2.xyz * stretch, late ? p2.xyz : b2.xyz, half_turn), m2.w);
}

#ifndef MODE_CARDS
// The four baked frames around a normalized phase and their Catmull-Rom weights. A straight blend of two cuts the corner
// of every arc between them, which shows close up.
void clip_frames(uint p_clip, float p_phase, out uvec4 r_frames, out vec4 r_weights) {
	vec4 c = clips.data[p_clip];
	uint first = uint(c.x);
	uint count = max(uint(c.y), 1u);
	bool loops = c.w > 0.5;
	float pos = loops ? fract(p_phase) * float(count) : clamp(p_phase, 0.0, 1.0) * float(count - 1u);
	uint f = min(uint(pos), count - 1u);
	float w = pos - floor(pos);
	r_weights = 0.5 * vec4(w * (w * (2.0 - w) - 1.0), w * w * (3.0 * w - 5.0) + 2.0, w * (w * (4.0 - 3.0 * w) + 1.0), w * w * (w - 1.0));
	if (loops) {
		// Looping clips are baked over [0, length): the frame after the last is the first.
		r_frames = first + (uvec4(f) + uvec4(count - 1u, 0u, 1u, 2u)) % count;
	} else {
		// Past either end, the curve goes on straight.
		if (f == 0u) {
			r_weights.yz += r_weights.x * vec2(2.0, -1.0);
			r_weights.x = 0.0;
		}
		if (f + 2u >= count) {
			r_weights.zy += r_weights.w * vec2(2.0, -1.0);
			r_weights.w = 0.0;
		}
		r_frames = first + uvec4(max(f, 1u) - 1u, f, min(uvec2(f) + uvec2(1u, 2u), uvec2(count - 1u)));
	}
}

void sample_clip(uint p_clip, float p_phase, uint p_bone, out vec4 r0, out vec4 r1, out vec4 r2) {
	uvec4 f;
	vec4 w;
	clip_frames(p_clip, p_phase, f, w);
	uvec4 o = (f * params.bone_count + p_bone) * 3u;
	r0 = frames.data[o.x] * w.x + frames.data[o.y] * w.y + frames.data[o.z] * w.z + frames.data[o.w] * w.w;
	r1 = frames.data[o.x + 1u] * w.x + frames.data[o.y + 1u] * w.y + frames.data[o.z + 1u] * w.z + frames.data[o.w + 1u] * w.w;
	r2 = frames.data[o.x + 2u] * w.x + frames.data[o.y + 2u] * w.y + frames.data[o.z + 2u] * w.z + frames.data[o.w + 2u] * w.w;
}

#endif // MODE_CARDS

// Clip length in seconds, for the phase: a looping clip spans count frames, a held one count - 1.
float clip_length(uint p_clip) {
	vec4 c = clips.data[p_clip];
	float spans = c.w > 0.5 ? c.y : max(c.y - 1.0, 1.0);
	return max(spans / max(c.z, 1e-6), 1e-6);
}

#ifdef MODE_CARDS
// Each figure's card (docs/ideas/crowd-impostors.md): its placement and colour, and the pose nearest to where it is in the
// clip that weighs most. MultiMeshPoseSchedule::card_pose() picks poses alike.
void main() {
	uint instance = gl_GlobalInvocationID.x;
	if (instance >= params.instance_count) {
		return;
	}
	uint io = instance * 6u;
	vec4 playback = instances.data[io + 5u];
	uint packed_clips = uint(max(playback.x, 0.0));
	uint clip_a = min(packed_clips & 4095u, params.clip_count - 1u);
	uint clip_b = min(packed_clips >> 12u, params.clip_count - 1u);
	float phase = (params.time * playback.z + playback.w) / clip_length(clip_a);
	uint clip = playback.y > 0.5 ? clip_b : clip_a;
	uvec2 held = clip_poses.data[clip];
	uint pose = held.x;
	if (clips.data[clip].w > 0.5) {
		pose += uint(floor(fract(phase) * float(held.y) + 0.5)) % held.y;
	} else {
		pose += uint(floor(clamp(phase, 0.0, 1.0) * float(held.y - 1u) + 0.5));
	}
	uint ro = (params.record_base + instance) * 5u;
	vec4 p0, p1, p2;
	drawn_placement(instance, p0, p1, p2);
	records.data[ro + 0u] = p0;
	records.data[ro + 1u] = p1;
	records.data[ro + 2u] = p2;
	records.data[ro + 3u] = instances.data[io + 3u];
	records.data[ro + 4u] = vec4(float(pose), 1.0, instances.data[io + 4u].zw); // The rest stays the figure's own.
}
#else
void main() {
	uint id = gl_GlobalInvocationID.x;
	if (id >= params.pose_count * params.bone_count) {
		return;
	}
	uint instance = id / params.bone_count;
	uint bone = id - instance * params.bone_count;
	bool copy = false;
	if (params.use_list) {
		uint pose = poses.data[instance];
		instance = pose & 0x7FFFFFFFu;
		copy = pose != instance;
	}
	uint record = instance * params.bone_count + bone;
	uint ro = (params.record_base + record) * 5u;
	if (copy) {
		uint po = (params.previous_base + record) * 5u;
		for (uint i = 0u; i < 5u; i++) {
			records.data[ro + i] = records.data[po + i];
		}
		return;
	}
	uint io = instance * 6u;

	vec4 playback = instances.data[io + 5u];
	uint packed_clips = uint(max(playback.x, 0.0));
	uint clip_a = min(packed_clips & 4095u, params.clip_count - 1u);
	uint clip_b = min(packed_clips >> 12u, params.clip_count - 1u);
	float blend = clamp(playback.y, 0.0, 1.0);

	// Both clips play on the first clip's normalised phase (a sync group: walk and run keep their feet together).
	float phase = (params.time * playback.z + playback.w) / clip_length(clip_a);

	vec4 s0, s1, s2;
	sample_clip(clip_a, phase, bone, s0, s1, s2);
	if (blend > 0.0 && clip_b != clip_a) {
		vec4 t0, t1, t2;
		sample_clip(clip_b, phase, bone, t0, t1, t2);
		s0 = mix(s0, t0, blend);
		s1 = mix(s1, t1, blend);
		s2 = mix(s2, t2, blend);
	}

	// Record = placement * skin, both 3x4 stored as rows (basis row, origin in w).
	vec4 p0, p1, p2;
	drawn_placement(instance, p0, p1, p2);
	records.data[ro + 0u] = p0.x * s0 + p0.y * s1 + p0.z * s2 + vec4(0.0, 0.0, 0.0, p0.w);
	records.data[ro + 1u] = p1.x * s0 + p1.y * s1 + p1.z * s2 + vec4(0.0, 0.0, 0.0, p1.w);
	records.data[ro + 2u] = p2.x * s0 + p2.y * s1 + p2.z * s2 + vec4(0.0, 0.0, 0.0, p2.w);
	records.data[ro + 3u] = instances.data[io + 3u];
	records.data[ro + 4u] = instances.data[io + 4u];
}
#endif // MODE_CARDS

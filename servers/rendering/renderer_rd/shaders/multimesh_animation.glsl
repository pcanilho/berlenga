#[compute]

#version 450

#VERSION_DEFINES

// Baked bone animation for MultiMesh crowds (docs/ideas/mobile-animated-crowds.md). One thread per bone of every
// animated instance: sample the instance's clip (and the clip it blends to, on the same normalised phase) from the bone
// animation buffer, blend between the two nearest baked frames, place it, and write the bone's record. The records are
// MultiMesh instance bones (multimesh_set_bones_per_instance()), so the Forward+ and Mobile vertex shaders skin from
// them as they do for particle trails, and culling, LODs, shadows and motion vectors read them as any record.

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// MultiMesh records, 5 vec4 each: three rows of the 3x4 transform, colour, custom data.
layout(set = 0, binding = 0, std430) buffer restrict writeonly Records {
	vec4 data[];
}
records;

// Skin matrix of each bone per baked frame, three rows: ((frame * bone_count) + bone) * 3.
layout(set = 0, binding = 1, std430) buffer restrict readonly Frames {
	vec4 data[];
}
frames;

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

layout(push_constant, std430) uniform Params {
	uint instance_count;
	uint bone_count;
	uint clip_count;
	uint record_base; // Record where this frame's half starts (the current motion-vector half).

	float time;
	uint pad0;
	uint pad1;
	uint pad2;
}
params;

// The two baked frames around a normalised phase and the weight of the second.
void clip_frames(uint p_clip, float p_phase, out uint r_f0, out uint r_f1, out float r_w) {
	vec4 c = clips.data[p_clip];
	uint first = uint(c.x);
	uint count = max(uint(c.y), 1u);
	float pos;
	if (c.w > 0.5) {
		// Looping clips are baked over [0, length): the frame after the last is the first.
		pos = fract(p_phase) * float(count);
		uint f = min(uint(pos), count - 1u);
		r_f0 = first + f;
		r_f1 = first + (f + 1u) % count;
	} else {
		pos = clamp(p_phase, 0.0, 1.0) * float(count - 1u);
		uint f = min(uint(pos), count - 1u);
		r_f0 = first + f;
		r_f1 = first + min(f + 1u, count - 1u);
	}
	r_w = pos - floor(pos);
}

void read_skin(uint p_frame, uint p_bone, out vec4 r0, out vec4 r1, out vec4 r2) {
	uint o = (p_frame * params.bone_count + p_bone) * 3u;
	r0 = frames.data[o + 0u];
	r1 = frames.data[o + 1u];
	r2 = frames.data[o + 2u];
}

void sample_clip(uint p_clip, float p_phase, uint p_bone, out vec4 r0, out vec4 r1, out vec4 r2) {
	uint f0, f1;
	float w;
	clip_frames(p_clip, p_phase, f0, f1, w);
	vec4 a0, a1, a2;
	read_skin(f0, p_bone, a0, a1, a2);
	if (w > 0.0 && f1 != f0) {
		vec4 b0, b1, b2;
		read_skin(f1, p_bone, b0, b1, b2);
		a0 = mix(a0, b0, w);
		a1 = mix(a1, b1, w);
		a2 = mix(a2, b2, w);
	}
	r0 = a0;
	r1 = a1;
	r2 = a2;
}

// Clip length in seconds, for the phase: a looping clip spans count frames, a held one count - 1.
float clip_length(uint p_clip) {
	vec4 c = clips.data[p_clip];
	float spans = c.w > 0.5 ? c.y : max(c.y - 1.0, 1.0);
	return max(spans / max(c.z, 1e-6), 1e-6);
}

void main() {
	uint id = gl_GlobalInvocationID.x;
	if (id >= params.instance_count * params.bone_count) {
		return;
	}
	uint instance = id / params.bone_count;
	uint bone = id - instance * params.bone_count;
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
	vec4 p0 = instances.data[io + 0u];
	vec4 p1 = instances.data[io + 1u];
	vec4 p2 = instances.data[io + 2u];
	uint ro = (params.record_base + id) * 5u;
	records.data[ro + 0u] = p0.x * s0 + p0.y * s1 + p0.z * s2 + vec4(0.0, 0.0, 0.0, p0.w);
	records.data[ro + 1u] = p1.x * s0 + p1.y * s1 + p1.z * s2 + vec4(0.0, 0.0, 0.0, p1.w);
	records.data[ro + 2u] = p2.x * s0 + p2.y * s1 + p2.z * s2 + vec4(0.0, 0.0, 0.0, p2.w);
	records.data[ro + 3u] = instances.data[io + 3u];
	records.data[ro + 4u] = instances.data[io + 4u];
}
